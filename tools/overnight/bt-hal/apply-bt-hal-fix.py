#!/usr/bin/env python3
"""Apply the experimental RootCanal Rust-deleter CFI workaround to an ext4 rootfs.

Usage (inside WSL):
  python3 apply-bt-hal-fix.py --in-place /mnt/f/9a/work/t172-bt-hal/rootfs/t172-bt-hal-root.img
  python3 apply-bt-hal-fix.py SOURCE_ROOTFS NEW_OUTPUT_ROOTFS

The source baseline images are refused. The patch edits only four bytes in the
HAL inode's existing data block, leaving ext4 metadata and inode xattrs intact.
"""
from __future__ import annotations
import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

VENDOR_PATH = "/vendor/bin/hw/android.hardware.bluetooth@1.1-service.sim"
ORIGINAL_HAL_SHA256 = "961214bcb4abed4e0617d86cc3008310110adf2a8fdb33999c56745d7413e283"
PATCHED_HAL_SHA256 = "3222f9e23e89d90f79bbc6d8d522b7257bf456515253ccdd904ad03f6fe950d0"
ORIGINAL_IMAGE_SHA256 = "de8232d8df16d0b13ea3ab1860a6100b1c82ad5da7c97c6a0825ee225c4f6ab6"
OTHER_BASELINE_SHA256 = {
    "9a214904907a6c6df626330d38630cf2d494bce1cf4bcaf84166578133003752",
    "7c10d00eeacf29f46adffd44f098f22215c8ba2c1e64451278f5bab2948c5ab1",
}
PATCH_OFFSET = 0x2E69A4                         # file offset == ELF vaddr in RX LOAD
ORIGINAL_WORD = bytes.fromhex("1fa40094")       # bl  __cfi_slowpath@plt
PATCHED_WORD = bytes.fromhex("1f2003d5")        # AArch64 nop


def sha256(path: str | os.PathLike[str]) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(16 * 1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def debugfs(image: Path, command: str, *, text: bool = True):
    proc = subprocess.run(
        ["debugfs", "-R", command, str(image)],
        stdout=subprocess.PIPE if text else subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        text=text,
        check=False,
    )
    if proc.returncode != 0:
        raise RuntimeError(f"debugfs failed ({proc.returncode}): {proc.stderr}")
    return proc.stdout, proc.stderr


def get_block(image: Path, logical_block: int) -> tuple[int, int]:
    out, err = debugfs(image, "stats")
    m = re.search(r"^Block size:\s+(\d+)", out, re.MULTILINE)
    if not m:
        raise RuntimeError("could not read ext4 block size")
    block_size = int(m.group(1))
    out, err = debugfs(image, f"bmap {VENDOR_PATH} {logical_block}")
    values = re.findall(r"\d+", out)
    if len(values) != 1:
        raise RuntimeError(f"debugfs bmap returned an unexpected result: {out!r} {err!r}")
    return block_size, int(values[0])


def dump_hal(image: Path, destination: Path):
    debugfs(image, f"dump {VENDOR_PATH} {destination}")
    if not destination.exists():
        raise RuntimeError("debugfs did not dump the vendor HAL")


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("image", help="an already-made private copy, or the source if 'output' is supplied")
    p.add_argument("output", nargs="?", help="new output copy; SOURCE is never modified when this is supplied")
    p.add_argument("--in-place", action="store_true", help="patch the private copy given as image")
    args = p.parse_args()
    source = Path(args.image).resolve()
    if args.output:
        if args.in_place:
            p.error("use either an output path or --in-place, not both")
        target = Path(args.output).resolve()
        if target == source:
            p.error("output must differ from source")
        if target.exists():
            p.error(f"refusing to overwrite existing output: {target}")
        src_hash = sha256(source)
        if src_hash not in {ORIGINAL_IMAGE_SHA256} | OTHER_BASELINE_SHA256:
            print(f"WARNING: source rootfs is not one of the recorded baselines: {src_hash}", file=sys.stderr)
        print(f"copying {source} -> {target}")
        target.parent.mkdir(parents=True, exist_ok=True)
        with open(source, "rb") as fin, open(target, "xb") as fout:
            shutil.copyfileobj(fin, fout, length=16 * 1024 * 1024)
        shutil.copystat(source, target)
    else:
        if not args.in_place:
            p.error("provide NEW_OUTPUT_ROOTFS to make a copy, or explicitly pass --in-place for a private copy")
        target = source

    if not target.is_file():
        raise SystemExit(f"not a regular file: {target}")
    if shutil.which("debugfs") is None:
        raise SystemExit("debugfs is required (e2fsprogs)")
    protected = {
        Path("/mnt/f/9a/work/t172-display-runtime/final/rootfs/t172-vnc-fix-root.img"),
        Path("/var/tmp/t167-delivery-root.img"),
        Path("/var/tmp/t171-bt-cap-work.img"),
    }
    if target in protected:
        raise SystemExit(f"REFUSING to modify a protected baseline rootfs: {target}")
    image_hash = sha256(target)
    if image_hash == ORIGINAL_IMAGE_SHA256 or image_hash in OTHER_BASELINE_SHA256:
        print("private-copy baseline hash confirmed; target path is not a protected original")

    with tempfile.TemporaryDirectory(prefix="bt-hal-verify-", dir=str(target.parent)) as td:
        before = Path(td) / "hal.before"
        dump_hal(target, before)
        before_hash = sha256(before)
        if before_hash == PATCHED_HAL_SHA256:
            print(f"already patched: {target}")
            print(f"rootfs sha256: {image_hash}")
            print(f"HAL sha256: {PATCHED_HAL_SHA256}")
            return 0
        if before_hash != ORIGINAL_HAL_SHA256:
            raise SystemExit(f"unexpected vendor HAL sha256 {before_hash}; refusing to patch")
        logical = PATCH_OFFSET // 4096
        in_block = PATCH_OFFSET % 4096
        block_size, physical_block = get_block(target, logical)
        if block_size != 4096:
            raise SystemExit(f"unexpected ext4 block size {block_size}")
        physical_offset = physical_block * block_size + in_block
        with open(target, "r+b", buffering=0) as f:
            f.seek(physical_offset)
            found = f.read(4)
            if found != ORIGINAL_WORD:
                raise SystemExit(f"unexpected bytes {found.hex()} at raw offset {physical_offset:#x}")
            f.seek(physical_offset)
            f.write(PATCHED_WORD)
            os.fsync(f.fileno())
        after = Path(td) / "hal.after"
        dump_hal(target, after)
        after_hash = sha256(after)
        if after_hash != PATCHED_HAL_SHA256:
            raise SystemExit(f"verification failed: extracted HAL hash is {after_hash}")
        original_bytes = before.read_bytes()
        patched_bytes = after.read_bytes()
        diffs = [(i, original_bytes[i], patched_bytes[i]) for i in range(len(original_bytes)) if original_bytes[i] != patched_bytes[i]]
        if len(diffs) != 3 or any(i < PATCH_OFFSET or i >= PATCH_OFFSET + 4 for i, _, _ in diffs):
            raise SystemExit(f"unexpected binary diff: {diffs}")
        print(f"patched {target}")
        print(f"ext4 block size={block_size}, logical block={logical}, physical block={physical_block}, raw offset={physical_offset:#x}")
        print("file byte differences (offset, original, patched):", " ".join(f"({i:#x},{a:02x},{b:02x})" for i, a, b in diffs))
        print(f"source HAL sha256: {ORIGINAL_HAL_SHA256}")
        print(f"patched HAL sha256: {after_hash}")
        print(f"rootfs sha256 before: {image_hash}")
        print(f"rootfs sha256 after:  {sha256(target)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
