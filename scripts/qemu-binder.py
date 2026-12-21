#!/usr/bin/env python3
"""Exercise Binder replies, PID namespaces and exits in diskless arm64 QEMU, not Android userspace."""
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
CASES = {
    'BASELINE': 'BR_REPLY, BR_DEAD_REPLY, matched release + failed reply',
    'NESTED': 'NSpid verified, sender local, release + failed reply global',
    'UNREGISTERED': 'exit before registration, BR_DEAD_REPLY, no inflight release or failed reply',
}


def check(log, case='BASELINE'):
    markers = [line.split('T70: ', 1)[1] for line in log.splitlines() if 'T70: ' in line]
    expected = ['v8 normal=BR_REPLY', 'server received second request; exiting before reply',
                'inflight=BR_DEAD_REPLY server_exit=1']
    if case == 'NESTED':
        expected += ['NSpid verified; sender=local release=global reply=global', 'outer reaped namespace init']
    elif case == 'UNREGISTERED':
        expected = ['server exiting before registration', 'unregistered=BR_DEAD_REPLY server_exit=1']
    if T57['FALLBACK'] not in log or any(s in log for s in T57['FATAL']) or markers != expected:
        raise ValueError(f'{case}: Binder probe failed ({len(markers)} markers, '
                         f'guest check failed={"check failed" in markers})')
    releases = log.count('binder: release ')
    replies = log.count('binder: send failed reply for transaction ')
    if case == 'UNREGISTERED':
        if releases or replies:
            raise ValueError('unexpected inflight Binder event without a registered server')
        return
    window = log.split('T70: server received', 1)[1].split('T70: inflight=', 1)[0]
    release = re.search(r'binder: release (\d+):\1 transaction (\d+) in, still active', window)
    reply = re.search(r'binder: send failed reply for transaction (\d+) to (\d+):\2\b', window)
    if (releases != 1 or replies != 1 or not release or not reply or release.end() > reply.start()
            or release[2] != reply[1] or release[1] == reply[2]):
        raise ValueError(f'{case}: expected one ordered matched release/reply pair; saw {releases}/{replies}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('images', type=Path, nargs='+', help='trusted ACK Image.gz files')
    parser.add_argument('--headers', required=True, type=Path)
    parser.add_argument('--embedded-dtb', required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='binder-virt-') as directory:
        tmp = Path(directory)
        for case, description in CASES.items():
            rd = T57['build_probe'](tmp, args.headers.resolve(), HERE / 'qemu-binder-init.c',
                                    ('dev', 'ipc', 'proc'), defines=(f'PROBE_CASE={case}',))
            for image in args.images:
                blob = image.read_bytes()
                cmd = T57['prepare_image'](tmp, MACHINE, gzip.decompress(blob), rd, 0x51b00000,
                                           T57['T39']['LK'], args.embedded_dtb)
                serial = tmp / 'serial.log'
                serial.write_bytes(b'')
                subprocess.run(cmd, cwd=tmp, stdin=subprocess.DEVNULL, check=True, timeout=25)
                check(serial.read_text(errors='replace'), case)
                print('PASS', hashlib.sha256(blob).hexdigest(), description, flush=True)


if __name__ == '__main__':
    main()
