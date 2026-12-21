#!/usr/bin/env python3
"""Check fs-verity builtin signatures on fresh virtio filesystems, using an ephemeral test CA."""
import argparse
import gzip
from hashlib import sha256
from pathlib import Path
import runpy
import struct
import subprocess as sp
import tempfile

HERE = Path(__file__).resolve().parent
T57 = runpy.run_path(str(HERE / 'qemu-t57.py'))
VIRT = ['qemu-system-aarch64', '-accel', 'tcg', '-cpu', 'cortex-a53', '-smp', '1',
        '-m', '512M', '-display', 'none', '-nic', 'none', '-no-reboot']


def signed_fixture(tmp):
    content = b'T71 fs-verity fixture\n'
    # A single block is its own Merkle root input. The digest covers the 256-byte descriptor.
    root = sha256(content.ljust(4096, b'\0')).digest()
    desc = struct.pack('<BBBBIQ64s32s144s', 1, 1, 12, 0, 0, len(content), root, b'', b'')
    digest = sha256(desc).digest()
    formatted = struct.pack('<8sHH32s', b'FSVerity', 1, len(digest), digest)
    sp.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-sha256', '-noenc', '-days', '1',
            '-subj', '/CN=QEMU-only fs-verity test/', '-keyout', 'private.pem', '-out', 'public.pem'],
           cwd=tmp, check=True, stderr=sp.PIPE, timeout=30)
    cert = sp.check_output(['openssl', 'x509', '-in', 'public.pem', '-outform', 'DER'], cwd=tmp, timeout=10)
    sig = sp.check_output(['openssl', 'cms', '-sign', '-binary', '-noattr', '-nocerts', '-md', 'sha256',
                           '-signer', 'public.pem', '-inkey', 'private.pem', '-outform', 'DER'],
                          input=formatted, cwd=tmp, timeout=10)
    return (('payload', content), ('expected', digest), ('cert.der', cert), ('sig.der', sig))


def run(tmp, cmd, fs, case):
    disk = tmp / f'{fs}-{case}.raw'
    with disk.open('xb') as f:
        f.truncate(128 * 1024 * 1024)
    mkfs = ['mkfs.ext4', '-q', '-b', '4096'] if fs == 'ext4' else ['mkfs.f2fs']
    sp.run(mkfs + ['-O', 'verity', disk.name], cwd=tmp, stdout=sp.DEVNULL, check=True, timeout=25)
    serial = tmp / 'serial.log'
    serial.write_bytes(b'')
    tag = 'wrong' if case == 'guard' else 't71-verity-fixture'
    if case == 'guard':
        before = sha256(disk.read_bytes()).digest()
    args = ['-drive', f'file={disk.name},format=raw,if=none,id=sample',
            '-device', f'virtio-blk-device,drive=sample,serial={tag}']
    sp.run(cmd + args, cwd=tmp, stdin=sp.DEVNULL, check=True, timeout=25)
    log = serial.read_text(errors='replace')
    markers = [line.split('T71: ', 1)[1] for line in log.splitlines() if 'T71: ' in line]
    if case == 'guard':
        if before != sha256(disk.read_bytes()).digest():
            raise ValueError('unexpected change to rejected virtual disk')
        expected = ['fixture rejected']
    elif case == 'baseline':
        expected = ['keyring and policy unavailable']
    else:
        expected = [fs, 'empty ring=ENOKEY', 'unsigned=EPERM', 'verified and measured',
                    'remount verified', 'done']
    if T57['FALLBACK'] not in log or any(fault in log for fault in T57['FATAL']) or markers != expected:
        raise ValueError(f'{case} {fs}: saw {markers!r}, expected {expected!r}')
    print('PASS', case, fs, ', '.join(markers), flush=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--headers', required=True, type=Path)
    ap.add_argument('--embedded-dtb', required=True, type=Path)
    ap.add_argument('baseline', type=Path, help='trusted Image.gz without built-in fs-verity signatures')
    ap.add_argument('fixed', type=Path, help='trusted Image.gz with built-in fs-verity signatures')
    args = ap.parse_args()
    with tempfile.TemporaryDirectory(prefix='verity-virt-') as directory:
        tmp = Path(directory)
        rd = T57['build_probe'](tmp, args.headers.resolve(), HERE / 'qemu-fsverity-init.c',
                                ('dev', 'proc', 'sys', 'mnt'), signed_fixture(tmp))
        for image, tests in [(args.baseline, [('ext4', 'baseline')]),
                             (args.fixed, [('ext4', 'guard'), ('ext4', 'signed'), ('f2fs', 'signed')])]:
            blob = image.read_bytes()
            print(image.name, sha256(blob).hexdigest(), flush=True)
            cmd = T57['prepare_image'](tmp, VIRT, gzip.decompress(blob), rd, 0x51b00000,
                                       T57['T39']['LK'], args.embedded_dtb)
            for fs, case in tests:
                run(tmp, cmd, fs, case)


if __name__ == '__main__':
    main()
