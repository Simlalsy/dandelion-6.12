#!/usr/bin/env python3
"""Exercise the vendor forward-call cleanup paths with no real queue or firmware."""
import argparse
from pathlib import Path
import subprocess
import tempfile

SHIM = r'''
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { OK, ALLOC, WORK, QUEUE };
static int fault, locks, traces, jobs, queued, notified, waited;
struct completion { bool init; };
static struct completion *live;
#define KATRACE_BEGIN(name) assert(!traces++)
#define KATRACE_END(name) assert(traces-- == 1)
#define cpus_read_lock() assert(!locks++)
#define cpus_read_unlock() assert(locks-- == 1)
#define IMSG_ERROR(...) ((void)0)
#define kmalloc(n, flags) alloc(n)
#define add_work_entry(...) work()
#define add_nq_entry(kind, cmd, ptr, addr, size, spare) enqueue(cmd, ptr, addr, size)

static void *alloc(size_t n)
{
    assert(!live && n == sizeof(*live));
    if (fault == ALLOC) return NULL;
    live = malloc(n);
    assert(live);
    return live;
}
static void init_completion(struct completion *p) { assert(p == live); p->init = true; }
static void kfree(struct completion *p) { assert(p == live); free(p); live = NULL; }
static int work(void)
{
    assert(locks && live && live->init && !jobs++);
    return fault == WORK ? -ENOMEM : 0;
}
static int enqueue(unsigned long long cmd, unsigned long long ptr,
                   unsigned long long addr, unsigned long long size)
{
    assert(locks && jobs == 1 && (struct completion *)ptr == live && !queued++);
    assert(cmd == 1 && addr == 2 && size == 3);
    return fault == QUEUE ? -EIO : 0;
}
static void teei_notify_switch_fn(void) { assert(queued && !notified++); }
static void wait_for_completion(struct completion *p)
{
    assert(locks && p == live && notified && !waited++);
}
'''

CASES = r'''
int main(void)
{
    const int errors[] = { 0, -ENOMEM, -ENOMEM, -EIO };
    for (int i = 0; i < 4; ++i) {
        fault = i;
        jobs = queued = notified = waited = 0;
        int rc = teei_forward_call(1, 2, 3);
        assert(rc == errors[i] && !live);
        assert(jobs == (i != ALLOC) && queued == (i == OK || i == QUEUE));
        assert(notified == (i == OK) && waited == (i == OK));
        if (locks || traces) {
            printf("unbalanced case=%d locks=%d traces=%d\n", i, locks, traces);
            return 1;
        }
    }
    puts("PASS forward: success, allocation failure, work failure, queue failure");
    return 0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('kernel', type=Path, help='trusted ACK kernel source tree')
    args = parser.parse_args()
    path = args.kernel / 'drivers/tee/teei/300/tz_driver/teei_smc_call.c'
    source = path.read_text()
    start = source.index('int teei_forward_call(')
    body = source[start:source.index('\n}', start) + 2]
    with tempfile.TemporaryDirectory(prefix='teei-forward-') as tmp:
        exe = Path(tmp) / 'test'
        subprocess.run(['gcc', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-O1', '-g', '-no-pie',
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-x', 'c', '-', '-o', exe],
                       input=(SHIM + body + CASES).encode(), check=True, timeout=30)
        raise SystemExit(subprocess.run([exe], timeout=10).returncode)


if __name__ == '__main__':
    main()
