#!/usr/bin/env python3
"""Exercise Binder replies, PID namespaces and opener-name hints in diskless arm64 QEMU."""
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
    'THREAD_EXIT': 'BINDER_THREAD_EXIT, matched BR_DEAD_REPLY while alive, same-fd reply, clean exit',
}


def cases(mode):
    tagged = mode == 't98'
    for case, description in CASES.items():
        yield case, description, (), (0, 0) if tagged and case != 'UNREGISTERED' else None
    if not mode:
        return
    names = ('SERVER_COMM="keystore2"', 'CLIENT_COMM="vold"')
    similar = ('SERVER_COMM="keystore2-test"', 'CLIENT_COMM="vold-test"')
    for description, flags, bits in [
        ('both names', names, (1, 1)),
        ('similar server', (similar[0], names[1]), (0, 1)),
        ('similar client', (names[0], similar[1]), (1, 0)),
        ('renamed away', names + ('RENAME_AFTER_OPEN', 'AFTER_SERVER="other"', 'AFTER_CLIENT="other"'), (1, 1)),
        ('renamed into match', similar + ('RENAME_AFTER_OPEN', 'AFTER_SERVER="keystore2"', 'AFTER_CLIENT="vold"'), (0, 0)),
        ('other context hwbinder', names + ('BINDER_PATH="/ipc/hwbinder"',), None),
        ('other context vndbinder', names + ('BINDER_PATH="/ipc/vndbinder"',), None),
        ('expired', names + ('EXPIRE_HINTS',), None),
    ]:
        yield 'NESTED', description, flags, bits if tagged else None


def check(log, case='BASELINE', bits=None):
    markers = [line.split('T70: ', 1)[1] for line in log.splitlines() if 'T70: ' in line]
    expected = ['v8 normal=BR_REPLY', 'server received second request; exiting before reply',
                'inflight=BR_DEAD_REPLY server_exit=1']
    if case == 'THREAD_EXIT':
        expected = ['v8 normal=BR_REPLY', 'server received second request; releasing Binder thread',
                    'inflight=BR_DEAD_REPLY WNOHANG=alive', 'same-fd=BR_REPLY WNOHANG=alive',
                    'finish=BR_REPLY server_exit=0']
    if case in ('NESTED', 'THREAD_EXIT'):
        expected += ['NSpid verified; sender=local release=global reply=global', 'outer reaped namespace init']
    elif case == 'UNREGISTERED':
        expected = ['server exiting before registration', 'unregistered=BR_DEAD_REPLY server_exit=1']
    if T57['FALLBACK'] not in log or any(s in log for s in T57['FATAL']) or markers != expected:
        raise ValueError(f'{case}: Binder probe failed ({len(markers)} markers, '
                         f'guest check failed={"check failed" in markers})')
    releases = log.count('binder: release ')
    replies = log.count('binder: send failed reply for transaction ')
    if log.count(' t98_') != (2 if bits is not None else 0):
        raise ValueError(f'{case}: unexpected opener hint count')
    if case == 'UNREGISTERED':
        if releases or replies:
            raise ValueError('unexpected inflight Binder event without a registered server')
        return
    window = log.split('T70: server received', 1)[1].split('T70: inflight=', 1)[0]
    server = '' if bits is None else f' t98_ks2={bits[0]}'
    client = '' if bits is None else f' t98_vold={bits[1]}'
    release = re.search(r'binder: release (\d+):\1 transaction (\d+) in, still active' + server + '$', window, re.M)
    reply = re.search(r'binder: send failed reply for transaction (\d+) to (\d+):\2' + client + '$', window, re.M)
    if (releases != 1 or replies != 1 or not release or not reply or release.end() > reply.start()
            or release[2] != reply[1] or release[1] == reply[2]):
        raise ValueError(f'{case}: expected one ordered matched release/reply pair; saw {releases}/{replies}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('images', type=Path, nargs='+', help='trusted ACK Image.gz files')
    parser.add_argument('--headers', required=True, type=Path)
    parser.add_argument('--embedded-dtb', required=True, type=Path)
    parser.add_argument('--opener-test', choices=('control', 't98'),
                        help='also run the name matrix, expecting no hints (control) or the T98 bits')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='binder-virt-') as directory:
        tmp = Path(directory)
        for case, description, flags, bits in cases(args.opener_test):
            rd = T57['build_probe'](tmp, args.headers.resolve(), HERE / 'qemu-binder-init.c',
                                    ('dev', 'ipc', 'proc'), defines=(f'PROBE_CASE={case}', *flags))
            for image in args.images:
                blob = image.read_bytes()
                cmd = T57['prepare_image'](tmp, MACHINE, gzip.decompress(blob), rd, 0x51b00000,
                                           T57['T39']['LK'], args.embedded_dtb)
                serial = tmp / 'serial.log'
                serial.write_bytes(b'')
                timeout = 65 if 'EXPIRE_HINTS' in flags else 25
                subprocess.run(cmd, cwd=tmp, stdin=subprocess.DEVNULL, check=True, timeout=timeout)
                check(serial.read_text(errors='replace'), case, bits)
                print('PASS', hashlib.sha256(blob).hexdigest(), description, flush=True)


if __name__ == '__main__':
    main()
