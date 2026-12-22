#!/usr/bin/env python3
"""Replay reviewed Android 13 read and scan code on disposable ARM64 F2FS fixtures."""
import argparse
import gzip
from hashlib import sha256
from pathlib import Path
import re
import runpy
import shutil
import struct
import subprocess as sp
import tempfile

HERE = Path(__file__).resolve().parent
REVIEWED = runpy.run_path(str(HERE / 'test-vold-de-scan.py'))['reviewed']
PLAIN = runpy.run_path(str(HERE / 'qemu-de-read.py'))
FS = runpy.run_path(str(HERE / 'qemu-fscrypt.py'))
T57 = FS['T57']
NEWC = runpy.run_path(str(HERE / 'pack-miniuser-boot.py'))['newc_entry']
CASES = ('clean', 'secondary', 'empty', 'single', 'sparse', 'newline', 'nul', 'long',
         'missing', 'directory', 'symlink', 'bind', 'alias', 'jail', 'renamed', 'other-exe', 'nested')
ENCRYPTED = ('clean', 'single', 'sparse', 'reserved', 'renamed', 'other-exe', 'empty', 'missing')
SUMMARY = re.compile(r'ok=([01]) pass=([012]) mismatch=([01]) failure=([01]) '
                     r'reads=([0-4]) eof=([0-2]) errors=([01]) bytes=([0-9]{1,4})')


def build(tmp, args):
    fragments = {
        'libbase-read': REVIEWED(args.libbase, ('file.cpp', 't100-libbase-file.cpp'), [('bool ReadFdToString(', 29)],
                                 '6cf1db3900da9c5393ef2b220f0e2fc12f7011191ef384ee1993643692de1397'),
        'storage-read': REVIEWED(args.storage, ('ks13.cpp', 'KeyStorage.cpp'), [('static bool readFileToString(', 7)],
                                 '70e472a99c4d1c567ab1e150ef8e0e5a825e0f176613675d910038d6b80f1754'),
        'version': REVIEWED(args.storage, ('ks13.cpp', 'KeyStorage.cpp'), [
            ('static const char* kCurrentVersion =', 1), ('static const char* kFn_version =', 1),
            ('bool retrieveKey(', 7)], 'e1a76b854504e3360f175de8266381028ae58ddd37a1e170d53f0d27df42ffac'),
        'scan': REVIEWED(args.fscrypt, ('fscrypt13.cpp', 'FsCrypt.cpp'), [('static bool is_numeric(', 48)],
                         'c5baf3bf13a5b86278738fdf2da90f6010d17b2ae4473015cdeadc2083dea624'),
    }
    for name, text in fragments.items():
        (tmp / (name + '.inc')).write_text(text, encoding='utf-8')
    prebuilt = args.ndk_prebuilt.resolve()
    sysroot, resource = prebuilt / 'sysroot', prebuilt / 'lib/clang/21'
    sp.run(['clang++', '--no-default-config', '--target=aarch64-linux-android33',
            '--sysroot=' + str(sysroot), '-resource-dir=' + str(resource), '-rtlib=compiler-rt',
            '-unwindlib=libunwind', '-stdlib=libc++', '-static', '-fuse-ld=lld', '-std=c++17', '-Wall',
            '-Wextra', '-Werror', '-Oz', '-Wl,--build-id=none', '-Wl,--gc-sections', '-s', '-I.',
            HERE / 'qemu-vold-guard.cpp', '-o', 'reader'], cwd=tmp, check=True, timeout=90)
    elf = (tmp / 'reader').read_bytes()
    phoff, = struct.unpack_from('<Q', elf, 32)
    stride, count = struct.unpack_from('<HH', elf, 54)
    if (elf[:6] != b'\x7fELF\x02\x01' or elf[16:20] != b'\x02\x00\xb7\x00' or stride != 56 or
            not count or phoff + stride * count > len(elf) or
            any(struct.unpack_from('<I', elf, phoff + i * stride)[0] in (2, 3) for i in range(count))):
        raise ValueError('expected a standalone ARM64 executable')
    print('Android API 33 static test ELF', len(elf), sha256(elf).hexdigest(), flush=True)
    return elf


def ramdisk(reader, case, old):
    parts = [NEWC(i, name, 0o040755, 2) for i, name in enumerate(('sys', 'proc', 'dev', 'data', 'system', 'system/bin'), 1)]
    parts.extend((NEWC(7, 'init', 0o100755, 1, reader), NEWC(8, 'system/bin/vold', 0o100755, 1, reader),
                  NEWC(9, 'case', 0o100400, 1, case.encode('ascii'))))
    if old:
        parts.append(NEWC(10, 'console', 0o100400, 1))
    if case in ('other-exe', 'enc-other-exe'):
        parts.append(NEWC(11, 'vold', 0o100755, 1, reader))
    parts.append(NEWC(0, 'TRAILER!!!', 0, 1))
    return gzip.compress(b''.join(parts), compresslevel=1, mtime=0)


def expectation(case, passed):
    one = 'one result=one'
    if case == 'clean':
        return (1, 2, 0, 0, 4, 2, 0, 2), [one, one]
    if case == 'secondary' and passed in (0, 1):
        n = passed + 1
        return (0, passed, 1, 0, 2*n, n, 0, n), [one] * n
    if case in ('missing', 'symlink'):
        return (0, 0, 0, 1, 0, 0, 0, 0), []
    if case == 'directory':
        return (0, 0, 0, 1, 1, 0, 1, 0), []
    sizes = {'empty': 0, 'single': 1, 'sparse': 1, 'reserved': 1, 'newline': 2, 'nul': 2, 'long': 1025,
             'bind': 1, 'alias': 1, 'jail': 1, 'renamed': 1, 'other-exe': 1, 'nested': 1}
    size = sizes[case]
    samples = ['zero result=eof' if not size else one if size == 1 else 'many result=many']
    return (0, 0, 1, 0, 1 + (size + 1023) // 1024, 1, 0, size), samples


def check(log, case, kind, *, de_io=False):
    if kind == 'virt419':
        booted = log.count(FS['VIRT419']) == 1 and 'Power down' in log and T57['FALLBACK'] not in log
    else:
        booted = log.count(T57['FALLBACK']) == 1
    if not booted or any(s in log for s in T57['FATAL']) or 'user_keys' in log or '/misc/vold' in log:
        raise ValueError(f'{case}: guest health or output privacy failure')
    marks = [line.split('VGUARD: ', 1)[1] for line in log.splitlines() if 'VGUARD: ' in line]
    reports = [line.split('T97:', 1)[1] for line in log.splitlines() if 'T97:' in line]
    if case == 'guard':
        if marks != ['rejected'] or reports or 'F2FS-fs (vda)' in log:
            raise ValueError('wrong disk accepted')
        return None
    encrypted = case.startswith('enc-')
    if encrypted:
        case = case[4:]
        if marks[:1] != ['v2 absent then inherited on read-only mount']:
            raise ValueError('missing policy or remount check')
        marks = marks[1:]
        expect_block = kind != 'virt419' and case != 'missing'
        if ('fscrypt: AES-256-XTS using blk-crypto-fallback' in log) != expect_block:
            raise ValueError('unexpected synthetic encryption layer')
    renamed = case in ('renamed', 'nested')
    if renamed:
        if marks[:1] != ['leader renamed']:
            raise ValueError(f'{case}: leader rename not confirmed')
        marks = marks[1:]
    comparison = case in ('alias', 'jail')
    earlier = []
    if comparison:
        if marks[:2] != ['comparison started', 'comparison finished']:
            raise ValueError(f'{case}: missing comparison')
        section = log.split('VGUARD: comparison started', 1)[1].split('VGUARD: comparison finished', 1)[0]
        earlier = [' de-read size=one result=one encrypted=0'] if kind == 'raw' else []
        if section.count('T97:') != len(earlier):
            raise ValueError(f'{case}: wrong comparison count')
        marks = marks[2:]
    if len(marks) != 3 or marks[0] != 'scan started' or marks[-1] != 'unmounted':
        raise ValueError(f'{case}: incomplete scan, {len(marks)} markers')
    row = SUMMARY.fullmatch(marks[1])
    if not row:
        raise ValueError(f'{case}: invalid summary')
    counts = tuple(map(int, row.groups()))
    expected, samples = expectation(case, counts[1])
    if counts != expected:
        raise ValueError(f'{case}: unexpected counters {counts}')
    if kind == 'exe':
        # In jail the executable itself is outside the new root, unlike the pre-exec nested case.
        tracked = case not in ('other-exe', 'jail')
    else:
        tracked = not renamed and (kind == 'mounted' or (kind == 'raw' and case != 'bind'))
    records = []
    if tracked:
        for sample in samples:
            line = f' de-read size={sample} encrypted={int(encrypted)}'
            if encrypted and sample == 'one result=one':
                slot = {'sparse': 'hole', 'reserved': 'reserved'}.get(case, 'address')
                line += f' first={slot} layer=block'
                if de_io:
                    io_class = 'ctx-noprofile-ok' if slot == 'address' else 'none'
                    line += f' format=v2-4k pre=absent io={io_class}'
            records.append(line)
    if reports != earlier + records:
        raise ValueError(f'{case}: unexpected read observations ({len(reports)})')
    window = log.split('VGUARD: scan started', 1)[1].split('VGUARD: ok=', 1)[0]
    if window.count('T97:') != len(records):
        raise ValueError('observation outside scan')
    return counts


def run(tmp, reader, kernel, board, mkfs, kind, case, *, de_io=False):
    old = kind == 'virt419'
    with tempfile.TemporaryDirectory(dir=tmp) as folder:
        work = Path(folder)
        disk = work / 'fixture.raw'
        with disk.open('xb') as f:
            f.truncate(128 << 20)
        features = 'encrypt,quota' if case.startswith('enc-') else 'quota'
        sp.run([mkfs, '-O', features, disk.name], cwd=work, check=True,
               stdin=sp.DEVNULL, stdout=sp.DEVNULL, timeout=25)
        rd = ramdisk(reader, case, old)
        cmd = (FS['prepare_virt419'](work, kernel, rd) if old else
               T57['prepare_image'](work, FS['QUOTA']['VIRT'], kernel, rd, 0x51b00000, T57['T39']['LK'], board))
        tag = 'wrong' if case == 'guard' else 'vold-read-fixture'
        before = sha256(disk.read_bytes()).digest() if case == 'guard' else None
        sp.run(cmd + ['-drive', 'file=fixture.raw,format=raw,if=none,id=sample',
                      '-device', 'virtio-blk-device,drive=sample,serial=' + tag],
               cwd=work, stdin=sp.DEVNULL, check=True, timeout=30)
        result = check((work / 'serial.log').read_text(errors='replace'), case, kind, de_io=de_io)
        if before is not None and before != sha256(disk.read_bytes()).digest():
            raise ValueError('wrong disk changed')
        _, flags = FS['QUOTA']['checkpoint'](disk)
        if not flags & 1 or flags & 0x800:
            raise ValueError('unclean fixture checkpoint')
        print('PASS', kind, case, result or 'unchanged', flush=True)
        return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--ndk-prebuilt', type=Path, required=True, help='trusted NDK r29 prebuilt toolchain directory')
    parser.add_argument('--libbase', type=Path, required=True, help='AOSP android-13.0.0_r1 libbase file.cpp')
    parser.add_argument('--storage', type=Path, required=True)
    parser.add_argument('--fscrypt', type=Path, required=True)
    parser.add_argument('--embedded-dtb', type=Path, required=True)
    parser.add_argument('--control', type=Path, required=True)
    parser.add_argument('--virt419', type=Path, help='trusted 4.19.325 virt validation build')
    parser.add_argument('--raw', type=Path, required=True, help='trusted T97 raw dentry probe, e.g. T99')
    parser.add_argument('--mounted', type=Path, required=True, help='trusted T100 mounted path probe')
    parser.add_argument('--exe', type=Path, help='trusted T101 or later executable path probe')
    parser.add_argument('--encrypted', action='store_true', help='add synthetic v2 checks with T102 as --exe')
    parser.add_argument('--de-io', action='store_true', help='require T104 observations from --exe')
    args = parser.parse_args()
    if args.de_io and not args.encrypted:
        parser.error('--de-io requires --encrypted')
    if args.encrypted and not args.exe:
        parser.error('--encrypted requires --exe')
    mkfs = shutil.which('mkfs.f2fs')
    if not mkfs or sha256(Path(mkfs).read_bytes()).hexdigest() != PLAIN['MKFS_SHA256']:
        parser.error('expected reviewed mkfs.f2fs')
    board = args.embedded_dtb
    control = sha256(args.control.read_bytes()).hexdigest()
    if PLAIN['CONTROLS'].get(control) != sha256(board.read_bytes()).hexdigest():
        parser.error('incorrect control or board')
    kernels = [('control', args.control), ('raw', args.raw), ('mounted', args.mounted)]
    if args.exe:
        kernels.append(('exe', args.exe))
    if args.virt419:
        kernels.append(('virt419', args.virt419))
    digests = [sha256(path.read_bytes()).hexdigest() for _, path in kernels]
    if len(set(digests)) != len(kernels) or any(d in PLAIN['CONTROLS'] for d in digests[1:]):
        parser.error('expected distinct kernel images and uninstrumented control first')
    with tempfile.TemporaryDirectory(prefix='android-vold-') as folder:
        tmp = Path(folder)
        reader = build(tmp, args)
        for kind, path in kernels:
            kernel = T57['T39']['DECODER']['arm64_image'](path)
            for case in ('guard', *CASES):
                run(tmp, reader, kernel, board, mkfs, kind, case)
            if args.encrypted and kind in ('control', 'exe', 'virt419'):
                for case in ENCRYPTED:
                    run(tmp, reader, kernel, board, mkfs, kind, 'enc-' + case, de_io=args.de_io and kind == 'exe')


if __name__ == '__main__':
    main()
