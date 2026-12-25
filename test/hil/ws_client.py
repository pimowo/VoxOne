"""Minimal RFC 6455 client for the VoxOne state channel (VOX-GEN2-14, M4b): host tests and the
L0 HIL flow share it. Standard library only.

Every client frame is masked (as the RFC requires); helpers for invalid frames (no mask, RSV bits,
bad opcodes, oversized or fragmented messages) exist for the negative tests. The session cookie is
passed in, held only in memory and never printed; repr() of a client shows no secrets.
"""

from __future__ import annotations

import base64
import hashlib
import json
import os
import socket
import struct
import time

GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
OP_CONT, OP_TEXT, OP_BIN, OP_CLOSE, OP_PING, OP_PONG = 0x0, 0x1, 0x2, 0x8, 0x9, 0xA


class HandshakeError(Exception):
    def __init__(self, status: int, headers: dict, body: bytes):
        super().__init__(f"handshake refused: HTTP {status}")
        self.status = status
        self.headers = headers
        self.body = body

    def json(self):
        try:
            return json.loads(self.body.decode("utf-8")) if self.body else None
        except ValueError:
            return None


class Closed(Exception):
    """The server closed the connection (close frame or TCP)."""

    def __init__(self, code: int | None, reason: str):
        super().__init__(f"closed code={code} reason={reason}")
        self.code = code
        self.reason = reason


def accept_of(key: str) -> str:
    return base64.b64encode(hashlib.sha1((key + GUID).encode("ascii")).digest()).decode("ascii")


def frame(op: int, payload: bytes = b"", *, fin: bool = True, mask: bool = True, rsv: int = 0,
          length: int | None = None, long_form: bool = False) -> bytes:
    """One client frame. length/long_form forge the header (negative tests)."""
    n = len(payload) if length is None else length
    b0 = (0x80 if fin else 0) | (rsv & 0x7) << 4 | (op & 0xF)
    m = 0x80 if mask else 0
    if n < 126 and not long_form:
        head = struct.pack("!BB", b0, m | n)
    elif n < 65536 and not long_form:
        head = struct.pack("!BBH", b0, m | 126, n)
    else:
        head = struct.pack("!BBQ", b0, m | 127, n)
    if not mask:
        return head + payload
    key = os.urandom(4)
    return head + key + bytes(c ^ key[i % 4] for i, c in enumerate(payload))


class WsClient:
    def __init__(self, host: str, port: int, *, cookie: str | None, origin: str | None = None,
                 path: str = "/api/v2/ws", protocols: str | None = "voxone.v2", timeout: float = 10.0,
                 extra: dict | None = None, version: str = "13", key: str | None = None,
                 upgrade: bool = True, connect: bool = True, rcvbuf: int | None = None):
        self.host, self.port, self.timeout = host, port, timeout
        self.sock: socket.socket | None = None
        self.buf = b""
        self.rx_bytes = 0
        self.messages: list[dict] = []
        self.protocol = None
        self.close_code: int | None = None
        self.close_reason = ""
        self.pings = 0
        self._cookie = cookie
        self._rcvbuf = rcvbuf
        if connect:
            self._handshake(origin, path, protocols, extra or {}, version, key, upgrade)

    def __repr__(self) -> str:
        return f"WsClient({self.host}:{self.port}, rx={self.rx_bytes})"

    # Handshake ----------------------------------------------------------------------------------
    def _handshake(self, origin, path, protocols, extra, version, key, upgrade):
        if self._rcvbuf:  # a small receive window: a client that does not read stalls the server side
            self.sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, self._rcvbuf)
            self.sock.settimeout(self.timeout)
            self.sock.connect((self.host, self.port))
        else:
            self.sock = socket.create_connection((self.host, self.port), timeout=self.timeout)
        key = key if key is not None else base64.b64encode(os.urandom(16)).decode("ascii")
        host = self.host if self.port == 80 else f"{self.host}:{self.port}"  # as a browser sends it
        lines = [f"GET {path} HTTP/1.1", f"Host: {host}"]
        if upgrade:
            lines += ["Upgrade: websocket", "Connection: Upgrade"]
        lines += [f"Sec-WebSocket-Key: {key}", f"Sec-WebSocket-Version: {version}"]
        if protocols:
            lines.append(f"Sec-WebSocket-Protocol: {protocols}")
        if origin:
            lines.append(f"Origin: {origin}")
        if self._cookie:
            lines.append(f"Cookie: vx_session={self._cookie}")
        for k, v in extra.items():
            lines.append(f"{k}: {v}")
        self.sock.sendall(("\r\n".join(lines) + "\r\n\r\n").encode("latin-1"))
        head = self._read_head()
        status_line, _, rest = head.partition("\r\n")
        status = int(status_line.split(" ")[1])
        headers = {}
        for line in rest.split("\r\n"):
            if ":" in line:
                k, v = line.split(":", 1)
                headers[k.strip().lower()] = v.strip()
        if status != 101:
            body = self.buf
            n = int(headers.get("content-length", "0"))
            end = time.monotonic() + self.timeout
            while len(body) < n and time.monotonic() < end:
                chunk = self.sock.recv(4096)
                if not chunk:
                    break
                body += chunk
            self.sock.close()
            self.sock = None
            raise HandshakeError(status, headers, body[:n])
        if headers.get("sec-websocket-accept") != accept_of(key):
            raise AssertionError("bad Sec-WebSocket-Accept")
        self.protocol = headers.get("sec-websocket-protocol")
        self.head_headers = headers

    def _read_head(self) -> str:
        end = time.monotonic() + self.timeout
        while b"\r\n\r\n" not in self.buf:
            if time.monotonic() > end:
                raise TimeoutError("no handshake response")
            chunk = self.sock.recv(4096)
            if not chunk:
                raise Closed(None, "eof_in_handshake")
            self.buf += chunk
        head, _, self.buf = self.buf.partition(b"\r\n\r\n")
        return head.decode("latin-1")

    # Frames -------------------------------------------------------------------------------------
    def send_raw(self, data: bytes):
        self.sock.sendall(data)

    def send_text(self, text: str):
        self.send_raw(frame(OP_TEXT, text.encode("utf-8")))

    def send_json(self, obj):
        self.send_text(json.dumps(obj, separators=(",", ":")))

    def ping(self, payload: bytes = b"p"):
        self.send_raw(frame(OP_PING, payload))

    def _need(self, n: int, deadline: float):
        while len(self.buf) < n:
            left = deadline - time.monotonic()
            if left <= 0:
                raise TimeoutError("no frame")
            self.sock.settimeout(left)
            try:
                chunk = self.sock.recv(65536)
            except socket.timeout as e:
                raise TimeoutError("no frame") from e
            except (ConnectionResetError, BrokenPipeError) as e:
                raise Closed(None, "reset") from e
            if not chunk:
                raise Closed(self.close_code, self.close_reason or "eof")
            self.rx_bytes += len(chunk)
            self.buf += chunk

    def recv_frame(self, timeout: float | None = None) -> tuple[bool, int, bytes]:
        deadline = time.monotonic() + (self.timeout if timeout is None else timeout)
        self._need(2, deadline)
        b0, b1 = self.buf[0], self.buf[1]
        if b1 & 0x80:
            raise AssertionError("server frame is masked")
        if b0 & 0x70:
            raise AssertionError("server frame has RSV bits")
        n = b1 & 0x7F
        off = 2
        if n == 126:
            self._need(4, deadline)
            n = struct.unpack("!H", self.buf[2:4])[0]
            off = 4
        elif n == 127:
            self._need(10, deadline)
            n = struct.unpack("!Q", self.buf[2:10])[0]
            off = 10
        self._need(off + n, deadline)
        payload = self.buf[off:off + n]
        self.buf = self.buf[off + n:]
        return bool(b0 & 0x80), b0 & 0x0F, payload

    def recv(self, timeout: float | None = None, *, answer_ping: bool = True) -> dict:
        """Next JSON message; pings are answered, a close frame raises Closed (after the echo)."""
        deadline = time.monotonic() + (self.timeout if timeout is None else timeout)
        while True:
            fin, op, payload = self.recv_frame(max(0.0, deadline - time.monotonic()))
            if op == OP_PING:
                self.pings += 1
                if answer_ping:
                    self.send_raw(frame(OP_PONG, payload))
                continue
            if op == OP_PONG:
                continue
            if op == OP_CLOSE:
                code = struct.unpack("!H", payload[:2])[0] if len(payload) >= 2 else None
                self.close_code, self.close_reason = code, payload[2:].decode("utf-8", "replace")
                try:
                    self.send_raw(frame(OP_CLOSE, payload[:2]))
                except OSError:
                    pass
                raise Closed(code, self.close_reason)
            if op != OP_TEXT or not fin:
                raise AssertionError(f"unexpected server frame op={op} fin={fin}")
            msg = json.loads(payload.decode("utf-8"))
            self.messages.append(msg)
            return msg

    def recv_until(self, pred, timeout: float = 10.0) -> dict:
        deadline = time.monotonic() + timeout
        while True:
            msg = self.recv(max(0.0, deadline - time.monotonic()))
            if pred(msg):
                return msg

    def wait_closed(self, timeout: float = 10.0) -> int | None:
        """Reads until the server closes; returns the close code (None = TCP close only)."""
        deadline = time.monotonic() + timeout
        try:
            while True:
                self.recv(max(0.0, deadline - time.monotonic()))
        except Closed as c:
            # After the close frame the server closes the TCP connection.
            try:
                self.sock.settimeout(max(0.1, deadline - time.monotonic()))
                while self.sock.recv(4096):
                    pass
            except OSError:
                pass
            return c.code

    def close(self, code: int = 1000, reason: str = "") -> int | None:
        if self.sock is None:
            return None
        try:
            self.send_raw(frame(OP_CLOSE, struct.pack("!H", code) + reason.encode("utf-8")))
            return self.wait_closed(5.0)
        except OSError:
            return None
        finally:
            self.abort()

    def abort(self):
        if self.sock is not None:
            try:
                self.sock.close()
            except OSError:
                pass
            self.sock = None
        self._cookie = None


class StateMirror:
    """Client-side model: snapshot + updates with seq/rev checks (what VoxOneHA/WWW will do)."""

    def __init__(self):
        self.state: dict = {}
        self.revs: dict = {}
        self.seq = 0
        self.updates = 0
        self.errors: list[str] = []

    def apply(self, msg: dict):
        seq = msg.get("seq")
        if seq != self.seq + 1:
            self.errors.append(f"seq gap: {self.seq} -> {seq}")
        self.seq = seq
        t = msg.get("type")
        if t == "snapshot":
            self.state = dict(msg["state"])
            self.revs = dict(msg["revs"])
        elif t == "update":
            sec, rev = msg["section"], msg["rev"]
            if rev <= self.revs.get(sec, 0):
                self.errors.append(f"rev not increasing in {sec}: {self.revs.get(sec)} -> {rev}")
            self.revs[sec] = rev
            self.state[sec] = msg["data"]
            self.updates += 1


def client_ws(rec, name: str, addr, cookie: str, duration: float, origin: str | None = None,
              slow: bool = False, rcvbuf: int | None = None, keep_open: list | None = None):
    """Load client in the http_load.run_clients convention: one WebSocket for `duration` seconds,
    applying every message to a StateMirror. slow=True: connects, then reads nothing until the end
    (with a small receive buffer when rcvbuf is set). Records one event: messages, bytes, seq/rev
    errors, the close code (None = still open at the end, then closed with 1000)."""
    t0 = time.monotonic()
    mirror = StateMirror()
    code = None
    err = ""
    c = None
    try:
        c = WsClient(addr[0], addr[1], cookie=cookie, origin=origin, rcvbuf=rcvbuf)
        if slow:
            time.sleep(max(0.0, duration - (time.monotonic() - t0)))
        while time.monotonic() - t0 < duration:
            try:
                mirror.apply(c.recv(max(0.05, duration - (time.monotonic() - t0))))
            except TimeoutError:
                break
        if slow:  # catch up: what does it get once it reads?
            end = time.monotonic() + 3.0
            while time.monotonic() < end:
                try:
                    mirror.apply(c.recv(0.5))
                except TimeoutError:
                    break
        code = None
    except Closed as e:
        code = e.code
    except (HandshakeError, OSError) as e:
        err = type(e).__name__ + (f":{e.status}" if isinstance(e, HandshakeError) else "")
    finally:
        rx = c.rx_bytes if c is not None else 0
        if c is not None and c.sock is not None:
            if keep_open is not None:
                keep_open.append(c)
            else:
                c.close()
    rec.add(name, t0, kind="ws", messages=mirror.seq, updates=mirror.updates, rx_bytes=rx,
            seq_errors=list(mirror.errors), close_code=code, error=err, state=mirror.state)

