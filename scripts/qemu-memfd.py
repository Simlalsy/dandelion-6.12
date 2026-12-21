#!/usr/bin/env python3
"""Check unprivileged memfd sharing and report the legacy ashmem gap on diskless ARM64 virt."""
import argparse
import gzip
import hashlib
from pathlib import Path
import runpy
import signal
import subprocess as sp
import sys
import tempfile

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
T57 = runpy.run_path(str(HERE / 'qemu-t57.py'))
MACHINE = ['qemu-system-aarch64', '-accel', 'tcg', '-cpu', 'cortex-a53', '-smp', '2',
           '-m', '512M', '-display', 'none', '-nic', 'none', '-nodefaults', '-no-reboot']
EVENTS = [
    'sender+receiver uid=gid=10000 caps=empty clone-before-create',
    'SCM_RIGHTS cloexec size=4225 seals=shrink+grow+future-write',
    'shrink grow write new-shared-rw=EPERM',
    'existing writer updated shared data; reader verified after both fd closes',
    'both mappings unmapped and children reaped',
]
GAP = '/dev/ashmem absent; ASHMEM_GET_SIZE on memfd=ENOTTY'


def check(log):
    events = [line.partition('Memfd: ')[2] for line in log.splitlines() if 'Memfd: ' in line]
    faults = [f for f in T57['FATAL'] if f in log]
    if (events != EVENTS + [GAP] or faults or T57['FALLBACK'] not in log or
            'reboot: Power down' not in log):
        raise ValueError(f'memfd or legacy baseline mismatch: events={events} faults={faults}')


def expired(signum, frame):
    raise TimeoutError('memfd test exceeded 90 seconds')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path, help='trusted ARM64 Image.gz without legacy ashmem')
    parser.add_argument('--headers', type=Path, required=True, help='exported ARM64 UAPI')
    parser.add_argument('--embedded-dtb', type=Path, required=True)
    args = parser.parse_args()
    signal.signal(signal.SIGALRM, expired)
    signal.alarm(90)
    blob = args.image.read_bytes()
    print(args.image.name, hashlib.sha256(blob).hexdigest(), flush=True)
    with tempfile.TemporaryDirectory(prefix='memfd-virt-') as name:
        tmp = Path(name)
        rd = T57['build_probe'](tmp, args.headers.resolve(), HERE / 'qemu-memfd-init.c', ('dev',))
        cmd = T57['prepare_image'](tmp, MACHINE, gzip.decompress(blob), rd, 0x51b00000,
                                   T57['T39']['LK'], args.embedded_dtb)
        sp.run(cmd, cwd=tmp, stdin=sp.DEVNULL, check=True, timeout=35)
        check((tmp / 'serial.log').read_text(errors='replace'))
    signal.alarm(0)
    print('PASS memfd:', '; '.join(EVENTS))
    print('GAP legacy ashmem:', GAP)


if __name__ == '__main__':
    try:
        main()
    except (OSError, EOFError, ValueError, sp.SubprocessError) as exc:
        sys.exit(f'FAIL memfd: {exc}')
