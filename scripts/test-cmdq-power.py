#!/usr/bin/env python3
"""Compile the ACK CMDQ IRQ and clock paths against an in-memory PM model."""
import argparse
from pathlib import Path
import subprocess as sp
import tempfile


def span(text, first, stop):
    start = text.index(first)
    return text[start:text.index(stop, start)]


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('kernel', type=Path, help='trusted T81 ACK source tree')
    root = cli.parse_args().kernel
    source = (root / 'drivers/mailbox/mtk-cmdq-mailbox.c').read_text()
    header = (root / 'include/linux/mailbox/mtk-cmdq-mailbox.h').read_text()
    types = [span(header, '#define CMDQ_MAX_EVENT', '\n'),
             span(source, '#define CMDQ_MBOX_AUTOSUSPEND_DELAY_MS', 'static inline u32 cmdq_convert_gce_addr(')]
    code = [span(source, 'static void cmdq_gctl_value_toggle(', 'static int cmdq_thread_suspend('),
            span(source, 'static int cmdq_init(', 'static int cmdq_thread_reset('),
            span(source, 'static irqreturn_t cmdq_irq_handler(', 'static int cmdq_mbox_send_data('),
            span(source, 'static int cmdq_probe(', 'static const struct dev_pm_ops cmdq_pm_ops')]
    with tempfile.TemporaryDirectory(prefix='gce-pm-') as tmp:
        wd = Path(tmp)
        (wd / 'types.inc').write_text('\n'.join(types))
        (wd / 'driver.inc').write_text('\n'.join(code))
        for pm in ('1', '0'):
            exe = wd / 'test'
            sp.run(['gcc', '-std=gnu11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                    '-Wno-unused-parameter', '-Wno-sign-compare', '-fno-omit-frame-pointer', '-no-pie',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-DCONFIG_PM=' + pm,
                    '-I', wd, Path(__file__).resolve().with_suffix('.c'), '-o', exe],
                   cwd=wd, check=True, timeout=30)
            sp.run([exe], cwd=wd, check=True, timeout=10)


if __name__ == '__main__':
    main()
