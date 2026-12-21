#!/usr/bin/env python3
"""Check allocation, CPU access, signaled sync files and Binder FD transfer on diskless QEMU."""
import argparse
import gzip
import hashlib
from pathlib import Path
import runpy
import subprocess as sp
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
T57 = runpy.run_path(str(HERE / 'qemu-t57.py'))
MACHINE = ['qemu-system-aarch64', '-accel', 'tcg', '-cpu', 'cortex-a53', '-smp', '2',
           '-m', '512M', '-display', 'none', '-nic', 'none', '-no-reboot', '-nodefaults']
EVENTS = ['system pixels=77120 tail=zero Binder=roundtrip sync=signaled',
          'system-uncached pixels=77120 tail=zero Binder=roundtrip sync=signaled',
          'child reaped and binder unmounted']


def run(tmp, rd, path, dtb, baseline, forced, peers=()):
    blob = path.read_bytes()
    boot = T57['T39']['LK'] + (' swiotlb=force' if forced else '')
    cmd = T57['prepare_image'](tmp, MACHINE, gzip.decompress(blob), rd, 0x51b00000, boot, dtb)
    serial = tmp / 'serial.log'
    serial.write_bytes(b'')
    sp.run(cmd, cwd=tmp, stdin=sp.DEVNULL, check=True, timeout=35)
    log = serial.read_text(errors='replace')
    actual = [line.partition('T82: ')[2] for line in log.splitlines() if 'T82: ' in line]
    expected = ['both heaps absent'] if baseline else EVENTS
    if peers:
        expected = [peers[0] + ' client v8', peers[1] + ' server v8', *expected]
    faults = [f for f in T57['FATAL'] if f in log]
    if (actual != expected or faults or T57['FALLBACK'] not in log or 'reboot: Power down' not in log or
            (forced and 'swiotlb=force' not in log)):
        raise ValueError(f'{path.name}: swiotlb=force:{forced} markers={actual} faults={faults}')
    print('PASS', hashlib.sha256(blob).hexdigest(), 'forced boot option' if forced else 'default',
          '; '.join(actual), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('baseline', type=Path, help='trusted Image.gz without DMABUF_HEAPS')
    parser.add_argument('fixed', type=Path, help='trusted Image.gz with the system heap built in')
    parser.add_argument('--embedded-dtb', type=Path, required=True)
    parser.add_argument('--headers', type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='dma-heaps-virt-') as name:
        tmp = Path(name)
        rd = T57['build_probe'](tmp, args.headers.resolve(), HERE / 'qemu-dma-heaps-init.c', ('dev', 'ipc'))
        run(tmp, rd, args.baseline, args.embedded_dtb, True, False)
        for forced in (False, True):
            run(tmp, rd, args.fixed, args.embedded_dtb, False, forced)


if __name__ == '__main__':
    main()
