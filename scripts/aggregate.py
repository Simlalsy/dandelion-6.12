#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Aggregate ACK 6.12 scan results per compatible string from mt6765.dts."""
import json
import re
import collections
import sys

sys.stdout.reconfigure(encoding='utf-8')
BASE = r'E:\dandelion-6.12\scripts'
LINE_RE = re.compile(r'^(.*?):(\d+):(.*)$')
Q_RE = re.compile(r'"([^"]*)"')

uniq = json.load(open(BASE + r'\compat_uniq.json', encoding='utf-8'))
nodes = json.load(open(BASE + r'\compat_nodes.json', encoding='utf-8'))


def parse_raw(fn):
    """returns list of (file, lineno, text)"""
    out = []
    try:
        with open(fn, encoding='utf-8', errors='replace') as f:
            for line in f:
                m = LINE_RE.match(line.rstrip('\n'))
                if m:
                    out.append((m.group(1), int(m.group(2)), m.group(3)))
    except FileNotFoundError:
        pass
    return out


raw_c = parse_raw(BASE + r'\raw_compat_c.txt')       # .compatible = "x"
raw_sf = parse_raw(BASE + r'\raw_shortform_c.txt')   # { "x", ...
raw_any = parse_raw(BASE + r'\raw_any_c.txt')        # any quoted string in key dirs
raw_bind = parse_raw(BASE + r'\raw_bindings.txt')    # bindings yaml

match = collections.defaultdict(set)      # compatible -> files (real id table)
shortform = collections.defaultdict(set)
anywhere = collections.defaultdict(set)
binding = collections.defaultdict(set)

for fp, ln, txt in raw_c:
    for s in Q_RE.findall(txt):
        match[s].add(fp)
for fp, ln, txt in raw_sf:
    for s in Q_RE.findall(txt):
        shortform[s].add(fp)
for fp, ln, txt in raw_any:
    for s in Q_RE.findall(txt):
        anywhere[s].add(fp)
for fp, ln, txt in raw_bind:
    for s in Q_RE.findall(txt):
        binding[s].add(fp)

# how many mt6765-ish strings does each driver dir have (family evidence)
mt6765_files = sorted({fp for fp, ln, txt in raw_any if 'mt6765' in txt})

res = {}
for c in uniq:
    res[c] = {
        'match': sorted(match.get(c, ())),
        'shortform': sorted(shortform.get(c, ())),
        'anywhere': sorted(anywhere.get(c, ())),
        'binding': sorted(binding.get(c, ())),
    }

with open(BASE + r'\agg.json', 'w', encoding='utf-8') as f:
    json.dump(res, f, indent=1, ensure_ascii=False)

direct = [c for c in uniq if res[c]['match'] or res[c]['shortform']]
semi = [c for c in uniq if c not in direct and res[c]['anywhere']]
none = [c for c in uniq if c not in direct and c not in semi]
print('EXACT_IN_ID_TABLE   = %d' % len(direct))
print('IN_DRIVER_SRC_ONLY  = %d' % len(semi))
print('NOT_FOUND_IN_DRIVER = %d' % len(none))
print()
print('### [A] EXACT — string present in an of_device_id / id table')
for c in direct:
    f = sorted(set(res[c]['match'] + res[c]['shortform']))
    print('%-46s %s' % (c, ', '.join(f[:3])))
print()
print('### [B] IN DRIVER SOURCE BUT NOT IN AN ID TABLE')
for c in semi:
    print('%-46s %s' % (c, ', '.join(res[c]['anywhere'][:4])))
print()
print('### [C] NOT FOUND IN ANY DRIVER')
for c in none:
    b = res[c]['binding']
    print('%-46s %s' % (c, ('binding: ' + b[0]) if b else '-'))
print()
print('### files that mention mt6765 in the mediatek driver dirs')
for f in mt6765_files:
    print(f)
