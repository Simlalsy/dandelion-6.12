#!/usr/bin/env python3
"""Apply and test the LK display patch in a disposable directory, not in the kernel tree."""
import argparse
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = Path('drivers/misc/bringup_fdt_override.c')
PATCH = ROOT / 'patches/t95-xinli-lk-match.patch'


def run(cmd, **kwargs):
    return subprocess.run(cmd, check=True, timeout=40, stdout=subprocess.PIPE, **kwargs).stdout


def compile_arm(tree, work, src, fbdev):
    obj = work / f'override-{fbdev}.o'
    includes = ['arch/arm64/include', 'arch/arm64/include/generated', 'include',
                'arch/arm64/include/uapi', 'arch/arm64/include/generated/uapi',
                'include/uapi', 'include/generated/uapi', 'drivers/misc']
    opts = ['clang', '--target=aarch64-linux-gnu', '-nostdinc', '-D__KERNEL__', '-std=gnu11',
            '-mgeneral-regs-only', '-fno-PIE', '-fno-strict-aliasing', '-Os', '-Werror',
            '-Wno-gnu', '-Wno-address-of-packed-member', '-DKBUILD_MODNAME="bringup_fdt_override"',
            '-DKBUILD_MODFILE="drivers/misc/bringup_fdt_override"', '-D__KBUILD_MODNAME=kmod_bringup_fdt_override']
    for folder in includes:
        opts.extend(['-I', tree / folder])
    for header in ('compiler-version.h', 'kconfig.h', 'compiler_types.h'):
        opts.extend(['-include', tree / 'include/linux' / header])
    if not fbdev:
        header = work / 'no-fbdev.h'
        header.write_text('#undef CONFIG_DRM_FBDEV_EMULATION\n')
        opts.extend(['-include', header])
    run([*opts, '-c', src, '-o', obj], cwd=work)
    assert (b'xiaomi,xinli-fps-x100' in obj.read_bytes()) == (not fbdev)


def check(work, tree, saved):
    src = work / SOURCE
    src.parent.mkdir(parents=True)
    baseline = ROOT / 'patches' / SOURCE.name
    assert baseline.read_bytes() == (tree / SOURCE).read_bytes()
    shutil.copyfile(baseline, src)
    run(['patch', '-p1', '--fuzz=0', '--batch', '--forward', '-i', PATCH], cwd=work)
    (work / 'override.inc').write_text(''.join(line for line in src.read_text().splitlines(True)
                                               if not line.startswith('#include')))
    lib = tree / 'scripts/dtc/libfdt'
    sources = [lib / f'{name}.c' for name in ('fdt', 'fdt_ro', 'fdt_rw', 'fdt_sw', 'fdt_wip', 'fdt_empty_tree')]
    tag = struct.pack('<QIII', 4096, 1, 6070, 0xfb0000) + b'nt36525b_vdo_hdp_boe_xinli_drv\0\0'
    cases = [('ok', tag, 6070), ('ok', tag[:12] + struct.pack('<I', 6089) + tag[16:], 6089)]
    for case in ('bad_board', 'bad_lk', 'standalone', 'unit', 'other_board', 'no_live_chosen', 'live_unit'):
        cases.append((case, tag, 0))
    for bad in (b'', tag[:-1], tag + b'\0', bytes(8) + tag[8:],
                struct.pack('>QIII', 4096, 1, 6070, 0xfb0000) + tag[20:]):
        cases.append(('ok', bad, 0))
    for i in (0, 8, 12, 16, 20, 49, 50, 51):
        bad = bytearray(tag)
        bad[i] ^= 1
        cases.append(('ok', bad, 0))
    if saved:
        with (ROOT / 'out/t93-lk-display/videolfb').open('rb') as f:
            raw = f.read(53)
        packed = run(['fdtget', '-t', 'bx', ROOT / 'out/lk-fdt.dtb', '/chosen', 'atag,videolfb'],
                     stderr=subprocess.DEVNULL)
        for value in (raw, bytes(int(x, 16) for x in packed.split())):
            assert len(value) == 52
            fps = struct.unpack_from('<I', value, 12)[0]
            assert fps in (6070, 6089)
            cases.append(('ok', value, fps))
    for fbdev in (1, 0):
        compile_arm(tree, work, src, fbdev)
        exe = work / 'test'
        run(['gcc', '-O1', '-std=gnu11', '-Wall', '-Werror', '-I', work, '-I', lib,
             f'-DCONFIG_DRM_FBDEV_EMULATION={fbdev}', Path(__file__).with_suffix('.c').resolve(),
             *sources, '-o', exe], cwd=work)
        for index, (case, value, expected) in enumerate(cases):
            result = int(run([exe, case], input=value, cwd=work))
            if result != (0 if fbdev else expected):
                raise SystemExit(f'FAIL fbdev={fbdev} case={index}')
        print(f'PASS arm64 object and {len(cases)} cases fbdev={fbdev}', flush=True)
    if saved:
        print('Saved tag rates (T93, LK DTB):', cases[-2][2], cases[-1][2])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('tree', type=Path, help='prepared T94 ARM64 control tree')
    parser.add_argument('--saved', action='store_true', help='also check the two local display tags')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='xinli-lk-') as directory:
        check(Path(directory), args.tree.resolve(), args.saved)
