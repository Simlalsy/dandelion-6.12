#!/usr/bin/env python3
"""Compare two trusted Image.gz files on QEMU-only F2FS quota fixtures."""
import argparse
import gzip
import hashlib
from pathlib import Path
import runpy
import shutil
import struct
import subprocess as sp
import sys
import tempfile

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
T57 = runpy.run_path(str(HERE / 'qemu-t57.py'))
newc = runpy.run_path(str(HERE / 'pack-miniuser-boot.py'))['newc_entry']
VIRT = ['qemu-system-aarch64', '-accel', 'tcg', '-cpu', 'cortex-a53', '-smp', '1',
        '-m', '512M', '-display', 'none', '-nic', 'none', '-no-reboot']


def build_probe(tmp, headers):
    elf = tmp / 'quota-init'
    sp.run(['clang', '--target=aarch64-linux-gnu', '-std=gnu11', '-Wall', '-Wextra', '-Werror',
            '-Os', '-ffreestanding', '-fno-stack-protector', '-fno-pic', '-fno-pie',
            '-nostdlib', '-static', '-fuse-ld=lld', '-Wl,-e,_start', '-Wl,--build-id=none',
            '-Wl,-z,max-page-size=4096', '-I', headers, HERE / 'qemu-f2fs-quota-init.c', '-o', elf],
           check=True, timeout=30)
    cpio = b''.join(newc(i, name, 0o040755, 2) for i, name in enumerate(('dev', 'sys', 'mnt'), 1))
    cpio += newc(4, 'init', 0o100755, 1, elf.read_bytes()) + newc(0, 'TRAILER!!!', 0, 1)
    return gzip.compress(cpio, mtime=0)


def checkpoint(disk):
    # Packed f2fs_super_block and f2fs_checkpoint for the 4 KiB synthetic fixture.
    with disk.open('rb') as f:
        f.seek(1024)
        sb = f.read(4096)
        magic, block_bits, seg_bits, cp = struct.unpack_from('<I12xII52xI', sb)
        if (magic, block_bits, seg_bits) != (0xf2f52010, 12, 9):
            raise ValueError('unexpected F2FS fixture layout')
        packs = []
        for start in (cp, cp + 512):
            f.seek(start * 4096)
            version, flags, count = struct.unpack('<Q124xII', f.read(140))
            if 2 <= count <= 512:
                f.seek((start + count - 1) * 4096)
                if struct.unpack('<Q', f.read(8))[0] == version:
                    packs.append((version, flags))
        # fsck can keep the same version on both packs. F2FS selects the first on ties.
        return max(packs, key=lambda pack: pack[0])


def run(tmp, cmd, disk, case):
    guard = case == 'wrong-serial'
    tag = 'wrong' if guard else 't65-quota-fixture'
    old_version, _ = checkpoint(disk)
    serial = tmp / 'serial.log'
    serial.write_bytes(b'')
    args = ['-drive', f'file={disk.name},format=raw,if=none,id=test',
            '-device', f'virtio-blk-device,drive=test,serial={tag}']
    sp.run(cmd + args, cwd=tmp, stdin=sp.DEVNULL, check=True, timeout=25)
    log = serial.read_text(errors='replace')
    version, flags = checkpoint(disk)
    failed = 'Failed to enable quota tracking (type=0, err=-3)' in log
    skipped = 'quota file may be corrupted, skip loading it' in log
    active = case in ('fixed', 'fixed-remount', 'after-fsck')
    required = ['T65: fixture rejected'] if guard else ['T65: unmounted']
    if not guard:
        required += (['T65: user=4 group=4', 'T65: accounted user=+1 group=+1']
                     if active else ['T65: user=-3 group=-3'])
    if (T57['FALLBACK'] not in log or any(fault in log for fault in T57['FATAL'])
            or not all(marker in log for marker in required)
            or failed != (case == 'baseline') or skipped != (case == 'previously-flagged')
            or bool(flags & 0x800) != (not active and not guard)
            or not guard and (version <= old_version or not flags & 1)
            or guard and ('F2FS-fs (vda)' in log or version != old_version)):
        details = [line for line in log.splitlines() if 'T65:' in line or 'F2FS-fs' in line
                   or any(fault in line for fault in T57['FATAL'])]
        raise ValueError(f'{case}: unexpected flags={flags:#x}, changed={version != old_version}\n'
                         + '\n'.join((details or log.splitlines())[-12:]))
    print(f'PASS {case}: flags={flags:#x} quota_need_fsck={int(bool(flags & 0x800))} '
          f'failure={int(failed)} skipped={int(skipped)} markers={required}', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('baseline', type=Path, help='Image.gz without QFMT_V2')
    parser.add_argument('fixed', type=Path, help='Image.gz with built-in QFMT_V2')
    parser.add_argument('--embedded-dtb', type=Path, required=True)
    parser.add_argument('--headers', type=Path, required=True, help='exported arm64 UAPI headers')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='quota-virt-') as directory:
        tmp = Path(directory)
        rd = build_probe(tmp, args.headers.resolve())
        baseline, fixed = tmp / 'baseline.raw', tmp / 'fixed.raw'
        with baseline.open('xb') as f:
            f.truncate(128 * 1024 * 1024)
        sp.run(['mkfs.f2fs', '-O', 'encrypt,verity,quota', baseline.name], cwd=tmp,
               stdout=sp.DEVNULL, check=True, timeout=20)
        shutil.copyfile(baseline, fixed)
        digest = hashlib.sha256(fixed.read_bytes()).digest()
        if hashlib.sha256(baseline.read_bytes()).digest() != digest or checkpoint(fixed)[1] & 0x800:
            raise ValueError('fixture copies do not share a clean baseline')
        for kernel, tests in [(args.baseline, [(baseline, 'baseline')]),
                              (args.fixed, [(fixed, 'wrong-serial'), (fixed, 'fixed'),
                                            (fixed, 'fixed-remount'), (baseline, 'previously-flagged')])]:
            kernel_gz = kernel.read_bytes()
            print(kernel.name, hashlib.sha256(kernel_gz).hexdigest(), flush=True)
            cmd = T57['prepare_image'](tmp, VIRT, gzip.decompress(kernel_gz), rd, 0x51b00000,
                                       T57['T39']['LK'], args.embedded_dtb)
            for disk, case in tests:
                run(tmp, cmd, disk, case)
                if case == 'wrong-serial' and hashlib.sha256(disk.read_bytes()).digest() != digest:
                    raise ValueError('rejected fixture changed')
        result = sp.run(['fsck.f2fs', '-a', baseline.name], cwd=tmp, stdout=sp.PIPE, timeout=25)
        if result.returncode not in (0, 1) or checkpoint(baseline)[1] & 0x800:
            raise ValueError(f'fsck exit={result.returncode}: {result.stdout[-500:]!r}')
        print(f'fsck.f2fs -a: exit={result.returncode}, quota_need_fsck=0', flush=True)
        run(tmp, cmd, baseline, 'after-fsck')


if __name__ == '__main__':
    main()
