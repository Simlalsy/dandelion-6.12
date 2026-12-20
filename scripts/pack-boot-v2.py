#!/usr/bin/env python3
"""Replace only the kernel in an Android boot v2 image, keeping ramdisk/cmdline/dtb intact."""
import argparse
import hashlib
import struct
from pathlib import Path


def page_align(n, page):
    return (n + page - 1) // page * page


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('template', type=Path, help='known-good Android boot v2 image (e.g. T39)')
    ap.add_argument('image_gz', type=Path, help='newly built arch/arm64/boot/Image.gz')
    ap.add_argument('output', type=Path)
    args = ap.parse_args()
    tpl = args.template.read_bytes()
    kernel = args.image_gz.read_bytes()
    if tpl[:8] != b'ANDROID!':
        raise SystemExit('template is not an Android boot image')
    if kernel[:2] != b'\x1f\x8b':
        raise SystemExit('new kernel is not gzip')
    old_kernel, old_addr, ramdisk, ramdisk_addr, second, second_addr = struct.unpack_from('<6I', tpl, 8)
    page, version = struct.unpack_from('<II', tpl, 36)
    if version != 2 or page != 2048:
        raise SystemExit(f'unexpected boot header version={version} page={page}')
    old_ramdisk_off = page + page_align(old_kernel, page)
    if tpl[page:page + 2] != b'\x1f\x8b':
        raise SystemExit('template kernel payload is not gzip')
    if tpl[old_ramdisk_off:old_ramdisk_off + 2] != b'\x1f\x8b':
        raise SystemExit('template ramdisk payload is not gzip')
    if len(kernel) == old_kernel and tpl[page:page + len(kernel)] == kernel:
        raise SystemExit('new kernel identical to template')
    header = bytearray(tpl[:page])
    struct.pack_into('<I', header, 8, len(kernel))
    # Refresh the v2 id digest (SHA-1 of kernel, ramdisk, second, recovery_dtbo).
    ramdisk_payload = tpl[old_ramdisk_off:old_ramdisk_off + ramdisk]
    second_off = old_ramdisk_off + page_align(ramdisk, page)
    second_payload = tpl[second_off:second_off + second]
    rec_size = struct.unpack_from('<I', tpl, 1632)[0]
    rec_off = struct.unpack_from('<Q', tpl, 1636)[0]
    rec_payload = tpl[rec_off:rec_off + rec_size] if rec_size else b''
    digest = hashlib.sha1(kernel + ramdisk_payload + second_payload + rec_payload).digest()
    struct.pack_into('<32s', header, 576, digest + b'\x00' * (32 - len(digest)))
    out = (bytes(header) + kernel + b'\x00' * (page_align(len(kernel), page) - len(kernel))
           + tpl[old_ramdisk_off:])
    if out[page + page_align(len(kernel), page):][:2] != b'\x1f\x8b':
        raise SystemExit('internal layout error')
    args.output.write_bytes(out)
    print(f'template kernel {old_kernel} B @ {old_addr:#x}; new kernel {len(kernel)} B @ {old_addr:#x}')
    print(f'ramdisk {ramdisk} B @ {ramdisk_addr:#x} (payload offset moved {old_ramdisk_off} -> {page + page_align(len(kernel), page)})')
    print(f'output {args.output} {len(out)} B sha256 {hashlib.sha256(out).hexdigest()}')


if __name__ == '__main__':
    main()
