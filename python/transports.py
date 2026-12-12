import serial
import socket
import time


class TransportBase:
    def read(self, size: int, timeout: float) -> bytes: ...
    def read_available(self, timeout: float) -> bytes: ...
    def write(self, data: bytes, timeout: float): ...
    def close(self): ...


class SerialTransport(TransportBase):
    def __init__(self, port: str, baud: int):
        self.ser = serial.Serial(port, baud, timeout=0.1, rtscts=True)
        time.sleep(0.2)
        self.ser.reset_input_buffer()

    def read(self, size: int, timeout: float) -> bytes:
        deadline = time.monotonic() + timeout
        buf = bytearray()
        while len(buf) < size:
            if time.monotonic() > deadline:
                return bytes(buf)
            chunk = self.ser.read(size - len(buf))
            if chunk:
                buf.extend(chunk)
        return bytes(buf)

    def read_available(self, timeout: float) -> bytes:
        time.sleep(timeout)
        n = self.ser.in_waiting
        return self.ser.read(n) if n else b""

    def write(self, data: bytes, timeout: float):
        self.ser.write(data)
        self.ser.flush()

    def close(self):
        self.ser.close()


class TcpTransport(TransportBase):
    def __init__(self, host: str, port: int, connect_timeout: float = 5.0):
        self.sock = socket.create_connection((host, port), connect_timeout)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.sock.settimeout(0.1)

    def read(self, size: int, timeout: float) -> bytes:
        
        deadline = time.monotonic() + timeout
        buf = bytearray()
        while len(buf) < size:
            remain = deadline - time.monotonic()
            if remain <= 0:
                break
            self.sock.settimeout(remain)
            try:
                chunk = self.sock.recv(size - len(buf))
            except socket.timeout:
                break
            if not chunk:
                raise ConnectionError("peer closed")
            buf.extend(chunk)
        return bytes(buf)

    def read_available(self, timeout: float) -> bytes:
        self.sock.settimeout(timeout)
        try:
            return self.sock.recv(65536)
        except socket.timeout:
            return b""

    def write(self, data: bytes, timeout: float):
        self.sock.settimeout(timeout)
        self.sock.sendall(data)

    def close(self):
        self.sock.close()