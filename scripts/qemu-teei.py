#!/usr/bin/env python3
"""Test normal-world TEEI dispatch in a diskless guest with a synthetic echo driver, not firmware."""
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
ENTRY = runpy.run_path(str(HERE / 'pack-miniuser-boot.py'))['newc_entry']
MACHINE = ['qemu-system-aarch64', '-accel', 'tcg', '-cpu', 'cortex-a53', '-smp', '2',
           '-m', '512M', '-display', 'none', '-nic', 'none', '-no-reboot', '-nodefaults']


def run(tmp, image, rd, dtb, abi, tag, baseline):
    boot = T57['T39']['LK'] + ' swiotlb=force'
    cmd = T57['prepare_image'](tmp, MACHINE, image, rd, 0x51b00000, boot, dtb)
    if tag:
        sp.run(['fdtput', 'virt.dtb', '/', 't89-echo-fixture'], cwd=tmp, check=True)
    serial = tmp / 'serial.log'
    serial.write_bytes(b'')
    try:
        sp.run(cmd, cwd=tmp, stdin=sp.DEVNULL, check=True, timeout=40)
    finally:
        log = serial.read_text(errors='replace')
        actual = [line.partition('T89: ')[2] for line in log.splitlines() if 'T89: ' in line]
        errors = (*T57['FATAL'], 'Unknown symbol', 'Call trace:', 'TEEI_BOOT_OK', 'TEEI load begin')
        faults = [message for message in errors if message in log]
        if 'reboot: Power down' not in log:
            print('Incomplete', abi, actual, faults, flush=True)
    offsets = ('offsets 1 and 2 alias first page' if baseline else 'offsets 1 and 2 distinct writable pages')
    cycle = ['echo registered', 'kernel clients both hostnames and temporary memrefs', offsets,
             'version hostname session invoke close mapped lifetime', 'contexts=4/4 sessions=4/4 invokes=3', 'unloaded']
    expected = [abi] + (cycle * 2 if tag else ['missing fixture refused'])
    if faults or actual != expected or T57['FALLBACK'] not in log or 'reboot: Power down' not in log:
        raise ValueError(f'{abi} tag={tag}: markers={actual} faults={faults}')
    print('BASELINE' if tag and baseline else 'PASS', abi,
          '; '.join(cycle) + ' x2' if tag else 'missing fixture refused', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('tree', type=Path, help='trusted built ACK with TEEI300, exported UAPI and module symbols')
    parser.add_argument('--embedded-dtb', type=Path, required=True)
    parser.add_argument('--baseline', action='store_true', help='require the old first-page alias instead of correct offsets')
    args = parser.parse_args()
    tree = args.tree.resolve()
    flags = {'CONFIG_ARM64_4K_PAGES=y', 'CONFIG_COMPAT=y', 'CONFIG_MODULES=y', 'CONFIG_MODULE_UNLOAD=y'}
    if not flags.issubset((tree / '.config').read_text().splitlines()):
        raise ValueError('incompatible guest configuration')
    blob = (tree / 'arch/arm64/boot/Image.gz').read_bytes()
    image = gzip.decompress(blob)
    print('Image.gz', hashlib.sha256(blob).hexdigest(), flush=True)
    with tempfile.TemporaryDirectory(prefix='teei-echo-virt-') as name:
        tmp = Path(name)
        include = 'drivers/tee/teei/300/common/include'
        ko = T57['compile_guest_module'](tmp, tree, HERE / 'qemu-teei-module.c', 't89echo',
                                          kbuild=f'ccflags-y += -I$(srctree)/{include}\n')
        for abi, compat in [('AArch64', None), ('ARMv7', tree / 'arch/arm64/include/generated')]:
            elf = tmp / 'probe-init'
            T57['compile_elf'](elf, tree / 'usr/include', HERE / 'qemu-teei-init.c',
                               compat_headers=compat, includes=(tree / include,))
            cpio = b''.join([ENTRY(1, 'dev', 0o040755, 2), ENTRY(2, 'sys', 0o040755, 2),
                             ENTRY(3, 'init', 0o100755, 1, elf.read_bytes()),
                             ENTRY(4, 't89echo.ko', 0o100400, 1, ko), ENTRY(0, 'TRAILER!!!', 0, 1)])
            rd = gzip.compress(cpio, mtime=0)
            for tag in (False, True):
                run(tmp, image, rd, args.embedded_dtb, abi, tag, args.baseline)


if __name__ == '__main__':
    main()
