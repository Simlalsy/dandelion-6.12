#!/usr/bin/env python3
"""Build a guest-only GEM DMA fixture and exercise it in diskless arm64 QEMU."""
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


def module(tmp, tree):
    return T57['compile_guest_module'](tmp, tree, HERE / 'qemu-gem-dma-module.c', 't87gem')


def run(tmp, image, rd, dtb, tag, force, memory):
    large = memory == '6G'
    machine = MACHINE.copy()
    machine[machine.index('-m') + 1] = memory
    params = ' swiotlb=8192,force' if force else ''
    if large:
        params = ' swiotlb=32768,force' if force else ' swiotlb=32768'
    cmd = T57['prepare_image'](tmp, machine, image, rd, 0x51b00000, T57['T39']['LK'] + params, dtb)
    if large:
        reg = sp.check_output(['fdtget', '-tx', 'virt.dtb', '/memory@40000000', 'reg'], cwd=tmp)
        if reg.split() != [b'0', b'40000000', b'1', b'80000000']:
            raise ValueError('expected 6 GiB QEMU virt RAM')
    if tag:
        sp.run(['fdtput', 'virt.dtb', '/', 't87-gem-fixture'], cwd=tmp, check=True)
        if large:
            sp.run(['fdtput', 'virt.dtb', '/', 't87-check-high-pages'], cwd=tmp, check=True)
    serial = tmp / 'serial.log'
    serial.write_bytes(b'')
    sp.run(cmd, cwd=tmp, stdin=sp.DEVNULL, check=True, timeout=45)
    log = serial.read_text(errors='replace')
    errors = (*T57['FATAL'], '*ERROR*', 'swiotlb buffer is full', 'Unknown symbol', 'Call trace:')
    faults = [line for line in log.splitlines() if any(marker in line for marker in errors)]
    actual = [line.partition('T87: ')[2] for line in log.splitlines() if 'T87: ' in line]
    transfer = ['import device=overlay bytes=65536', 'import device=parent bytes=65536']
    if large:
        mapping = 'translated' if force else 'identity'
        transfer = [f'GEM DMA source=parent contiguous low pages=16 peer DMA={mapping}', transfer[0],
                    f'GEM DMA source=overlay contiguous low pages=16 peer DMA={mapping}', transfer[1]]
    cycle = ['parent and overlay registered', 'busy unload refused', *transfer,
             'two-way dumb mmap and re-export']
    cached = ['import device=overlay bytes=65536', 'cached imported']
    if large:
        cached.insert(0, 'system pages above DMA32=16')
        cycle += cached + ['system-uncached pages above DMA32=16',
                           'failed import detached and references restored',
                           'system pages above DMA32=16', 'import device=overlay bytes=65536',
                           *transfer, 'uncached bounce refused; cached retry imported; two-way dumb pixels verified']
    else:
        cycle += cached
        cycle += ['uncached bounce refused'] if force else ['import device=overlay bytes=65536', 'uncached imported']
    cycle += ['overlay reference restored', 'unloaded and nodes gone']
    expected = cycle * 2 if tag else ['missing fixture refused']
    bounced = log.count('Cannot map uncached system heap buffer for t87-scanout, as it requires SWIOTLB')
    if (faults or actual != expected or 'reboot: Power down' not in log or T57['FALLBACK'] not in log or
            (large and 'software IO TLB: mapped' not in log) or (params and params.strip() not in log.split()) or
            bounced != (2 if tag and (large or force) else 0)):
        raise ValueError(f'guest {memory=} {tag=} {params=}: markers={actual}, bounces={bounced}, faults={faults[:3]}')
    print('PASS GEM DMA fixture', memory, params.strip() or 'default', '; '.join(expected[:len(cycle)]),
          'x2' if tag else '', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('tree', type=Path, help='trusted, built ACK arm64 tree with T86, without VKMS')
    parser.add_argument('--embedded-dtb', type=Path, required=True)
    parser.add_argument('--memory', choices=['512M', '6G'], default='512M',
                        help='6G compares swiotlb=32768 with swiotlb=32768,force')
    args = parser.parse_args()
    tree = args.tree.resolve()
    config = (tree / '.config').read_text().splitlines()
    required = {'CONFIG_MODULES=y', 'CONFIG_MODULE_UNLOAD=y', 'CONFIG_DRM_GEM_DMA_HELPER=y',
                'CONFIG_DMABUF_HEAPS_SYSTEM=y', '# CONFIG_DRM_VKMS is not set'}
    if args.memory == '6G':
        required.update({'CONFIG_SWIOTLB=y', 'CONFIG_ZONE_DMA32=y', 'CONFIG_ARM64_4K_PAGES=y'})
    if not required.issubset(config):
        raise ValueError('incompatible guest kernel configuration')
    blob = (tree / 'arch/arm64/boot/Image.gz').read_bytes()
    image = gzip.decompress(blob)
    print('Image.gz', hashlib.sha256(blob).hexdigest(), flush=True)
    with tempfile.TemporaryDirectory(prefix='gem-dma-virt-') as name:
        tmp = Path(name)
        ko = module(tmp, tree)
        rd = T57['build_probe'](tmp, tree / 'usr/include', HERE / 'qemu-gem-dma-init.c',
                                ('dev', 'sys'), [('t87gem.ko', ko)])
        for tag, force in [(False, False), (True, False), (True, True)]:
            run(tmp, image, rd, args.embedded_dtb, tag, force, args.memory)


if __name__ == '__main__':
    main()
