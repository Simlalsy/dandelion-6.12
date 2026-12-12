#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Print unique compatibles + node grouping summary from extracted JSON."""
import json
import sys
sys.stdout.reconfigure(encoding='utf-8')

d = json.load(open(r'E:\dandelion-6.12\scripts\compat_nodes.json', encoding='utf-8'))
uniq = sorted({c for n in d for c in n['compat']})
print('entries=%d unique=%d' % (len(d), len(uniq)))
print('=' * 60)
for c in uniq:
    print(c)
