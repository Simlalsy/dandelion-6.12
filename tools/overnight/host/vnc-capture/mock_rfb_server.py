#!/usr/bin/env python3
"""Loopback-only RFB 3.8 mock peer for exercising client.py without hardware.

This is test equipment, not a VNC daemon.  Its default demo answers one capture
with a Raw full-screen update; tests supply custom handlers for fragmentation,
deltas, pseudo-rectangles and failures.
"""
from __future__ import annotations

import argparse
import socket
import struct
import threading
import time
from dataclasses import dataclass
from typing import Any, Callable, Iterable, Sequence


GREETING = b"RFB 003.008\n"
DEFAULT_SERVER_PIXEL_FORMAT = struct.pack("!BBBBHHHBBB3x", 16, 16, 0, 1, 31, 63, 31, 11, 5, 0)


class MockServerError(RuntimeError):
    pass


def recv_exact(conn: socket.socket, size: int) -> bytes:
    data = bytearray()
    while len(data) < size:
        chunk = conn.recv(size - len(data))
        if not chunk:
            raise EOFError(f"mock peer closed after {len(data)}/{size} bytes")
        data.extend(chunk)
    return bytes(data)


def send_in_chunks(conn: socket.socket, data: bytes, chunks: Sequence[int] = (1,), delay: float = 0.0) -> None:
    if not chunks or any(size <= 0 for size in chunks):
        raise ValueError("chunk sizes must be positive")
    offset = 0
    index = 0
    while offset < len(data):
        size = chunks[index % len(chunks)]
        conn.sendall(data[offset : offset + size])
        offset += size
        index += 1
        if delay:
            time.sleep(delay)


def welcome(conn: socket.socket, *, version: bytes = GREETING, security_types: bytes = b"\x02\x01",
            server_pf: bytes = DEFAULT_SERVER_PIXEL_FORMAT) -> dict[str, Any]:
    """Run server-side 3.8 None handshake up to and including ServerInit."""
    if len(security_types) > 255:
        raise ValueError("too many security types")
    conn.sendall(version)
    client_version = recv_exact(conn, 12)
    if client_version != GREETING:
        raise MockServerError(f"client did not select RFB 3.8: {client_version!r}")
    conn.sendall(bytes((len(security_types),)) + security_types)
    chosen = recv_exact(conn, 1)[0]
    if chosen != 1:
        raise MockServerError(f"client did select security type {chosen}, expected None=1")
    conn.sendall(struct.pack("!I", 0))
    client_init = recv_exact(conn, 1)[0]
    return {"client_version": client_version, "chosen_security": chosen, "client_init": client_init,
            "server_pf": server_pf}


def send_server_init(conn: socket.socket, width: int, height: int, *, name: bytes = b"mock-rfb",
                     server_pf: bytes = DEFAULT_SERVER_PIXEL_FORMAT, name_length: int | None = None) -> None:
    if len(server_pf) != 16:
        raise ValueError("server pixel format must be 16 bytes")
    advertised_name_length = len(name) if name_length is None else name_length
    conn.sendall(struct.pack("!HH", width, height) + server_pf + struct.pack("!I", advertised_name_length) + name)


@dataclass
class ClientSetup:
    pixel_format_wire: bytes
    pixel_format: dict[str, Any]
    encodings: tuple[int, ...]
    request: tuple[int, int, int, int, int]

    @property
    def format_name(self) -> str:
        pf = self.pixel_format
        if (pf["bpp"], pf["depth"], pf["big"], pf["true"], pf["rmax"], pf["gmax"], pf["bmax"]) != (32, 24, 0, 1, 255, 255, 255):
            raise MockServerError(f"client requested an unexpected pixel format: {pf}")
        shifts = (pf["rshift"], pf["gshift"], pf["bshift"])
        if shifts == (0, 8, 16):
            return "rgba"
        if shifts == (16, 8, 0):
            return "bgra"
        raise MockServerError(f"client requested an unsupported channel shift layout: {pf}")


def read_client_setup(conn: socket.socket) -> ClientSetup:
    """Read SetPixelFormat, SetEncodings and the single FramebufferUpdateRequest."""
    set_pf_message = recv_exact(conn, 20)
    msg_type = set_pf_message[0]
    if msg_type != 0 or set_pf_message[1:4] != b"\x00\x00\x00":
        raise MockServerError(f"bad SetPixelFormat header {set_pf_message[:4]!r}")
    pixel_format_wire = set_pf_message[4:]
    fields = struct.unpack("!BBBBHHHBBB", pixel_format_wire[:13])
    keys = ("bpp", "depth", "big", "true", "rmax", "gmax", "bmax", "rshift", "gshift", "bshift")
    parsed = dict(zip(keys, fields))
    if pixel_format_wire[13:] != b"\x00\x00\x00":
        raise MockServerError("non-zero padding in SetPixelFormat format")

    head = recv_exact(conn, 4)
    msg_type, encoding_count = struct.unpack("!BxH", head)
    if msg_type != 2 or head[1] != 0:
        raise MockServerError(f"bad SetEncodings header {head!r}")
    encoding_bytes = recv_exact(conn, encoding_count * 4)
    encodings = struct.unpack(f"!{encoding_count}i", encoding_bytes)

    request_bytes = recv_exact(conn, 10)
    request_type, incremental, x, y, width, height = struct.unpack("!BBHHHH", request_bytes)
    if request_type != 3:
        raise MockServerError(f"bad FramebufferUpdateRequest type {request_type}")
    return ClientSetup(pixel_format_wire, parsed, encodings, (incremental, x, y, width, height))


def framebuffer_update(rectangles: Iterable[bytes], *, count: int | None = None) -> bytes:
    blobs = list(rectangles)
    advertised_count = len(blobs) if count is None else count
    if not 0 <= advertised_count <= 65535:
        raise ValueError("rectangle count does not fit u16")
    return struct.pack("!BBH", 0, 0, advertised_count) + b"".join(blobs)


def rectangle(x: int, y: int, width: int, height: int, encoding: int, payload: bytes = b"") -> bytes:
    return struct.pack("!HHHHi", x, y, width, height, encoding) + payload


def raw_rectangle(x: int, y: int, width: int, height: int, payload: bytes) -> bytes:
    if len(payload) != width * height * 4:
        raise ValueError("Raw payload must be exactly width * height * 4 bytes")
    return rectangle(x, y, width, height, 0, payload)


def rgb_to_wire(rgb: bytes | bytearray | Iterable[tuple[int, int, int]], pixel_format: str = "rgba", *, pad: int = 0xA5) -> bytes:
    """Pack RGB888 in the client's requested wire order, with a deliberately non-zero padding byte."""
    if not 0 <= pad <= 255:
        raise ValueError("pad must be one byte")
    if pixel_format not in ("rgba", "bgra"):
        raise ValueError("pixel_format must be rgba or bgra")
    if isinstance(rgb, (bytes, bytearray, memoryview)):
        if len(rgb) % 3:
            raise ValueError("RGB input length must be divisible by 3")
        count = len(rgb) // 3
        wire = bytearray(count * 4)
        if pixel_format == "rgba":
            wire[0::4], wire[1::4], wire[2::4] = rgb[0::3], rgb[1::3], rgb[2::3]
        elif pixel_format == "bgra":
            wire[0::4], wire[1::4], wire[2::4] = rgb[2::3], rgb[1::3], rgb[0::3]
        else:
            raise ValueError("pixel_format must be rgba or bgra")
        wire[3::4] = bytes((pad,)) * count
        return bytes(wire)
        wire = bytearray(len(values) * 4)
        for index, (red, green, blue) in enumerate(values):
            if not all(0 <= value <= 255 for value in (red, green, blue)):
                raise ValueError("RGB channels must be bytes")
            triplet = (red, green, blue) if pixel_format == "rgba" else (blue, green, red)
            wire[index * 4 : index * 4 + 4] = bytes((*triplet, pad))
        return bytes(wire)


def server_cut_text(text: bytes, *, negative_length: int | None = None) -> bytes:
    length = len(text) if negative_length is None else negative_length
    return struct.pack("!B3xI", 3, length) + text


def bell() -> bytes:
    return b"\x02"


def set_colour_map(first: int = 0, entries: Iterable[tuple[int, int, int]] = ()) -> bytes:
    table = list(entries)
    return struct.pack("!BxHH", 1, first, len(table)) + b"".join(struct.pack("!HHH", *entry) for entry in table)


class MockRFBServer:
    """One-shot loopback listener; calls handler(connection, server) on a daemon thread."""

    def __init__(self, handler: Callable[[socket.socket, "MockRFBServer"], Any], *, port: int = 0,
                 accept_timeout: float = 10.0) -> None:
        self.handler = handler
        self.listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.listener.bind(("127.0.0.1", port))
        self.listener.listen(1)
        self.port = self.listener.getsockname()[1]
        self.accept_timeout = accept_timeout
        self.error: BaseException | None = None
        self.connected = threading.Event()
        self._done = threading.Event()
        self._started = False
        self._thread = threading.Thread(target=self._run, name="mock-rfb-server", daemon=True)

    def _run(self) -> None:
        try:
            self.listener.settimeout(self.accept_timeout)
            conn, _ = self.listener.accept()
            self.connected.set()
            with conn:
                conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                self.handler(conn, self)
        except BaseException as exc:
            self.error = exc
        finally:
            self.listener.close()
            self._done.set()

    def start(self) -> "MockRFBServer":
        if self._started:
            raise RuntimeError("mock server already started")
        self._started = True
        self._thread.start()
        return self

    def wait(self, timeout: float = 5.0) -> None:
        if not self._done.wait(timeout):
            raise TimeoutError("mock server handler did not finish in time")
        self._thread.join(timeout=0.1)
        if self.error is not None:
            raise MockServerError(f"mock server handler failed: {self.error}") from self.error

    def __enter__(self) -> "MockRFBServer":
        return self.start()

    def __exit__(self, exc_type: Any, exc: Any, traceback: Any) -> None:
        if not self._started:
            self.listener.close()
            return
        if not self._done.is_set():
            if exc_type is not None:
                self.listener.close()
                self._done.wait(1.0)
                return
            if not self._done.wait(self.accept_timeout + 1.0):
                raise TimeoutError("mock server handler did not finish; client did not connect or close as expected")
        self._thread.join(timeout=0.1)
        if self.error is not None and exc_type is None:
            raise MockServerError(f"mock server handler failed: {self.error}") from self.error


def demo_rgb(width: int, height: int) -> bytes:
    rgb = bytearray(width * height * 3)
    for y in range(height):
        row = y * width * 3
        for x in range(width):
            offset = row + x * 3
            rgb[offset : offset + 3] = bytes(((x * 5 + y) & 255, (y * 3 + 17) & 255, (x + y * 7) & 255))
    return bytes(rgb)


def serve_demo(conn: socket.socket, server: "MockRFBServer") -> None:
    width, height = server.width, server.height
    welcome(conn)
    send_server_init(conn, width, height)
    setup = read_client_setup(conn)
    if setup.encodings != (0,):
        raise MockServerError(f"expected Raw-only encodings, got {setup.encodings}")
    if setup.request != (0, 0, 0, width, height):
        raise MockServerError(f"expected a non-incremental full request, got {setup.request}")
    payload = rgb_to_wire(demo_rgb(width, height), setup.format_name, pad=0xA5)
    conn.sendall(framebuffer_update([raw_rectangle(0, 0, width, height, payload)]))


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Loopback-only mock RFB 3.8 server for offline client testing.")
    parser.add_argument("--port", type=int, default=0, help="loopback TCP port (default: ephemeral, printed on start)")
    parser.add_argument("--width", type=int, default=720)
    parser.add_argument("--height", type=int, default=1600)
    args = parser.parse_args(argv)
    if not 1 <= args.width <= 65535 or not 1 <= args.height <= 65535:
        parser.error("dimensions must be in 1..65535")
    server: MockRFBServer
    def handler(conn: socket.socket, peer: MockRFBServer) -> None:
        serve_demo(conn, peer)
    server = MockRFBServer(handler, port=args.port)
    server.width, server.height = args.width, args.height
    with server:
        print(f"MOCK_RFB_LISTEN 127.0.0.1:{server.port} size={args.width}x{args.height}", flush=True)
        server.wait(timeout=120.0)
    print("MOCK_RFB_DONE", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
