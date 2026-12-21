#!/usr/bin/env python3
"""Compile a trusted MT6765 I2C transfer path against a host-only MMIO/DMA model."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile


def block(source, declaration, end):
    start = source.index('\n' + declaration) + 1
    return source[start:source.index(end, start) + len(end)] + '\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('kernel', type=Path, help='trusted local kernel tree with MT6765 I2C support')
    args = parser.parse_args()
    path = args.kernel.resolve() / 'drivers/i2c/busses/i2c-mt65xx.c'
    source = path.read_text()
    if 'static const struct mtk_i2c_compatible mt6765_compat =' not in source:
        parser.error('MT6765 I2C support is missing from i2c-mt65xx.c')
    definitions = (args.kernel / 'include/linux/soc/mediatek/mtk_sip_svc.h').read_text()
    command, = re.findall(r'^#define MTK_SIP_I2C_CONTROL\s+MTK_SIP_SMC_CMD\(0x[\da-fA-F]+\)$',
                          definitions, re.MULTILINE)
    types = [command + '\n', *re.findall(r'^#define (?:I2C_|MAX_).*\n', source, re.MULTILINE)]
    types.extend(block(source, decl, '\n};') for decl in (
        'enum i2c_mt65xx_clks {', 'enum DMA_REGS_OFFSET {', 'enum mtk_trans_op {',
        'enum I2C_REGS_OFFSET {', 'static const u16 mt_i2c_regs_mt6765[] = {',
        'struct mtk_i2c_compatible {', 'struct mtk_i2c_ac_timing {', 'struct mtk_i2c {',
        'static const struct i2c_adapter_quirks mt6765_i2c_quirks = {',
        'static const struct mtk_i2c_compatible mt6765_compat = {'))
    functions = [block(source, decl, '\n}') for decl in (
        'static u16 mtk_i2c_readw_bank(', 'static void mtk_i2c_writew_bank(',
        'static u16 mtk_i2c_readw(', 'static void mtk_i2c_writew(',
        'static u8 mtk_i2c_readb(', 'static void mtk_i2c_writeb(',
        'static u16 mtk_i2c_irq_mask(', 'static void mtk_i2c_start(',
        'static int mtk_i2c_transfer_error(', 'static void mtk_i2c_configure(',
        'static void mtk_i2c_reset_dma(', 'static void mtk_i2c_init_hw(',
        'static void mtk_i2c_recover(', 'static int mtk_i2c_do_transfer(',
        'static irqreturn_t mtk_i2c_irq(', 'static int mtk_i2c_parse_dt(',
        'static int mtk_i2c_mt6765_counts(', 'static int mtk_i2c_set_speed_mt6765(',
        'static int mtk_i2c_enable_channel(', 'static int mtk_i2c_prepare_hw(',
        'static int mtk_i2c_suspend_noirq(', 'static int mtk_i2c_resume_noirq(')]
    test = Path(__file__).with_suffix('.c').resolve()
    with tempfile.TemporaryDirectory(prefix='mt6765-transfer-') as tmp:
        work = Path(tmp)
        (work / 'types.inc').write_text(''.join(types))
        (work / 'transfer.inc').write_text(''.join(functions))
        exe = work / 'test'
        subprocess.run(['gcc', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
                        '-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-fno-omit-frame-pointer', '-fno-pie', '-no-pie', '-I', work, test, '-o', exe],
                       cwd=work, check=True, timeout=30)
        env = dict(os.environ, ASAN_OPTIONS='detect_leaks=1:halt_on_error=1', UBSAN_OPTIONS='halt_on_error=1')
        raise SystemExit(subprocess.run([exe], env=env, cwd=work, timeout=10).returncode)


if __name__ == '__main__':
    main()
