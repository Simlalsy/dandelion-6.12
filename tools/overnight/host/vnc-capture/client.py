#!/usr/bin/env python3
"""Capture one complete RFB 3.8 framebuffer over the loopback tunnel as a PNG.

Only None security and Raw (encoding 0) are requested.  The client keeps the
color-channel layout the server is asked to produce; it does not rotate, swap
orientation, or interpret the fourth (padding) byte as alpha.
"""
from __future__ import annotations

import argparse
import ipaddress
import math
import os
import re
import socket
import struct
import sys
import threading
import time
import zlib
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any


RAW_ENCODING = 0
DESKTOP_SIZE = -223
LAST_RECT = -224
POINTER_POS = -232
CURSOR = -239
MAX_TEXT_BYTES = 16 * 1024 * 1024
MAX_CUT_TEXT_BYTES = 64 * 1024 * 1024


class RFBError(RuntimeError):
    """Base class for capture failures."""


class RFBTimeout(RFBError):
    """The overall --timeout expired."""


class RFBClosed(RFBError):
    """The peer closed or reset the connection before capture completed."""


class RFBProtocolError(RFBError):
    """The peer sent a response that is not usable RFB for this capture."""


@dataclass(frozen=True)
class PixelFormat:
    name: str
    bits_per_pixel: int
    depth: int
    big_endian: bool
    true_colour: bool
    red_max: int
    green_max: int
    blue_max: int
    red_shift: int
    green_shift: int
    blue_shift: int

    def pack(self) -> bytes:
        return struct.pack(
            "!BBBBHHHBBB3x",
            self.bits_per_pixel,
            self.depth,
            int(self.big_endian),
            int(self.true_colour),
            self.red_max,
            self.green_max,
            self.blue_max,
            self.red_shift,
            self.green_shift,
            self.blue_shift,
        )


# Little-endian 32-bit values: RGBA has R,G,B in bytes 0,1,2; BGRA has B,G,R.
# In both cases byte 3 is padding (not an alpha channel): depth is 24.
PIXEL_FORMATS = {
    "rgba": PixelFormat("rgba", 32, 24, False, True, 255, 255, 255, 0, 8, 16),
    "bgra": PixelFormat("bgra", 32, 24, False, True, 255, 255, 255, 16, 8, 0),
}


@dataclass
class CaptureResult:
    path: Path | None
    width: int
    height: int
    pixel_format: str
    complete: bool
    covered_pixels: int
    total_pixels: int
    elapsed_seconds: float
    server_version: str
    server_name: str
    stats: dict[str, Any] = field(default_factory=dict)


def _validate_loopback(host: str) -> str:
    try:
        ip = ipaddress.ip_address(host)
    except ValueError as exc:
        raise ValueError("host must be a loopback IP literal (127.0.0.1 or ::1)") from exc
    if not ip.is_loopback:
        raise ValueError("refusing a non-loopback host; this client only targets the local tunnel")
    return host


class RFBCaptureClient:
    """Single-use, loopback-only RFB 3.8 Raw capture client."""

    def __init__(
        self,
        port: int,
        *,
        host: str = "127.0.0.1",
        pixel_format: str = "rgba",
        timeout: float = 600.0,
        shared: bool = True,
    ) -> None:
        if not isinstance(port, int) or not 1 <= port <= 65535:
            raise ValueError("port must be an integer in 1..65535")
        if pixel_format not in PIXEL_FORMATS:
            raise ValueError("pixel_format must be 'rgba' or 'bgra'")
        if not math.isfinite(timeout) or timeout <= 0:
            raise ValueError("timeout must be a positive finite number of seconds")
        self.host = _validate_loopback(host)
        self.port = port
        self.pixel_format = PIXEL_FORMATS[pixel_format]
        self.timeout = float(timeout)
        self.shared = bool(shared)
        self.sock: socket.socket | None = None
        self.width: int | None = None
        self.height: int | None = None
        self.server_version = ""
        self.server_name = ""
        self.initial_pixel_format = b""
        self._started = 0.0
        self._deadline = 0.0
        self._pixels: bytearray | None = None
        self._coverage: bytearray | None = None
        self._requested = False
        self.stats: dict[str, Any] = self._new_stats()

    @staticmethod
    def _new_stats() -> dict[str, Any]:
        return {
            "bytes_received": 0,
            "bytes_sent": 0,
            "updates_received": 0,
            "rectangles_raw": 0,
            "rectangles_ignored": 0,
            "ignored_by_encoding": {},
            "ignored_server_messages": {"set_colour_map": 0, "bell": 0, "server_cut_text": 0},
            "raw_payload_bytes": 0,
            "clipped_raw_rectangles": 0,
        }

    def __enter__(self) -> "RFBCaptureClient":
        return self

    def __exit__(self, exc_type: Any, exc: Any, traceback: Any) -> None:
        self.close()

    def close(self) -> None:
        sock, self.sock = self.sock, None
        if sock is not None:
            try:
                sock.close()
            except OSError:
                pass

    @property
    def has_partial_pixels(self) -> bool:
        return self._pixels is not None and self.stats["raw_payload_bytes"] > 0

    def _remaining(self, what: str) -> float:
        remaining = self._deadline - time.monotonic()
        if remaining <= 0:
            raise RFBTimeout(
                f"overall timeout of {self.timeout:g}s expired after {self.stats['bytes_received']} "
                f"server bytes while {what}"
            )
        return remaining

    def _timeout(self, what: str) -> RFBTimeout:
        return RFBTimeout(
            f"overall timeout of {self.timeout:g}s expired after {self.stats['bytes_received']} "
            f"server bytes while {what}"
        )

    def _read_into(self, buf: bytearray | memoryview, what: str) -> None:
        assert self.sock is not None
        view = memoryview(buf)
        while view:
            self.sock.settimeout(self._remaining(what))
            try:
                count = self.sock.recv_into(view)
            except TimeoutError as exc:
                raise self._timeout(what) from exc
            except (ConnectionResetError, ConnectionAbortedError) as exc:
                raise RFBClosed(
                    f"server reset the connection after {self.stats['bytes_received']} bytes while {what}"
                ) from exc
            except OSError as exc:
                raise RFBError(f"receive failed while {what}: {exc}") from exc
            if count == 0:
                raise RFBClosed(
                    f"server closed the connection after {self.stats['bytes_received']} bytes while {what}"
                )
            self.stats["bytes_received"] += count
            view = view[count:]

    def _read_exact(self, size: int, what: str) -> bytes:
        buf = bytearray(size)
        self._read_into(buf, what)
        return bytes(buf)

    def _discard_exact(self, size: int, what: str) -> None:
        scratch = bytearray(min(size, 65536))
        view = memoryview(scratch)
        while size:
            take = min(size, len(scratch))
            self._read_into(view[:take], what)
            size -= take

    def _send(self, data: bytes, what: str) -> None:
        assert self.sock is not None
        self.sock.settimeout(self._remaining(what))
        try:
            self.sock.sendall(data)
        except TimeoutError as exc:
            raise self._timeout(what) from exc
        except OSError as exc:
            raise RFBError(f"send failed while {what}: {exc}") from exc
        self.stats["bytes_sent"] += len(data)

    def _read_reason(self, what: str) -> str:
        length = struct.unpack("!I", self._read_exact(4, what))[0]
        if length > MAX_TEXT_BYTES:
            raise RFBProtocolError(f"{what}: text length {length} exceeds {MAX_TEXT_BYTES}")
        return self._read_exact(length, what).decode("utf-8", "replace")

    def connect(self) -> None:
        """Connect to the proxy and finish the RFB 3.8 None-auth handshake."""
        if self.sock is not None:
            raise RFBError("client is already connected")
        self._started = time.monotonic()
        self._deadline = self._started + self.timeout
        try:
            sock = socket.create_connection((self.host, self.port), timeout=self._remaining("connecting"))
        except TimeoutError as exc:
            raise self._timeout("connecting") from exc
        except OSError as exc:
            raise RFBError(f"could not connect to {self.host}:{self.port}: {exc}") from exc
        self.sock = sock
        try:
            sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        except OSError:
            pass

        greeting = self._read_exact(12, "receiving RFB protocol greeting")
        match = re.fullmatch(rb"RFB (\d{3})\.(\d{3})\n", greeting)
        if not match:
            raise RFBProtocolError(f"unexpected RFB greeting {greeting!r}")
        major, minor = int(match.group(1)), int(match.group(2))
        self.server_version = f"{major}.{minor:03d}"
        if major != 3 or minor < 8:
            raise RFBProtocolError(f"RFB 3.8 is required; server offered RFB {self.server_version}")
        self._send(b"RFB 003.008\n", "selecting RFB 3.8")

        count = self._read_exact(1, "receiving security type count")[0]
        if count == 0:
            reason = self._read_reason("receiving security refusal reason")
            raise RFBProtocolError(f"server refused RFB connection: {reason!r}")
        methods = self._read_exact(count, "receiving security types")
        if 1 not in methods:
            offered = ", ".join(str(item) for item in methods)
            raise RFBProtocolError(f"server does not offer None security (type 1); offered: [{offered}]")
        self._send(b"\x01", "selecting None security")

        status = struct.unpack("!I", self._read_exact(4, "receiving None security result"))[0]
        if status != 0:
            try:
                reason = self._read_reason("receiving security failure reason")
            except RFBClosed:
                reason = "<server closed without a reason>"
            raise RFBProtocolError(f"None security failed with status {status}: {reason}")

        self._send(bytes((1 if self.shared else 0,)), "sending ClientInit")
        init = self._read_exact(24, "receiving ServerInit header")
        width, height = struct.unpack("!HH", init[:4])
        self.initial_pixel_format = init[4:20]
        name_length = struct.unpack("!I", init[20:24])[0]
        if not width or not height:
            raise RFBProtocolError(f"server advertised an empty framebuffer ({width}x{height})")
        if name_length > MAX_TEXT_BYTES:
            raise RFBProtocolError(f"ServerInit name length {name_length} exceeds {MAX_TEXT_BYTES}")
        self.server_name = self._read_exact(name_length, "receiving server name").decode("utf-8", "replace")
        self.width, self.height = width, height
        self._pixels = bytearray(width * height * 4)
        self._coverage = bytearray(width * height)

    def request_full_update(self) -> None:
        """Send SetPixelFormat + Raw-only SetEncodings + one full non-incremental request."""
        if self.sock is None or self.width is None or self.height is None:
            raise RFBError("connect() must complete before requesting an update")
        if self._requested:
            raise RFBError("a full update was already requested by this client")
        set_pixel_format = struct.pack("!B3x", 0) + self.pixel_format.pack()
        set_encodings = struct.pack("!BxHi", 2, 1, RAW_ENCODING)
        request = struct.pack("!BBHHHH", 3, 0, 0, 0, self.width, self.height)
        self._send(set_pixel_format + set_encodings + request, "sending capture setup")
        self._requested = True

    def _covered_count(self) -> int:
        assert self._coverage is not None
        return self._coverage.count(1)

    def _note_ignored_rect(self, name: str) -> None:
        self.stats["rectangles_ignored"] += 1
        counts = self.stats["ignored_by_encoding"]
        counts[name] = counts.get(name, 0) + 1

    def _read_raw_rect(self, x: int, y: int, width: int, height: int) -> None:
        assert self._pixels is not None and self._coverage is not None
        assert self.width is not None and self.height is not None
        if x + width > self.width or y + height > self.height:
            self.stats["clipped_raw_rectangles"] += 1
        visible_width = max(0, min(width, self.width - x))
        visible_top = y
        visible_bottom = min(y + height, self.height)
        row_bytes = width * 4
        copy_bytes = visible_width * 4
        coverage_fill = b"\x01" * visible_width
        for row_index in range(height):
            what = f"receiving Raw rectangle payload row {row_index + 1}/{height}"
            pixels = bytearray(row_bytes)
            self._read_into(pixels, what)
            self.stats["raw_payload_bytes"] += row_bytes
            destination_y = y + row_index
            if visible_width and visible_top <= destination_y < visible_bottom:
                destination_pixel = destination_y * self.width + x
                destination_byte = destination_pixel * 4
                self._pixels[destination_byte : destination_byte + copy_bytes] = pixels[:copy_bytes]
                self._coverage[destination_pixel : destination_pixel + visible_width] = coverage_fill
        self.stats["rectangles_raw"] += 1

    def _read_framebuffer_update(self) -> None:
        assert self.width is not None and self.height is not None
        self.stats["updates_received"] += 1
        _, rectangle_count = struct.unpack("!BH", self._read_exact(3, "receiving FramebufferUpdate header"))
        for index in range(rectangle_count):
            header = self._read_exact(12, f"receiving rectangle header {index + 1}/{rectangle_count}")
            x, y, width, height, encoding = struct.unpack("!HHHHi", header)
            if encoding == RAW_ENCODING:
                self._read_raw_rect(x, y, width, height)
            elif encoding == LAST_RECT:
                self._note_ignored_rect("last_rect")
                break
            elif encoding == DESKTOP_SIZE:
                self._note_ignored_rect("desktop_size")
            elif encoding == POINTER_POS:
                self._note_ignored_rect("pointer_pos")
            elif encoding == CURSOR:
                self._note_ignored_rect("cursor")
                if width or height:
                    self._discard_exact(
                        width * height * 4 + ((width + 7) // 8) * height,
                        "discarding Cursor pseudo-rectangle payload",
                    )
            else:
                kind = "pseudo-encoding" if encoding < 0 else "encoding"
                raise RFBProtocolError(
                    f"unsupported {kind} {encoding} in rectangle {index + 1}/{rectangle_count}; "
                    "only Raw (0) was requested"
                )

    def _read_server_message(self) -> None:
        message_type = self._read_exact(1, "receiving server message type")[0]
        ignored = self.stats["ignored_server_messages"]
        if message_type == 0:
            self._read_framebuffer_update()
        elif message_type == 1:
            _, _, colour_count = struct.unpack("!BHH", self._read_exact(5, "receiving SetColourMapEntries header"))
            self._discard_exact(colour_count * 6, "discarding SetColourMapEntries data")
            ignored["set_colour_map"] += 1
        elif message_type == 2:
            ignored["bell"] += 1
        elif message_type == 3:
            tail = self._read_exact(7, "receiving ServerCutText header")
            text_length = struct.unpack("!I", tail[3:7])[0]
            if text_length > MAX_CUT_TEXT_BYTES:
                raise RFBProtocolError(f"ServerCutText length {text_length} exceeds {MAX_CUT_TEXT_BYTES}")
            self._discard_exact(text_length, "discarding ServerCutText data")
            ignored["server_cut_text"] += 1
        else:
            raise RFBProtocolError(f"unknown server-to-client message type {message_type}")

    def receive_full_update(self) -> CaptureResult:
        """Read updates and non-update messages until every framebuffer pixel is covered."""
        if not self._requested or self.width is None or self.height is None or self._coverage is None:
            raise RFBError("request_full_update() must complete before receiving")
        total = self.width * self.height
        while self._covered_count() < total:
            self._read_server_message()
        return self.result()

    def result(self, path: Path | None = None, *, complete: bool | None = None) -> CaptureResult:
        if self.width is None or self.height is None or self._coverage is None:
            raise RFBError("no framebuffer geometry is available")
        covered = self._covered_count()
        total = self.width * self.height
        return CaptureResult(
            path=path,
            width=self.width,
            height=self.height,
            pixel_format=self.pixel_format.name,
            complete=(covered == total) if complete is None else complete,
            covered_pixels=covered,
            total_pixels=total,
            elapsed_seconds=time.monotonic() - self._started,
            server_version=self.server_version,
            server_name=self.server_name,
            stats={
                **self.stats,
                "ignored_by_encoding": dict(self.stats["ignored_by_encoding"]),
                "ignored_server_messages": dict(self.stats["ignored_server_messages"]),
            },
        )

    def rgb_snapshot(self) -> bytes:
        """Return RGB888; uncovered pixels are black (only useful with --save-partial)."""
        if self._pixels is None or self.width is None or self.height is None:
            raise RFBError("no framebuffer has been negotiated")
        packed = self._pixels
        rgb = bytearray(self.width * self.height * 3)
        if self.pixel_format.name == "rgba":
            rgb[0::3], rgb[1::3], rgb[2::3] = packed[0::4], packed[1::4], packed[2::4]
        else:
            rgb[0::3], rgb[1::3], rgb[2::3] = packed[2::4], packed[1::4], packed[0::4]
        return bytes(rgb)


def encode_png(width: int, height: int, rgb: bytes | bytearray) -> bytes:
    """Encode RGB888 as an 8-bit truecolor PNG using only zlib/struct."""
    if width <= 0 or height <= 0 or width > 0x7FFFFFFF or height > 0x7FFFFFFF:
        raise ValueError("invalid PNG dimensions")
    stride = width * 3
    if len(rgb) != stride * height:
        raise ValueError("RGB buffer length does not match width * height * 3")
    scanlines = bytearray((stride + 1) * height)
    for y in range(height):
        source = y * stride
        target = y * (stride + 1)
        scanlines[target + 1 : target + 1 + stride] = rgb[source : source + stride]

    def chunk(tag: bytes, payload: bytes) -> bytes:
        return struct.pack("!I", len(payload)) + tag + payload + struct.pack("!I", zlib.crc32(tag + payload) & 0xFFFFFFFF)

    ihdr = struct.pack("!IIBBBBB", width, height, 8, 2, 0, 0, 0)
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", ihdr)
        + chunk(b"IDAT", zlib.compress(scanlines, 6))
        + chunk(b"IEND", b"")
    )


def write_png_atomic(path: Path, width: int, height: int, rgb: bytes | bytearray) -> None:
    data = encode_png(width, height, rgb)
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(f".{path.name}.{os.getpid()}.{threading.get_ident()}.tmp")
    try:
        with open(temporary, "wb") as handle:
            handle.write(data)
            handle.flush()
            os.fsync(handle.fileno())
        os.replace(temporary, path)
    finally:
        try:
            temporary.unlink()
        except FileNotFoundError:
            pass


def capture(
    port: int,
    out: str | os.PathLike[str],
    *,
    host: str = "127.0.0.1",
    pixel_format: str = "rgba",
    timeout: float = 600.0,
    save_partial: bool = False,
    shared: bool = True,
) -> CaptureResult:
    """Capture a complete screen to a PNG. On RFB failure, optionally save partial pixels."""
    destination = Path(out)
    client = RFBCaptureClient(port, host=host, pixel_format=pixel_format, timeout=timeout, shared=shared)
    try:
        with client:
            client.connect()
            client.request_full_update()
            result = client.receive_full_update()
            write_png_atomic(destination, result.width, result.height, client.rgb_snapshot())
            result.path = destination
            return result
    except RFBError as exc:
        if save_partial and client.has_partial_pixels and client.width is not None and client.height is not None:
            try:
                write_png_atomic(destination, client.width, client.height, client.rgb_snapshot())
                setattr(exc, "partial_saved", str(destination))
            except OSError as write_exc:
                setattr(exc, "partial_save_error", str(write_exc))
        raise


def _positive_timeout(value: str) -> float:
    try:
        parsed = float(value)
    except ValueError as exc:
        raise argparse.ArgumentTypeError("timeout must be a number") from exc
    if not math.isfinite(parsed) or parsed <= 0:
        raise argparse.ArgumentTypeError("timeout must be positive and finite")
    return parsed


def _port(value: str) -> int:
    try:
        parsed = int(value)
    except ValueError as exc:
        raise argparse.ArgumentTypeError("port must be an integer") from exc
    if not 1 <= parsed <= 65535:
        raise argparse.ArgumentTypeError("port must be in 1..65535")
    return parsed


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Capture a full RFB 3.8 framebuffer as PNG via the localhost VNC tunnel (None auth, Raw only)."
    )
    parser.add_argument("--host", default="127.0.0.1", help="loopback IP literal of the host proxy (default: 127.0.0.1)")
    parser.add_argument("--port", type=_port, required=True, help="proxy loopback listener port, e.g. 5901")
    parser.add_argument("--out", required=True, help="destination PNG path")
    parser.add_argument(
        "--timeout", type=_positive_timeout, default=600.0,
        help="overall wall-clock budget in seconds, including connect and handshake (default: 600)",
    )
    parser.add_argument(
        "--pixel-format", choices=sorted(PIXEL_FORMATS), default="rgba",
        help="wire byte order requested from the server; fourth byte is ignored padding (default: rgba)",
    )
    parser.add_argument(
        "--save-partial", action="store_true",
        help="on failure, write pixels received so far as PNG (uncovered pixels are black); exit is still nonzero",
    )
    args = parser.parse_args(argv)
    try:
        result = capture(
            args.port,
            args.out,
            host=args.host,
            pixel_format=args.pixel_format,
            timeout=args.timeout,
            save_partial=args.save_partial,
        )
    except (RFBError, ValueError, OSError) as exc:
        partial = getattr(exc, "partial_saved", None)
        if partial:
            print(f"CAPTURE_PARTIAL out={partial}", file=sys.stderr, flush=True)
        error_save = getattr(exc, "partial_save_error", None)
        if error_save:
            print(f"CAPTURE_PARTIAL_SAVE_FAILED {error_save}", file=sys.stderr, flush=True)
        print(f"CAPTURE_ERROR {type(exc).__name__}: {exc}", file=sys.stderr, flush=True)
        return 1
    stats = result.stats
    print(
        f"CAPTURE_OK out={result.path} size={result.width}x{result.height} format={result.pixel_format} "
        f"covered={result.covered_pixels}/{result.total_pixels} server=\"RFB {result.server_version}\" "
        f"raw_rects={stats['rectangles_raw']} ignored_rects={stats['rectangles_ignored']} "
        f"updates={stats['updates_received']} bytes_rx={stats['bytes_received']} "
        f"elapsed={result.elapsed_seconds:.3f}s",
        flush=True,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
