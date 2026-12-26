#!/usr/bin/env python3
"""Create the one-instruction experimental RootCanal CFI workaround binary."""
from pathlib import Path
import hashlib, struct
root = Path(__file__).resolve().parent
src = root / "extracted/bin/android.hardware.bluetooth@1.1-service.sim"
out = root / "patched/bin/android.hardware.bluetooth@1.1-service.sim"
out.parent.mkdir(parents=True, exist_ok=True)
data = bytearray(src.read_bytes())
assert len(data) == 3455352
# ELF vaddr 0x2e69a4 lies in the file-offset==vaddr executable LOAD segment.
off = 0x2e69a4
assert data[off:off+4] == bytes.fromhex("1fa40094"), data[off:off+4].hex()
data[off:off+4] = bytes.fromhex("1f2003d5")  # AArch64 NOP
out.write_bytes(data)
print("original sha256", hashlib.sha256(src.read_bytes()).hexdigest())
print("patched  sha256", hashlib.sha256(data).hexdigest())
print("changed file offset", hex(off), "4 bytes: 1fa40094 -> 1f2003d5")
