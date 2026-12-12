#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Show every node whose compatible list has 2+ strings (fallback strings matter)."""
import json
import sys
sys.stdout.reconfigure(encoding='utf-8')
d = json.load(open(r'E:\dandelion-6.12\scripts\compat_nodes.json', encoding='utf-8'))
multi = [n for n in d if len(n['compat']) > 1]
print('nodes with multiple compatibles: %d / %d' % (len(multi), len(d)))
print()
for n in multi:
    print('L%-5d %-26s %s' % (n['line'], n['node'][:26], ' , '.join(n['compat'])))
