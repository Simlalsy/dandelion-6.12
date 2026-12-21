#!/usr/bin/env python3
"""Exercise the trusted system heap attachment copy on synthetic compound pages."""
import argparse
from pathlib import Path
import subprocess as sp
import tempfile

SHIM = r'''
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PAGE_SIZE (1UL << PAGE_SHIFT)
#define round_down(n, m) ((n) & ~((m) - 1))
#define ERR_PTR(x) ((void *)(intptr_t)(x))
#define min_t(t, x, y) ((t)(x) < (t)(y) ? (t)(x) : (t)(y))
#define check_add_overflow(x, y, z) __builtin_add_overflow(x, y, z)
#define kzalloc(n, g) (failure == 1 ? NULL : calloc(1, n))
#define kfree(p) free(p)
#define dma_max_mapping_size(d) ((d)->limit)
#define nth_page(p, n) ((p) + (n))
#define sg_page(s) ((s)->page)
#define sg_next(s) ((s)->next)
#define for_each_sgtable_sg(t, s, i) for ((i)=0, (s)=(t)->sgl; (i)<(t)->orig_nents; (i)++, (s)=sg_next(s))
struct device { size_t limit; };
struct page { unsigned int id; };
struct scatterlist { struct page *page; unsigned int length, offset; struct scatterlist *next; };
struct sg_table { struct scatterlist *sgl; unsigned int orig_nents; };
static int failure;
static int sg_alloc_table(struct sg_table *t, unsigned int n, int g)
{
    if (failure == 2) return -ENOMEM;
    assert(n && n < 4096);
    t->orig_nents = n;
    t->sgl = calloc(2 * n, sizeof(*t->sgl));
    for (unsigned i = 1; i < n; i++) t->sgl[2*i-2].next = &t->sgl[2*i];
    return 0;
}
#define GFP_KERNEL 0
static void sg_set_page(struct scatterlist *s, struct page *p, unsigned len, unsigned off)
{
    assert(s && p && !s->page && len && !(len % PAGE_SIZE) && !off);
    s->page = p; s->length = len; s->offset = off;
}
'''

TEST = r'''
static void check_copy(struct sg_table *orig, struct sg_table *copy, size_t limit)
{
    assert(copy != orig && copy->sgl != orig->sgl);
    struct scatterlist *next = copy->sgl, *sg;
    unsigned i, n = 0;
    for_each_sgtable_sg(orig, sg, i) {
        size_t done = 0;
        while (done < sg->length) {
            assert(next && !next->offset && next->length <= limit);
            assert(next->page == sg->page + done / PAGE_SIZE);
            done += next->length;
            next = sg_next(next);
            n++;
        }
        assert(done == sg->length);
    }
    assert(!next && n == copy->orig_nents);
}
static void release(struct sg_table *copy) { free(copy->sgl); free(copy); }
int main(void)
{
    static struct page pages[4096];
    struct scatterlist sg[4] = {
        {pages + 3000, 1 << 20, 0, &sg[2]}, {pages, PAGE_SIZE, 0, &sg[3]},
        {pages + 123, 1 << 16, 0, &sg[1]}, {pages + 500, 1 << 20, 0, NULL}};
    struct sg_table orig = {sg, 4};
    struct scatterlist saved[4];
    memcpy(saved, sg, sizeof(sg));
    struct device full = {SIZE_MAX}, dev = {PAGE_SIZE - 1};
    assert(dup_sg_table(&orig, &dev) == ERR_PTR(-E2BIG));
    struct sg_table *direct = dup_sg_table(&orig, &full);
    assert(direct->orig_nents == 4);
    for (size_t i = 1; i <= (1UL << 20) / PAGE_SIZE; i++) {
        dev.limit = i * PAGE_SIZE + 37;
        struct sg_table *copy = dup_sg_table(&orig, &dev);
        check_copy(&orig, copy, dev.limit);
        check_copy(&orig, direct, full.limit);
        assert(!memcmp(sg, saved, sizeof(sg)));
        release(copy);
    }
    dev.limit = 256 * 1024;
    struct sg_table *copy = dup_sg_table(&orig, &dev);
    assert(copy->orig_nents == 10);
    check_copy(&orig, copy, dev.limit);
    release(copy);
    release(direct);
    for (failure = 1; failure <= 2; failure++)
        assert(dup_sg_table(&orig, &dev) == ERR_PTR(-ENOMEM));
    assert(!memcmp(sg, saved, sizeof(sg)));
    printf("PASS page=%lu: %lu limits, two importers, ownership, tail, allocation failure\n",
           PAGE_SIZE, (1UL << 20) / PAGE_SIZE);
    return 0;
}
'''


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('kernel', type=Path, help='trusted ACK with the T84 patch')
    text = (cli.parse_args().kernel / 'drivers/dma-buf/heaps/system_heap.c').read_text()
    start = text.index('static struct sg_table *dup_sg_table(')
    code = text[start:text.index('\n}', start) + 2]
    with tempfile.TemporaryDirectory(prefix='heap-limits-') as wd:
        exe = Path(wd) / 'test'
        for shift in (12, 14, 16):
            sp.run(['gcc', '-std=gnu11', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
                    '-no-pie', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                    f'-DPAGE_SHIFT={shift}', '-x', 'c', '-', '-o', exe],
                   input='\n'.join((SHIM, code, TEST)), text=True, check=True, timeout=25)
            sp.run([exe], check=True, timeout=10)


if __name__ == '__main__':
    main()
