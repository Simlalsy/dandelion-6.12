#!/usr/bin/env python3
"""Build a standalone display control DTB without modifying the kernel tree or boot image."""
import argparse
import hashlib
from pathlib import Path
import runpy
import subprocess as sp
import tempfile

HERE = Path(__file__).resolve().parent
DISPLAY = runpy.run_path(str(HERE / 'check-display-dtb.py'))
BOARD = Path('arch/arm64/boot/dts/mediatek/dandelion.dts')
PATCH = HERE.parent / 'patches/t79-dandelion-bias-disabled.patch'


def compile_dtb(tree, source):
    prefixes = tree / 'scripts/dtc/include-prefixes'
    mediatek = tree / BOARD.parent
    cpp = sp.run(['clang', '-E', '-nostdinc', '-I', prefixes, '-I', mediatek,
                  '-undef', '-D__DTS__', '-x', 'assembler-with-cpp', source],
                 capture_output=True, timeout=25)
    if cpp.returncode:
        raise ValueError('board preprocessing failed; check the trusted kernel tree')
    dtc = tree / 'scripts/dtc/dtc'
    flags = ['-Wno-' + name for name in ('unique_unit_address', 'unit_address_vs_reg',
             'avoid_unnecessary_addr_size', 'alias_paths', 'graph_child_address', 'simple_bus_reg')]
    result = sp.run([dtc, '-I', 'dts', '-O', 'dtb', '-b', '0', '-i', mediatek, '-i', prefixes, *flags],
                    input=cpp.stdout, capture_output=True, timeout=25)
    if result.returncode:
        raise ValueError('DTC could not compile the board')
    return result.stdout, result.stderr


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('kernel', type=Path, help='trusted built ACK tree with the T63 board, before T79')
    cli.add_argument('baseline', type=Path, help='known-good embedded T63 DTB')
    cli.add_argument('output', type=Path, help='new, standalone .dtb file')
    mode = cli.add_mutually_exclusive_group()
    mode.add_argument('--dma-control', action='store_true',
                      help='disable only the four display DMA consumers instead of adding the bias subtree')
    mode.add_argument('--xinli', action='store_true',
                      help='rebuild T94 first, then add the disabled Xinli panel, bias and SPI3 pins')
    args = cli.parse_args()
    kernel = args.kernel.resolve()
    control = args.dma_control or args.xinli
    patch = PATCH.with_name('t94-dandelion-display-dma-control.patch') if control else PATCH
    if args.output.suffix != '.dtb' or args.output.resolve().is_relative_to(kernel):
        cli.error('output must be a new .dtb outside the kernel source tree')
    with tempfile.TemporaryDirectory(prefix='bias-dtb-') as tmp:
        src = Path(tmp) / BOARD
        src.parent.mkdir(parents=True)
        src.write_bytes((kernel / BOARD).read_bytes())
        original, before = compile_dtb(kernel, src)
        if original != args.baseline.read_bytes():
            raise ValueError('rebuilt board differs from the pinned DTB')
        DISPLAY['check'](original)

        def patched(delta):
            sp.run(['git', 'apply', '--whitespace=error', '--include=' + str(BOARD), delta],
                   cwd=tmp, check=True, timeout=10)
            blob, after = compile_dtb(kernel, src)
            if before != after:
                raise ValueError('DTC diagnostics changed')
            return blob

        candidate = patched(patch)
        if control:
            DISPLAY['check_dma_control'](original, candidate)
            changes = 'only four display DMA consumers disabled'
            if args.xinli:
                t94 = candidate
                candidate = patched(PATCH.with_name('t95-dandelion-xinli-disabled.patch'))
                DISPLAY['check_xinli'](t94, candidate)
                changes = 'pinned T94 plus disabled Xinli, bias and SPI3 wiring'
        else:
            DISPLAY['check'](candidate, bias=True)
            changed = DISPLAY['nodes'](candidate)
            for key in ('outp', 'outn'):
                del changed[DISPLAY['BIAS'] + (key,)]
            del changed[DISPLAY['BIAS']]
            if changed != DISPLAY['nodes'](original):
                raise ValueError('unexpected changes outside the disabled regulator subtree')
            changes = 'disabled I2C6 and bias, unchanged original nodes'
        with args.output.open('xb') as dest:
            dest.write(candidate)
    print(f'PASS exact baseline, {changes};'
          f' DTC warnings={before.count(b"Warning (")}, bytes={len(candidate)},'
          f' sha256={hashlib.sha256(candidate).hexdigest()}')


if __name__ == '__main__':
    main()
