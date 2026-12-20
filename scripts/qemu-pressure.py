#!/usr/bin/env python3
"""Compare global PSI and cgroup v1/v2 interfaces under diskless arm64 virt."""
import argparse
import gzip
import hashlib
from pathlib import Path
import runpy
import subprocess as sp
import sys
import tempfile

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
T57 = runpy.run_path(str(HERE / 'qemu-t57.py'))
MACHINE = ['qemu-system-aarch64', '-accel', 'tcg', '-cpu', 'cortex-a53', '-smp', '1',
           '-m', '512M', '-display', 'none', '-nic', 'none', '-no-reboot']


def run(tmp, dtb, image, ramdisk, params, legacy, global_psi, group_psi):
    cmd = T57['prepare_image'](tmp, MACHINE, image, ramdisk, 0x51b00000,
                               T57['T39']['LK'] + ' ' + params, dtb)
    serial = tmp / 'serial.log'
    serial.write_bytes(b'')
    sp.run(cmd, cwd=tmp, stdin=sp.DEVNULL, check=True, timeout=25)
    log = serial.read_text(errors='replace')
    events = {line.partition('T66: ')[2] for line in log.splitlines() if 'T66: ' in line}
    expected = {'global=some+full duplicate=busy' if global_psi else 'global=absent',
                'cpuset=cpus+mems+tasks' if legacy else 'cpuset=ENODEV',
                'memory=usage+eventfd' if legacy else 'memory=EINVAL',
                'v2=readable' if group_psi else 'v2=absent', 'schedtune=EINVAL', 'done'}
    if (T57['FALLBACK'] not in log or any(f in log for f in T57['FATAL']) or events != expected
            or ('Disabling pressure control group feature' in log) != (global_psi and 'cgroup_disable=pressure' in params)):
        details = [line for line in log.splitlines() if 'T66:' in line or 'pressure' in line
                   or 'cgroup' in line or any(f in line for f in T57['FATAL'])]
        raise ValueError(f'{params}: missing={expected - events}, unexpected={events - expected}\n'
                         + '\n'.join((details or log.splitlines())[-20:]))
    print('PASS', params or '(defaults)', ', '.join(sorted(events)), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('baseline', type=Path, help='trusted Image.gz without PSI or legacy controllers')
    parser.add_argument('fixed', type=Path, help='trusted Image.gz with PSI, MEMCG_V1 and CPUSETS_V1')
    parser.add_argument('--embedded-dtb', type=Path, required=True)
    parser.add_argument('--headers', type=Path, required=True, help='exported arm64 UAPI headers')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='pressure-virt-') as directory:
        tmp = Path(directory)
        rd = T57['build_probe'](tmp, args.headers.resolve(), HERE / 'qemu-pressure-init.c',
                                ('dev', 'proc', 'cpuset', 'memory', 'stune', 'v2'))
        for kernel, legacy in ((args.baseline, False), (args.fixed, True)):
            blob = kernel.read_bytes()
            print(kernel.name, hashlib.sha256(blob).hexdigest(), flush=True)
            image = gzip.decompress(blob)
            run(tmp, args.embedded_dtb, image, rd, 'cgroup_disable=pressure', legacy, legacy, False)
            if legacy:
                run(tmp, args.embedded_dtb, image, rd, '', True, True, True)
                run(tmp, args.embedded_dtb, image, rd, 'psi=0', True, False, False)


if __name__ == '__main__':
    main()
