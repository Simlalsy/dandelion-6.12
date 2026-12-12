#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Print the exact-match list (HEAD baseline) compactly."""
import json
import sys
sys.stdout.reconfigure(encoding='utf-8')
a = json.load(open(r'E:\dandelion-6.12\scripts\agg.json', encoding='utf-8'))
ex = {k: v for k, v in a.items() if v['match'] or v['shortform']}
print('count=%d' % len(ex))
for k in sorted(ex):
    f = sorted(set(ex[k]['match'] + ex[k]['shortform']))
    print('%-46s %s' % (k, ', '.join(f[:2])))
