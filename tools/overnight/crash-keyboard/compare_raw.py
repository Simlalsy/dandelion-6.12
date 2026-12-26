#!/usr/bin/env python3
"""Compare two raw images and require exactly the original-to-patched byte changes."""
from pathlib import Path
import sys

old_path, new_path, orig_path, patched_path, report_path = map(Path, sys.argv[1:6])
OFFSET = 357841 * 4096
EXPECTED_LENGTH = 15400
EXPECTED_RAW_LENGTH = 3444244480
orig = orig_path.read_bytes()
patched = patched_path.read_bytes()
assert len(orig) == len(patched) == EXPECTED_LENGTH
binary_diffs = [(i, a, b) for i, (a, b) in enumerate(zip(orig, patched)) if a != b]
assert len(binary_diffs) == 68, f"binary diff count: {len(binary_diffs)}"
expected = [(OFFSET + i, a, b) for i, a, b in binary_diffs]
old_size = old_path.stat().st_size
new_size = new_path.stat().st_size
assert old_size == new_size == EXPECTED_RAW_LENGTH, (old_size, new_size)
actual = []
chunk_size = 8 << 20
with old_path.open("rb") as old, new_path.open("rb") as new:
    for base in range(0, old_size, chunk_size):
        a = old.read(chunk_size)
        b = new.read(chunk_size)
        assert len(a) == len(b), f"short read at {base}"
        if a == b:
            continue
        for j, (x, y) in enumerate(zip(a, b)):
            if x != y:
                if len(actual) >= len(expected):
                    raise SystemExit(f"Too many differing bytes; first extra at {base+j:#x} ({x:#04x}->{y:#04x})")
                actual.append((base + j, x, y))
    assert old.read(1) == b"" and new.read(1) == b""
if actual != expected:
    for i, (got, want) in enumerate(zip(actual, expected)):
        if got != want:
            raise SystemExit(f"Mismatch at differing-byte index {i}: raw {got}, expected {want}")
    raise SystemExit(f"Differing-position mismatch: actual={len(actual)}, expected={len(expected)}")
lines = [
    "RAW BYTE COMPARISON: source t185 versus new t192",
    f"source_size {old_size} new_size {new_size}",
    f"embedded_original_size {len(orig)} embedded_patched_size {len(patched)}",
    f"embedded_original_to_patched_differing_positions {len(binary_diffs)}",
    "embedded_extracted_from debugfs_dump: t185 original bytes and t184 patched bytes",
    f"raw_data_offset {OFFSET} {OFFSET:#x}",
    f"raw_differing_positions {len(actual)}",
    f"raw_differing_range {actual[0][0]:#x}..{actual[-1][0]:#x}",
    "Each raw change exactly equals original->patched at the matching embedded byte index; no other raw bytes differ.",
    "index relative_offset absolute_offset original patched",
]
for i, (pos, a, b) in enumerate(actual):
    rel = pos - OFFSET
    assert (rel, a, b) == binary_diffs[i]
    lines.append(f"{i + 1} {rel} {pos:#x} {a:#04x} {b:#04x}")
report_path.write_text("\n".join(lines) + "\n", encoding="ascii")
print("\n".join(lines[:10]))
