#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Extract compatible strings from mt6765.dts, grouped by node, deduped.

Not modifying any source; read-only analysis of the local reference dts.
"""
import re
import sys
import json
import collections

DTS = r"E:\dandelion-6.12\refs\anvil\mt6765.dts"

# node header:  label: name@addr {   |  name@addr {  |  name {
NODE_RE = re.compile(r'^\s*(?:([A-Za-z0-9_\-]+)\s*:\s*)?([A-Za-z0-9_,\.\+\-]+(?:@[0-9a-fA-F,]+)?)\s*\{\s*(?:/\*.*\*/\s*)?$')
COMPAT_RE = re.compile(r'^\s*compatible\s*=\s*(.+?);\s*$')
STR_RE = re.compile(r'"([^"]*)"')
# close of node: line that is only "};" possibly with trailing comment
CLOSE_RE = re.compile(r'^\s*\}\s*;\s*(?:/\*.*\*/)?\s*$')


def strip_comments(line):
    # remove /* ... */ on the same line (dts rarely has // but handle it)
    line = re.sub(r'/\*.*?\*/', '', line)
    line = re.sub(r'//.*$', '', line)
    return line


def main():
    with open(DTS, 'r', encoding='utf-8', errors='replace') as f:
        raw = f.read().splitlines()

    stack = []          # list of node names
    nodes = []          # (path, compat_list, line_no)
    cur_compat = None

    i = 0
    n = len(raw)
    while i < n:
        rawline = raw[i]
        lineno = i + 1
        i += 1
        line = strip_comments(rawline).rstrip()
        if not line.strip():
            continue

        # multi-line compatible: accumulate until the terminating ';'
        if re.match(r'^\s*compatible\s*=', line) and ';' not in line:
            buf = line
            while i < n and ';' not in buf:
                nxt = strip_comments(raw[i]).rstrip()
                i += 1
                buf += ' ' + nxt
            vals = STR_RE.findall(buf)
            path = '/'.join(stack) if stack else '<root>'
            nodes.append({'line': lineno, 'path': path, 'node': stack[-1] if stack else '<root>',
                          'compat': vals})
            continue

        m = COMPAT_RE.match(line)
        if m:
            vals = STR_RE.findall(m.group(1))
            path = '/'.join(stack) if stack else '<root>'
            nodes.append({'line': lineno, 'path': path, 'node': stack[-1] if stack else '<root>',
                          'compat': vals})
            continue

        # count braces to detect open/close even for properties spanning lines
        opens = line.count('{')
        closes = line.count('}')

        if opens and not closes:
            nm = NODE_RE.match(line)
            if nm:
                label, name = nm.group(1), nm.group(2)
                stack.append(name)
            else:
                # property with { } like interrupt-map or anonymous block
                stack.append('{}')
        elif closes and not opens:
            if CLOSE_RE.match(line) and stack:
                stack.pop()
            elif stack and line.strip() == '};':
                stack.pop()
        elif opens and closes:
            # single-line node {...}; ignore, but if nested close+open handle nothing
            pass

    # dedupe by (node, compat tuple)
    seen = collections.OrderedDict()
    for n in nodes:
        key = (n['node'], tuple(n['compat']))
        if key not in seen:
            seen[key] = n
        else:
            seen[key].setdefault('also', []).append(n['line'])

    out = list(seen.values())
    with open(r'E:\dandelion-6.12\scripts\compat_nodes.json', 'w', encoding='utf-8') as f:
        json.dump(out, f, indent=1, ensure_ascii=False)
    uniq = sorted({c for n in out for c in n['compat']})
    with open(r'E:\dandelion-6.12\scripts\compat_uniq.json', 'w', encoding='utf-8') as f:
        json.dump(uniq, f, indent=1, ensure_ascii=False)
    print('TOTAL_NODE_COMPAT_ENTRIES=%d' % len(out))
    print('UNIQUE_COMPAT_STRINGS=%d' % len(uniq))


if __name__ == '__main__':
    main()
