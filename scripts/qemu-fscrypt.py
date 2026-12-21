#!/usr/bin/env python3
"""Exercise F2FS fscrypt v1/v2 using only ephemeral keys and temporary virtio disks."""
import argparse
import gzip
from hashlib import sha256
from pathlib import Path
import runpy
import secrets
import subprocess as sp
import tempfile

HERE = Path(__file__).resolve().parent
QUOTA = runpy.run_path(str(HERE / 'qemu-f2fs-quota.py'))
T57 = QUOTA['T57']


def run(tmp, cmd, disk, mode, implementation, guard=False):
    _, flags = QUOTA['checkpoint'](disk)
    if flags & 0x800:
        raise ValueError('unexpected quota flag on fixture')
    serial = tmp / 'serial.log'
    serial.write_bytes(b'')
    if guard:
        before = sha256(disk.read_bytes()).digest()
    tag = 'wrong' if guard else 't74-fbe-fixture'
    args = ['-drive', f'file={disk.name},format=raw,if=none,id=fbe',
            '-device', f'virtio-blk-device,drive=fbe,serial={tag}']
    sp.run(cmd + args, cwd=tmp, stdin=sp.DEVNULL, check=True, timeout=35)
    log = serial.read_text(errors='replace')
    records = [s.split('T74: ', 1)[1] for s in log.splitlines() if 'T74: ' in s]
    expected = ['v1 policy and data verified', 'v2 policy and data verified',
                'created and unmounted' if mode[0] == 'W' else 'absent then reinstalled and unmounted']
    if guard:
        expected = ['fixture rejected']
        if sha256(disk.read_bytes()).digest() != before or 'F2FS-fs (vda)' in log:
            raise ValueError('rejected virtual disk touched')
    if T57['FALLBACK'] not in log or any(x in log for x in T57['FATAL']) or records != expected:
        missing = 'Missing crypto API support' in log
        raise ValueError(f'{mode}: {records!r}, missing implementation={missing}')
    if guard:
        print('PASS rejected wrong fixture tag, unchanged disk', flush=True)
        return
    _, flags = QUOTA['checkpoint'](disk)
    if flags & 0x800 or not flags & 1:
        raise ValueError('unclean checkpoint')
    api = 'fscrypt: AES-256-XTS using implementation ' in log
    fallback = 'fscrypt: AES-256-XTS using blk-crypto-fallback' in log
    names = 'fscrypt: AES-256-CBC-CTS using implementation ' in log
    if not names or api == fallback or fallback != (implementation == 'fallback'):
        raise ValueError(f'{mode}: crypto path api={api}, fallback={fallback}, filenames={names}')
    print('PASS', mode, implementation, 'AES-XTS/CTS v1+v2', records[-1], flush=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--headers', required=True, type=Path)
    ap.add_argument('--embedded-dtb', required=True, type=Path)
    ap.add_argument('image', type=Path, help='trusted ACK Image.gz without inline fallback')
    ap.add_argument('--inline', type=Path, help='trusted ACK Image.gz with inline fallback')
    args = ap.parse_args()
    kernels = [args.image, args.inline or args.image]
    with tempfile.TemporaryDirectory(prefix='fscrypt-virt-') as directory:
        tmp = Path(directory)
        for i in range(2):
            disk = tmp / f'fixture{i}.raw'
            with disk.open('xb') as f:
                f.truncate(128 * 1024 * 1024)
            sp.run(['mkfs.f2fs', '-O', 'encrypt,verity,quota', disk.name], cwd=tmp,
                   stdout=sp.DEVNULL, check=True, timeout=25)
            keys = (('first', secrets.token_bytes(64)), ('second', secrets.token_bytes(64)))
            for j, op in enumerate(('W', 'R')):
                index = (i + j) % 2
                mode = op + ('I' if index else 'F')
                blob = kernels[index].read_bytes()
                print('Image.gz', sha256(blob).hexdigest(), flush=True)
                rd = T57['build_probe'](tmp, args.headers.resolve(), HERE / 'qemu-fscrypt-init.c',
                                        ('dev', 'sys', 'mnt'), (*keys, ('mode', mode.encode())))
                cmd = T57['prepare_image'](tmp, QUOTA['VIRT'], gzip.decompress(blob), rd, 0x51b00000,
                                           T57['T39']['LK'], args.embedded_dtb)
                impl = 'fallback' if index and args.inline else 'crypto-api'
                if not i and not j:
                    run(tmp, cmd, disk, mode, impl, guard=True)
                run(tmp, cmd, disk, mode, impl)


if __name__ == '__main__':
    main()
