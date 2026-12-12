#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Print node -> compatible pairs, compact, for table authoring."""
import json
import sys
sys.stdout.reconfigure(encoding='utf-8')
d = json.load(open(r'E:\dandelion-6.12\scripts\compat_nodes.json', encoding='utf-8'))
for n in d:
    print('%-28s | %s' % (n['node'][:28], ' , '.join(n['compat'])))
