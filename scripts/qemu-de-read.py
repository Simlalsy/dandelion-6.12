#!/usr/bin/env python3
"""Verify the T97 plain F2FS read probe against a reviewed uninstrumented kernel in QEMU."""
import argparse
import gzip
from hashlib import sha256
from pathlib import Path
import runpy
import shutil
import subprocess as sp
import tempfile

HERE = Path(__file__).resolve().parent
QUOTA = runpy.run_path(str(HERE / 'qemu-f2fs-quota.py'))
T57 = QUOTA['T57']
MKFS_SHA256 = '2eca39342b7653bd437624efce48fc7c58e3fd49cec3f3f66e463cf6a5c4e0f5'
CONTROLS = {
    '79adc74624ab6bfc712bb158e00bb13ee337c5e8dbaef3d5c57b778872bce1a3': '16bfccd15e926b6c5410a258ba6142f1056b7d7c565f34313f07acbbd3b28601',
    '79095f0c530039194a58e2ad9838a3cfb40d8bdaa97f9cc7aa5a12aba697363a': 'a816ff4ea6ba1432ba42c1a207ffd8f0940d9564cd324f6a12faf5f93566a08b',
}
READS = [('one', 'one'), ('zero', 'eof'), ('one', 'one'), ('many', 'many'),
         ('many', 'one'), ('one', 'error'), ('one', 'one'), ('one', 'one')]


def check(log, case):
    if log.count(T57['FALLBACK']) != 1 or any(s in log for s in T57['FATAL']):
        raise ValueError(f'{case}: guest boot or kernel health check failed')
    records = []
    for line in log.splitlines():
        for prefix in ('PLAIN: ', 'T97: de-read'):
            if prefix in line:
                records.append(line[line.index(prefix):])
    if case == 'guard':
        if records != ['PLAIN: fixture rejected'] or 'F2FS-fs (vda)' in log:
            raise ValueError('wrong serial not rejected before mount')
        return
    window = 'expired' if case == 'expired' else 'active'
    expected = ['PLAIN: eight exclusions checked', f'PLAIN: {window} window']
    if case == 'probe':
        expected += [f'T97: de-read size={size} result={result} encrypted=0' for size, result in READS]
    expected.append('PLAIN: eight eligible reads')
    if case == 'probe':
        expected.append('T97: de-read limit')
    expected += ['PLAIN: ninth read', 'PLAIN: post-limit reads', 'PLAIN: unmounted']
    if records != expected:
        index = next((i for i, pair in enumerate(zip(records, expected)) if pair[0] != pair[1]),
                     min(len(records), len(expected)))
        raise ValueError(f'{case}: marker mismatch at {index + 1}, received {len(records)}, expected {len(expected)}')


def run(tmp, command, disk, case):
    guard = case == 'guard'
    tag = 'wrong' if guard else 'de-read-fixture'
    if guard:
        before = sha256(disk.read_bytes()).digest()
    serial = tmp / 'serial.log'
    serial.write_bytes(b'')
    sp.run(command + ['-drive', 'file=fixture.raw,format=raw,if=none,id=plain',
                      '-device', f'virtio-blk-device,drive=plain,serial={tag}'],
           cwd=tmp, stdin=sp.DEVNULL, check=True, timeout=65 if case == 'expired' else 30)
    check(serial.read_text(errors='replace'), case)
    if guard:
        if sha256(disk.read_bytes()).digest() != before:
            raise ValueError('wrong serial changed synthetic disk')
        print('PASS guard: wrong serial, no mount, disk unchanged', flush=True)
        return
    _, flags = QUOTA['checkpoint'](disk)
    if not flags & 1 or flags & 0x800:
        raise ValueError('unclean checkpoint')
    reports = '8 categories, one limit, then silent' if case == 'probe' else 'no reports'
    print(f'PASS {case}: eight exclusions, {reports}, clean unmount', flush=True)


def build_reader(tmp, headers, *, expired=False):
    return T57['build_probe'](tmp, headers, HERE / 'qemu-de-read-init.c',
                              ('dev', 'sys', 'data', 'system', 'system/bin'),
                              defines=('EXPIRED',) if expired else (), exec_copy='system/bin/vold')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--headers', type=Path, required=True, help='trusted exported arm64 UAPI headers')
    parser.add_argument('--embedded-dtb', type=Path, required=True, help='exact common embedded DTB')
    parser.add_argument('--control', type=Path, required=True, help='unmodified T94 #90 or T96 #92 Image.gz')
    parser.add_argument('images', nargs='+', type=Path, help='trusted T97 or later instrumented Image.gz files')
    args = parser.parse_args()
    mkfs = shutil.which('mkfs.f2fs')
    if not mkfs or sha256(Path(mkfs).read_bytes()).hexdigest() != MKFS_SHA256:
        parser.error('expected the reviewed mkfs.f2fs on PATH')
    board = sha256(args.embedded_dtb.read_bytes()).hexdigest()
    for index, image in enumerate([args.control, *args.images]):
        blob = image.read_bytes()
        digest = sha256(blob).hexdigest()
        control = index == 0
        if (control and CONTROLS.get(digest) != board) or (not control and digest in CONTROLS):
            parser.error('expected the reviewed control kernel and board, distinct from the probe')
        print('Image.gz', digest, flush=True)
        for case in (('control',) if control else ('probe', 'expired')):
            with tempfile.TemporaryDirectory(prefix='de-read-') as work:
                tmp = Path(work)
                disk = tmp / 'fixture.raw'
                with disk.open('xb') as f:
                    f.truncate(128 * 1024 * 1024)
                sp.run([mkfs, '-O', 'quota', disk.name], cwd=tmp, stdin=sp.DEVNULL,
                       stdout=sp.DEVNULL, check=True, timeout=25)
                rd = build_reader(tmp, args.headers.resolve(), expired=case == 'expired')
                cmd = T57['prepare_image'](tmp, QUOTA['VIRT'], gzip.decompress(blob), rd, 0x51b00000,
                                           T57['T39']['LK'], args.embedded_dtb)
                run(tmp, cmd, disk, 'guard')
                run(tmp, cmd, disk, case)


if __name__ == '__main__':
    main()
