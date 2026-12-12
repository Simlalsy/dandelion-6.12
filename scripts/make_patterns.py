#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Build patterns.txt (one compatible per line) for grep -F -f."""
import json

uniq = json.load(open(r'E:\dandelion-6.12\scripts\compat_uniq.json', encoding='utf-8'))
with open(r'E:\dandelion-6.12\scripts\patterns.txt', 'w', encoding='utf-8', newline='\n') as f:
    for c in uniq:
        if '"' in c or '\\' in c:
            continue
        f.write(c + '\n')
print('patterns=%d' % len(uniq))
