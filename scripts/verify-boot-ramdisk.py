#!/usr/bin/env python3
"""Verify a refreshed boot v2 candidate against a same-kernel template and new gzip ramdisk."""
import argparse
import hashlib
import struct
from pathlib import Path


def fields(blob):
    kernel, kernel_addr, ramdisk, ramdisk_addr, second, second_addr = struct.unpack_from('<6I', blob, 8)
    page, version = struct.unpack_from('<II', blob, 36)
    rec_size = struct.unpack_from('<I', blob, 1632)[0]
    return kernel, kernel_addr, ramdisk, ramdisk_addr, second, second_addr, page, version, rec_size


def align(size, page):
    return (size + page - 1) // page * page


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('template', type=Path)
    parser.add_argument('candidate', type=Path)
    parser.add_argument('image_gz', type=Path)
    parser.add_argument('ramdisk_gz', type=Path)
    args = parser.parse_args()
    template, candidate = args.template.read_bytes(), args.candidate.read_bytes()
    image, ramdisk = args.image_gz.read_bytes(), args.ramdisk_gz.read_bytes()
    if any(len(b) < 2048 or b[:8] != b'ANDROID!' for b in (template, candidate)):
        parser.error('expected two Android boot images')
    t, c = fields(template), fields(candidate)
    if t[6] != 2048 or c[6] != 2048:
        parser.error('expected 2048-byte boot pages')
    tk, tka, tr, tra, ts, tsa, tp, tv, trec = t
    ck, cka, cr, cra, cs, csa, cp, cv, crec = c
    checks = {
        'Android boot v2 page 2048': tp == cp == 2048 and tv == cv == 2,
        'template and candidate kernel sizes equal Image.gz': tk == ck == len(image),
        'candidate kernel payload equals Image.gz': candidate[cp:cp + ck] == image,
        'template kernel payload identical': template[tp:tp + tk] == candidate[cp:cp + ck],
        'candidate ramdisk equals gzip archive': candidate[cp + align(ck, cp):cp + align(ck, cp) + cr] == ramdisk,
        'template ramdisk was replaced': template[tp + align(tk, tp):tp + align(tk, tp) + tr] != ramdisk,
        'header unchanged except ramdisk size and id': (template[:16] == candidate[:16] and
                                                        template[20:576] == candidate[20:576] and
                                                        template[608:2048] == candidate[608:2048]),
        'kernel and ramdisk load addresses unchanged': (tka, tra) == (cka, cra) == (0x40080000, 0x51b00000),
        'second and recovery_dtbo stages unused': ts == cs == tsa == csa == trec == crec == 0,
        'ramdisk length, gzip and zero padding': (cr == len(ramdisk) and ramdisk[:2] == b'\x1f\x8b' and
            not any(candidate[cp + align(ck, cp) + cr:cp + align(ck, cp) + align(cr, cp)])),
        'v2 id digest matches kernel, ramdisk and second': candidate[576:608] == hashlib.sha1(image + ramdisk).digest() + bytes(12),
        'trailing dtb and data unchanged': template[tp + align(tk, tp) + align(tr, tp):] == candidate[cp + align(ck, cp) + align(cr, cp):],
    }
    print(f'template {args.template.name} size {len(template)} sha256 {hashlib.sha256(template).hexdigest()}')
    print(f'candidate {args.candidate.name} size {len(candidate)} sha256 {hashlib.sha256(candidate).hexdigest()}')
    print(f'kernel {ck} bytes, ramdisk {cr} bytes, ramdisk offset {cp + align(ck, cp)}')
    for name, ok in checks.items():
        print(f'{"PASS" if ok else "FAIL"}: {name}')
    return 0 if all(checks.values()) else 1


if __name__ == '__main__':
    raise SystemExit(main())
