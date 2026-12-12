#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Show the 30 exact matches and the newly-surfaced strings after the parser fix."""
import json
import sys
sys.stdout.reconfigure(encoding='utf-8')
B = r'E:\dandelion-6.12\scripts'
a = json.load(open(B + r'\agg.json', encoding='utf-8'))
uniq = json.load(open(B + r'\compat_uniq.json', encoding='utf-8'))
ex = {k: v for k, v in a.items() if v['match'] or v['shortform']}
print('exact=%d' % len(ex))
for k in sorted(ex):
    f = sorted(set(ex[k]['match'] + ex[k]['shortform']))
    print('  %-46s %s' % (k, ', '.join(f[:2])))
print()
# strings that were not in the earlier 349 list
old = set(json.load(open(B + r'\uniq_old.json', encoding='utf-8'))) if False else None
new = [c for c in uniq if ',' in c and ('mt6765' in c or 'mt6758' in c or 'mt6761' in c)]
print('mt67xx strings now captured: %d' % len(new))
for c in sorted(new):
    print('  ', c)
