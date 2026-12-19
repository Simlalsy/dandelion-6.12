#!/usr/bin/env python3
"""Rewrite the 512-byte Android boot v2 main cmdline (dandelion LK ignores extra_cmdline)."""
import argparse
import hashlib
from pathlib import Path


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('template', type=Path)
    ap.add_argument('output', type=Path)
    ap.add_argument('--remove', nargs='*', default=[], help='tokens to drop')
    ap.add_argument('--append', nargs='*', default=[], help='tokens to append')
    args = ap.parse_args()
    blob = args.template.read_bytes()
    if blob[:8] != b'ANDROID!' or len(blob) < 2048:
        raise SystemExit('not an Android boot image')
    main = blob[64:576].split(b'\0')[0].decode('ascii')
    extra = blob[608:1632].split(b'\0')[0].decode('ascii')
    # Boot v2 concatenates both fields in the spec, but this LK only consumes the main field.
    parts = (main + extra).split()
    for token in args.remove:
        if token not in parts:
            raise SystemExit(f'token to remove not found: {token}')
        parts.remove(token)
    parts += args.append
    rewritten = ' '.join(parts).encode('ascii')
    if len(rewritten) > 511:
        raise SystemExit(f'main cmdline is {len(rewritten)} bytes, exceeds 511')
    header = bytearray(blob[:2048])
    header[64:576] = b'\0' * 512
    header[64:64 + len(rewritten)] = rewritten
    header[608:1632] = b'\0' * 1024
    out = bytes(header) + blob[2048:]
    args.output.write_bytes(out)
    print(f'main cmdline length {len(main)} -> {len(rewritten)} bytes; extra cleared ({len(extra)} bytes was present)')
    print(rewritten.decode('ascii'))
    print(f'output {args.output} {len(out)} B sha256 {hashlib.sha256(out).hexdigest()}')


if __name__ == '__main__':
    main()
