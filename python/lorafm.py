import argparse
import sys
import time
from datetime import datetime

from transports import SerialTransport, TcpTransport
from device import Device, StreamFormat


def make_transport(args):
    if args.host:
        return TcpTransport(args.host, args.tcp_port)
    return SerialTransport(args.port, args.baud)


def run_rx(dev: Device, args):
    out = open(args.output, "wb") if args.output else sys.stdout.buffer
    total = 0

    def sink(payload: bytes):
        nonlocal total
        out.write(payload)
        total += len(payload)
        print(f"[{datetime.now():%H:%M:%S.%f}] rx {len(payload)} "
              f"total={total}", file=sys.stderr)

    try:
        dev.stream_rx(sink, args.duration, args.rate, StreamFormat.PCM)
    except KeyboardInterrupt:
        dev.stop()
    finally:
        print(f"\nFinished. Total received: {total} bytes", file=sys.stderr)
        if args.output:
            out.close()


def run_tx(dev: Device, args):
    if args.input:
        f = open(args.input, "rb")
        source = f.read
    else:
        source = sys.stdin.buffer.read

    try:
        dev.stream_tx(source, args.rate, StreamFormat.PCM,
                      chunk_size=160, delay=args.delay)
    finally:
        if args.input:
            f.close()


def main():
    p = argparse.ArgumentParser(description="LoRa FM client")
    p.add_argument("--freq", type=int, required=True)
    p.add_argument("--rx", action="store_true")
    p.add_argument("--tx", action="store_true")
    p.add_argument("--carrier", action="store_true")
    p.add_argument("--txpower", type=int, default=2)
    p.add_argument("--rate", type=int, default=8000)
    p.add_argument("--fcorr", type=int, default=0)
    p.add_argument("--bitrate", type=int, default=48000)
    p.add_argument("--port", default="/dev/ttyACM0")
    p.add_argument("--baud", type=int, default=115200)
    p.add_argument("--duration", type=int, default=16000,
                   help="bytes; 0 = unlimited")
    p.add_argument("--input")
    p.add_argument("--output")
    p.add_argument("--host")
    p.add_argument("--tcp-port", type=int, default=1234)
    p.add_argument("--getrssi", action="store_true", help="Read RSSI at --freq and exit")
    p.add_argument("--delay", type=float, default=0.0,
                   help="pause between TX chunks, seconds (e.g. 0.01 for BT SPP)")
    args = p.parse_args()

    if not (args.rx or args.tx or args.carrier or args.getrssi):
        p.error("specify --rx, --tx, --carrier or --getrssi")
    if args.rx and args.tx:
        p.error("--rx and --tx are mutually exclusive")

    dev = Device(make_transport(args))




    if not dev.init(args.bitrate):
        print("init failed", file=sys.stderr)
        sys.exit(1)
    if not dev.set_freq(args.freq + args.fcorr):
        print("set_freq failed", file=sys.stderr)
        sys.exit(1)

    if args.getrssi:
        rssi = dev.get_rssi(args.freq + args.fcorr)
        if rssi is None:
            print("getrssi failed", file=sys.stderr)
            sys.exit(1)
        print(f"RSSI at {args.freq + args.fcorr} Hz: {rssi} dBm")
        return

    if not dev.set_power(args.txpower):
        print("set_power failed", file=sys.stderr)
        sys.exit(1)


    if args.carrier:
        while True:
            dev.carrier()
            time.sleep(4.99)
            
    elif args.rx:
        run_rx(dev, args)
    else:
        run_tx(dev, args)


if __name__ == "__main__":
    main()