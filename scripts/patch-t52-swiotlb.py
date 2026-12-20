#!/usr/bin/env python3
"""Switch the built-in boot FDT's swiotlb=noforce token to swiotlb=force in place."""
import argparse
import hashlib
from pathlib import Path

OLD = b'swiotlb=noforce'
NEW = b'swiotlb=force  '


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('input', type=Path)
    ap.add_argument('output', type=Path)
    args = ap.parse_args()
    data = args.input.read_bytes()
    if len(OLD) != len(NEW):
        raise SystemExit('replacement must preserve length')
    if data.count(OLD) != 1:
        raise SystemExit(f'expected exactly one {OLD!r}, found {data.count(OLD)}')
    off = data.index(OLD)
    fdt_magic = b'\xd0\x0d\xfe\xed'
    fdt_off = data.rfind(fdt_magic, 0, off)
    if fdt_off < 0 or off - fdt_off < 40:
        raise SystemExit('swiotlb token is not inside an FDT')
    total = int.from_bytes(data[fdt_off + 4:fdt_off + 8], 'big')
    if not fdt_off < off < fdt_off + total:
        raise SystemExit('token lies outside FDT totalsize')
    if data.count(NEW) != 0:
        raise SystemExit('output token already present')
    patched = data[:off] + NEW + data[off + len(OLD):]
    args.output.write_bytes(patched)
    print(f'fdt_offset={fdt_off} fdt_totalsize={total} token_offset={off}')
    print(f'{OLD.decode()!r} -> {NEW.decode()!r} ({len(OLD)} bytes preserved)')
    print(f'input  {args.input} {len(data)} B sha256 {hashlib.sha256(data).hexdigest()}')
    print(f'output {args.output} {len(patched)} B sha256 {hashlib.sha256(patched).hexdigest()}')


if __name__ == '__main__':
    main()
