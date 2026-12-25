#!/usr/bin/env python3
"""Offline protocol/PNG/CLI tests for client.py; all sockets and outputs stay local."""
from __future__ import annotations

import os
import re
import shutil
import struct
import subprocess
import sys
import threading
import time
import unittest
import zlib
from pathlib import Path

from PIL import Image

import client
from mock_rfb_server import (
    DEFAULT_SERVER_PIXEL_FORMAT,
    GREETING,
    MockRFBServer,
    bell,
    demo_rgb,
    framebuffer_update,
    raw_rectangle,
    read_client_setup,
    recv_exact,
    rectangle,
    rgb_to_wire,
    send_in_chunks,
    send_server_init,
    server_cut_text,
    set_colour_map,
    welcome,
)

BASE = Path(__file__).resolve().parent
RESULTS = BASE / "results"
TMP = BASE / "test-tmp"
LARGE_PNG_CACHE: dict[str, bytes] = {}


def pattern_rgb(width: int, height: int, tag: int = 0) -> bytes:
    rgb = bytearray(width * height * 3)
    offset = 0
    for y in range(height):
        for x in range(width):
            rgb[offset] = (x * 5 + y * 3 + tag * 41 + 7) & 0xFF
            rgb[offset + 1] = (x * 2 + y * 7 + tag * 67 + 19) & 0xFF
            rgb[offset + 2] = (x * 11 + y + tag * 97 + 37) & 0xFF
            offset += 3
    return bytes(rgb)


def large_rgb(width: int = 720, height: int = 1600) -> bytes:
    key = f"{width}x{height}"
    if key not in LARGE_PNG_CACHE:
        LARGE_PNG_CACHE[key] = pattern_rgb(width, height, tag=3)
    return LARGE_PNG_CACHE[key]


def paint(canvas: bytearray, canvas_width: int, x: int, y: int, width: int, height: int, rgb: bytes) -> None:
    for row in range(height):
        source = row * width * 3
        target = ((y + row) * canvas_width + x) * 3
        canvas[target : target + width * 3] = rgb[source : source + width * 3]


def decode_png_independently(path: Path) -> tuple[int, int, bytes]:
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise AssertionError("bad PNG signature")
    offset = 8
    tags = []
    idat = bytearray()
    width = height = 0
    while offset < len(data):
        length = struct.unpack("!I", data[offset : offset + 4])[0]
        tag = data[offset + 4 : offset + 8]
        payload = data[offset + 8 : offset + 8 + length]
        stored_crc = struct.unpack("!I", data[offset + 8 + length : offset + 12 + length])[0]
        actual_crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
        if stored_crc != actual_crc:
            raise AssertionError(f"bad CRC for chunk {tag!r}")
        tags.append(tag)
        if tag == b"IHDR":
            width, height, depth, colour_type, compression, filter_method, interlace = struct.unpack("!IIBBBBB", payload)
            if (depth, colour_type, compression, filter_method, interlace) != (8, 2, 0, 0, 0):
                raise AssertionError("PNG is not 8-bit RGB with standard filters")
        elif tag == b"IDAT":
            idat.extend(payload)
        elif tag != b"IEND":
            raise AssertionError(f"unexpected PNG chunk {tag!r}")
        offset += 12 + length
        if tag == b"IEND":
            if length != 0:
                raise AssertionError("non-empty IEND")
            break
    if offset != len(data) or tags != [b"IHDR", b"IDAT", b"IEND"]:
        raise AssertionError(f"unexpected PNG chunk layout/trailing bytes: {tags!r}, end={offset}/{len(data)}")
    raw = zlib.decompress(idat)
    stride = width * 3
    if len(raw) != (stride + 1) * height:
        raise AssertionError("wrong decompressed scanline length")
    rgb = bytearray(stride * height)
    for y in range(height):
        start = y * (stride + 1)
        if raw[start] != 0:
            raise AssertionError("unexpected PNG filter byte")
        rgb[y * stride : (y + 1) * stride] = raw[start + 1 : start + 1 + stride]
    return width, height, bytes(rgb)


def assert_png_matches(test: unittest.TestCase, path: Path, width: int, height: int, expected_rgb: bytes) -> None:
    test.assertEqual(decode_png_independently(path), (width, height, expected_rgb))
    with Image.open(path) as image:
        test.assertEqual(image.format, "PNG")
        test.assertEqual(image.mode, "RGB")
        test.assertEqual(image.size, (width, height))
        test.assertEqual(image.tobytes(), expected_rgb)


def full_screen_handler(width: int, height: int, rgb: bytes, pixel_format: str, *, pad: int = 0xA5,
                        observed: dict | None = None, name: bytes = b"mock-rfb"):
    def handler(conn, server):
        hello = welcome(conn)
        send_server_init(conn, width, height, name=name)
        setup = read_client_setup(conn)
        if observed is not None:
            observed.update(hello=hello, setup=setup)
        if setup.format_name != pixel_format:
            raise AssertionError(f"mock expected {pixel_format}, client requested {setup.format_name}")
        payload = rgb_to_wire(rgb, setup.format_name, pad=pad)
        conn.sendall(framebuffer_update([raw_rectangle(0, 0, width, height, payload)]))
    return handler


class CaptureTestCase(unittest.TestCase):
    def setUp(self) -> None:
        RESULTS.mkdir(exist_ok=True)
        if TMP.exists():
            shutil.rmtree(TMP)
        TMP.mkdir(exist_ok=True)

    def tearDown(self) -> None:
        if TMP.exists():
            shutil.rmtree(TMP)


class FullScreenTests(CaptureTestCase):
    def test_full_screen_rgba_request_and_png_exact(self) -> None:
        width, height = 37, 23
        rgb = pattern_rgb(width, height, tag=1)
        observed: dict = {}
        out = TMP / "rgba.png"
        with MockRFBServer(full_screen_handler(width, height, rgb, "rgba", pad=0xA5, observed=observed, name="Mock-远程-✓".encode())) as server:
            result = client.capture(server.port, out, timeout=5.0)
        self.assertTrue(result.complete)
        self.assertEqual((result.width, result.height, result.pixel_format), (width, height, "rgba"))
        self.assertEqual((result.covered_pixels, result.total_pixels), (width * height, width * height))
        self.assertEqual(result.path, out)
        self.assertEqual(result.server_version, "3.008")
        self.assertEqual(result.server_name, "Mock-远程-✓")
        self.assertEqual(observed["hello"]["client_version"], GREETING)
        self.assertEqual(observed["hello"]["chosen_security"], 1)
        self.assertEqual(observed["hello"]["client_init"], 1)
        self.assertEqual(observed["hello"]["server_pf"], DEFAULT_SERVER_PIXEL_FORMAT)
        self.assertEqual(observed["setup"].pixel_format_wire, bytes.fromhex("20 18 00 01 00ff 00ff 00ff 00 08 10 000000"))
        self.assertEqual(observed["setup"].pixel_format, {"bpp": 32, "depth": 24, "big": 0, "true": 1, "rmax": 255, "gmax": 255, "bmax": 255, "rshift": 0, "gshift": 8, "bshift": 16})
        self.assertEqual(observed["setup"].encodings, (0,))
        self.assertEqual(observed["setup"].request, (0, 0, 0, width, height))
        self.assertEqual(result.stats["updates_received"], 1)
        self.assertEqual(result.stats["rectangles_raw"], 1)
        self.assertEqual(result.stats["rectangles_ignored"], 0)
        self.assertEqual(result.stats["raw_payload_bytes"], width * height * 4)
        assert_png_matches(self, out, width, height, rgb)

    def test_full_screen_bgra_wire_order_and_padding_ignored(self) -> None:
        width, height = 31, 19
        rgb = pattern_rgb(width, height, tag=2)
        observed: dict = {}
        out = TMP / "bgra.png"
        with MockRFBServer(full_screen_handler(width, height, rgb, "bgra", pad=0x7E, observed=observed)) as server:
            result = client.capture(server.port, out, pixel_format="bgra", timeout=5.0)
        self.assertTrue(result.complete)
        self.assertEqual(observed["setup"].pixel_format_wire, bytes.fromhex("20 18 00 01 00ff 00ff 00ff 10 08 00 000000"))
        self.assertEqual(observed["setup"].pixel_format["rshift"], 16)
        self.assertEqual(observed["setup"].pixel_format["bshift"], 0)
        self.assertEqual(observed["setup"].encodings, (0,))
        self.assertEqual(observed["setup"].request, (0, 0, 0, width, height))
        assert_png_matches(self, out, width, height, rgb)

    def test_real_expected_geometry_720x1600_is_one_complete_full_raw_screen(self) -> None:
        width, height = 720, 1600
        rgb = large_rgb(width, height)
        for pixel_format in ("rgba", "bgra"):
            with self.subTest(pixel_format=pixel_format):
                observed: dict = {}
                out = RESULTS / f"fullscreen_720x1600_{pixel_format}.png"
                with MockRFBServer(full_screen_handler(width, height, rgb, pixel_format, pad=0xD3, observed=observed)) as server:
                    result = client.capture(server.port, out, pixel_format=pixel_format, timeout=15.0)
                self.assertTrue(result.complete)
                self.assertEqual((result.covered_pixels, result.total_pixels), (1_152_000, 1_152_000))
                self.assertEqual(observed["setup"].encodings, (0,))
                self.assertEqual(observed["setup"].request, (0, 0, 0, width, height))
                self.assertEqual(result.stats["updates_received"], 1)
                self.assertEqual(result.stats["rectangles_raw"], 1)
                self.assertEqual(result.stats["raw_payload_bytes"], 4_608_000)
                self.assertEqual(result.stats["clipped_raw_rectangles"], 0)
                assert_png_matches(self, out, width, height, rgb)


class StreamingAndUpdateTests(CaptureTestCase):
    def test_fragmented_greeting_handshake_headers_and_pixel_rows(self) -> None:
        width, height = 9, 7
        rgb = pattern_rgb(width, height, tag=3)
        observed: dict = {}
        wire_bytes = {"count": 0}

        def handler(conn, server):
            def send(data, chunks=(1,), delay=0.0002):
                wire_bytes["count"] += len(data)
                send_in_chunks(conn, data, chunks=chunks, delay=delay)
            send(GREETING)
            client_version = recv_exact(conn, 12)
            send(b"\x01\x01")
            chosen = recv_exact(conn, 1)[0]
            send(struct.pack("!I", 0), chunks=(1, 2))
            client_init = recv_exact(conn, 1)[0]
            name = b"split-rfb"
            init = struct.pack("!HH", width, height) + DEFAULT_SERVER_PIXEL_FORMAT + struct.pack("!I", len(name))
            send(init, chunks=(1, 2, 3))
            send(name, chunks=(1,))
            setup = read_client_setup(conn)
            payload = rgb_to_wire(rgb, setup.format_name, pad=0xB4)
            update = framebuffer_update([raw_rectangle(0, 0, width, height, payload)])
            send(update, chunks=(1, 2, 3, 5, 7, 11, 13), delay=0.00025)
            observed.update(client_version=client_version, chosen=chosen, client_init=client_init, setup=setup)

        out = TMP / "split.png"
        with MockRFBServer(handler) as server:
            result = client.capture(server.port, out, timeout=5.0)
        self.assertEqual(observed["client_version"], GREETING)
        self.assertEqual((observed["chosen"], observed["client_init"]), (1, 1))
        self.assertEqual(observed["setup"].encodings, (0,))
        self.assertEqual(observed["setup"].request, (0, 0, 0, width, height))
        self.assertEqual(result.stats["bytes_received"], wire_bytes["count"])
        self.assertEqual(result.stats["raw_payload_bytes"], width * height * 4)
        self.assertEqual(result.stats["updates_received"], 1)
        self.assertEqual(result.stats["rectangles_raw"], 1)
        assert_png_matches(self, out, width, height, rgb)

    def test_multiple_updates_and_rect_union_with_overlap_last_writer_wins(self) -> None:
        width, height = 11, 9
        expected = bytearray(width * height * 3)
        specs = [
            (1, 4, 3, 7, 6, 11),
            (1, 0, 0, 6, 5, 22),
            (2, 6, 0, 5, 3, 33),
            (2, 0, 5, 4, 4, 44),
        ]
        encoded_updates: dict[int, list[bytes]] = {1: [], 2: []}
        for update_number, x, y, w, h, tag in specs:
            region = pattern_rgb(w, h, tag=tag)
            paint(expected, width, x, y, w, h, region)
            payload = rgb_to_wire(region, "rgba", pad=0xE7)
            encoded_updates[update_number].append(raw_rectangle(x, y, w, h, payload))

        def handler(conn, server):
            welcome(conn)
            send_server_init(conn, width, height)
            setup = read_client_setup(conn)
            if setup.encodings != (0,):
                raise AssertionError("not Raw-only")
            conn.sendall(framebuffer_update(encoded_updates[1]))
            conn.sendall(framebuffer_update(encoded_updates[2]))

        out = TMP / "union.png"
        with MockRFBServer(handler) as server:
            result = client.capture(server.port, out, timeout=5.0)
        self.assertTrue(result.complete)
        self.assertEqual(result.stats["updates_received"], 2)
        self.assertEqual(result.stats["rectangles_raw"], 4)
        self.assertEqual(result.stats["rectangles_ignored"], 0)
        self.assertEqual(result.stats["raw_payload_bytes"], sum(w * h * 4 for _, _, _, w, h, _ in specs))
        assert_png_matches(self, out, width, height, bytes(expected))

    def test_bell_colour_map_cut_text_empty_update_and_other_rects_are_drained(self) -> None:
        width, height = 8, 6
        left, right = pattern_rgb(4, 6, tag=51), pattern_rgb(4, 6, tag=52)
        expected = bytearray(width * height * 3)
        paint(expected, width, 0, 0, 4, 6, left)
        paint(expected, width, 4, 0, 4, 6, right)

        def handler(conn, server):
            welcome(conn)
            send_server_init(conn, width, height)
            read_client_setup(conn)
            left_update = framebuffer_update([raw_rectangle(0, 0, 4, 6, rgb_to_wire(left, "rgba"))])
            right_update = framebuffer_update([raw_rectangle(4, 0, 4, 6, rgb_to_wire(right, "rgba"))])
            noise = (
                bell()
                + set_colour_map(3, [(1, 2, 3), (65535, 0, 32768), (9, 8, 7)])
                + server_cut_text(b"clipboard\x00bytes\n\xff")
                + framebuffer_update([])
                + bell()
            )
            conn.sendall(left_update + noise + right_update)

        out = TMP / "messages.png"
        with MockRFBServer(handler) as server:
            result = client.capture(server.port, out, timeout=5.0)
        self.assertEqual(result.stats["updates_received"], 3)
        self.assertEqual(result.stats["rectangles_raw"], 2)
        self.assertEqual(result.stats["ignored_server_messages"], {"set_colour_map": 1, "bell": 2, "server_cut_text": 1})
        assert_png_matches(self, out, width, height, bytes(expected))

    def test_unsolicited_update_sent_before_server_reads_client_request(self) -> None:
        width, height = 13, 7
        rgb = pattern_rgb(width, height, tag=7)
        observed: dict = {}

        def handler(conn, server):
            welcome(conn)
            send_server_init(conn, width, height)
            early_update = framebuffer_update([raw_rectangle(0, 0, width, height, rgb_to_wire(rgb, "rgba", pad=0x66))])
            conn.sendall(early_update)
            observed["setup"] = read_client_setup(conn)

        out = TMP / "server_initiated.png"
        with MockRFBServer(handler) as server:
            result = client.capture(server.port, out, timeout=5.0)
        self.assertEqual(observed["setup"].encodings, (0,))
        self.assertEqual(observed["setup"].request, (0, 0, 0, width, height))
        self.assertTrue(result.complete)
        self.assertEqual(result.stats["updates_received"], 1)
        self.assertEqual(result.stats["rectangles_raw"], 1)
        assert_png_matches(self, out, width, height, rgb)

    def test_desktop_size_pointer_cursor_and_last_rect_ignored_without_resize_or_drawing(self) -> None:
        width, height = 12, 8
        top, bottom = pattern_rgb(width, 4, tag=81), pattern_rgb(width, 4, tag=82)
        cursor_width, cursor_height = 5, 3
        cursor_pixels = bytes((index * 37 + 11) & 0xFF for index in range(cursor_width * cursor_height * 4))
        cursor_mask = bytes([0xAA]) * ((cursor_width + 7) // 8) * cursor_height
        cursor_rect = rectangle(2, 2, cursor_width, cursor_height, -239, cursor_pixels + cursor_mask)
        first_update = framebuffer_update(
            [
                raw_rectangle(0, 0, width, 4, rgb_to_wire(top, "rgba", pad=0x91)),
                rectangle(0, 0, 137, 211, -223),
                rectangle(3, 4, 0, 0, -232),
                cursor_rect,
                rectangle(0, 0, 0, 0, -224),
            ],
            count=23,
        )
        second_update = framebuffer_update([raw_rectangle(0, 4, width, 4, rgb_to_wire(bottom, "rgba", pad=0x92))])

        def handler(conn, server):
            welcome(conn)
            send_server_init(conn, width, height)
            read_client_setup(conn)
            conn.sendall(first_update + second_update)

        out = TMP / "pseudo.png"
        with MockRFBServer(handler) as server:
            result = client.capture(server.port, out, timeout=5.0)
        self.assertEqual((result.width, result.height), (width, height))
        self.assertEqual(result.stats["updates_received"], 2)
        self.assertEqual(result.stats["rectangles_raw"], 2)
        self.assertEqual(result.stats["rectangles_ignored"], 4)
        self.assertEqual(result.stats["ignored_by_encoding"], {"desktop_size": 1, "pointer_pos": 1, "cursor": 1, "last_rect": 1})
        self.assertEqual(result.stats["raw_payload_bytes"], width * height * 4)
        assert_png_matches(self, out, width, height, top + bottom)

    def test_raw_rectangles_clip_to_screen_and_zero_area_rectangles_are_consumed(self) -> None:
        width, height = 6, 5
        specs = [
            ("normal", 4, 3, 5, 4, 1),
            ("normal", 0, 0, 3, 3, 2),
            ("zero-width", 2, 2, 0, 3, 0),
            ("normal", 3, 0, 3, 3, 3),
            ("normal", 0, 3, 4, 2, 4),
            ("zero-height", 1, 1, 2, 0, 0),
            ("outside", 8, 7, 2, 2, 5),
        ]
        expected = bytearray(width * height * 3)
        rectangles = []
        for kind, x, y, w, h, tag in specs:
            if kind in ("zero-width", "zero-height"):
                rectangles.append(raw_rectangle(x, y, w, h, b""))
                continue
            region = pattern_rgb(w, h, tag=tag)
            rectangles.append(raw_rectangle(x, y, w, h, rgb_to_wire(region, "rgba", pad=0xF1)))
            for row in range(y, min(y + h, height)):
                for col in range(x, min(x + w, width)):
                    source = ((row - y) * w + (col - x)) * 3
                    target = (row * width + col) * 3
                    expected[target : target + 3] = region[source : source + 3]

        def handler(conn, server):
            welcome(conn)
            send_server_init(conn, width, height)
            read_client_setup(conn)
            conn.sendall(framebuffer_update(rectangles))

        out = TMP / "clipped.png"
        with MockRFBServer(handler) as server:
            result = client.capture(server.port, out, timeout=5.0)
        self.assertEqual(result.stats["rectangles_raw"], len(specs))
        self.assertEqual(result.stats["clipped_raw_rectangles"], 2)
        self.assertEqual(result.stats["raw_payload_bytes"], sum(w * h * 4 for kind, _, _, w, h, _ in specs if kind not in ("zero-width", "zero-height")))
        assert_png_matches(self, out, width, height, bytes(expected))


class FailureAndCliTests(CaptureTestCase):
    def _assert_capture_error(self, handler, error_type, pattern: str, *, timeout: float = 3.0) -> client.RFBError:
        out = TMP / "must-not-exist.png"
        self.assertFalse(out.exists())
        with MockRFBServer(handler) as server:
            with self.assertRaises(error_type) as caught:
                client.capture(server.port, out, timeout=timeout)
        self.assertIn(pattern, str(caught.exception))
        self.assertFalse(out.exists())
        return caught.exception

    def test_handshake_rejections(self) -> None:
        with self.subTest(case="malformed greeting"):
            def malformed(conn, server):
                conn.sendall(b"NOT-RFB-HELLO")
            self._assert_capture_error(malformed, client.RFBProtocolError, "unexpected RFB greeting")

        with self.subTest(case="RFB 3.7 too old"):
            def old_version(conn, server):
                conn.sendall(b"RFB 003.007\n")
            self._assert_capture_error(old_version, client.RFBProtocolError, "server offered RFB 3.007")

        with self.subTest(case="security refusal"):
            def refused(conn, server):
                reason = b"capture refused"
                conn.sendall(GREETING)
                self.assertEqual(recv_exact(conn, 12), GREETING)
                conn.sendall(b"\x00" + struct.pack("!I", len(reason)) + reason)
            self._assert_capture_error(refused, client.RFBProtocolError, "capture refused")

        with self.subTest(case="no None security"):
            def vnc_only(conn, server):
                conn.sendall(GREETING)
                self.assertEqual(recv_exact(conn, 12), GREETING)
                conn.sendall(b"\x02\x02\x10")
            self._assert_capture_error(vnc_only, client.RFBProtocolError, "does not offer None security")

        with self.subTest(case="None security failure includes reason"):
            def denied(conn, server):
                reason = b"denied by mock"
                conn.sendall(GREETING)
                self.assertEqual(recv_exact(conn, 12), GREETING)
                conn.sendall(b"\x01\x01")
                self.assertEqual(recv_exact(conn, 1), b"\x01")
                conn.sendall(struct.pack("!I", 1) + struct.pack("!I", len(reason)) + reason)
            self._assert_capture_error(denied, client.RFBProtocolError, "denied by mock")

        with self.subTest(case="empty framebuffer"):
            def empty_screen(conn, server):
                welcome(conn)
                send_server_init(conn, 0, 40)
            self._assert_capture_error(empty_screen, client.RFBProtocolError, "empty framebuffer (0x40)")

    def test_unsupported_encoding_and_unknown_server_message_fail_closed(self) -> None:
        cases = [
            ("CopyRect", framebuffer_update([rectangle(0, 0, 1, 1, 1)]), "encoding 1"),
            ("RRE", framebuffer_update([rectangle(0, 0, 1, 1, 2)]), "encoding 2"),
            ("unadvertised XCursor pseudo", framebuffer_update([rectangle(0, 0, 1, 1, -240)]), "pseudo-encoding -240"),
            ("unknown top-level", b"\x63", "message type 99"),
        ]
        for label, bad_bytes, expected in cases:
            with self.subTest(case=label):
                def handler(conn, server, bad_bytes=bad_bytes):
                    welcome(conn)
                    send_server_init(conn, 5, 4)
                    read_client_setup(conn)
                    conn.sendall(bad_bytes)
                self._assert_capture_error(handler, client.RFBProtocolError, expected)

    def test_eof_with_partial_framebuffer_is_failure_preserves_existing_atomically(self) -> None:
        width, height = 8, 6
        rgb = pattern_rgb(width, height, tag=91)
        top = rgb[: width * 3 * 3]
        expected_partial = top + bytes(width * 3 * (height - 3))
        out = TMP / "existing.png"
        out.write_bytes(b"KEEP-EXISTING")

        def handler(conn, server):
            welcome(conn)
            send_server_init(conn, width, height)
            read_client_setup(conn)
            conn.sendall(framebuffer_update([raw_rectangle(0, 0, width, 3, rgb_to_wire(rgb[: width * 3 * 3], "rgba"))]) + b"\x00\x00")

        with MockRFBServer(handler) as server:
            with self.assertRaises(client.RFBClosed) as caught:
                client.capture(server.port, out, timeout=3.0)
        self.assertIsNone(getattr(caught.exception, "partial_saved", None))
        self.assertEqual(out.read_bytes(), b"KEEP-EXISTING")

        with MockRFBServer(handler) as server:
            with self.assertRaises(client.RFBClosed) as caught:
                client.capture(server.port, out, save_partial=True, timeout=3.0)
        self.assertEqual(getattr(caught.exception, "partial_saved", None), str(out))
        assert_png_matches(self, out, width, height, expected_partial)

    def test_timeout_fails_without_output_but_opt_in_partial_writes_black_for_uncovered(self) -> None:
        width, height = 10, 8
        rgb = pattern_rgb(width, height, tag=92)
        expected_partial = rgb[: width * 3 * 4] + bytes(width * 3 * 4)

        def handler(conn, server, release):
            welcome(conn)
            send_server_init(conn, width, height)
            read_client_setup(conn)
            conn.sendall(framebuffer_update([raw_rectangle(0, 0, width, 4, rgb_to_wire(rgb[: width * 3 * 4], "rgba"))]))
            release.wait(5.0)

        no_partial = TMP / "timed-out.png"
        release = threading.Event()
        with MockRFBServer(lambda conn, server: handler(conn, server, release)) as server:
            started = time.monotonic()
            with self.assertRaises(client.RFBTimeout) as caught:
                client.capture(server.port, no_partial, timeout=0.22)
            elapsed = time.monotonic() - started
            release.set()
        self.assertIn("overall timeout of 0.22s expired", str(caught.exception))
        self.assertLess(elapsed, 2.0)
        self.assertIsNone(getattr(caught.exception, "partial_saved", None))
        self.assertFalse(no_partial.exists())

        partial = RESULTS / "partial_timeout.png"
        release = threading.Event()
        with MockRFBServer(lambda conn, server: handler(conn, server, release)) as server:
            with self.assertRaises(client.RFBTimeout) as caught:
                client.capture(server.port, partial, timeout=0.22, save_partial=True)
            release.set()
        self.assertEqual(getattr(caught.exception, "partial_saved", None), str(partial))
        assert_png_matches(self, partial, width, height, expected_partial)

    def test_cli_end_to_end_bgra_and_nonzero_timeout_exit_with_partial(self) -> None:
        width, height = 24, 15
        rgb = pattern_rgb(width, height, tag=54)
        observed: dict = {}
        out = RESULTS / "cli_capture_bgra.png"
        with MockRFBServer(full_screen_handler(width, height, rgb, "bgra", pad=0xC7, observed=observed)) as server:
            completed = subprocess.run(
                [sys.executable, str(BASE / "client.py"), "--host", "127.0.0.1", "--port", str(server.port),
                 "--out", str(out), "--timeout", "5", "--pixel-format", "bgra"],
                cwd=BASE, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=12,
            )
        self.assertEqual(completed.returncode, 0, completed.stderr)
        self.assertIn("CAPTURE_OK", completed.stdout)
        self.assertIn(f"size={width}x{height}", completed.stdout)
        self.assertIn("format=bgra", completed.stdout)
        self.assertIn("raw_rects=1", completed.stdout)
        self.assertEqual(observed["setup"].encodings, (0,))
        self.assertEqual(observed["setup"].request, (0, 0, 0, width, height))
        assert_png_matches(self, out, width, height, rgb)

        partial = TMP / "cli_partial.png"
        expected_partial = rgb[: width * 3 * 6] + bytes(width * 3 * (height - 6))
        release = threading.Event()

        def section(conn, server):
            welcome(conn)
            send_server_init(conn, width, height)
            read_client_setup(conn)
            conn.sendall(framebuffer_update([raw_rectangle(0, 0, width, 6, rgb_to_wire(rgb[: width * 3 * 6], "rgba"))]))
            release.wait(5.0)

        with MockRFBServer(section) as server:
            timed_out = subprocess.run(
                [sys.executable, str(BASE / "client.py"), "--port", str(server.port), "--out", str(partial),
                 "--timeout", "0.25", "--save-partial"],
                cwd=BASE, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=12,
            )
            release.set()
        self.assertNotEqual(timed_out.returncode, 0)
        self.assertIn("RFBTimeout", timed_out.stderr)
        self.assertIn("CAPTURE_PARTIAL", timed_out.stderr)
        self.assertNotIn("CAPTURE_OK", timed_out.stdout)
        assert_png_matches(self, partial, width, height, expected_partial)

    def test_standalone_mock_script_and_client_cli_as_separate_processes(self) -> None:
        width, height = 64, 40
        environment = {**os.environ, "PYTHONUTF8": "1", "PYTHONIOENCODING": "utf-8"}
        mock_process = subprocess.Popen(
            [sys.executable, str(BASE / "mock_rfb_server.py"), "--port", "0",
             "--width", str(width), "--height", str(height)],
            cwd=BASE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
            encoding="utf-8", errors="replace", env=environment,
        )
        try:
            listen_line = mock_process.stdout.readline()
            match = re.fullmatch(r"MOCK_RFB_LISTEN 127\.0\.0\.1:(\d+) size=64x40\n", listen_line)
            self.assertIsNotNone(match, f"mock did not announce its port: {listen_line!r}")
            port = int(match.group(1))
            out = RESULTS / "standalone_mock_demo.png"
            completed = subprocess.run(
                [sys.executable, str(BASE / "client.py"), "--port", str(port), "--out", str(out), "--timeout", "5"],
                cwd=BASE, capture_output=True, text=True, encoding="utf-8", errors="replace",
                timeout=12, env=environment,
            )
            self.assertEqual(completed.returncode, 0, completed.stderr)
            self.assertIn("CAPTURE_OK", completed.stdout)
            self.assertIn("format=rgba", completed.stdout)
            mock_stdout, mock_stderr = mock_process.communicate(timeout=10)
            self.assertEqual(mock_process.returncode, 0, mock_stderr)
            self.assertIn("MOCK_RFB_DONE", mock_stdout)
            assert_png_matches(self, out, width, height, demo_rgb(width, height))
        finally:
            if mock_process.poll() is None:
                mock_process.kill()
                mock_process.wait(timeout=5)

    def test_loopback_guard_and_argument_validation(self) -> None:
        for host in ("192.0.2.1", "8.8.8.8", "example.com", "0.0.0.0", "localhost"):
            with self.subTest(host=host):
                with self.assertRaises(ValueError):
                    client.RFBCaptureClient(5901, host=host, timeout=1.0)
        with self.assertRaises(ValueError):
            client.RFBCaptureClient(5901, pixel_format="rgb565", timeout=1.0)
        with self.assertRaises(ValueError):
            client.RFBCaptureClient(5901, timeout=0.0)
        with self.assertRaises(ValueError):
            client.RFBCaptureClient(5901, timeout=float("nan"))
        with self.assertRaises(ValueError):
            client.RFBCaptureClient(5901, timeout=float("inf"))
        with self.assertRaises(ValueError):
            client.RFBCaptureClient(0, timeout=1.0)


if __name__ == "__main__":
    unittest.main(verbosity=2)
