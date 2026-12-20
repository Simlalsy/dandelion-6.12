#!/usr/bin/env python3
"""Check a built kernel and its boot header bundle against the expected DTBs."""
import argparse
import gzip
import hashlib
import re
import sys
from pathlib import Path


def occurrences(haystack: bytes, needle: bytes) -> int:
    count = 0
    start = 0
    while (pos := haystack.find(needle, start)) >= 0:
        count += 1
        start = pos + 1
    return count


def parse_header_bundle(path: Path) -> bytes:
    text = path.read_text()
    marker = 'bringup_board_dtb[] = {'
    if marker not in text:
        raise ValueError(f'{path}: missing {marker}')
    array = text.split(marker, 1)[1].split('};', 1)[0]
    values = re.findall(r'0x([0-9a-fA-F]{2})', array)
    if not values:
        raise ValueError(f'{path}: no bytes in bringup_board_dtb')
    return bytes(int(value, 16) for value in values)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--vmlinux', type=Path, required=True)
    parser.add_argument('--image-gz', type=Path, required=True)
    parser.add_argument('--good-dtb', type=Path, required=True)
    parser.add_argument('--bad-dtb', type=Path)
    parser.add_argument('--header-bundle', type=Path)
    args = parser.parse_args()

    vmlinux = args.vmlinux.read_bytes()
    image_gz = args.image_gz.read_bytes()
    image = gzip.decompress(image_gz)
    good_dtb = args.good_dtb.read_bytes()
    bad_dtb = args.bad_dtb.read_bytes() if args.bad_dtb else None

    print(f'vmlinux {args.vmlinux.name} bytes {len(vmlinux)} sha256 {hashlib.sha256(vmlinux).hexdigest()}')
    print(f'image_gz {args.image_gz.name} bytes {len(image_gz)} sha256 {hashlib.sha256(image_gz).hexdigest()}')
    print(f'Image bytes {len(image)} sha256 {hashlib.sha256(image).hexdigest()}')
    banner = re.search(rb'Linux version 6\.12[^\x00\n]{0,220}', image)
    print(f'banner {banner.group(0).decode("ascii", "replace") if banner else None}')
    if not banner:
        print('FAIL: Linux 6.12 banner not found', file=sys.stderr)
        return 1

    failed = False
    for name, blob in [('vmlinux', vmlinux), ('Image', image)]:
        good_count = occurrences(blob, good_dtb)
        print(f'{name}: good_dtb_occurrences {good_count}')
        if good_count != 1:
            print(f'FAIL: expected exactly one {len(good_dtb)}-byte good DTB in {name}', file=sys.stderr)
            failed = True
        if bad_dtb is not None:
            bad_count = occurrences(blob, bad_dtb)
            print(f'{name}: bad_dtb_occurrences {bad_count}')
            if bad_count != 0:
                print(f'FAIL: found stale {len(bad_dtb)}-byte bad DTB in {name}', file=sys.stderr)
                failed = True

    if args.header_bundle:
        header_blob = parse_header_bundle(args.header_bundle)
        matches = header_blob == good_dtb
        print(f'header_blob_len {len(header_blob)} equals_good_dtb {matches}')
        if not matches:
            print('FAIL: generated header bundle does not equal good DTB', file=sys.stderr)
            failed = True
    return 1 if failed else 0


if __name__ == '__main__':
    raise SystemExit(main())
