#!/usr/bin/env python3
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import subprocess

HERE = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser(description='Cross-build the offline gralloc and display clients (NDK r29).')
    parser.add_argument('--ndk-bin', type=Path, required=True)
    parser.add_argument('--headers', type=Path, required=True, action='append')
    parser.add_argument('--adapter', type=Path, help='Optional matching Bliss ARM64 libhwc2onfbadapter.so')
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    headers = [p.resolve(strict=True) for p in args.headers]
    index = json.loads((HERE / 'headers.json').read_text())
    for name, entry in index.items():
        if not args.adapter and ('hwcomposer' in name or name.startswith('hwc2onfbadapter/')):
            continue
        if Path(name).is_absolute() or '..' in Path(name).parts:
            parser.error('invalid header path')
        path = next((d / name for d in headers if (d / name).is_file()), None)
        if not path or sha256(path.read_bytes()).hexdigest() != entry['sha256']:
            parser.error(f'missing or mismatched {name}: {entry["url"]}')
    if args.adapter:
        expected = json.loads((HERE / 'results.json').read_text())['T162']['adapter_sha256']
        if sha256(args.adapter.read_bytes()).hexdigest() != expected:
            parser.error('not the recorded Bliss adapter')
    suffix = '.exe' if os.name == 'nt' else ''
    clang = args.ndk_bin.resolve(strict=True) / ('clang' + suffix)
    flags = ['-O2', '-Wall', '-Wextra', '-Werror', '-fstack-protector-strong', '-D_FORTIFY_SOURCE=2',
             '-Wl,--no-undefined,-z,relro,-z,now', *[f'-I{p}' for p in headers]]
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    for abi, target, bits in [('arm64-v8a', 'aarch64-linux-android33', 64),
                              ('armeabi-v7a', 'armv7a-linux-androideabi33', 32)]:
        folder = out / abi
        folder.mkdir()
        common = [clang, '--target=' + target, '-std=gnu11', '-fvisibility=hidden', '-fno-common', '-Wformat=2',
                  '-ffunction-sections', '-fdata-sections', '-Wl,--gc-sections,--build-id=sha1', *flags,
                  'linear.c', 'panel.c', 'fbdev.c', 'fb_format.c']
        subprocess.run([*common, '-fPIC', '-shared', '-Wl,-soname,gralloc.dandelion.so',
                        '-o', folder / 'gralloc.dandelion.so'], cwd=HERE, check=True)
        subprocess.run([*common, '-static', 'test.c', '-o', out / f'test{bits}'], cwd=HERE, check=True)
    if args.adapter:
        subprocess.run([clang.with_name('clang++' + suffix), '--target=aarch64-linux-android33', '-std=c++17',
                        '-fPIE', '-pie', '-fno-exceptions', '-fno-rtti', '-nostdlib++', *flags, 'client.cpp',
                        args.adapter.resolve(), '-ldl', '-o', out / 'client'], cwd=HERE, check=True)


if __name__ == '__main__':
    main()
