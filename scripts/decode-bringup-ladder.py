#!/usr/bin/env python3
"""Decode dandelion pmsg-ramoops-0 or a raw 64 KiB pmsg region."""
import argparse
import json
from pathlib import Path
import runpy
from struct import error as StructError, unpack_from
import sys
import zlib

RUNG = (b'R0HEAD', b'R1ERLY', b'R2PURE', b'R3CORE', b'R4POST', b'R5ARCH', b'R6SUBS', b'R7DEVC', b'R8LATE')
SETUP = (b'S1IORM', b'S2FDT', b'S3PARM', b'S4SCS', b'S5IDMAP', b'S6EFI', b'S7MEMB', b'S8PAGE')
OLD_SETUP = (b'S1IORM', b'S2FDT', b'S3PARM', b'S4DAIF', b'S5EFI', b'S6MEMB', b'S7PAGI', b'S8DEVT')

TRACE_OFF = 0x800          # region offset; payload starts at region offset 12
TRACE_MAGIC = b'T40T'
TRACE_LIMIT = 7600
TRACE_OFF_DATA = TRACE_OFF - 12
WATERMARK_OFF_DATA = 0x8000 - 12

MILESTONES = {
    0xE10000EE: 'early_initcall_level_done',
    0xE1E1B451: 'do_basic_setup_done',
    0xE1B451C5: 'kernel_init_freeable_after_do_basic_setup',
    0xE1F00D00: 'wait_for_initramfs_done',
    0xE1E1F00D: 'console_on_rootfs_done',
    0xE1E1F1E1: 'kernel_init_freeable_returned',
    0xE1A511C1: 'async_synchronize_full_done',
    0xE1E1A11A: 'about_to_run_init',
}
LEVELS = ('pure', 'core', 'postcore', 'arch', 'subsys', 'fs', 'device', 'late')
INIT_BOUNDS = ('__initcall_start', *(f'__initcall{i}_start' for i in range(8)), '__initcall_end')
DEFAULT_RELOC = 0x80000
PMSG_SIZE = 0x10000
MAX_GZIP = 32 << 20
MAX_IMAGE = 64 << 20
MAX_MAP = 32 << 20


def payload(raw, capacity=65536):
    if not raw.startswith(b'DBGC'):
        return raw
    if len(raw) < 12:
        raise ValueError('truncated DBGC header')
    start, size = unpack_from('<II', raw, 4)
    if start > size or size > min(len(raw), capacity) - 12:
        raise ValueError('invalid DBGC start or size')
    ring = raw[12:12 + size]
    return ring[start:] + ring[:start]


def decode(raw):
    data = payload(raw)
    t39 = data[:8] == b'T39ALGN\0'
    t40 = t39 and data[TRACE_OFF_DATA:TRACE_OFF_DATA + 4] == TRACE_MAGIC

    def matched(tags, offset):
        return [tag.decode() for n, tag in enumerate(tags)
                if data[offset + 8*n:offset + 8*n + 8] == tag.ljust(8, b'\0')]
    if t39:
        setup = matched(SETUP, 0x100 - 12)
        rungs = matched(RUNG[1:], 8)
        mark, first = b'T39MARK!', WATERMARK_OFF_DATA if t40 else 0x200 - 12
    else:
        setup = matched(OLD_SETUP, 0)
        rungs = matched(RUNG[:8], 0)
        mark, first = b'D333MARK', 80 - 12
    count = sum(data[i:i+8] == mark for i in range(first, len(data)-7, 8))
    return t39, setup, rungs, count


def decode_trace(raw):
    """Return the T40 tag list, or None when the record predates T40."""
    data = payload(raw)
    if data[:8] != b'T39ALGN\0' or data[TRACE_OFF_DATA:TRACE_OFF_DATA + 4] != TRACE_MAGIC:
        return None
    count, = unpack_from('<I', data, TRACE_OFF_DATA + 4)
    if count > TRACE_LIMIT:
        raise ValueError(f'invalid trace count {count}')
    return [unpack_from('<I', data, TRACE_OFF_DATA + 8 + 4 * i)[0] for i in range(count)]


def load_symbols(path):
    table = {}
    for line in Path(path).read_text(errors='replace').splitlines():
        parts = line.split()
        if len(parts) >= 3:
            try:
                table[int(parts[0], 16) & 0xffffffff] = parts[2]
            except ValueError:
                pass
    return table


def describe(tag, symbols=None, reloc=0, annotate=False):
    if 0xE1000000 <= tag <= 0xE1000007:
        return f'level_done:{LEVELS[tag & 7]}'
    if tag in MILESTONES:
        return MILESTONES[tag]
    if symbols:
        link = (tag - reloc) & 0xffffffff
        name = symbols.get(link)
        if name:
            return f'{name} [{link:#010x}]' if annotate else name
    return f'fn:{tag:#010x}'


def detect_reloc(trace, symbols):
    """Runtime function pointers can carry a relocation offset versus System.map."""
    if not trace or trace[0] in MILESTONES:
        return 0
    anchor = next((addr for addr, name in symbols.items() if name == 'cpu_suspend_init'), None)
    if anchor is None:
        return 0
    return (trace[0] - anchor) & 0xffffffff


def read_limited(path, limit):
    with path.open('rb') as src:
        data = src.read(limit + 1)
    if not data or len(data) > limit:
        raise ValueError('invalid input size')
    return data


def expdb_pmsg(path):
    with path.open('rb') as src:
        directory = src.read(4096)
        entries = [unpack_from('<4I', directory, pos + 4)
                   for pos in range(0x28, len(directory) - 63, 64)
                   if directory[pos + 32:pos + 64].split(b'\0')[0] == b'SYS_PSTORE_RAW']
        if len(entries) != 1:
            raise ValueError('invalid pstore directory')
        exists, offset, size, saved = entries[0]
        if (exists != 1 or offset < 4096 or size != 0xe0000 or saved != size or
                offset + size > src.seek(0, 2)):
            raise ValueError('incomplete pstore')
        src.seek(offset + 0xd0000 - 0x1000 - 0x40000)
        console = src.read(0x40000)
        src.seek(offset + 0xd0000)
        raw = src.read(PMSG_SIZE)
    if len(raw) != PMSG_SIZE or not raw.startswith(b'DBGC'):
        raise ValueError('invalid pmsg')
    return raw, console


def arm64_image(path):
    decoder = zlib.decompressobj(16 + zlib.MAX_WBITS)
    image = decoder.decompress(read_limited(path, MAX_GZIP), MAX_IMAGE + 1)
    if len(image) > MAX_IMAGE or not decoder.eof or decoder.unused_data:
        raise ValueError('invalid gzip member')
    if len(image) < 64 or image[56:60] != b'ARM\x64' or image[24] & 1:
        raise ValueError('expected little-endian arm64 Image')
    return image


def initcall_symbols(path):
    required = {'_text', '_end', *INIT_BOUNDS}
    bounds, functions = {}, set()
    for line in read_limited(path, MAX_MAP).splitlines():
        fields = line.split()
        if len(fields) < 3:
            continue
        address, kind, name = fields[:3]
        if kind in (b'T', b't'):
            functions.add(int(address, 16))
        name = name.decode('ascii')
        if name in required or name in ('_edata', 'linux_banner'):
            if name in bounds:
                raise ValueError('duplicate boundary')
            bounds[name] = int(address, 16)
    if not required.issubset(bounds):
        raise ValueError('missing boundary')
    return bounds, functions


def expected_trace(image, bounds, functions, reloc=DEFAULT_RELOC):
    base = bounds['_text']
    end = bounds['_end']
    image_size, = unpack_from('<Q', image, 16)
    if (not 0 <= base < end < 1 << 64 or end - base != image_size or
            len(image) > image_size or bounds.get('_edata', end) - base != len(image)):
        raise ValueError('inconsistent image layout')
    limits = [bounds[name] for name in INIT_BOUNDS]
    if (limits != sorted(limits) or any(addr % 4 for addr in limits) or
            limits[0] < base + 64 or limits[-1] > base + len(image)):
        raise ValueError('invalid initcall boundaries')
    count = (limits[-1] - limits[0]) // 4
    if not 0 < count <= TRACE_LIMIT - len(LEVELS) - len(MILESTONES):
        raise ValueError('invalid initcall count')

    early, *tail = MILESTONES
    markers = [early] + [0xE1000000 | i for i in range(len(LEVELS))]
    expected = []
    for start, stop, marker in zip(limits, limits[1:], markers):
        for entry in range(start, stop, 4):
            # PREL32 is relative to this entry, not to the start of the table.
            target = entry + unpack_from('<i', image, entry - base)[0]
            if target % 4 or not base <= target < base + len(image) or target not in functions:
                raise ValueError('invalid initcall target')
            expected.append((target + reloc) & 0xffffffff)
        expected.append(marker)
    return expected + tail


def compare_trace(actual, expected):
    if not actual:
        raise ValueError('empty trace')
    overlap = min(len(actual), len(expected))
    prefix = overlap
    differences = 0
    for i, (seen, wanted) in enumerate(zip(actual, expected)):
        if seen != wanted:
            prefix = min(prefix, i)
            differences += 1
    status = 'mismatch'
    if prefix == len(actual):
        status = 'exact' if len(actual) == len(expected) else 'partial'
    return {'status': status, 'observed_entries': len(actual), 'expected_entries': len(expected),
            'expected_functions': len(expected) - len(LEVELS) - len(MILESTONES),
            'matching_prefix': prefix, 'positional_mismatches': differences,
            'unpaired_entries': abs(len(actual) - len(expected))}


def verify(args):
    try:
        stage = 'record'
        if args.expdb:
            raw, console = expdb_pmsg(args.record)
        else:
            raw = read_limited(args.record, PMSG_SIZE)
        actual = decode_trace(raw)
        if not actual:
            raise ValueError('missing trace')
        stage = 'image'
        image = arm64_image(args.image_gz)
        stage = 'symbols'
        bounds, functions = initcall_symbols(args.symbols)
        stage = 'layout'
        reloc = DEFAULT_RELOC if args.reloc is None else args.reloc
        expected = expected_trace(image, bounds, functions, reloc)
        result = compare_trace(actual, expected)
        if not args.expdb:
            return result

        # Different builds can have byte-identical initcall addresses and markers.
        offset = bounds.get('linux_banner', 0) - bounds['_text']
        if not 64 <= offset < len(image):
            raise ValueError('missing banner')
        linked, sep, _ = image[offset:offset + 512].partition(b'\n\0')
        parser = runpy.run_path(str(Path(__file__).with_name('android-init-evidence.py')))
        version = parser['BANNER'].fullmatch(linked)
        if not sep or not version:
            raise ValueError('invalid banner')
        stage = 'console'
        if len(console) != 0x40000 or not console.startswith(b'DBGC'):
            raise ValueError('missing console')
        boot = parser['active_boot'](payload(console, capacity=len(console)))
        if isinstance(boot, dict):
            return {**result, 'trace_status': result['status'], 'status': 'invalid', 'reason': boot['reason']}
        lines, banner = boot
        result.update(trace_status=result['status'], expected_build=int(version[3]), observed_build=int(banner[3]),
                      banner_match=lines[1] == linked)
        if not result['banner_match']:
            result.update(status='mismatch', reason='banner_mismatch')
        return result
    except (OSError, ValueError, StructError, zlib.error):
        return {'status': 'invalid', 'reason': stage}


class CheckParser(argparse.ArgumentParser):
    def error(self, message):
        print(json.dumps({'status': 'invalid', 'reason': 'arguments'}))
        self.exit(2)


if __name__ == '__main__':
    checking = any(arg.startswith('--') and any(option.startswith(arg.split('=', 1)[0])
                                                for option in ('--image-gz', '--expdb'))
                   for arg in sys.argv[1:])
    parser = (CheckParser if checking else argparse.ArgumentParser)(description=__doc__)
    parser.add_argument('record', type=Path)
    parser.add_argument('--symbols', type=Path, help='System.map used to name initcall function addresses')
    parser.add_argument('--reloc', type=lambda text: int(text, 0), default=None,
                        help='runtime relocation (verify: fixed project default; decode: auto-detect)')
    parser.add_argument('--image-gz', type=Path, help='verify every marker against the matching Image.gz and --symbols')
    parser.add_argument('--expdb', action='store_true', help='read pmsg from an expdb record (requires --image-gz)')
    args = parser.parse_args()
    if args.image_gz or args.expdb:
        if not args.image_gz or not args.symbols:
            parser.error('verification requires --image-gz and --symbols')
        result = verify(args)
        print(json.dumps(result, sort_keys=True))
        raise SystemExit({'exact': 0, 'invalid': 2}.get(result['status'], 1))
    try:
        raw = args.record.read_bytes()
        t39, setup, rungs, count = decode(raw)
        trace = decode_trace(raw)
    except ValueError as exc:
        parser.error(str(exc))
    if not (t39 or setup or rungs or count):
        raise SystemExit('No valid ladder markers. Boot progress unknown.')
    symbols = load_symbols(args.symbols) if args.symbols else None
    reloc = 0
    if symbols and trace:
        reloc = args.reloc if args.reloc is not None else detect_reloc(trace, symbols)
    print('format:', ('T40 (T39 ladder + initcall trace)' if trace is not None else 'T39') if t39 else 'legacy')
    print('setup_arch:', ' '.join(setup) or '<none>')
    print('initcalls/entry:', ' '.join(rungs) or '<none>')
    print('watermark slots:', count)
    if trace is not None:
        print(f'initcall trace entries: {len(trace)}')
        if symbols:
            print(f'runtime relocation offset: {reloc:#x} (runtime - System.map link address)')
        for i, tag in enumerate(trace):
            print(f'  {i:4d}  {tag:#010x}  {describe(tag, symbols, reloc, annotate=bool(reloc))}')
    else:
        print('initcall trace entries: <none: pre-T40 record>')
