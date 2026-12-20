#!/usr/bin/env python3
"""Decode dandelion pmsg-ramoops-0 or a raw 64 KiB pmsg region."""
import argparse
from pathlib import Path
from struct import unpack_from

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


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('record', type=Path)
    parser.add_argument('--symbols', type=Path, help='System.map used to name initcall function addresses')
    parser.add_argument('--reloc', type=lambda text: int(text, 0), default=None,
                        help='runtime relocation offset (default: auto-detect from the first traced initcall)')
    args = parser.parse_args()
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
