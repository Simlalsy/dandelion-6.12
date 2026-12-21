#!/usr/bin/env python3
"""Compare a headless ACK build and its test-only VKMS peer in diskless arm64 QEMU."""
import argparse
import gzip
import hashlib
from pathlib import Path
import re
import runpy
import subprocess as sp
import sys
import tempfile

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
T57 = runpy.run_path(str(HERE / 'qemu-t57.py'))
MACHINE = ['qemu-system-aarch64', '-accel', 'tcg', '-cpu', 'cortex-a53', '-smp', '2',
           '-m', '512M', '-display', 'none', '-nic', 'none', '-no-reboot', '-nodefaults']
FRAMES = ['vkms atomic primary+writeback 640x480', 'wrong size rejected; valid TEST_ONLY accepted',
          'frame=1 PRIME flip writeback-fence pixels=307200', 'frame=2 PRIME flip writeback-fence pixels=307200',
          'disabled and released']


def run(tmp, rd, path, dtb, params, expected):
    blob = path.read_bytes()
    cmd = T57['prepare_image'](tmp, MACHINE, gzip.decompress(blob), rd, 0x51b00000,
                               T57['T39']['LK'] + ' ' + params, dtb)
    serial = tmp / 'serial.log'
    serial.write_bytes(b'')
    try:
        sp.run(cmd, cwd=tmp, stdin=sp.DEVNULL, check=True, timeout=40)
    except sp.SubprocessError:
        print('\n'.join(serial.read_text(errors='replace').splitlines()[-14:]), file=sys.stderr)
        raise
    log = serial.read_text(errors='replace')
    actual = [line.partition('T83: ')[2] for line in log.splitlines() if 'T83: ' in line]
    faults = [line for line in log.splitlines() if any(e in line for e in (*T57['FATAL'], '*ERROR*'))]
    if (actual != expected or faults or T57['FALLBACK'] not in log or 'reboot: Power down' not in log or
            (params and params not in log)):
        raise ValueError(f'{path.name}: {params} markers={actual}, faults={faults[:4]}')
    if params.startswith('swiotlb='):
        # On this 512 MiB guest arm64 can shrink even an explicit default-sized pool.
        expected_kib = {'swiotlb=force': 512, 'swiotlb=32768,force': 512,
                        'swiotlb=8192,force': 16384, 'swiotlb=24576,force': 65536}[params]
        pools = re.findall(r'software IO TLB: mapped \[mem (0x[0-9a-f]+)-(0x[0-9a-f]+)\]', log)
        if [int(end, 16) - int(start, 16) for start, end in pools] != [expected_kib * 1024]:
            raise ValueError(f'unexpected SWIOTLB capacity for {params}')
    pressure = [line for line in log.splitlines() if 'swiotlb buffer is full' in line]
    if expected == FRAMES and pressure:
        raise ValueError('unexpected SWIOTLB exhaustion')
    if expected == [FRAMES[0], 'PRIME import EIO']:
        if params == 'swiotlb=8192,force':
            marker = 'sz: 1048576 bytes), total 8192 (slots), used 0 (slots)'
        else:
            marker = 'sz: 262144 bytes), total 256 (slots), used 256 (slots)'
        if not any(marker in row for row in pressure):
            raise ValueError(f'unexpected mapping limit: {pressure[:2]}')
    print('PASS', hashlib.sha256(blob).hexdigest(), params or 'default', '; '.join(actual), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('baseline', type=Path, help='trusted ACK with DRM but no VKMS')
    parser.add_argument('virtual', type=Path, help='trusted QEMU-only ACK with system heaps and VKMS')
    parser.add_argument('fixed', type=Path, help='trusted VKMS with per-device SG mapping limits')
    parser.add_argument('--embedded-dtb', type=Path, required=True)
    parser.add_argument('--headers', type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='vkms-virt-') as name:
        tmp = Path(name)
        rd = T57['build_probe'](tmp, args.headers.resolve(), HERE / 'qemu-vkms-init.c', ('dev',))
        run(tmp, rd, args.baseline, args.embedded_dtb, '', ['no card'])
        run(tmp, rd, args.virtual, args.embedded_dtb, 'vkms.enable_writeback=0', ['vkms no writeback'])
        run(tmp, rd, args.virtual, args.embedded_dtb, '', FRAMES)
        rejected = [FRAMES[0], 'PRIME import EIO']
        run(tmp, rd, args.virtual, args.embedded_dtb, 'swiotlb=8192,force', rejected)
        run(tmp, rd, args.fixed, args.embedded_dtb, 'swiotlb=force', rejected)
        run(tmp, rd, args.fixed, args.embedded_dtb, '', FRAMES)
        run(tmp, rd, args.fixed, args.embedded_dtb, 'swiotlb=8192,force', FRAMES)
        run(tmp, rd, args.fixed, args.embedded_dtb, 'swiotlb=32768,force', rejected)
        run(tmp, rd, args.fixed, args.embedded_dtb, 'swiotlb=24576,force', FRAMES)


if __name__ == '__main__':
    main()
