import struct
import threading
import sys

# ---------- Packet types ----------
PKT_CMD   = 0x01
PKT_ACK   = 0x02
PKT_REP   = 0x03
PKT_PCM   = 0x0f
PKT_ADPCM = 0x10
PKT_OPUS  = 0x11

PKT_MAX_PAYLOAD = 240
HDR = struct.Struct("<BBB")          # type, seq, len
CRC = struct.Struct("<H")


def cobs_encode(data: bytes) -> bytes:
    out = bytearray()
    out.append(0)                    # placeholder for the first code byte
    code_pos = 0
    code = 1
    for b in data:
        if b == 0:
            out[code_pos] = code
            code_pos = len(out)
            out.append(0)
            code = 1
        else:
            out.append(b)
            code += 1
            if code == 0xFF:
                out[code_pos] = code
                code_pos = len(out)
                out.append(0)
                code = 1
    out[code_pos] = code
    return bytes(out)


def cobs_decode(data: bytes) -> bytes:
    out = bytearray()
    i = 0
    while i < len(data):
        code = data[i]
        i += 1
        if code == 0:
            raise ValueError("zero byte inside COBS frame")
        copy = code - 1
        if i + copy > len(data):
            raise ValueError("truncated COBS frame")
        out.extend(data[i:i + copy])
        i += copy
        if code != 0xFF and i < len(data):
            out.append(0)
    return bytes(out)


def crc16(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) if (crc & 0x8000) else (crc << 1)
            crc &= 0xFFFF
    return crc


def build_packet(ptype: int, seq: int, payload: bytes) -> bytes:
    if len(payload) > PKT_MAX_PAYLOAD:
        raise ValueError("payload too large")
    raw = HDR.pack(ptype, seq & 0xFF, len(payload)) + payload
    raw += CRC.pack(crc16(raw))
    return cobs_encode(raw) + b"\x00"


def parse_packet(frame: bytes):
    """frame — COBS-encoded bytes without the trailing 0x00.
    Returns (ptype, seq, payload) or None on error."""
    try:
        raw = cobs_decode(frame)
    except ValueError:
        return None
    if len(raw) < HDR.size + CRC.size:
        return None
    ptype, seq, plen = HDR.unpack_from(raw, 0)
    if plen > PKT_MAX_PAYLOAD:
        return None
    if len(raw) != HDR.size + plen + CRC.size:
        return None
    crc_rx = CRC.unpack_from(raw, HDR.size + plen)[0]
    if crc16(raw[:HDR.size + plen]) != crc_rx:
        return None
    payload = raw[HDR.size:HDR.size + plen]
    return ptype, seq, payload

class PacketParser:
    """Accumulates bytes until 0x00, then emits complete packets."""
    def __init__(self, on_packet):
        self._buf = bytearray()
        self._on_packet = on_packet

    def feed(self, data: bytes):
        for b in data:
            if b == 0:
                if self._buf:
                    pkt = parse_packet(bytes(self._buf))
                    self._buf.clear()
                    if pkt is not None:
                        self._on_packet(pkt)
                continue
            self._buf.append(b)
            if len(self._buf) > 300:      # sanity bound
                self._buf.clear()


class Protocol:
    def __init__(self, transport):
        self.transport = transport
        self._seq = 0
        self._pending = {}
        self._acks = {}
        self._lock = threading.Lock()
        self.parser = PacketParser(self._on_packet)
        self.on_audio = None

        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._reader, daemon=True)
        self._thread.start()

    def _reader(self):
        while not self._stop.is_set():
            try:
                data = self.transport.read_available(0.1)
            except (ConnectionError, OSError):
                break
            if data:
                self.parser.feed(data)

    def _on_packet(self, pkt):
        ptype, seq, payload = pkt
        if ptype == PKT_ACK:
            with self._lock:
                ev = self._pending.pop(seq, None)
                self._acks[seq] = payload
            if ev:
                ev.set()
        elif ptype == PKT_REP:
            print("REPORT:", str(payload), file=sys.stderr)
        elif ptype in (PKT_PCM, PKT_ADPCM, PKT_OPUS) and self.on_audio:
            self.on_audio(ptype, seq, payload)

    def send_command(self, cmd_id, args=b"", timeout=5.0):
        seq = self._seq
        self._seq = (self._seq + 1) & 0xFF
        payload = bytes([cmd_id]) + args

        ev = threading.Event()
        with self._lock:
            self._pending[seq] = ev
        if cmd_id == 1:
            self.transport.write(b"\x00", timeout)
        self.transport.write(build_packet(PKT_CMD, seq, payload), timeout)

        if not ev.wait(timeout):
            with self._lock:
                self._pending.pop(seq, None)
            raise TimeoutError(f"no ACK for cmd {cmd_id} seq {seq}")

        with self._lock:
            return self._acks.pop(seq)

    def send_audio(self, seq: int, ptype: int, payload: bytes,
                   timeout: float = 2.0):
        self.transport.write(build_packet(ptype, seq, payload), timeout)

    def close(self):
        self._stop.set()
        self._thread.join(timeout=1.0)
        self.transport.close()