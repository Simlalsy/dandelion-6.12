#!/usr/bin/env python3
"""Run an eight-CPU diskless task-group probe using a trusted ARM64 Image.gz."""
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
MACHINE = ['qemu-system-aarch64', '-accel', 'tcg', '-cpu', 'cortex-a53', '-smp', '8',
           '-m', '512M', '-display', 'none', '-nic', 'none', '-no-reboot', '-nodefaults']
EVENTS = [
    'v1 root cpus=0-7 mems=0',
    'swappiness=180 root apps system',
    'cpus=0-7 foreground+boost/top-app, 0-3 background, 4-7 system-background, 2-7 restricted',
    'child affinity + execution CPU verified',
    'v2 frozen pending request silent 50ms',
    'v2 thawed reply received',
    'child reaped cpuacct usage increased v2 empty',
    'groups removed hierarchies unmounted',
]


def check(log):
    boot = [T57['FALLBACK'], 'psci: PSCIv', 'SMP: Total of 8 processors activated.',
            'CPU: All CPU(s) started at EL2', 'Disabling pressure control group feature',
            'reboot: Power down']
    missing = [marker for marker in boot if marker not in log]
    faults = [line for line in log.splitlines() if any(f in line for f in T57['FATAL'])]
    events = [line.partition('TaskGroups: ')[2] for line in log.splitlines() if 'TaskGroups: ' in line]
    if missing or faults or events != EVENTS:
        raise ValueError(f'missing={missing} faults={faults[:3]} events={events}')


def expired(signum, frame):
    raise TimeoutError('task-group probe exceeded 90 seconds')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path, help='trusted Image.gz with the board DTB')
    parser.add_argument('--headers', type=Path, required=True, help='exported ARM64 UAPI headers')
    parser.add_argument('--embedded-dtb', type=Path, required=True, help='exact board DTB in the image')
    args = parser.parse_args()
    signal.signal(signal.SIGALRM, expired)
    signal.alarm(90)
    blob = args.image.read_bytes()
    print(args.image.name, hashlib.sha256(blob).hexdigest(), flush=True)
    with tempfile.TemporaryDirectory(prefix='taskgroups-virt-') as directory:
        tmp = Path(directory)
        rd = T57['build_probe'](tmp, args.headers.resolve(), HERE / 'qemu-taskgroups-init.c',
                                ('dev', 'cpuset', 'memcg', 'acct', 'v2'))
        cmd = T57['prepare_image'](tmp, MACHINE, gzip.decompress(blob), rd, 0x51b00000,
                                   T57['T39']['LK'] + ' cgroup_disable=pressure', args.embedded_dtb)
        log = tmp / 'serial.log'
        try:
            sp.run(cmd, cwd=tmp, stdin=sp.DEVNULL, check=True, timeout=40)
        except sp.SubprocessError:
            if log.exists():
                print('\n'.join(log.read_text(errors='replace').splitlines()[-15:]), file=sys.stderr)
            raise
        check(log.read_text(errors='replace'))
    signal.alarm(0)
    print('PASS taskgroups: eight CPUs at EL2; ' + '; '.join(EVENTS))


if __name__ == '__main__':
    try:
        main()
    except (OSError, EOFError, ValueError, sp.SubprocessError) as exc:
        sys.exit(f'FAIL taskgroups: {exc}')
