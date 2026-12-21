#!/usr/bin/env python3
"""Check saved dandelion LK and reserved-memory properties, not display operation."""
import argparse
import json
from pathlib import Path
import re
import struct
import sys


TAG = struct.Struct('<QIII')
REG = struct.Struct('>QQ')
PANEL = b'nt36525b_vdo_hdp_boe_xinli_drv'
COMPATIBLE = b'mediatek,framebuffer\0'
GEOMETRY = ('720x1600', '736x4800', '2944', '32')
PAGE_SIZE = 4096


class Mismatch(ValueError):
    pass


class Parser(argparse.ArgumentParser):
    def error(self, message):
        raise OSError


def read_property(path, limit):
    if str(path).startswith(('\\\\', '//')) or path.is_symlink():
        raise OSError
    path = path.resolve(strict=True)
    if path.parts[1:2] in [('proc',), ('sys',), ('dev',)] or not path.is_file():
        raise OSError
    with path.open('rb') as prop:
        data = prop.read(limit + 1)
    if len(data) > limit:
        raise Mismatch('property_size')
    return data


def name(raw):
    value, nul, pad = raw.partition(b'\0')
    if not nul or any(pad) or not re.fullmatch(rb'[A-Za-z0-9_]{1,255}', value):
        raise Mismatch('name_encoding')
    return value


def check(tag, reg, compatible, no_map, independent=None, geometry=GEOMETRY):
    if len(tag) <= TAG.size or len(reg) != REG.size:
        raise Mismatch('property_size')
    base, found, fps, vram = TAG.unpack_from(tag)
    reserved, length = REG.unpack(reg)
    if compatible != COMPATIBLE or no_map != b'':
        raise Mismatch('reservation_attributes')
    if found != 1 or name(tag[TAG.size:]) != PANEL:
        raise Mismatch('combined_panel')
    # Only the combined tag is authoritative when both properties exist.
    separate = 'absent' if independent is None else (
        'match' if name(independent) == PANEL else 'conflict')
    if not base or base != reserved or vram != length:
        raise Mismatch('reservation_mismatch')
    if base % PAGE_SIZE or length % PAGE_SIZE:
        raise Mismatch('reservation_alignment')
    if base + length > 1 << 48:
        raise Mismatch('physical_range')
    if geometry != GEOMETRY:
        raise Mismatch('geometry_mismatch')
    size, virtual_size, stride, bpp = geometry
    width, height = map(int, size.split('x'))
    virtual_width, virtual_height = map(int, virtual_size.split('x'))
    stride, bpp = int(stride), int(bpp)
    pages, extra = divmod(virtual_height, height)
    page_bytes = stride * height
    if (extra or pages != 3 or virtual_width != (width + 31) // 32 * 32 or
            stride * 8 != virtual_width * bpp or page_bytes % PAGE_SIZE):
        raise Mismatch('page_layout')
    if page_bytes * pages > vram:
        raise Mismatch('insufficient_vram')
    return {'status': 'layout_match', 'panel': PANEL.decode('ascii'),
            'independent_lcmname': separate, 'base': hex(base), 'vram': vram,
            'fps_raw': fps, 'size': size, 'virtual_size': virtual_size,
            'stride': stride, 'bpp': bpp, 'pages': pages, 'page_bytes': page_bytes,
            'required_bytes': pages * page_bytes, 'scanout': 'unverified'}


def main(argv):
    parser = Parser(prog='check-lk-framebuffer.py', description=__doc__, allow_abbrev=False,
                    epilog='Supply raw properties from one boot. This cannot verify their provenance.')
    for field in ('videolfb', 'reg', 'compatible', 'no-map', 'lcmname'):
        parser.add_argument('--' + field, type=Path, required=field != 'lcmname',
                            help='Saved raw property; no-map must be a present empty file')
    for field, expected in zip(('size', 'virtual-size', 'stride', 'bpp'), GEOMETRY):
        parser.add_argument('--' + field, metavar=expected,
                            help='Optional observed geometry; supply all four or none')
    try:
        args = parser.parse_args(argv)
        geometry = (args.size, args.virtual_size, args.stride, args.bpp)
        supplied = sum(item is not None for item in geometry)
        if supplied not in (0, 4):
            raise OSError
        result = check(read_property(args.videolfb, TAG.size + 256),
                       read_property(args.reg, REG.size),
                       read_property(args.compatible, len(COMPATIBLE)),
                       read_property(args.no_map, 0),
                       read_property(args.lcmname, 256) if args.lcmname else None,
                       geometry if supplied else GEOMETRY)
        result['geometry_source'] = 'provided' if supplied else 'fixed_profile'
    except Mismatch as error:
        print(json.dumps({'status': 'mismatch', 'reason': str(error)}))
        return 1
    except (OSError, ValueError, RuntimeError):
        print(json.dumps({'status': 'insufficient_input'}))
        return 2
    print(json.dumps(result, sort_keys=True))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
