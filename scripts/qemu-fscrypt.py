#!/usr/bin/env python3
"""Exercise F2FS fscrypt v1/v2 using only ephemeral keys and temporary virtio disks."""
import argparse
import gzip
from hashlib import sha256
from pathlib import Path
import runpy
import secrets
import shutil
import struct
import subprocess as sp
import tempfile

HERE = Path(__file__).resolve().parent
QUOTA = runpy.run_path(str(HERE / 'qemu-f2fs-quota.py'))
T57 = QUOTA['T57']


VIRT419 = 'Linux version 4.19.325-cip135-st19-virt-f2fs-check '


def prepare_virt419(tmp, image, ramdisk):
    if (image[56:60] != b'ARM\x64' or len(image) >= 0x3f80000 or
            image.count(VIRT419.encode()) != 1 or T57['FALLBACK'].encode() in image):
        raise ValueError('expected a 4.19.325 virt-f2fs-check build without a board override')
    (tmp / 'virt419.img').write_bytes(image)
    (tmp / 'virt419.cpio.gz').write_bytes(ramdisk)
    return QUOTA['VIRT'] + ['-nodefaults', '-machine', 'virt,gic-version=3',
                            '-serial', 'file:serial.log', '-monitor', 'none', '-kernel', 'virt419.img',
                            '-initrd', 'virt419.cpio.gz', '-append', 'console=ttyAMA0 loglevel=8 panic=1']


def run(tmp, cmd, disk, mode, implementation, *, subblock, guard=False):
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
    policies = ['v2 512-byte'] if subblock else ['v1', 'v2']
    expected = ['plain marker exact after rename with xattr']
    for label in policies:
        expected.extend(['encrypted marker exact after rename with xattr', f'{label} policy and data verified'])
    expected.append('created and unmounted' if mode[0] == 'W' else 'absent then reinstalled and unmounted')
    if guard:
        expected = ['fixture rejected']
        if sha256(disk.read_bytes()).digest() != before or 'F2FS-fs (vda)' in log:
            raise ValueError('rejected virtual disk touched')
    old = implementation == 'virt419-api'
    if old:
        booted = log.count(VIRT419) == 1 and 'Power down' in log and T57['FALLBACK'] not in log
    else:
        booted = T57['FALLBACK'] in log
    if not booted or any(x in log for x in T57['FATAL']) or records != expected:
        missing = 'Missing crypto API support' in log
        raise ValueError(f'{mode}: {records!r}, booted={booted}, missing implementation={missing}')
    if guard:
        print('PASS rejected wrong fixture tag, unchanged disk', flush=True)
        return
    _, flags = QUOTA['checkpoint'](disk)
    if flags & 0x800 or not flags & 1:
        raise ValueError('unclean checkpoint')
    api = 'fscrypt: AES-256-XTS using implementation ' in log
    fallback = 'fscrypt: AES-256-XTS using blk-crypto-fallback' in log
    cipher = 'AES-256-CTS-CBC' if old else 'AES-256-CBC-CTS'
    names = f'fscrypt: {cipher} using implementation ' in log
    if not names or api == fallback or fallback != (implementation == 'fallback'):
        raise ValueError(f'{mode}: crypto path api={api}, fallback={fallback}, filenames={names}')
    policy = 'v2 512-byte units' if subblock else 'v1+v2'
    print('PASS', mode, implementation, 'AES-XTS/CTS', policy, records[-1], flush=True)


def checked_copy(disk, option):
    # f2fs_super_block.version is a 256-byte kernel stamp, unrelated to vold's version file.
    checked = disk.with_name(disk.stem + option + '.raw')
    original = sha256(disk.read_bytes()).digest()
    with disk.open('rb') as src, checked.open('xb') as dst:
        shutil.copyfileobj(src, dst)
    if sha256(checked.read_bytes()).digest() != original:
        raise ValueError('inconsistent fixture copy')
    positions = (1024 + 1668, 4096 + 1024 + 1668)
    stamp = b'Linux version synthetic-previous-guest'.ljust(256, b'\0')
    with checked.open('r+b') as f:
        for pos in positions:
            f.seek(pos - 1668)
            magic, bits, checksum = struct.unpack('<I12xI12xI', f.read(36))
            f.seek(pos)
            version = f.read(256)
            f.seek(pos + 512)
            features = int.from_bytes(f.read(4), 'little')
            if ((magic, bits, checksum) != (0xf2f52010, 12, 0) or features & 0x800 or
                    not version.startswith(b'Linux version ') or version == stamp):
                raise ValueError('unexpected synthetic superblock layout')
            f.seek(pos)
            f.write(stamp)
    result = sp.run(['fsck.f2fs', '--kernel-check', option, checked.name], cwd=checked.parent,
                    stdin=sp.DEVNULL, capture_output=True, timeout=30)
    if result.returncode or b'update superblock' not in (result.stdout + result.stderr).lower():
        raise ValueError(f'fsck did not confirm stamp update: exit={result.returncode}')
    with disk.open('rb') as src, checked.open('rb') as dst:
        before, after = src.read(8192), bytearray(dst.read(8192))
        padding = 0
        for pos in positions:
            version = before[pos:pos + 256]
            end = pos + version.index(0) + 1
            if before[pos:end] != after[pos:end]:
                raise ValueError('kernel stamp text not restored')
            padding += sum(a != b for a, b in zip(before[end:pos + 256], after[end:pos + 256]))
            after[end:pos + 256] = before[end:pos + 256]
        if before != after:
            raise ValueError('unexpected change outside kernel stamp fields')
        more = any(chunk != dst.read(len(chunk)) for chunk in iter(lambda: src.read(1 << 20), b''))
        more = more or bool(dst.read(1))
    if sha256(disk.read_bytes()).digest() != original:
        raise ValueError('writer disk changed')
    if option == '-a' and more:
        raise ValueError('automatic check changed more than kernel stamps')
    print(f'fsck.f2fs {option} both stamps updated; padding delta={padding}; '
          f'changes beyond superblocks: {more}', flush=True)
    return checked


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--headers', required=True, type=Path)
    base = ap.add_mutually_exclusive_group(required=True)
    base.add_argument('--embedded-dtb', type=Path)
    base.add_argument('--virt419', action='store_true', help='use the 4.19.325 virt-f2fs-check image as the baseline')
    ap.add_argument('image', type=Path, help='trusted baseline Image.gz for filesystem-layer encryption')
    ap.add_argument('--inline', type=Path, help='trusted ACK Image.gz with inline fallback')
    ap.add_argument('--inline-embedded-dtb', type=Path, help='exact board DTB for --inline if different')
    ap.add_argument('--fsck-copy', action='store_true',
                    help='also read a checked copy of each clean synthetic writer disk')
    ap.add_argument('--v2-subblock', action='store_true',
                    help='test v2 alone with 512-byte data units across both backends (requires --inline)')
    args = ap.parse_args()
    if args.virt419 and (not args.inline or not args.inline_embedded_dtb or args.v2_subblock):
        ap.error('--virt419 requires --inline and --inline-embedded-dtb, without --v2-subblock')
    if args.v2_subblock and not args.inline:
        ap.error('--v2-subblock requires --inline')
    if args.inline_embedded_dtb and not args.inline:
        ap.error('--inline-embedded-dtb requires --inline')
    kernels = [args.image, args.inline or args.image]
    boards = [args.embedded_dtb, args.inline_embedded_dtb or args.embedded_dtb]
    with tempfile.TemporaryDirectory(prefix='fscrypt-virt-') as directory:
        tmp = Path(directory)
        for i in range(2):
            disk = tmp / f'fixture{i}.raw'
            with disk.open('xb') as f:
                f.truncate(128 * 1024 * 1024)
            sp.run(['mkfs.f2fs', '-O', 'encrypt,verity,quota', disk.name], cwd=tmp,
                   stdout=sp.DEVNULL, check=True, timeout=25)
            key_names = ('second',) if args.v2_subblock else ('first', 'second')
            keys = tuple((name, secrets.token_bytes(64)) for name in key_names)
            for j, op in enumerate(('W', 'R')):
                index = (i + j) % 2
                mode = op + ('I' if index else 'F')
                blob = kernels[index].read_bytes()
                print('Image.gz', sha256(blob).hexdigest(), flush=True)
                old = args.virt419 and not index
                defines = ('VIRT419_CONSOLE',) if old else ('V2_SUBBLOCK',) if args.v2_subblock else ()
                rd = T57['build_probe'](tmp, args.headers.resolve(), HERE / 'qemu-fscrypt-init.c',
                                        ('dev', 'sys', 'mnt'), (*keys, ('mode', mode.encode())), defines=defines)
                if old:
                    cmd = prepare_virt419(tmp, gzip.decompress(blob), rd)
                    impl = 'virt419-api'
                else:
                    cmd = T57['prepare_image'](tmp, QUOTA['VIRT'], gzip.decompress(blob), rd, 0x51b00000,
                                               T57['T39']['LK'], boards[index])
                    impl = 'fallback' if index and args.inline else 'crypto-api'
                if not i and not j:
                    run(tmp, cmd, disk, mode, impl, subblock=args.v2_subblock, guard=True)
                run(tmp, cmd, disk, mode, impl, subblock=args.v2_subblock)
                if args.fsck_copy and op == 'W':
                    copies = [checked_copy(disk, option) for option in ('-a', '-f')]
                if args.fsck_copy and op == 'R':
                    for copy in copies:
                        run(tmp, cmd, copy, mode, impl, subblock=args.v2_subblock)
                        print('verified', copy.stem, 'markers, xattrs and multi-page contents', flush=True)


if __name__ == '__main__':
    main()
