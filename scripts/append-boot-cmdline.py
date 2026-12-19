#!/usr/bin/env python3
"""Append options to boot v2 extra_cmdline by editing only header bytes (historical T43 tool).

WARNING: dandelion's LK consumed only the 512-byte main cmdline and ignored these appended
options on hardware (T43 negative result).  For that LK use rewrite-boot-main-cmdline.py.
This script is retained to reproduce the T43 experiment; it is not the working dandelion path.
"""
import argparse
import hashlib
from pathlib import Path


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('template', type=Path)
    ap.add_argument('output', type=Path)
    ap.add_argument('options', nargs='+', help='options to append at the end of the existing command line')
    args = ap.parse_args()
    blob = args.template.read_bytes()
    if blob[:8] != b'ANDROID!' or len(blob) < 2048:
        raise SystemExit('not an Android boot image')
    main = blob[64:576].split(b'\0')[0]
    extra = blob[608:1632].split(b'\0')[0]
    old = main + extra
    addition = ' '.join(args.options).encode('ascii')
    if any(opt.encode('ascii') in old.split() for opt in args.options):
        raise SystemExit('one of the requested options is already present')
    new_extra = (extra + b' ' + addition) if extra else addition
    if len(new_extra) >= 1024:
        raise SystemExit(f'extra cmdline would be {len(new_extra)} bytes (max 1023)')
    header = bytearray(blob[:2048])
    header[608:1632] = b'\0' * 1024
    header[608:608 + len(new_extra)] = new_extra
    out = bytes(header) + blob[2048:]
    args.output.write_bytes(out)
    print('old cmdline tail:', old[-120:].decode('ascii', 'replace'))
    print('new cmdline tail:', (main + new_extra)[-200:].decode('ascii', 'replace'))
    print(f'extra_cmdline length {len(extra)} -> {len(new_extra)}')
    print(f'output {args.output} {len(out)} B sha256 {hashlib.sha256(out).hexdigest()}')


if __name__ == '__main__':
    main()
