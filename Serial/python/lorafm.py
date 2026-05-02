import sys
import serial
import argparse
import time
import struct

def send_init(ser:serial.Serial, freq, rate, bitrate):
            ser.reset_input_buffer()
            time.sleep(1)
            ser.reset_input_buffer()
            cmd = f"init:{freq}:{rate}:{str(bitrate)}\n"
            print(cmd)
            ser.write(cmd.encode('utf-8'))
            ser.flushOutput()
            data = ser.readline()
            print(data)
            if data!=b"ok\r\n":
                print("Init failed",file=sys.stderr)
                exit();
            else:
                print("Init ok",file=sys.stderr)    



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
    
    args = parser.parse_args()

    if not args.rx and not args.tx and not args.carrier:
        print("Error: You must specify either --rx or --tx or --carrier mode", file=sys.stderr)
        return

    if args.rx and args.tx:
        print("Error: Cannot specify both --rx and --tx at the same time", file=sys.stderr)
        return

    bitrate = 48000*4
    #bitrate = 8000
    # Открытие serial порта
    ser = serial.Serial(args.port, args.baud, timeout=10, rtscts=True )
    freq = args.freq + args.fcorr
    if args.carrier:
            send_init(ser,freq,args.rate, bitrate)    
            print('Do radio carrier transmission')
            while(1):
                ser.write(f"carrier:{args.txpower}\r\n".encode('utf-8'))
                ser.flushOutput()
                time.sleep(4.99)


    elif args.rx:
        output = open(args.output, 'wb') if args.output else sys.stdout.buffer
        
        try:
            send_init(ser,freq,args.rate, bitrate)    
            cmd = f"read\r\n"
            ser.write(cmd.encode('utf-8'))
            if args.duration!=0:
                print(f"Read {args.duration} samples")
            else:
                print(f"Read samples")
            #print(f"Sending command: {cmd.strip()}", file=sys.stderr)
            
            counter = 0
            try:
                while True:
                    available = ser.in_waiting
                    if available > 0:
                        data = ser.read(available)
                        counter += len(data)
                        output.write(data)
                        if args.duration!=0 and counter>args.duration: 
                            ser.write(b"stop\r\n");    
                            break
                        #print(f"Received {counter} bytes", end='\r', file=sys.stderr, flush=True)
            except KeyboardInterrupt:
                ser.write(b"stop\r\n");    
                print(f"\nFinished. Total received: {counter} bytes", file=sys.stderr)
        finally:
            ser.write(b"stop\r\n");    
            if args.output and output:
                output.close()
    
    elif args.tx:
        input_src = open(args.input, 'rb') if args.input else sys.stdin.buffer
        
        try:
            send_init(ser,freq,args.rate, bitrate)    
            cmd = f"write:{args.txpower}\r\n"
            ser.write(cmd.encode('utf-8'))
            print('Do radio transmission with power ', args.txpower)
            counter = 0
            while True:
                data = input_src.read(8000)
                if not data:
                    break
                while(True):
                    line = ser.readline()
                    #print(line)
                    if line.startswith(b"ready"):
                        #print("get ready")
                        time.sleep(0.1)
                        break
                ser.write(struct.pack('<H', len(data)))
                ser.write(data)
                ser.flushOutput()
                counter += len(data)
                #print(f"                  Sent {counter} bytes", end='\r', file=sys.stderr, flush=True)
                print(f"Sent {counter} bytes", file=sys.stderr, flush=True)
            ser.write(b"stop\r\n");    
            print(f"\nFinished. Total sent: {counter} bytes", file=sys.stderr)
        finally:
            if args.input and input_src:
                input_src.close()



if __name__ == '__main__':
    main()