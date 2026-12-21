#!/usr/bin/env python3
"""Check ARM_V7S table allocation and 32-bit DMA in 6 GiB diskless QEMU, not MTK hardware."""
import argparse
import gzip
from hashlib import sha256
from pathlib import Path
import runpy
import subprocess as sp
import tempfile

HERE = Path(__file__).resolve().parent
T57 = runpy.run_path(str(HERE / 'qemu-t57.py'))
MACHINE = ['qemu-system-aarch64', '-accel', 'tcg', '-cpu', 'cortex-a53', '-smp', '2',
           '-m', '6G', '-display', 'none', '-nic', 'none', '-no-reboot', '-nodefaults']
REFUSAL = 'Cannot accommodate DMA translation for IOMMU page tables'


def run(tmp, image, rd, dtb, option, tagged=True):
    cmd = T57['prepare_image'](tmp, MACHINE, image, rd, 0x51b00000,
                               T57['T39']['LK'] + ' ' + option, dtb)
    if tagged:
        sp.run(['fdtput', 'virt.dtb', '/', 't94-pgtable-fixture'], cwd=tmp, check=True)
    serial = tmp / 'serial.log'
    serial.write_bytes(b'')
    sp.run(cmd, cwd=tmp, stdin=sp.DEVNULL, check=True, timeout=55)
    log = serial.read_text(errors='replace')
    actual = [s.partition('T94: ')[2] for s in log.splitlines() if 'T94: ' in s]
    force = option == 'swiotlb=force'
    low = 'translated' if force else 'direct'
    table = 'refused' if force else '4K and 64K high page round trips; freed'
    cycle = [f'low page {low} within 32-bit mask', 'high page translated within 32-bit mask',
             f'ARM_V7S {table}', 'unloaded']
    expected = cycle * 2 if tagged else ['missing fixture refused']
    errors = (*T57['FATAL'], 'Unknown symbol', 'Call trace:', 'swiotlb buffer is full',
              'Page table does not fit in PTE')
    faults = [marker for marker in errors if marker in log]
    if (actual != expected or faults or log.count(REFUSAL) != (2 if tagged and force else 0) or
            T57['FALLBACK'] not in log or 'reboot: Power down' not in log or
            'software IO TLB: mapped' not in log or (option and option not in log)):
        raise ValueError(f'{option=} {tagged=} markers={actual} faults={faults} refusals={log.count(REFUSAL)}')
    print('PASS', option or 'default', '; '.join(actual[:len(cycle)]), 'x2' if tagged else '', flush=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('tree', type=Path, help='trusted built ACK arm64 tree with exported UAPI')
    ap.add_argument('--embedded-dtb', required=True, type=Path)
    args = ap.parse_args()
    tree = args.tree.resolve()
    required = {'CONFIG_ARM64_4K_PAGES=y', 'CONFIG_MODULES=y', 'CONFIG_MODULE_UNLOAD=y',
                'CONFIG_ZONE_DMA32=y', 'CONFIG_SWIOTLB=y', 'CONFIG_IOMMU_IO_PGTABLE_ARMV7S=y'}
    if not required.issubset((tree / '.config').read_text().splitlines()):
        ap.error('incompatible guest kernel configuration')
    blob = (tree / 'arch/arm64/boot/Image.gz').read_bytes()
    print('Image.gz', sha256(blob).hexdigest(), flush=True)
    image = gzip.decompress(blob)
    with tempfile.TemporaryDirectory(prefix='mt6765-pgtable-') as directory:
        tmp = Path(directory)
        ko = T57['compile_guest_module'](tmp, tree, HERE / 'qemu-mt6765-pgtable-module.c', 't94pt')
        rd = T57['build_probe'](tmp, tree / 'usr/include', HERE / 'qemu-mt6765-pgtable-init.c',
                                ('dev', 'sys'), [('t94pt.ko', ko)])
        run(tmp, image, rd, args.embedded_dtb, '', tagged=False)
        for option in ('', 'swiotlb=force', 'swiotlb=32768'):
            run(tmp, image, rd, args.embedded_dtb, option)


if __name__ == '__main__':
    main()
