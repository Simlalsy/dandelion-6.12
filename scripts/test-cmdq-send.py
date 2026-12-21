#!/usr/bin/env python3
"""Check the direct CMDQ send path against a trusted ACK mailbox core."""
import argparse
from pathlib import Path
import re
import subprocess as sp
import tempfile

SHIM = r'''
#include <assert.h>
#include <errno.h>
#include <stdio.h>
struct mbox_chan { int lock; void *cl; unsigned int msg_count; void *active_req; };
struct cmdq_pkt { int result; };
static unsigned calls;
#define spin_lock_irqsave(l, f) do { assert(!*(l)); *(l) = 1; (f) = 7; } while (0)
#define spin_unlock_irqrestore(l, f) do { assert(*(l) && (f) == 7); *(l) = 0; } while (0)
static int cmdq_mbox_send_data(struct mbox_chan *chan, struct cmdq_pkt *pkt)
{
    assert(chan->lock);
    ++calls;
    return pkt->result;
}
'''

TEST = r'''
int main(void)
{
    struct cmdq_pkt packet = {0};
    void *states[] = {MBOX_NO_MSG, NULL, &packet};
    int returns[] = {0, -ENOMEM, -EAGAIN};
    int failed = 0;
    for (int open = 0; open < 2; ++open)
        for (unsigned queued = 0; queued < 2; ++queued)
            for (int state = 0; state < 3; ++state)
                for (int rc = 0; rc < 3; ++rc) {
                    struct mbox_chan c = {0, open ? &packet : NULL, queued, states[state]};
                    packet.result = returns[rc];
                    calls = 0;
                    int result = cmdq_mbox_send(&c, &packet);
                    int accepted = open && !queued && !state;
                    assert(!c.lock && c.active_req == states[state] && c.msg_count == queued);
                    if (result != (accepted ? packet.result : -EBUSY) || calls != (unsigned)accepted) {
                        ++failed;
                        printf("client=%d queue=%u active=%s send_rc=%d actual=%d calls=%u\n",
                               open, queued, state == 0 ? "idle" : state == 1 ? "null" : "packet",
                               packet.result, result, calls);
                    }
                }
    if (failed) return 1;
    puts("PASS CMDQ: 36 client, deferred queue, idle/NULL/active and return cases");
    return 0;
}
'''


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('kernel', type=Path, help='trusted kernel with the MT6765 DRM patches')
    root = cli.parse_args().kernel
    header = (root / 'include/linux/mailbox_controller.h').read_text()
    sentinel, = re.findall(r'^#define MBOX_NO_MSG\s+\(\(void \*\)-1\)$', header, re.M)
    core = (root / 'drivers/mailbox/mailbox.c').read_text()
    if 'chan->active_req = MBOX_NO_MSG;' not in core or 'chan->active_req != MBOX_NO_MSG' not in core:
        raise ValueError('different mailbox core contract')
    source = (root / 'drivers/mailbox/mtk-cmdq-mailbox.c').read_text()
    start = source.index('int cmdq_mbox_send(')
    body = source[start:source.index('\n}', start) + 2]
    with tempfile.TemporaryDirectory(prefix='cmdq-send-') as tmp:
        exe = Path(tmp) / 'check'
        sp.run(['gcc', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-O1', '-g', '-no-pie',
                '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-x', 'c', '-', '-o', exe],
               input='\n'.join([SHIM, sentinel, body, TEST]), text=True, check=True, timeout=30)
        raise SystemExit(sp.run([exe], timeout=10).returncode)


if __name__ == '__main__':
    main()
