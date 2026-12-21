#!/usr/bin/env python3
"""Resolve selected INTIDs in a v17 DTB: GICv3 SPIs, directly or via MTK SYSIRQ."""
import json
from pathlib import Path
import re
import struct
import sys


TRIGGERS = {1: 'rising', 2: 'falling', 4: 'level-high', 8: 'level-low'}
NODE_PART = re.compile('[a-z][a-z_-]{0,30}[0-9]{0,2}(@[0-9a-f]{1,8})?')


def nodes(blob):
    magic, total, start, names, _, version, _, _, nsize, size = struct.unpack_from('>10I', blob)
    if (magic != 0xd00dfeed or version != 17 or total != len(blob) or
            not 40 <= start <= start + size <= names <= names + nsize <= total):
        raise ValueError
    data = blob[start:start + size]
    strings = blob[names:names + nsize]
    tree, path, pos = {}, (), 0
    while pos < size:
        tag, = struct.unpack_from('>I', data, pos)
        pos += 4
        if tag == 1:
            end = data.index(0, pos)
            name = data[pos:end].decode('ascii')
            if bool(path) != bool(name) or '/' in name:
                raise ValueError
            path += (name,)
            if path in tree:
                raise ValueError
            tree[path] = {}
            pos = (end + 4) & ~3
        elif tag == 2 and path:
            path = path[:-1]
        elif tag == 3 and path:
            length, offset = struct.unpack_from('>II', data, pos)
            pos += 8
            key = strings[offset:strings.index(0, offset)].decode('ascii')
            if key in tree[path] or pos + length > size:
                raise ValueError
            tree[path][key] = data[pos:pos + length]
            pos = (pos + length + 3) & ~3
        elif tag == 9 and not path and tree and pos == size:
            return tree
        elif tag != 4:
            raise ValueError
    raise ValueError


def resolve(blob, wanted):
    tree = nodes(blob)
    handles = {}
    for path, props in tree.items():
        for key in ('phandle', 'linux,phandle'):
            if key in props:
                h = props[key]
                if (len(h) != 4 or h in (bytes(4), b'\xff' * 4) or
                        handles.setdefault(h, path) != path):
                    raise ValueError

    def parent(path):
        while path:
            props = tree[path]
            if 'interrupt-parent' in props:
                return handles.get(props['interrupt-parent'])
            path = path[:-1]
            if path and tree[path].keys() & {'interrupt-controller', '#interrupt-cells', 'interrupt-map'}:
                return path
        return None

    def domains(path):
        chain = []
        for _ in range(2):
            path = parent(path)
            props = tree.get(path, {})
            if (props.get('interrupt-controller') != b'' or 'interrupt-map' in props or
                    props.get('#interrupt-cells') != struct.pack('>I', 3)):
                return None
            compat = props.get('compatible', b'').split(b'\0')
            if compat[-1]:
                return None
            if b'arm,gic-v3' in compat:
                return chain + ['gic-v3']
            if b'mediatek,mt6577-sysirq' not in compat:
                return None
            chain.append('mtk-sysirq')
        return None

    matches = []
    for path, props in tree.items():
        raw = props.get('interrupts')
        if not raw or len(raw) % 12 or 'interrupts-extended' in props:
            continue
        chain = domains(path)
        if not chain:
            continue
        status = props.get('status', b'absent\0')
        if status not in (b'absent\0', b'okay\0', b'ok\0', b'disabled\0', b'reserved\0', b'fail\0'):
            status = b'unknown\0'
        for index, (kind, spi, flags) in enumerate(struct.iter_unpack('>III', raw)):
            if kind or spi > 987 or spi + 32 not in wanted or flags not in TRIGGERS:
                continue
            name = '/' + '/'.join(p if NODE_PART.fullmatch(p) else '<redacted>' for p in path[1:])
            matches.append(dict(intid=spi + 32, spi=spi, node=name, index=index,
                                status=status[:-1].decode(), flags=flags,
                                trigger=TRIGGERS[flags], controllers=chain))
    return matches


def main(args):
    if len(args) < 2 or not all(re.fullmatch('[0-9]{1,4}', s) and 32 <= int(s) <= 1019 for s in args[1:]):
        print('usage: gic-intid.py FILE.dtb INTID [INTID ...]  (32..1019)', file=sys.stderr)
        return 2
    wanted = set(map(int, args[1:]))
    try:
        path = Path(args[0])
        if not path.is_file():
            raise ValueError
        matches = resolve(path.read_bytes(), wanted)
    except (OSError, ValueError, struct.error):
        print('invalid or unsupported DTB', file=sys.stderr)
        return 2
    unresolved = sorted(wanted - {m['intid'] for m in matches})
    print(json.dumps(dict(matches=matches, unresolved=unresolved)))
    return int(bool(unresolved))


if __name__ == '__main__':
    raise SystemExit(main(sys.argv[1:]))
