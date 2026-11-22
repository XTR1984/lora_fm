#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Lora FM GUI / CLI.

Запуск без аргументов -> GUI.
Запуск с аргументами  -> старый CLI-режим (см. --help).

Зависимости:
    pip install pyserial
    pip install sounddevice          # опционально, для --play / "Play audio"
    sudo apt install python3-tk      # если tkinter отсутствует
    sudo apt install libportaudio2   # для sounddevice на Linux
"""
import sys
import os
import json
import time
import socket
import struct
import threading
import queue
import argparse
from pathlib import Path

import serial  # pyserial

try:
    import tkinter as tk
    from tkinter import ttk, filedialog, messagebox
    HAS_TK = True
except ImportError:
    HAS_TK = False

try:
    import sounddevice as sd
    HAS_SD = True
except Exception:
    HAS_SD = False


SETTINGS_FILE = Path.home() / ".lora_fm_gui.json"

DEFAULT_SETTINGS = {
    "freq": 868000000,
    "fcorr": 0,
    "rate": 8000,
    "txpower": 2,
    "port": "/dev/ttyACM0",
    "baud": 230400,
    "duration": 16000,
    "host": "",
    "tcp_port": 1234,
    "input": "",
    "output": "",
    "mode": "rx",           # rx | tx | carrier
    "play_audio": False,
    "audio_device": "",
}


# ---------------------------------------------------------------------------
# Settings
# ---------------------------------------------------------------------------
def load_settings():
    s = dict(DEFAULT_SETTINGS)
    try:
        if SETTINGS_FILE.exists():
            s.update(json.loads(SETTINGS_FILE.read_text()))
    except Exception as e:
        print(f"Settings load error: {e}", file=sys.stderr)
    return s


def save_settings(s):
    try:
        SETTINGS_FILE.write_text(json.dumps(s, indent=2))
    except Exception as e:
        print(f"Settings save error: {e}", file=sys.stderr)


# ---------------------------------------------------------------------------
# Low-level protocol helpers
# ---------------------------------------------------------------------------
def send_init(ser: serial.Serial, freq, rate, bitrate, log=print):
    ser.reset_input_buffer()
    time.sleep(1)
    ser.reset_input_buffer()
    cmd = f"init:{freq}:{rate}:{str(bitrate)}\r\n"
    log(cmd.strip())
    ser.write(cmd.encode("utf-8"))
    ser.flushOutput()
    data = ser.readline()
    log(repr(data))
    if data != b"ok\r\n":
        log("Init failed")
        return False
    log("Init ok")
    return True


def send_init_tcp(sock: socket.socket, freq, rate, bitrate, log=print):
    cmd = f"init:{freq}:{rate}:{str(bitrate)}\r\n"
    log(cmd.strip())
    sock.send(cmd.encode("utf-8"))
    data = b""
    while not data.endswith(b"\r\n"):
        chunk = sock.recv(1)
        if not chunk:
            break
        data += chunk
    log(repr(data))
    if data != b"ok\r\n":
        log("Init failed")
        return False
    log("Init ok")
    return True


def connect_to_host(host, port=1234, log=print):
    sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    sock.connect((host, port))
    log(f"Connected to {host}:{port}")
    return sock


# ---------------------------------------------------------------------------
# Audio player (RX -> sound card)
# ---------------------------------------------------------------------------
class AudioPlayer(threading.Thread):
    """Проигрывает сырые int16 mono из очереди в звуковую карту."""

    def __init__(self, samplerate, log, stop_event,
                 device=None, max_queue_seconds=2.0):
        super().__init__(daemon=True)
        self.samplerate = samplerate
        self.device = device
        self.log = log
        self.stop_event = stop_event
        self.q = queue.Queue(maxsize=max(1, int(samplerate * max_queue_seconds)))
        self._buf = b""
        # 50 мс блок, кратный 2 байтам (int16)
        self._block = int(samplerate * 0.05) * 2
        if self._block < 2:
            self._block = 2

    def feed(self, data: bytes):
        # Не блокируем приём: при переполнении дропаем самое старое.
        try:
            self.q.put_nowait(data)
        except queue.Full:
            try:
                self.q.get_nowait()
            except queue.Empty:
                pass
            try:
                self.q.put_nowait(data)
            except queue.Full:
                pass

    def run(self):
        if not HAS_SD:
            self.log("Audio: sounddevice not installed")
            return
        try:
            stream = sd.RawOutputStream(
                samplerate=self.samplerate,
                channels=1,
                dtype="int16",
                device=self.device,
                blocksize=0,
                latency="low",
            )
            stream.start()
            self.log(f"Audio: playing on rate={self.samplerate}")
        except Exception as e:
            self.log(f"Audio open failed: {e}")
            return

        try:
            while not self.stop_event.is_set():
                try:
                    chunk = self.q.get(timeout=0.1)
                    self._buf += chunk
                except queue.Empty:
                    if len(self._buf) < self._block:
                        self._buf += b"\x00" * (self._block - len(self._buf))
                while len(self._buf) >= self._block:
                    block, self._buf = (
                        self._buf[: self._block],
                        self._buf[self._block:],
                    )
                    stream.write(block)
        except Exception as e:
            self.log(f"Audio write failed: {e}")
        finally:
            try:
                stream.stop()
                stream.close()
            except Exception:
                pass
            self.log("Audio: stopped")


# ---------------------------------------------------------------------------
# Worker
# ---------------------------------------------------------------------------
class LoraWorker(threading.Thread):
    def __init__(self, cfg, log_cb, stop_event):
        super().__init__(daemon=True)
        self.cfg = cfg
        self.log = log_cb
        self.stop_event = stop_event
        self.connection = None

    # -------- connection --------
    def _open_connection(self):
        cfg = self.cfg
        if cfg.get("host"):
            self.connection = connect_to_host(
                cfg["host"], cfg["tcp_port"], log=self.log
            )
            return send_init_tcp(
                self.connection,
                cfg["freq"] + cfg["fcorr"],
                cfg["rate"],
                48000 * 4,
                log=self.log,
            )
        self.connection = serial.Serial(
            cfg["port"], cfg["baud"], timeout=10, rtscts=True
        )
        return send_init(
            self.connection,
            cfg["freq"] + cfg["fcorr"],
            cfg["rate"],
            48000 * 4,
            log=self.log,
        )

    def _send(self, data: bytes):
        if self.cfg.get("host"):
            self.connection.send(data)
        else:
            self.connection.write(data)
            self.connection.flushOutput()

    # -------- carrier --------
    def run_carrier(self):
        if not self._open_connection():
            return
        self.log("Carrier transmission started")
        while not self.stop_event.is_set():
            self._send(f"carrier:{self.cfg['txpower']}\r\n".encode())
            # ~5 сек, но с реакцией на stop
            for _ in range(499):
                if self.stop_event.is_set():
                    break
                time.sleep(0.01)
        self.log("Carrier stopped")

    # -------- rx --------
    def run_rx(self):
        if not self._open_connection():
            return
        cfg = self.cfg
        out_path = cfg.get("output", "")
        out_fp = open(out_path, "wb") if out_path else sys.stdout.buffer
        use_tcp = bool(cfg.get("host"))

        player = None
        if cfg.get("play_audio"):
            if not HAS_SD:
                self.log("Play audio requested but sounddevice is not installed")
            else:
                player = AudioPlayer(
                    samplerate=cfg["rate"],
                    log=self.log,
                    stop_event=self.stop_event,
                    device=cfg.get("audio_device") or None,
                )
                player.start()

        try:
            self._send(b"read\r\n")
            self.log("Reading samples...")
            counter = 0
            while not self.stop_event.is_set():
                if use_tcp:
                    data = self.connection.recv(4096)
                    if not data:
                        break
                else:
                    available = self.connection.in_waiting
                    if available == 0:
                        time.sleep(0.005)
                        continue
                    data = self.connection.read(available)

                counter += len(data)
                if player:
                    player.feed(data)
                try:
                    out_fp.write(data)
                    out_fp.flush()
                except BrokenPipeError:
                    self.log("Output pipe closed — continue to audio only")
                    out_fp = open(os.devnull, "wb")

                if cfg["duration"] != 0 and counter > cfg["duration"]:
                    break
            self.log(f"RX finished: {counter} bytes")
        finally:
            try:
                self._send(b"stop\r\n")
            except Exception:
                pass
            if out_path:
                try:
                    out_fp.close()
                except Exception:
                    pass
            # дадим аудио-потоку корректно завершиться
            if player:
                # stop_event уже может быть установлен
                if not self.stop_event.is_set():
                    self.stop_event.set()
                player.join(timeout=2)

    # -------- tx --------
    def run_tx(self):
        if not self._open_connection():
            return
        cfg = self.cfg
        in_path = cfg.get("input", "")
        if in_path:
            src = open(in_path, "rb")
        else:
            src = sys.stdin.buffer
        use_tcp = bool(cfg.get("host"))
        self._send(f"write:{cfg['txpower']}\r\n".encode())
        self.log(f"TX power {cfg['txpower']} freq {cfg['freq'] + cfg['fcorr']}")
        counter = 0
        try:
            while not self.stop_event.is_set():
                data = src.read(8000)
                if not data:
                    break
                # ждём "ready"
                while not self.stop_event.is_set():
                    if use_tcp:
                        self.connection.settimeout(1.0)
                        try:
                            line = self.connection.recv(1024)
                        except socket.timeout:
                            continue
                    else:
                        line = self.connection.readline()
                    self.log(repr(line))
                    if line.startswith(b"ready"):
                        time.sleep(0.1)
                        break
                if self.stop_event.is_set():
                    break
                if use_tcp:
                    self.connection.send(struct.pack("<H", len(data)))
                    self.connection.send(data)
                else:
                    self.connection.write(struct.pack("<H", len(data)))
                    self.connection.write(data)
                    self.connection.flushOutput()
                counter += len(data)
                self.log(f"Sent {counter} bytes")
            self._send(b"stop\r\n")
            self.log(f"TX finished: {counter} bytes")
        finally:
            if in_path:
                try:
                    src.close()
                except Exception:
                    pass

    def run(self):
        try:
            mode = self.cfg["mode"]
            if mode == "carrier":
                self.run_carrier()
            elif mode == "rx":
                self.run_rx()
            elif mode == "tx":
                self.run_tx()
        except Exception as e:
            self.log(f"ERROR: {e}")
        finally:
            if self.connection:
                try:
                    self.connection.close()
                except Exception:
                    pass


# ---------------------------------------------------------------------------
# GUI
# ---------------------------------------------------------------------------
class LoraGUI:
    def __init__(self, root):
        self.root = root
        root.title("Lora FM")
        root.geometry("760x720")

        self.settings = load_settings()
        self.worker = None
        self.stop_event = threading.Event()
        self.log_queue = queue.Queue()

        self._build_ui()
        self._load_into_ui()
        self._poll_log()

    # ---------- UI ----------
    def _build_ui(self):
        pad = {"padx": 6, "pady": 3}
        frm = ttk.Frame(self.root, padding=8)
        frm.pack(fill="both", expand=True)
        frm.columnconfigure(0, weight=1)

        # ----- Mode -----
        mode_frm = ttk.LabelFrame(frm, text="Mode")
        mode_frm.grid(row=0, column=0, sticky="ew", **pad)
        self.var_mode = tk.StringVar(value="rx")
        for i, (val, text) in enumerate(
            [("rx", "RX"), ("tx", "TX"), ("carrier", "Carrier")]
        ):
            ttk.Radiobutton(
                mode_frm, text=text, value=val, variable=self.var_mode
            ).grid(row=0, column=i, padx=8, pady=4)

        # ----- Radio -----
        rf = ttk.LabelFrame(frm, text="Radio")
        rf.grid(row=1, column=0, sticky="ew", **pad)
        rf.columnconfigure(1, weight=1)

        self.var_freq = tk.StringVar()
        self.var_fcorr = tk.StringVar()
        self.var_rate = tk.StringVar()
        self.var_txpower = tk.StringVar()

        self._row(rf, 0, "Frequency (Hz)", self.var_freq)
        self._row(rf, 1, "Freq correction", self.var_fcorr)
        self._row(rf, 2, "Sample rate", self.var_rate)
        self._row(rf, 3, "TX power (2..20)", self.var_txpower)

        # ----- Connection -----
        cf = ttk.LabelFrame(
            frm, text="Connection (leave Host empty for serial)"
        )
        cf.grid(row=2, column=0, sticky="ew", **pad)
        cf.columnconfigure(1, weight=1)

        self.var_port = tk.StringVar()
        self.var_baud = tk.StringVar()
        self.var_host = tk.StringVar()
        self.var_tcp_port = tk.StringVar()

        self._row(cf, 0, "Serial port", self.var_port)
        self._row(cf, 1, "Baud", self.var_baud)
        self._row(cf, 2, "Host / IP", self.var_host)
        self._row(cf, 3, "TCP port", self.var_tcp_port)

        # ----- Data -----
        df = ttk.LabelFrame(frm, text="Data")
        df.grid(row=3, column=0, sticky="ew", **pad)
        df.columnconfigure(1, weight=1)

        self.var_duration = tk.StringVar()
        self.var_input = tk.StringVar()
        self.var_output = tk.StringVar()

        self._row(df, 0, "RX duration (0=unlim)", self.var_duration)

        # input
        ttk.Label(df, text="Input file / stdin").grid(
            row=1, column=0, sticky="w", **pad
        )
        ttk.Entry(df, textvariable=self.var_input).grid(
            row=1, column=1, sticky="ew", **pad
        )
        ttk.Button(df, text="…", width=3, command=self._pick_input).grid(
            row=1, column=2, **pad
        )

        # output
        ttk.Label(df, text="Output file / stdout").grid(
            row=2, column=0, sticky="w", **pad
        )
        ttk.Entry(df, textvariable=self.var_output).grid(
            row=2, column=1, sticky="ew", **pad
        )
        ttk.Button(df, text="…", width=3, command=self._pick_output).grid(
            row=2, column=2, **pad
        )

        # audio
        self.var_play = tk.BooleanVar(value=False)
        ttk.Checkbutton(
            df, text="Play audio (RX)", variable=self.var_play
        ).grid(row=3, column=0, columnspan=3, sticky="w", padx=6, pady=3)

        self.var_audio_dev = tk.StringVar()
        ttk.Label(df, text="Audio device (name/number)").grid(
            row=4, column=0, sticky="w", **pad
        )
        ttk.Entry(df, textvariable=self.var_audio_dev).grid(
            row=4, column=1, sticky="ew", **pad
        )
        ttk.Button(df, text="List", width=5, command=self._list_audio_devices).grid(
            row=4, column=2, **pad
        )

        # ----- Buttons -----
        btn_frm = ttk.Frame(frm)
        btn_frm.grid(row=4, column=0, sticky="ew", **pad)
        self.btn_start = ttk.Button(btn_frm, text="▶ Start", command=self.start)
        self.btn_start.pack(side="left", padx=4)
        self.btn_stop = ttk.Button(
            btn_frm, text="■ Stop", command=self.stop, state="disabled"
        )
        self.btn_stop.pack(side="left", padx=4)
        ttk.Button(btn_frm, text="Save settings", command=self._save_now).pack(
            side="right", padx=4
        )

        # ----- Log -----
        lf = ttk.LabelFrame(frm, text="Log")
        lf.grid(row=5, column=0, sticky="nsew", **pad)
        frm.rowconfigure(5, weight=1)
        lf.columnconfigure(0, weight=1)
        lf.rowconfigure(0, weight=1)
        self.txt_log = tk.Text(lf, height=16, wrap="none")
        self.txt_log.grid(row=0, column=0, sticky="nsew")
        sb = ttk.Scrollbar(lf, command=self.txt_log.yview)
        sb.grid(row=0, column=1, sticky="ns")
        self.txt_log.configure(yscrollcommand=sb.set)

    def _row(self, parent, row, label, var):
        ttk.Label(parent, text=label).grid(
            row=row, column=0, sticky="w", padx=6, pady=3
        )
        ttk.Entry(parent, textvariable=var).grid(
            row=row, column=1, sticky="ew", padx=6, pady=3
        )

    def _pick_input(self):
        p = filedialog.askopenfilename()
        if p:
            self.var_input.set(p)

    def _pick_output(self):
        p = filedialog.asksaveasfilename()
        if p:
            self.var_output.set(p)

    def _list_audio_devices(self):
        if not HAS_SD:
            messagebox.showerror("sounddevice", "sounddevice not installed")
            return
        try:
            devs = sd.query_devices()
            lines = [
                f"{i}: {d['name']} "
                f"(in={d['max_input_channels']}, out={d['max_output_channels']})"
                for i, d in enumerate(devs)
            ]
            self.log("Audio devices:\n" + "\n".join(lines))
        except Exception as e:
            self.log(f"query_devices failed: {e}")

    # ---------- settings <-> UI ----------
    def _load_into_ui(self):
        s = self.settings
        self.var_mode.set(s.get("mode", "rx"))
        self.var_freq.set(str(s.get("freq", 868000000)))
        self.var_fcorr.set(str(s.get("fcorr", 0)))
        self.var_rate.set(str(s.get("rate", 8000)))
        self.var_txpower.set(str(s.get("txpower", 2)))
        self.var_port.set(s.get("port", "/dev/ttyACM0"))
        self.var_baud.set(str(s.get("baud", 230400)))
        self.var_host.set(s.get("host", ""))
        self.var_tcp_port.set(str(s.get("tcp_port", 1234)))
        self.var_duration.set(str(s.get("duration", 16000)))
        self.var_input.set(s.get("input", ""))
        self.var_output.set(s.get("output", ""))
        self.var_play.set(bool(s.get("play_audio", False)))
        self.var_audio_dev.set(s.get("audio_device", ""))

    def _collect(self):
        return {
            "mode": self.var_mode.get(),
            "freq": int(self.var_freq.get() or 0),
            "fcorr": int(self.var_fcorr.get() or 0),
            "rate": int(self.var_rate.get() or 8000),
            "txpower": int(self.var_txpower.get() or 2),
            "port": self.var_port.get(),
            "baud": int(self.var_baud.get() or 230400),
            "host": self.var_host.get().strip(),
            "tcp_port": int(self.var_tcp_port.get() or 1234),
            "duration": int(self.var_duration.get() or 0),
            "input": self.var_input.get().strip(),
            "output": self.var_output.get().strip(),
            "play_audio": bool(self.var_play.get()),
            "audio_device": self.var_audio_dev.get().strip(),
        }

    def _save_now(self):
        try:
            self.settings = self._collect()
        except ValueError as e:
            messagebox.showerror("Invalid value", str(e))
            return
        save_settings(self.settings)
        self.log(f"Settings saved to {SETTINGS_FILE}")

    # ---------- log ----------
    def log(self, msg):
        self.log_queue.put(str(msg))

    def _poll_log(self):
        try:
            while True:
                msg = self.log_queue.get_nowait()
                self.txt_log.insert("end", msg + "\n")
                self.txt_log.see("end")
        except queue.Empty:
            pass
        self.root.after(100, self._poll_log)

    # ---------- start/stop ----------
    def start(self):
        try:
            cfg = self._collect()
        except ValueError as e:
            messagebox.showerror("Invalid value", str(e))
            return
        self.settings = cfg
        save_settings(cfg)
        self.stop_event.clear()
        self.worker = LoraWorker(cfg, self.log, self.stop_event)
        self.worker.start()
        self.btn_start.configure(state="disabled")
        self.btn_stop.configure(state="normal")
        self.log("=== START ===")

    def stop(self):
        self.log("=== STOP requested ===")
        self.stop_event.set()
        if self.worker and self.worker.is_alive():
            self.worker.join(timeout=3)
        self.btn_start.configure(state="normal")
        self.btn_stop.configure(state="disabled")


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------
def cli_main(argv):
    parser = argparse.ArgumentParser(description="Lora FM")
    parser.add_argument("--freq", type=int, required=True)
    parser.add_argument("--rx", action="store_true")
    parser.add_argument("--tx", action="store_true")
    parser.add_argument("--carrier", action="store_true")
    parser.add_argument("--txpower", type=int, default=2)
    parser.add_argument("--rate", type=int, default=8000)
    parser.add_argument("--fcorr", type=int, default=0)
    parser.add_argument("--port", default="/dev/ttyACM0")
    parser.add_argument("--baud", type=int, default=230400)
    parser.add_argument("--duration", type=int, default=16000)
    parser.add_argument("--input", type=str)
    parser.add_argument("--output", type=str)
    parser.add_argument("--host", type=str)
    parser.add_argument("--tcp-port", type=int, default=1234)
    parser.add_argument("--play", action="store_true",
                        help="Play RX audio to sound card")
    parser.add_argument("--audio-device", type=str, default="",
                        help="Audio output device (name or index)")
    args = parser.parse_args(argv)

    if not (args.rx or args.tx or args.carrier):
        print("Error: specify --rx / --tx / --carrier", file=sys.stderr)
        return 1
    if args.rx and args.tx:
        print("Error: cannot use --rx and --tx together", file=sys.stderr)
        return 1

    cfg = {
        "mode": "rx" if args.rx else "tx" if args.tx else "carrier",
        "freq": args.freq,
        "fcorr": args.fcorr,
        "rate": args.rate,
        "txpower": args.txpower,
        "port": args.port,
        "baud": args.baud,
        "host": args.host or "",
        "tcp_port": args.tcp_port,
        "duration": args.duration,
        "input": args.input or "",
        "output": args.output or "",
        "play_audio": bool(args.play),
        "audio_device": args.audio_device,
    }
    stop = threading.Event()
    worker = LoraWorker(cfg, lambda m: print(m, file=sys.stderr), stop)
    try:
        if cfg["mode"] == "carrier":
            worker.run_carrier()
        elif cfg["mode"] == "rx":
            worker.run_rx()
        else:
            worker.run_tx()
    except KeyboardInterrupt:
        stop.set()
    return 0


def main():
    if len(sys.argv) > 1:
        sys.exit(cli_main(sys.argv[1:]))

    if not HAS_TK:
        print("tkinter not available; use CLI mode.", file=sys.stderr)
        sys.exit(1)

    root = tk.Tk()
    app = LoraGUI(root)

    def on_close():
        app.stop()
        root.destroy()

    root.protocol("WM_DELETE_WINDOW", on_close)
    root.mainloop()


if __name__ == "__main__":
    main()