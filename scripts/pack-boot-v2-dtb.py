#!/usr/bin/env python3
"""Replace only the DTB payload of an Android boot v2 image."""
import argparse
import hashlib
import struct
from pathlib import Path

FDT_MAGIC = b'\xd0\x0d\xfe\xed'


def page_align(n, page):
    return (n + page - 1) // page * page


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('template', type=Path)
    ap.add_argument('dtb', type=Path)
    ap.add_argument('output', type=Path)
    args = ap.parse_args()
    blob = args.template.read_bytes()
    dtb = args.dtb.read_bytes()
    if blob[:8] != b'ANDROID!':
        raise SystemExit('template is not an Android boot image')
    page, version = struct.unpack_from('<II', blob, 36)
    if version != 2:
        raise SystemExit(f'unexpected boot header version {version}')
    if dtb[:4] != FDT_MAGIC or struct.unpack_from('>I', dtb, 4)[0] != len(dtb):
        raise SystemExit('new payload is not a complete flattened device tree')
    kernel_size, _, ramdisk_size, _, second_size, _ = struct.unpack_from('<6I', blob, 8)
    pos = page
    kernel = blob[pos:pos + kernel_size]
    pos += page_align(kernel_size, page)
    ramdisk = blob[pos:pos + ramdisk_size]
    pos += page_align(ramdisk_size, page)
    second = blob[pos:pos + second_size]
    pos += page_align(second_size, page)
    rec_size = struct.unpack_from('<I', blob, 1632)[0]
    rec_offset = struct.unpack_from('<Q', blob, 1636)[0]
    rec = b''
    if rec_size:
        if rec_offset != pos:
            raise SystemExit('unexpected recovery_dtbo offset')
        rec = blob[pos:pos + rec_size]
        pos += page_align(rec_size, page)
    off = pos
    old_size = struct.unpack_from('<I', blob, 1648)[0]
    old_dtb = blob[off:off + old_size]
    if old_dtb[:4] != FDT_MAGIC:
        raise SystemExit('template DTB missing at computed offset')
    if blob[off + old_size:] != b'\x00' * (len(blob) - off - old_size):
        raise SystemExit('unexpected data after template DTB')
    # v2 id covers kernel, ramdisk, second and recovery_dtbo; the DTB is outside it.
    id_digest = hashlib.sha1(kernel + ramdisk + second + rec).digest()
    if blob[576:596] != id_digest:
        raise SystemExit('template boot id does not match kernel+ramdisk+second+recovery_dtbo')
    if not blob[596:608] == b'\x00' * 12:
        raise SystemExit('unexpected bytes after template SHA-1 id')
    header = bytearray(blob[:page])
    struct.pack_into('<I', header, 1648, len(dtb))
    out = bytes(header) + blob[page:off] + dtb + b'\x00' * (-len(dtb) % page)
    args.output.write_bytes(out)
    print(f'kernel {kernel_size} B sha256 {hashlib.sha256(kernel).hexdigest()}')
    print(f'ramdisk {ramdisk_size} B sha256 {hashlib.sha256(ramdisk).hexdigest()}')
    print(f'DTB {old_size} B sha256 {hashlib.sha256(old_dtb).hexdigest()} -> {len(dtb)} B sha256 {hashlib.sha256(dtb).hexdigest()}')
    print(f'DTB addr unchanged: {struct.unpack_from("<Q", out, 1652)[0]:#x}; payload offset {off:#x}')
    print(f'boot {len(out)} B sha256 {hashlib.sha256(out).hexdigest()}')
    header_diff = [i for i in range(page) if header[i] != blob[i]]
    if not header_diff or any(not 1648 <= i <= 1651 for i in header_diff):
        raise SystemExit(f'unexpected header changes at {header_diff}')
    if out[page:off] != blob[page:off] or out[off + len(dtb):].strip(b'\x00'):
        raise SystemExit('internal layout check failed')


if __name__ == '__main__':
    main()
