#!/usr/bin/env python3
"""Host tests for cap2fb: Android screencap raw v1 -> XRGB8888 fbdev rows."""
from __future__ import annotations
import os
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BIN = Path(os.environ.get("CAP2FB_BIN", str(ROOT / "build/cap2fb-host-x86_64")))
SENTINEL = 0xA5
RAW_RGBA, RAW_RGBX, RAW_BGRA = 1, 2, 5


def rgba_pixels(width, height, seed=0):
    out = bytearray(width * height * 4)
    pos = 0
    for y in range(height):
        for x in range(width):
            out[pos:pos + 4] = bytes(((x * 53 + y * 19 + seed + 11) & 255,
                                      (x * 29 + y * 43 + seed * 3 + 23) & 255,
                                      (x * 13 + y * 71 + seed * 7 + 37) & 255,
                                      (x * 17 + y * 31 + seed * 5 + 41) & 255))
            pos += 4
    return bytes(out)


def source_pixels(width, height, fmt, seed=0):
    rgba = rgba_pixels(width, height, seed)
    if fmt == RAW_RGBA:
        return rgba
    if fmt == RAW_RGBX:
        out = bytearray(rgba)
        out[3::4] = bytes([0xEE]) * (width * height)
        return bytes(out)
    if fmt == RAW_BGRA:
        out = bytearray(rgba)
        out[0::4], out[2::4] = rgba[2::4], rgba[0::4]
        return bytes(out)
    raise ValueError(fmt)


def raw_frame(width, height, fmt, pixels, ds=1):
    assert len(pixels) == width * height * 4
    return struct.pack("<IIII", width, height, fmt, ds) + pixels


def expected_fb(width, height, fmt, pixels, stride):
    out = bytearray([SENTINEL]) * (stride * height)
    swap = fmt in (RAW_RGBA, RAW_RGBX)
    for y in range(height):
        src = y * width * 4
        dst = y * stride
        for x in range(width):
            r, g, b = pixels[src], pixels[src + 1], pixels[src + 2]
            out[dst:dst + 4] = bytes((b, g, r, 0)) if swap else bytes((r, g, b, 0))
            src += 4
            dst += 4
    return bytes(out)


def run(binary, fb, data=None, extra=(), timeout=25):
    return subprocess.run([str(binary), "--fb", str(fb), *extra], input=data,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=timeout)


def args(w, h, stride, order=None):
    out = ["--nominal-fb", "--width", str(w), "--height", str(h), "--stride", str(stride)]
    if order is not None:
        out += ["--input-order", order]
    return out


def test_default_720_rgba_auto(tmp):
    w, h, stride = 720, 1600, 2944
    pixels = bytearray(rgba_pixels(w, h, 1))
    pixels[0:4] = bytes((0x12, 0x34, 0x56, 0xAB))
    pixels = bytes(pixels)
    data = raw_frame(w, h, RAW_RGBA, pixels)
    fb = tmp / "default.raw"
    fb.write_bytes(bytes([SENTINEL]) * (stride * h))
    p = run(BIN, fb, data, ["--nominal-fb"])  # all geometry and auto defaults
    assert p.returncode == 0 and p.stdout == b"", p.stderr
    actual = fb.read_bytes()
    expected = expected_fb(w, h, RAW_RGBA, pixels, stride)
    assert len(actual) == 4710400 and actual == expected
    assert actual[0:4] == bytes((0x56, 0x34, 0x12, 0x00)) and int.from_bytes(actual[:4], "little") == 0x00123456
    for y in range(h):
        assert actual[y * stride + 2880:(y + 1) * stride] == bytes([SENTINEL]) * 64
    for token in (b"raw header accepted: 720x1600 format=1 RGBA_8888 dataspace_code=1 sRGB",
                  b"payload_bytes=4608000", b"order=RGBA-in/BGRX-out (swap R/B, clear X)",
                  b"frame written nominally: rows=1600 visible_bytes=4608000 stride=2944 padding untouched",
                  b"presentation done"):
        assert token in p.stderr, (token, p.stderr)
    return "real default 720x1600/2944 RGBA_8888 input, pixel 12 34 56 AB -> 56 34 12 00, all 64 pad bytes/row untouched"


def test_auto_formats_and_correct(tmp):
    w, h, stride = 7, 5, 32
    for fmt, name in ((RAW_RGBA, "RGBA_8888"), (RAW_RGBX, "RGBX_8888"), (RAW_BGRA, "BGRA_8888")):
        pixels = source_pixels(w, h, fmt, fmt)
        fb = tmp / f"fmt{fmt}.raw"
        fb.write_bytes(bytes([SENTINEL]) * (stride * h))
        p = run(BIN, fb, raw_frame(w, h, fmt, pixels), args(w, h, stride, "auto"))
        assert p.returncode == 0, p.stderr
        assert fb.read_bytes() == expected_fb(w, h, fmt, pixels, stride)
        assert name.encode() in p.stderr and b"padding untouched" in p.stderr
        for y in range(h):
            assert fb.read_bytes()[y * stride + w * 4:(y + 1) * stride] == bytes([SENTINEL]) * (stride - w * 4)
    for fmt in (RAW_RGBA, RAW_RGBX):
        pixels = source_pixels(w, h, fmt, 9)
        fb = tmp / f"correct{fmt}.raw"
        fb.write_bytes(bytes([SENTINEL]) * (stride * h))
        p = run(BIN, fb, raw_frame(w, h, fmt, pixels), args(w, h, stride, "correct"))
        assert p.returncode == 0, p.stderr
        assert fb.read_bytes() == expected_fb(w, h, fmt, pixels, stride)
        assert b"order=RGBA-in/BGRX-out" in p.stderr
    pixels = source_pixels(w, h, RAW_BGRA, 10)
    fb = tmp / "correct5.raw"
    before = bytes([SENTINEL]) * (stride * h)
    fb.write_bytes(before)
    p = run(BIN, fb, raw_frame(w, h, RAW_BGRA, pixels), args(w, h, stride, "correct"))
    assert p.returncode != 0 and b"header says BGRA_8888" in p.stderr and fb.read_bytes() == before
    return "auto: RGBA/RGBX swap R/B, BGRA direct; correct: forced swap for RGBA/RGBX, rejects BGRA; all alpha/X cleared"


def test_dataspaces_and_rejections(tmp):
    w, h, stride = 5, 3, 24
    pixels = source_pixels(w, h, RAW_RGBA, 4)
    for ds, label in ((0, b"other/unknown"), (1, b"sRGB"), (2, b"DISPLAY_P3")):
        fb = tmp / f"ds{ds}.raw"
        fb.write_bytes(bytes([SENTINEL]) * (stride * h))
        p = run(BIN, fb, raw_frame(w, h, RAW_RGBA, pixels, ds), args(w, h, stride))
        assert p.returncode == 0 and label in p.stderr, p.stderr
        assert fb.read_bytes() == expected_fb(w, h, RAW_RGBA, pixels, stride)
    bad_payloads = [
        (raw_frame(w + 1, h, RAW_RGBA, source_pixels(w + 1, h, RAW_RGBA)), b"raw geometry 6x3 does not match target 5x3"),
        (raw_frame(w, h + 1, RAW_RGBA, source_pixels(w, h + 1, RAW_RGBA)), b"raw geometry 5x4 does not match target 5x3"),
        (raw_frame(w, h, 0, pixels), b"unsupported raw format=0"),
        (raw_frame(w, h, 3, pixels), b"unsupported raw format=3"),
        (raw_frame(w, h, 4, pixels), b"unsupported raw format=4"),
        (raw_frame(w, h, RAW_RGBA, pixels, 3), b"invalid normalized dataspace code=3"),
        (b"", b"incomplete/empty raw header: got=0 expected=16"),
        (b"\x05\x00\x00\x00" * 3 + b"\x01\x00", b"incomplete/empty raw header: got=14 expected=16"),
        (b"\x89PNG\r\n\x1a\n" + b"\x00" * 8, b"does not match target"),
    ]
    for i, (data, token) in enumerate(bad_payloads):
        fb = tmp / f"bad{i}.raw"
        before = bytes([SENTINEL]) * (stride * h)
        fb.write_bytes(before)
        p = run(BIN, fb, data, args(w, h, stride))
        assert p.returncode == 1 and token in p.stderr, (i, p.stderr)
        assert fb.read_bytes() == before and b"frame complete" not in p.stderr, i
    return "dataspace codes 0/1/2 accepted; wrong W/H, formats 0/3/4, ds=3, empty/partial headers and PNG magic rejected untouched"


def test_truncated_pixel_rows(tmp):
    w, h, stride = 8, 4, 40
    pixels = source_pixels(w, h, RAW_RGBA, 13)
    fb = tmp / "short.raw"
    fb.write_bytes(bytes([SENTINEL]) * (stride * h))
    # Header + two complete rows + first 17 bytes of row 2 (row is 32 bytes).
    data = struct.pack("<IIII", w, h, RAW_RGBA, 1) + pixels[:2 * w * 4 + 17]
    p = run(BIN, fb, data, args(w, h, stride))
    assert p.returncode == 1, p.stderr
    assert b"truncated raw frame at row=2 got=17 expected_row_bytes=32; prior rows already presented" in p.stderr, p.stderr
    actual = fb.read_bytes()
    full_expected = expected_fb(w, h, RAW_RGBA, pixels, stride)
    assert actual[:2 * stride] == full_expected[:2 * stride]
    assert actual[2 * stride:] == bytes([SENTINEL]) * (2 * stride)
    return "EOF mid-row2: rows 0-1 remain present, unfinished row2 and later untouched; clear partial-frame diagnostic"


def test_streaming_first_rows_before_eof(tmp):
    w, h, stride = 6, 4, 28
    pixels = source_pixels(w, h, RAW_RGBA, 17)
    header = struct.pack("<IIII", w, h, RAW_RGBA, 1)
    fb = tmp / "stream.raw"
    fb.write_bytes(bytes([SENTINEL]) * (stride * h))
    expected = expected_fb(w, h, RAW_RGBA, pixels, stride)
    proc = subprocess.Popen([str(BIN), "--fb", str(fb), *args(w, h, stride)], stdin=subprocess.PIPE,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert proc.stdin is not None
    proc.stdin.write(header + pixels[:2 * w * 4])
    proc.stdin.flush()
    deadline = time.monotonic() + 3.0
    seen_live = False
    while time.monotonic() < deadline:
        if fb.read_bytes()[:2 * stride] == expected[:2 * stride]:
            seen_live = True
            break
        if proc.poll() is not None:
            break
        time.sleep(0.005)
    assert seen_live, f"first rows not presented while stdin still open; rc={proc.poll()}"
    mid = fb.read_bytes()
    assert mid[:2 * stride] == expected[:2 * stride] and mid[2 * stride:] == bytes([SENTINEL]) * (2 * stride)
    proc.stdin.write(pixels[2 * w * 4:])
    proc.stdin.close()
    proc.wait(timeout=5)
    out = proc.stdout.read()
    err = proc.stderr.read()
    assert proc.returncode == 0 and out == b"", err
    assert b"frame written nominally: rows=4" in err
    assert fb.read_bytes() == expected
    return "first 2 rows visible before remaining stdin/EOF; no whole-frame buffering stall"


def test_cli_and_fb_guards(tmp):
    fb = tmp / "guard.raw"
    fb.write_bytes(b"\xa5" * 120)
    p = subprocess.run([str(BIN), "--help"], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert p.returncode == 0 and b"--input-order auto|correct" in p.stdout and p.stderr == b""
    p = run(BIN, fb, b"", ["--nominal-fb", "--width", "7", "--stride", "20", "--height", "3"])
    assert p.returncode == 2 and b"invalid geometry" in p.stderr and fb.read_bytes() == b"\xa5" * 120
    p = run(BIN, fb, b"", ["--nominal-fb", "--input-order", "bogus"])
    assert p.returncode == 2 and b"invalid value for --input-order" in p.stderr
    p = run(BIN, fb, b"", ["--nominal-fb", "--width", "4", "--height", "3", "--stride", "20", "--no-such-flag"])
    assert p.returncode == 2 and b"unknown option" in p.stderr
    # Without --nominal-fb a regular file must fail FBIOGET before consuming stdin or writing.
    p = run(BIN, fb, b"", ["--width", "4", "--height", "3", "--stride", "20"])
    assert p.returncode == 3 and b"FBIOGET_VSCREENINFO failed errno=" in p.stderr and fb.read_bytes() == b"\xa5" * 120
    p = run(BIN, tmp / "does-not-exist.raw", b"", ["--nominal-fb"])
    assert p.returncode == 3 and b"open " in p.stderr and b"failed errno=2" in p.stderr
    return "help 0; bad geometry/order/option 2; regular-file strict FBIOGET failure and missing fb open failure 3; untouched"


TESTS = [
    ("Default 720x1600 RGBA_8888 auto output", test_default_720_rgba_auto),
    ("Auto RGBA/RGBX/BGRA and correct override", test_auto_formats_and_correct),
    ("Dataspace codes and malformed header rejection", test_dataspaces_and_rejections),
    ("Truncated Raw pixel rows / clean partial EOF", test_truncated_pixel_rows),
    ("Streaming first rows before EOF", test_streaming_first_rows_before_eof),
    ("CLI and fbdev guard paths", test_cli_and_fb_guards),
]


def main():
    if not BIN.is_file():
        print(f"missing host binary: {BIN}", file=sys.stderr)
        return 2
    print(f"cap2fb host test binary: {BIN}")
    passed = 0
    for i, (name, fn) in enumerate(TESTS, 1):
        t0 = time.monotonic()
        try:
            with tempfile.TemporaryDirectory(prefix="cap2fb-test-") as d:
                detail = fn(Path(d))
        except BaseException as e:
            import traceback
            print(f"[FAIL {i:02d}/{len(TESTS):02d}] {name}")
            traceback.print_exc()
            return 1
        print(f"[PASS {i:02d}/{len(TESTS):02d}] {name} ({time.monotonic()-t0:.2f}s): {detail}", flush=True)
        passed += 1
    print(f"ALL {passed}/{len(TESTS)} TESTS PASSED")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
