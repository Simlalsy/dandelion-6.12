#!/usr/bin/env python3
"""Exercise normal Binder replies and service exit in diskless arm64 QEMU, not Android userspace."""
import argparse
import gzip
import hashlib
from pathlib import Path
import re
import runpy
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
T57 = runpy.run_path(str(HERE / 'qemu-t57.py'))
MACHINE = ['qemu-system-aarch64', '-accel', 'tcg', '-cpu', 'cortex-a53', '-smp', '1',
           '-m', '512M', '-display', 'none', '-nic', 'none', '-no-reboot']


def check(log):
    markers = [line.split('T70: ', 1)[1] for line in log.splitlines() if 'T70: ' in line]
    if (T57['FALLBACK'] not in log or any(s in log for s in T57['FATAL']) or markers != [
            'v8 normal=BR_REPLY', 'server received second request; exiting before reply',
            'inflight=BR_DEAD_REPLY server_exit=1']):
        raise ValueError(f'Binder probe failed: {markers}')
    window = log.split('T70: server received', 1)[1].split('T70: inflight=', 1)[0]
    release = re.findall(r'binder: release \d+:\d+ transaction (\d+) in, still active', window)
    reply = re.findall(r'binder: send failed reply for transaction (\d+) to \d+:\d+', window)
    if len(release) != 1 or release != reply:
        raise ValueError(f'expected one matched release/reply pair; saw {len(release)}/{len(reply)}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('images', type=Path, nargs='+', help='trusted ACK Image.gz files')
    parser.add_argument('--headers', required=True, type=Path)
    parser.add_argument('--embedded-dtb', required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='binder-virt-') as directory:
        tmp = Path(directory)
        rd = T57['build_probe'](tmp, args.headers.resolve(), HERE / 'qemu-binder-init.c', ('dev', 'ipc'))
        for image in args.images:
            blob = image.read_bytes()
            cmd = T57['prepare_image'](tmp, MACHINE, gzip.decompress(blob), rd, 0x51b00000,
                                       T57['T39']['LK'], args.embedded_dtb)
            serial = tmp / 'serial.log'
            serial.write_bytes(b'')
            subprocess.run(cmd, cwd=tmp, stdin=subprocess.DEVNULL, check=True, timeout=25)
            check(serial.read_text(errors='replace'))
            print('PASS', hashlib.sha256(blob).hexdigest(), 'BR_REPLY, BR_DEAD_REPLY, matched release + failed reply')


if __name__ == '__main__':
    main()
