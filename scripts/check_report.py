#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Sanity-check the report: table row counts, column consistency, size."""
import re
import sys
sys.stdout.reconfigure(encoding='utf-8')
p = r'E:\dandelion-6.12\docs\02-driver-gap.md'
txt = open(p, encoding='utf-8').read()
lines = txt.splitlines()
print('lines=%d chars=%d' % (len(lines), len(txt)))

tables = 0
rows_total = 0
cur_rows = 0
cur_cols = None
bad = []
for i, ln in enumerate(lines, 1):
    if ln.startswith('|'):
        n = ln.count('|')
        if set(ln.replace('|', '').replace('-', '').replace(':', '').strip()) == set():
            # separator row
            continue
        cur_rows += 1
        if cur_cols is None:
            cur_cols = n
        elif n != cur_cols:
            bad.append((i, n, cur_cols, ln[:60]))
    else:
        if cur_rows:
            tables += 1
            rows_total += max(0, cur_rows - 1)  # minus header
            cur_rows = 0
            cur_cols = None
if cur_rows:
    tables += 1
    rows_total += max(0, cur_rows - 1)

print('tables=%d data_rows=%d' % (tables, rows_total))
print('column mismatches:', len(bad))
for b in bad[:10]:
    print('  line %d: cols=%d expected=%d  %s' % b)

# count rows in the six main gap tables specifically
in_main = False
cnt = 0
for ln in lines:
    if ln.startswith('### 2.'):
        in_main = True
        continue
    if ln.startswith('## 3'):
        in_main = False
    if in_main and ln.startswith('|') and '---' not in ln:
        cnt += 1
print('rows inside section 2.x tables (incl. headers):', cnt)
