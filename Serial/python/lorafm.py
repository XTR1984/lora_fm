import sys
import serial
import argparse
import time
import struct
import socket
from datetime import datetime

def send_init(ser:serial.Serial, freq, rate, bitrate):
            ser.reset_input_buffer()
            time.sleep(1)
            ser.reset_input_buffer()
            cmd = f"init:{freq}:{rate}:{str(bitrate)}\r\n"
            print(cmd)
            ser.write(cmd.encode('utf-8'))
            ser.flushOutput()
            data = ser.readline()
            print(data)
            if data!=b"ok\r\n":
                print("Init failed",file=sys.stderr)
                return False
            else:
                print("Init ok",file=sys.stderr)
                return True

def send_init_tcp(sock: socket.socket, freq, rate, bitrate):
    cmd = f"init:{freq}:{rate}:{str(bitrate)}\r\n"
    print(cmd, file=sys.stderr)
    sock.send(cmd.encode('utf-8'))
    data = b""
    while not data.endswith(b"\r\n"):
        chunk = sock.recv(1)
        if not chunk:
            break
        data += chunk
    print(data, file=sys.stderr)
    if data != b"ok\r\n":
        print("Init failed", file=sys.stderr)
        return False
    else:
        print("Init ok", file=sys.stderr)
        return True


def connect_to_host(host, port=1234):
    sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    try:
        sock.connect((host, port))
        print(f"Connected to {host}:{port}", file=sys.stderr)
        return sock
    except Exception as e:
        print(f"Failed to connect to {host}:{port} - {e}", file=sys.stderr)
        sys.exit(1)


def recv_until(sock, expected, timeout=5.0):
    """Читает из сокета, пока не получит `expected`. Бросает TimeoutError/ConnectionError."""
    sock.settimeout(timeout)
    data = b""
    while not data.endswith(expected):
        chunk = sock.recv(1)
        if not chunk:
            raise ConnectionError(f"сокет закрыт, получено: {data!r}")
        data += chunk
    return data

def main():
    # Парсинг аргументов командной строки
    parser = argparse.ArgumentParser(description='Lora FM')
    parser.add_argument('--freq', type=int, required=True, help='Frequency in Hz')
    parser.add_argument('--rx', action='store_true', help='Enable rx mode')
    parser.add_argument('--tx', action='store_true', help='Enable tx mode')
    parser.add_argument('--carrier', action='store_true', help='Turn on just carrier')
    parser.add_argument('--txpower', type=int,default=2, help='TX power 2..20')
    parser.add_argument('--rate', type=int,default=8000, help='Sample rate 8000,16000')
    parser.add_argument('--fcorr', type=int,default=0, help='Frequency correction')
    parser.add_argument('--port', default='/dev/ttyACM0', help='Serial port (default: /dev/ttyACM0)')
    parser.add_argument('--baud', type=int, default=230400, help='Baud rate (default: 230400)')
    parser.add_argument('--duration', type=int, default=16000, help='RX duration in samples (0-for unlim)')
    parser.add_argument('--input', type=str, help='Input file (stdin if not specified)')
    parser.add_argument('--output', type=str, help='Output file (stdout if not specified)')
    parser.add_argument('--host', type=str, help='host or ip address of module')
    parser.add_argument('--tcp-port', type=int, default=1234, help='TCP command port (default: 1234)')
    parser.add_argument('--tcp-data-port', type=int, default=1235, help='TCP data port (default: 1235)')
    
    args = parser.parse_args()

    if not args.rx and not args.tx and not args.carrier:
        print("Error: You must specify either --rx or --tx or --carrier mode", file=sys.stderr)
        return

    if args.rx and args.tx:
        print("Error: Cannot specify both --rx and --tx at the same time", file=sys.stderr)
        return

    use_tcp = args.host is not None
    connection = None

    bitrate = 48000
    freq = args.freq + args.fcorr

    #bitrate = 8000
    if not use_tcp:
        connection = serial.Serial(args.port, args.baud, timeout=10, rtscts=True)
        initres = send_init(connection, freq, args.rate, bitrate)
    else:
        cmd_sock = connect_to_host(args.host, args.tcp_port)
        data_sock = connect_to_host(args.host, args.tcp_data_port)
        initres = send_init_tcp(cmd_sock, freq, args.rate, bitrate)
    if not initres:
        exit(1)

    if args.carrier:
            print('Do radio carrier transmission')
            while(1):
                cmd = f"carrier:{args.txpower}\r\n".encode('utf-8')
                if use_tcp:
                   cmd_sock.send(cmd)
                else:
                   connection.write(cmd)
                   connection.flushOutput()
                time.sleep(4.99)

    elif args.rx:
        output = open(args.output, 'wb') if args.output else sys.stdout.buffer

        try:
            cmd = b"read\r\n"
            if use_tcp:
                cmd_sock.send(cmd)
            else:
                connection.write(cmd)

            if args.duration != 0:
                print(f"Read {args.duration} samples")
            else:
                print(f"Read samples")

            counter = 0
            try:
                while True:
                    if use_tcp:
                        if args.duration != 0:
                            need = args.duration - counter
                            if need <= 0:
                                break
                            chunk = data_sock.recv(min(16000, need))
                        else:
                            chunk = data_sock.recv(16000)
                        if not chunk:
                            break
                        data = chunk
                    else:
                        available = connection.in_waiting
                        if available > 0:
                            data = connection.read(available)
                            
                        else:
                            data = b""
                    counter += len(data)
                    print(f"[{datetime.now().strftime('%H:%M:%S.%f')[:-3]}] readed {len(data)} counter= {counter}", file=sys.stderr)
                    output.write(data)
                    if args.duration != 0 and counter >= args.duration:
                        if use_tcp:
                            cmd_sock.send(b"stop\r\n")
                        else:
                            connection.write(b"stop\r\n")
                        break
            except KeyboardInterrupt:
                if use_tcp:
                    cmd_sock.send(b"stop\r\n")
                else:
                    connection.write(b"stop\r\n")
            print(f"\nFinished. Total received: {counter} bytes", file=sys.stderr)
        finally:
            if use_tcp:
                pass
                #cmd_sock.send(b"stop\r\n")
            else:
                connection.write(b"stop\r\n")
            if args.output and output:
                output.close()
        
    elif args.tx:
        input_src = open(args.input, 'rb') if args.input else sys.stdin.buffer

        try:
            cmd = f"write:{args.txpower}\r\n".encode('utf-8')
            if use_tcp:
                cmd_sock.send(cmd)
            else:
                connection.write(cmd)
            print(f'Do radio transmission with power {args.txpower} on freq {freq}')
            counter = 0
            while True:
                data = input_src.read(4000)
                if not data:
                    break
                if use_tcp:
                    data_sock.sendall(data)
                else:
                    while True:
                        line = connection.readline()
                        if line.startswith(b"ready"):
                            time.sleep(0.1)
                            break
                    datalen = struct.pack('<H', len(data))
                    connection.write(datalen)
                    connection.write(data)
                    connection.flushOutput()
                counter += len(data)
                print(f"Sent {counter} bytes", file=sys.stderr, flush=True)

            cmd = b"stop\r\n"
            if use_tcp:
                recv_until(cmd_sock, b"writed\r\n", 10)
                #cmd_sock.send(cmd)
                pass
            else:
                connection.write(cmd)
            print(f"\nFinished. Total sent: {counter} bytes", file=sys.stderr)
        finally:
            if args.input and input_src:
                input_src.close()
        


if __name__ == '__main__':
    main()