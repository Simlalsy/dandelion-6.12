#!/usr/bin/env python3
"""Run trusted ACK CMDQ functions against a host-only controller model."""
import argparse
from pathlib import Path
import subprocess as sp
import tempfile


def span(text, first, stop):
    start = text.index(first)
    return text[start:text.index(stop, start)]


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('kernel', type=Path, help='trusted source tree with the tc63 DRM patch')
    root = cli.parse_args().kernel
    source = (root / 'drivers/mailbox/mtk-cmdq-mailbox.c').read_text()
    header = (root / 'include/linux/mailbox/mtk-cmdq-mailbox.h').read_text()
    core = (root / 'include/linux/mailbox_controller.h').read_text()
    types = [span(core, '#define MBOX_NO_MSG', '\n'), span(header, '#define CMDQ_INST_SIZE', '\n'),
             span(header, 'struct cmdq_cb_data {', 'int cmdq_mbox_send('),
             span(source, '#define CMDQ_MBOX_AUTOSUSPEND_DELAY_MS', 'u8 cmdq_get_shift_pa(')]
    resume = source.index('static void cmdq_thread_resume(')
    functions = [span(source, 'static int cmdq_thread_suspend(', 'static void cmdq_thread_resume('),
                 source[resume:source.index('\n}', resume) + 2],
                 span(source, 'static int cmdq_thread_reset(', 'static irqreturn_t cmdq_irq_handler('),
                 span(source, 'static int cmdq_mbox_send_data(', 'static int cmdq_mbox_startup('),
                 span(source, 'static int cmdq_mbox_startup(', 'static const struct mbox_chan_ops')]
    project = Path(__file__).resolve().with_suffix('.c')
    with tempfile.TemporaryDirectory(prefix='cmdq-host-') as tmp:
        wd = Path(tmp)
        (wd / 'types.inc').write_text('\n'.join(types))
        (wd / 'driver.inc').write_text('\n'.join(functions))
        exe = wd / 'check'
        sp.run(['gcc', '-std=gnu11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                '-Wno-unused-parameter', '-fno-omit-frame-pointer', '-no-pie',
                '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-I', wd, project, '-o', exe],
               cwd=wd, check=True, timeout=35)
        raise SystemExit(sp.run([exe], cwd=wd, timeout=15).returncode)


if __name__ == '__main__':
    main()
