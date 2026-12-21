#!/usr/bin/env python3
"""Run ARMv7 and AArch64 Binder v8 clients and servers on the same diskless ACK guest."""
import argparse
import gzip
from pathlib import Path
import runpy
import tempfile

HERE = Path(__file__).resolve().parent
HEAPS = runpy.run_path(str(HERE / 'qemu-dma-heaps.py'))
ENTRY = runpy.run_path(str(HERE / 'pack-miniuser-boot.py'))['newc_entry']


def compile_pair(tmp, tree, device):
    headers = tree / 'usr/include'
    source = HERE / 'qemu-dma-heaps-init.c'
    flags = ('CROSS_ABI', f'BINDER_PATH="/ipc/{device}"')
    native, compat = tmp / 'aarch64', tmp / 'armv7'
    HEAPS['T57']['compile_elf'](native, headers, source, flags)
    HEAPS['T57']['compile_elf'](compat, headers, source, flags,
                               compat_headers=tree / 'arch/arm64/include/generated')
    return {'AArch64': native.read_bytes(), 'ARMv7': compat.read_bytes()}


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('image', type=Path)
    cli.add_argument('--tree', type=Path, required=True, help='built ACK tree with exported UAPI and ARM compat syscalls')
    cli.add_argument('--embedded-dtb', type=Path, required=True)
    args = cli.parse_args()
    with tempfile.TemporaryDirectory(prefix='binder-compat-virt-') as path:
        tmp = Path(path)
        for device in ('binder', 'hwbinder', 'vndbinder'):
            images = compile_pair(tmp, args.tree.resolve(), device)
            for client, server in [('ARMv7', 'AArch64'), ('AArch64', 'ARMv7'), ('ARMv7', 'ARMv7')]:
                cpio = b''.join([ENTRY(1, 'dev', 0o040755, 2), ENTRY(2, 'ipc', 0o040755, 2),
                                 ENTRY(3, 'init', 0o100755, 1, images[client]),
                                 ENTRY(4, 'peer', 0o100755, 1, images[server]),
                                 ENTRY(0, 'TRAILER!!!', 0, 1)])
                print('Checking', device, client, server, flush=True)
                HEAPS['run'](tmp, gzip.compress(cpio, mtime=0), args.image, args.embedded_dtb, False,
                             device != 'binder', (client, server))


if __name__ == '__main__':
    main()
