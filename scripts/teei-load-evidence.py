#!/usr/bin/env python3
"""Validate one TEEI load batch. Linked means kernel list insertion only."""
import argparse
from collections import Counter
import json
from pathlib import Path
import re
import runpy
import sys


PREFIX = r'(?:\[ *[0-9]+\.[0-9]+\] )?'
BOOT = re.compile(PREFIX + r'Booting Linux on physical CPU\b')
IRQ154 = re.compile(PREFIX + r'Unexpected interrupt \(irqnr 154\)\r?\n')
VFS_FIELDS = ('notify', 'read', 'write', 'intr')
VFS = re.compile(PREFIX + r'T92: VFS after=(0|[1-9][0-9]?)' +
                 ''.join(rf' {field}=(0|[1-9][0-9]{{0,9}})' for field in VFS_FIELDS) + r'\r?\n')
LOAD = re.compile(r'T92:\s*VFS|VFS after=|TEEI\s*load|begin slot=\S* kind=|slot=\S* kind=\S* stage=|'
                  r'requests=[0-9]+ failed=|^ ?source=\S* err=')
SUMMARY = re.compile(PREFIX + r'TEEI load requests=(0|[1-9][0-9]?) failed=(0|[1-9][0-9]?)\r?\n')
BEGIN = re.compile(PREFIX + r'TEEI load begin slot=([1-9][0-9]?) kind=(drv|ta)\r?\n')
SLOT = re.compile(PREFIX + r'TEEI load slot=([1-9][0-9]?) kind=(drv|ta) stage=([a-z_]+) '
                  r'rc=(0|-[1-9][0-9]?) gp=(0x[0-9a-f]{8}) origin=([0-4])'
                  r'(?: source=(none|reply|client|shm|pack|session|forward|unpack) '
                  r'err=(none|nomem|invalid|other))?\r?\n')
STAGE_RC = {'not_ready': -16, 'context': -22, 'alloc': -12, 'open': -5,
            'id': -5, 'duplicate': 0, 'linked': 0}


def invalid(reason):
    return {'status': 'invalid', 'reason': reason}


def valid_source(stage, source, err, gp, origin):
    if source == 'none':
        return stage in ('not_ready', 'context', 'alloc', 'duplicate') and err == 'none'
    if source in ('reply', 'client'):
        return stage in ('open', 'id', 'linked') and err == 'none'
    if stage not in ('open', 'id') or err == 'none' or origin != 2:
        return False
    if source in ('forward', 'unpack'):
        return gp == '0xffff000e'
    return gp == ('0xffff000c' if err == 'nomem' else '0xffff0000')


def parse(lines):
    records, totals, error = [], None, None
    paired, pending = False, None
    irq154, samples = [], []
    for raw in lines:
        line = raw.decode('ascii', errors='replace')
        if BOOT.match(line):
            records, totals, error = [], None, None
            paired, pending = False, None
            irq154.clear()
            samples.clear()
        if paired and not totals and IRQ154.fullmatch(line):
            irq154.append({'pending_slot': pending[0] if pending else None,
                           'failed_before': sum(r['rc'] != 0 for r in records)})
        if error or not LOAD.search(line):
            continue
        if totals:
            error = 'records_after_summary'
            continue
        snapshot = VFS.fullmatch(line)
        if snapshot:
            after, *counters = map(int, snapshot.groups())
            if pending or after != len(samples) or after != len(records):
                error = 'vfs_sequence'
            elif max(counters) > 0xffffffff or (samples and any(
                    new < old for new, old in zip(counters, samples[-1]))):
                error = 'vfs_counter'
            else:
                samples.append(counters)
            continue
        if samples and len(samples) != len(records) + 1:
            error = 'missing_vfs_checkpoint'
            continue
        summary = SUMMARY.fullmatch(line)
        if summary:
            requests, failed = map(int, summary.groups())
            if pending:
                error = 'missing_result'
            elif not failed <= requests <= 30:
                error = 'invalid_totals'
            totals = {'requests': requests, 'failed': failed}
            continue
        begin = BEGIN.fullmatch(line)
        if begin:
            slot = int(begin[1])
            if pending or (records and not paired):
                error = 'unexpected_begin'
            elif slot != len(records) + 1 or slot > 30:
                error = 'slot_sequence'
            else:
                paired, pending = True, (slot, begin[2])
            continue
        match = SLOT.fullmatch(line)
        if not match:
            error = 'malformed_record'
            continue
        slot, kind, stage, rc, gp, origin, source, err = match.groups()
        slot, rc, origin = int(slot), int(rc), int(origin)
        if slot != len(records) + 1 or slot > 30:
            error = 'slot_sequence'
        elif paired != bool(source) or (paired and pending != (slot, kind)):
            error = 'unpaired_result'
        elif (STAGE_RC.get(stage) != rc or (stage == 'id' and kind != 'drv') or
              bool(int(gp, 16)) != (stage in ('context', 'open', 'id')) or
              (origin and stage not in ('open', 'id')) or
              (paired and not valid_source(stage, source, err, gp, origin))):
            error = 'invalid_result'
        else:
            record = {'slot': slot, 'kind': kind, 'stage': stage, 'rc': rc,
                      'gp': gp, 'origin': origin}
            if paired:
                record.update(source=source, err=err)
                pending = None
            records.append(record)
    if error:
        return invalid(error)
    if pending:
        return {'status': 'incomplete', 'pending_slot': pending[0], 'pending_kind': pending[1]}
    if not totals:
        return invalid('missing_summary') if records or samples else {'status': 'no_records'}
    if samples and (len(samples) != totals['requests'] + 1 or (records and not paired)):
        return invalid('vfs_count')
    if records and len(records) != totals['requests']:
        return invalid('request_count')
    if records and sum(r['rc'] != 0 for r in records) != totals['failed']:
        return invalid('failure_count')
    result = {'status': 'complete' if records else 'aggregate_only', **totals}
    if samples:
        deltas = [{'after': i, **{k: b - a for k, a, b in zip(VFS_FIELDS, previous, sample)}}
                  for i, (previous, sample) in enumerate(zip(samples, samples[1:]), 1)]
        result['vfs'] = {'scope': 'shared_channel_windows',
                         'before': dict(zip(VFS_FIELDS, samples[0])), 'deltas': deltas}
    if records:
        result.update(records=records, stage_counts=dict(Counter(r['stage'] for r in records)),
                      linked_scope='kernel_list_only')
    if paired:
        result['open_tee_item_not_found'] = dict(Counter(
            r['kind'] for r in records if r['stage'] == 'open' and r['gp'] == '0xffff0008'
            and r['origin'] == 3 and r['source'] == 'reply'))
        result['irq154_in_batch'] = irq154
    return result


def parse_console(stream, expected_build):
    if expected_build is None:
        return parse(stream)
    active_boot = runpy.run_path(str(Path(__file__).with_name('android-init-evidence.py')))['active_boot']
    boot = active_boot(stream.read(0x40001), expected_build=expected_build)
    if isinstance(boot, dict):
        return {'status': 'invalid', **{k: v for k, v in boot.items() if k != 'evidence'}}
    lines, _ = boot
    return parse(line + b'\n' for line in lines)


class Parser(argparse.ArgumentParser):
    def error(self, message):
        print(json.dumps(invalid('arguments')))
        self.exit(2)


def main():
    parser = Parser(prog='teei-load-evidence.py', description=__doc__, allow_abbrev=False)
    parser.add_argument('console', help='saved console or - for stdin')
    parser.add_argument('--strict', action='store_true', help='require per-slot evidence')
    parser.add_argument('--require-vfs', action='store_true', help='require paired slots and shared VFS counters')
    parser.add_argument('--expect-build', type=int, metavar='N',
                        help='require a full timestamped console with kernel build #N in the last boot')
    args = parser.parse_args()
    if args.expect_build is not None and not 1 <= args.expect_build <= 999999:
        parser.error('invalid build number')
    try:
        if args.console == '-':
            result = parse_console(sys.stdin.buffer, args.expect_build)
        else:
            with open(args.console, 'rb') as console:
                result = parse_console(console, args.expect_build)
    except (OSError, ValueError):
        result = invalid('input')
    print(json.dumps(result, sort_keys=True))
    if args.require_vfs:
        return int(result['status'] != 'complete' or 'vfs' not in result)
    if result['status'] == 'aggregate_only':
        return int(args.strict)
    return int(result['status'] != 'complete')


if __name__ == '__main__':
    sys.exit(main())
