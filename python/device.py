import struct
import time
from enum import IntEnum
import sys

from protocol import (
    Protocol, PKT_PCM, PKT_ADPCM, PKT_OPUS, PKT_MAX_PAYLOAD,
)


class Cmd(IntEnum):
    INIT     = 1
    SETFREQ  = 2
    SETPOWER = 3
    READ     = 4
    WRITE    = 5
    CARRIER  = 6
    STOP     = 7
    GETRSSI  = 8


class StreamFormat(IntEnum):
    PCM   = 0
    ADPCM = 1
    OPUS  = 2


class CmdStatus(IntEnum):
    OK    = 0
    BUSY  = 1
    ERROR = 2


class Device:
    # Single source of truth: stream format -> packet type.
    _PKT_BY_FORMAT = {
        StreamFormat.PCM:   PKT_PCM,
        StreamFormat.ADPCM: PKT_ADPCM,
        StreamFormat.OPUS:  PKT_OPUS,
    }

    def __init__(self, transport):
        self.proto = Protocol(transport)
        self.rate = 8000
        self.format = StreamFormat.PCM

    # ---------- low-level commands ----------

    def _cmd(self, cmd: Cmd, args: bytes = b"",
             timeout: float = 5.0) -> tuple[bool, str]:
        ack = self.proto.send_command(cmd, args, timeout)
        ok = (len(ack) >= 2 and ack[0] == cmd and ack[1] == CmdStatus.OK)
        msg = ack[2:].decode("utf-8", errors="replace") if len(ack) > 2 else ""
        return ok, msg

    def init(self, bitrate: int) -> bool:
        ok, _ = self._cmd(Cmd.INIT, struct.pack("<i", bitrate))
        return ok

    def set_freq(self, freq: int) -> bool:
        ok, _ = self._cmd(Cmd.SETFREQ, struct.pack("<I", freq))
        return ok

    def set_power(self, power: int) -> bool:
        ok, _ = self._cmd(Cmd.SETPOWER, struct.pack("<b", power))
        return ok

    def carrier(self, timeout: float = 2.0) -> bool:
        ok, _ = self._cmd(Cmd.CARRIER, args=b"", timeout=timeout)
        return ok

    def stop(self) -> bool:
        try:
            #ok, _ = self._cmd(Cmd.STOP, args=b"",timeout=3.0)
            return True
        except TimeoutError:
            return False


    def stream_rx(self, sink, duration_bytes: int = 0,
                  rate: int = 8000,
                  fmt: StreamFormat = StreamFormat.PCM):
        """Start RX and pipe incoming audio frames into `sink(payload)`.

        Blocks until duration_bytes reached (or forever if 0),
        then sends STOP.
        """
        self.rate = rate
        self.format = fmt

        # Accept only the packet type matching the chosen format.
        want_type = self._PKT_BY_FORMAT[fmt]

        total = 0
        def _on_audio(ptype, seq, payload):
            nonlocal total
            if ptype != want_type:
                return
            sink(payload)
            total += len(payload)

        self.proto.on_audio = _on_audio

        ok, msg = self._cmd(Cmd.READ, struct.pack("<ib", rate, int(fmt)))
        if not ok:
            self.proto.on_audio = None
            raise RuntimeError(f"READ failed: {msg}")

        try:
            while duration_bytes == 0 or total < duration_bytes:
                time.sleep(0.05)
        finally:
            self.proto.on_audio = None
            self.stop()

    def stream_tx(self, source, rate: int = 8000,
                  fmt: StreamFormat = StreamFormat.PCM,
                  chunk_size: int = 160, delay=0):
        """Start TX and pull chunks from `source(n)` until it returns b''.

        `source` is a callable that returns at most `chunk_size` bytes
        (e.g. `open(file, 'rb').read`, or a generator wrapper).
        """
        self.rate = rate
        self.format = fmt
        pkt_type = self._PKT_BY_FORMAT[fmt]

        ok, msg = self._cmd(Cmd.WRITE, struct.pack("<ib", rate, int(fmt)))
        if not ok:
            raise RuntimeError(f"WRITE failed: {msg}")

        seq = 0
        try:
            while True:
                data = source(chunk_size)
                if not data:
                    break
                if len(data) > PKT_MAX_PAYLOAD:
                    data = data[:PKT_MAX_PAYLOAD]

                self.proto.send_audio(seq, pkt_type, data)
                seq = (seq + 1) & 0xFF
                if delay:
                    time.sleep(delay)
        finally:
            self.stop()

    def get_rssi(self, freq: int) -> int | None:
        """Request RSSI at given frequency. Returns RSSI in dBm, or None on error."""
        ack = self.proto.send_command(Cmd.GETRSSI, struct.pack("<I", freq))
        if len(ack) < 3 or ack[0] != Cmd.GETRSSI or ack[1] != CmdStatus.OK:
            return None
        # ACK payload: [cmdId][status][rssi:int8]
        rssi = struct.unpack_from("<b", ack, 2)[0]
        return rssi