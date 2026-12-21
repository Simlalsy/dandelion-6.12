#!/usr/bin/env python3
"""Check trusted ACK and Blossom TEEI headers using ACK's exported UAPI, without running code."""
import argparse
from pathlib import Path
import re
import subprocess


def kernel_types(vendor):
    header = (vendor / 'common/include/tee_drv.h').read_text()
    start = header.index('struct tee_param_memref {')
    end = header.index('\n};', header.index('struct tee_param {', start)) + 3
    core = (vendor / 'tee/tee_core.c').read_text()
    stride = next(line for line in core.splitlines() if line.startswith('#define TEE_IOCTL_PARAM_SIZE('))
    return '\n'.join(('typedef __SIZE_TYPE__ size_t;', 'typedef unsigned long long u64;',
                      header[start:end], stride))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('ack', type=Path, help='trusted ACK kernel root with usr/include')
    parser.add_argument('blossom', type=Path, help='trusted Blossom kernel root')
    args = parser.parse_args()
    uapi = args.ack.resolve() / 'usr/include'
    if not (uapi / 'linux/ioctl.h').is_file():
        parser.error('ACK exported UAPI missing from usr/include')
    checks = Path(__file__).with_suffix('.c').read_text()
    for label, root in [('ACK', args.ack), ('Blossom', args.blossom)]:
        vendor = root.resolve() / 'drivers/tee/teei/300'
        try:
            source = kernel_types(vendor) + '\n#line 1 "test-teei-abi.c"\n' + checks
        except (OSError, ValueError, StopIteration):
            parser.error(f'{label}: cannot extract TEEI parameter types or size macro')
        for target, width in [('aarch64-linux-gnu', 8), ('armv7a-linux-gnueabihf', 4)]:
            result = subprocess.run(['clang', '--target=' + target, '-std=gnu11', '-Wall', '-Wextra',
                                     '-Werror', '-ffreestanding', '-fsyntax-only', '-nostdinc',
                                     '-isystem', uapi, '-I', vendor / 'common/include',
                                     f'-DEXPECTED_PTR={width}', '-x', 'c', '-'],
                                    input=source, text=True, capture_output=True, timeout=15)
            if result.returncode:
                line = re.search(r'^test-teei-abi\.c:(\d+):\d+: error:', result.stderr, re.MULTILINE)
                where = f' at test-teei-abi.c:{line[1]}' if line else ' in driver headers or toolchain'
                raise SystemExit(f'FAIL {label} {target}: ABI compile check{where}')
            print(f'PASS {label} {target}: ioctl codes, layouts, offsets and parameter stride')


if __name__ == '__main__':
    main()
