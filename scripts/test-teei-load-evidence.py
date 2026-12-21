#!/usr/bin/env python3
import io
import json
from pathlib import Path
import runpy
import subprocess
import sys
import unittest


SCRIPT = Path(__file__).with_name('teei-load-evidence.py')
parse = runpy.run_path(str(SCRIPT))['parse']
BOOT = b'[    0.000000] Booting Linux on physical CPU\n'
LEGACY = b'[   12.123456] TEEI load requests=22 failed=21\n'
FIRST = b'TEEI load slot=1 kind=drv stage=open rc=-5 gp=0xffff0001 origin=3\n'
SECOND = b'TEEI load slot=2 kind=ta stage=linked rc=0 gp=0x00000000 origin=0\n'
SUMMARY = b'TEEI load requests=2 failed=1\n'
BATCH = FIRST + SECOND + SUMMARY
BEGIN1 = b'TEEI load begin slot=1 kind=drv\n'
BEGIN2 = b'TEEI load begin slot=2 kind=ta\n'
RESULT1 = (b'TEEI load slot=1 kind=drv stage=id rc=-5 gp=0xffff000e origin=2 '
           b'source=forward err=nomem\n')
RESULT2 = SECOND[:-1] + b' source=reply err=none\n'
PAIRED = BEGIN1 + RESULT1 + BEGIN2 + RESULT2 + SUMMARY


class EvidenceTest(unittest.TestCase):
    def cli(self, log, status, *args):
        result = subprocess.run([sys.executable, '-I', '-B', str(SCRIPT), *args],
                                input=log, capture_output=True)
        self.assertEqual(result.returncode, status)
        self.assertEqual(result.stderr, b'')
        self.assertNotIn(b'PRIVATE', result.stdout)
        return json.loads(result.stdout)

    def invalid(self, log):
        result = parse(io.BytesIO(log))
        self.assertEqual(result['status'], 'invalid')
        self.assertEqual(set(result), {'status', 'reason'})
        self.assertNotIn('PRIVATE', result['reason'])

    def test_legacy_and_no_evidence(self):
        totals = {'status': 'aggregate_only', 'requests': 22, 'failed': 21}
        self.assertEqual(self.cli(LEGACY, 0, '-'), totals)
        self.assertEqual(self.cli(LEGACY, 1, '--strict', '-'), totals)
        self.assertEqual(self.cli(b'PRIVATE\xff\n', 1, '-'), {'status': 'no_records'})

    def test_all_stages(self):
        log = FIRST + SECOND + (
            b'TEEI load slot=3 kind=ta stage=not_ready rc=-16 gp=0x00000000 origin=0\n'
            b'TEEI load slot=4 kind=drv stage=context rc=-22 gp=0x00000001 origin=0\n'
            b'TEEI load slot=5 kind=drv stage=alloc rc=-12 gp=0x00000000 origin=0\n'
            b'TEEI load slot=6 kind=drv stage=id rc=-5 gp=0xffffffff origin=4\n'
            b'TEEI load slot=7 kind=ta stage=duplicate rc=0 gp=0x00000000 origin=0\n'
            b'TEEI load requests=7 failed=5\n')
        result = self.cli(log, 0, '--strict', '-')
        self.assertEqual(result['status'], 'complete')
        self.assertEqual((result['requests'], result['failed']), (7, 5))
        self.assertEqual(result['stage_counts'], {'open': 1, 'linked': 1, 'not_ready': 1,
                                                 'context': 1, 'alloc': 1, 'id': 1, 'duplicate': 1})
        self.assertEqual(result['records'][0], {'slot': 1, 'kind': 'drv', 'stage': 'open',
                                                'rc': -5, 'gp': '0xffff0001', 'origin': 3})
        self.assertEqual(result['linked_scope'], 'kernel_list_only')

    def test_active_boot(self):
        timed = b''.join(b'[    1.000001] ' + line + b'\r\n' for line in BATCH.splitlines())
        log = BOOT + LEGACY + FIRST + BOOT + timed.replace(b'\r\n', b'\r\nPRIVATE\x00\n')
        self.assertEqual(self.cli(log, 0, '--strict', '-'), parse(io.BytesIO(BATCH)))
        self.assertEqual(parse(io.BytesIO(BATCH + BOOT)), {'status': 'no_records'})
        self.invalid(FIRST + BOOT + SECOND + SUMMARY)

    def test_expected_build(self):
        header = (b'[    0.000000] Booting Linux on physical CPU 0x00 [0x1234]\n'
                  b'[    0.000000] Linux version 6.12.97-private (PRIVATE) #88 SMP\n')
        batch = b''.join(b'[    1.000001] ' + line + b'\n' for line in PAIRED.splitlines())
        old = header + batch
        new = old.replace(b'#88', b'#89')
        rejected = {'status': 'invalid', 'reason': 'build_mismatch',
                    'expected_build': 89, 'observed_build': 88}
        self.assertEqual(self.cli(new + old, 1, '--expect-build', '89', '--strict', '-'), rejected)
        self.assertEqual(self.cli(old, 1, '--expect-build', '89', '--require-vfs', '-'), rejected)
        self.assertEqual(self.cli(old + new, 0, '--expect-build', '89', '-'), parse(io.BytesIO(PAIRED)))
        self.assertEqual(self.cli(old + header.replace(b'#88', b'#89'), 1, '--expect-build', '89', '-'),
                         {'status': 'no_records'})
        for data in (PAIRED, header + header.splitlines(keepends=True)[1] + batch,
                     old + header.splitlines(keepends=True)[0], b'x' * 0x40000 + old):
            result = self.cli(data, 1, '--expect-build', '88', '-')
            self.assertEqual(set(result), {'status', 'reason'})
            self.assertEqual(result['status'], 'invalid')
        for value in ('0', '-1', '1000000', 'PRIVATE'):
            self.assertEqual(self.cli(old, 2, '--expect-build', value, '-')['reason'], 'arguments')

    def test_incomplete_or_mixed(self):
        cases = [FIRST, FIRST + SECOND, FIRST + SUMMARY, SECOND + SUMMARY, FIRST + BATCH,
                 SECOND + FIRST + SUMMARY, BATCH + FIRST, BATCH + SUMMARY,
                 LEGACY + BATCH, BATCH + LEGACY, BATCH[:-1], FIRST[:-1] + SECOND + SUMMARY,
                 FIRST.replace(b'load', b'lo\nad') + BATCH, LEGACY.split(b'load ')[1] + BATCH,
                 BATCH.replace(b'kind=', b'ki\nnd='), BATCH.replace(b'failed=1', b'failed=0'),
                 BATCH.replace(b'requests=2', b'requests=1'), b'TEEI load requests=1 failed=2\n',
                 b'TEEI load requests=31 failed=1\n', b'TEEI load requests=01 failed=0\n']
        for i, case in enumerate(cases):
            with self.subTest(case=i):
                self.invalid(case)

    def test_fields(self):
        for old, new in [(b'slot=1', b'slot=0'), (b'slot=1', b'slot=01'), (b'drv', b'PRIVATE'),
                         (b'open', b'PRIVATE'), (b'-5', b'-22'), (b'-5', b'-7'),
                         (b'0xffff0001', b'0x00000000'), (b'0xffff0001', b'0xFFFF0001'),
                         (b'0xffff0001', b'0x0000001'), (b'origin=3', b'origin=5'),
                         (b'0x00000000', b'0x00000001'), (b'origin=0', b'origin=1'),
                         (b'drv stage=open', b'ta stage=id'), (b'open rc=-5', b'context rc=-22'),
                         (b'failed=1', b'failed=1 PRIVATE'), (b'TEEI load', b'PRIVATE TEEI load'),
                         (b'TEEI load', b'TEEI  load'), (b'kind=', b'kind=\xff')]:
            with self.subTest(field=old, value=new):
                self.invalid(BATCH.replace(old, new, 1))

    def test_paired_batch(self):
        timed = b''.join(b'[    2.000001] ' + line + b'\r\n' for line in PAIRED.splitlines())
        result = self.cli(BATCH + BOOT + timed, 0, '--strict', '-')
        self.assertEqual(result['status'], 'complete')
        self.assertEqual(result['stage_counts'], {'id': 1, 'linked': 1})
        self.assertEqual([(r['source'], r['err']) for r in result['records']],
                         [('forward', 'nomem'), ('reply', 'none')])
        self.assertEqual(parse(io.BytesIO(PAIRED + BOOT + BATCH)), parse(io.BytesIO(BATCH)))

    def test_t91_open_replies_and_irq(self):
        irq = b'[    8.846502] Unexpected interrupt (irqnr 154)\n'
        batch = []
        for slot in range(1, 23):
            kind = b'drv' if slot <= 16 or slot == 22 else b'ta'
            tag = b'slot=%d kind=%s' % (slot, kind)
            batch.append(b'TEEI load begin ' + tag + b'\n')
            if slot == 22:
                batch.append(irq)
                fields = b'stage=linked rc=0 gp=0x00000000 origin=0'
            else:
                fields = b'stage=open rc=-5 gp=0xffff0008 origin=3'
            batch.append(b'TEEI load ' + tag + b' ' + fields + b' source=reply err=none\n')
        log = b''.join(batch) + LEGACY
        result = self.cli(log, 0, '--strict', '-')
        self.assertEqual(result['open_tee_item_not_found'], {'drv': 16, 'ta': 5})
        self.assertEqual(result['irq154_in_batch'], [{'pending_slot': 22, 'failed_before': 21}])
        for old, change in ((b'stage=open', b'stage=id'), (b'origin=3', b'origin=4'),
                            (b'source=reply', b'source=client'), (b'gp=0xffff0008', b'gp=0xffff0001')):
            changed = parse(io.BytesIO(log.replace(old, change, 1)))
            self.assertEqual(changed['open_tee_item_not_found'], {'drv': 15, 'ta': 5})
        self.assertEqual(parse(io.BytesIO(log + BOOT + LEGACY)), parse(io.BytesIO(LEGACY)))
        stale = log + BOOT + irq + PAIRED + irq
        self.assertEqual(parse(io.BytesIO(stale))['irq154_in_batch'], [])
        between = BEGIN1 + RESULT1 + irq + BEGIN2 + RESULT2 + SUMMARY
        self.assertEqual(parse(io.BytesIO(between))['irq154_in_batch'],
                         [{'pending_slot': None, 'failed_before': 1}])
        for noise in (b'app: ' + irq, irq.replace(b'154', b'1540'), irq.replace(b'154', b'155')):
            self.assertEqual(parse(io.BytesIO(log.replace(irq, noise)))['irq154_in_batch'], [])

    def test_vfs_windows(self):
        before = b'T92: VFS after=0 notify=7 read=6 write=5 intr=1\n'
        first = b'T92: VFS after=1 notify=7 read=7 write=5 intr=2\n'
        last = b'T92: VFS after=2 notify=9 read=9 write=8 intr=2\n'
        log = before + BEGIN1 + RESULT1 + first + BEGIN2 + RESULT2 + last + SUMMARY
        result = self.cli(log, 0, '--require-vfs', '-')
        self.assertEqual(result['vfs']['scope'], 'shared_channel_windows')
        self.assertEqual(result['vfs']['before'], {'notify': 7, 'read': 6, 'write': 5, 'intr': 1})
        self.assertEqual(result['vfs']['deltas'], [
            {'after': 1, 'notify': 0, 'read': 1, 'write': 0, 'intr': 1},
            {'after': 2, 'notify': 2, 'read': 2, 'write': 3, 'intr': 0}])
        self.assertNotIn('vfs', self.cli(log + BOOT + PAIRED, 1, '--require-vfs', '-'))
        self.assertEqual(parse(io.BytesIO(PAIRED + BOOT + log)), result)
        timed = b''.join(b'[    2.100000] ' + line + b'\r\n' for line in log.splitlines())
        self.assertEqual(parse(io.BytesIO(timed)), result)
        for bad in (log.replace(before, b''), log.replace(first, b''), log.replace(last, b''),
                    log.replace(before, before * 2), log.replace(first, first * 2),
                    log.replace(RESULT1 + first, first + RESULT1), log.replace(first + BEGIN2, BEGIN2 + first),
                    log.replace(b'after=1', b'after=2'), log.replace(b'write=8', b'write=4'),
                    log.replace(b'intr=2', b'intr=4294967296'), log.replace(b'intr=1', b'intr=01'),
                    log.replace(first, b'PRIVATE ' + first), log + last, before + BATCH, before + LEGACY,
                    before, before + BEGIN1 + RESULT1 + first + SUMMARY):
            self.invalid(bad)
        zero = before + b'TEEI load requests=0 failed=0\n'
        self.assertEqual(parse(io.BytesIO(zero))['vfs']['deltas'], [])

    def test_pending(self):
        self.assertEqual(self.cli(BEGIN1, 1, '-'),
                         {'status': 'incomplete', 'pending_slot': 1, 'pending_kind': 'drv'})
        log = BEGIN1 + RESULT1 + BEGIN2 + b'PRIVATE\xff\n'
        self.assertEqual(self.cli(log, 1, '--strict', '-'),
                         {'status': 'incomplete', 'pending_slot': 2, 'pending_kind': 'ta'})
        self.assertEqual(parse(io.BytesIO(log + BOOT + LEGACY)), parse(io.BytesIO(LEGACY)))

    def test_pairing_errors(self):
        cases = [BEGIN1[:-1], BEGIN1 + SUMMARY, BEGIN1 + RESULT1, BEGIN2, BEGIN1 + PAIRED,
                 FIRST + BEGIN2, BEGIN1 + BATCH, FIRST + BEGIN2 + RESULT2 + SUMMARY,
                 BEGIN1 + RESULT1 + SECOND + SUMMARY, PAIRED + BEGIN1, PAIRED[:-1],
                 PAIRED.replace(BEGIN1, b''), PAIRED.replace(BEGIN2, b''),
                 PAIRED.replace(RESULT2, b''), PAIRED.replace(BEGIN2, BEGIN1),
                 PAIRED.replace(b'kind=drv', b'kind=ta', 1), PAIRED.replace(b'slot=1', b'slot=2', 1),
                 PAIRED.replace(b'begin slot=1', b'begin slot=31'), PAIRED.replace(b'err=', b'\nerr='),
                 PAIRED.replace(b'source=forward', b'source=PRIVATE'), PAIRED.replace(b'nomem', b'PRIVATE'),
                 PAIRED.replace(b'source=reply', b'source=none'), PAIRED.replace(b'err=none', b'err=other'),
                 PAIRED.replace(b'err=nomem', b'err=none'), PAIRED.replace(b'forward', b'reply'),
                 PAIRED.replace(b' source=reply err=none', b'')]
        for i, case in enumerate(cases):
            with self.subTest(case=i):
                self.invalid(case)

    def test_local_sources(self):
        for source in ('shm', 'pack', 'session', 'forward', 'unpack'):
            for err in ('nomem', 'invalid', 'other'):
                gp = 'ffff000c' if err == 'nomem' else 'ffff0000'
                if source in ('forward', 'unpack'):
                    gp = 'ffff000e'
                with self.subTest(source=source, err=err):
                    row = (f'TEEI load slot=1 kind=drv stage=open rc=-5 gp=0x{gp} origin=2 '
                           f'source={source} err={err}\n').encode()
                    log = BEGIN1 + row + b'TEEI load requests=1 failed=1\n'
                    self.assertEqual(parse(io.BytesIO(log))['status'], 'complete')
                    self.invalid(log.replace(b'origin=2', b'origin=1'))
                    for wrong in {b'ffff000e', b'ffff000c', b'ffff0000'} - {gp.encode()}:
                        self.invalid(log.replace(gp.encode(), wrong))

    def test_none_and_service_sources(self):
        for stage, rc, gp in [('not_ready', -16, 0), ('context', -22, 1), ('alloc', -12, 0),
                              ('duplicate', 0, 0), ('open', -5, 1), ('id', -5, 1), ('linked', 0, 0)]:
            for source in ('none', 'reply', 'client'):
                with self.subTest(stage=stage, source=source):
                    row = (f'TEEI load slot=1 kind=drv stage={stage} rc={rc} gp=0x{gp:08x} '
                           f'origin=0 source={source} err=none\n').encode()
                    log = BEGIN1 + row + b'TEEI load requests=1 failed=%d\n' % (rc != 0)
                    if (stage in ('open', 'id', 'linked')) == (source in ('reply', 'client')):
                        self.assertEqual(parse(io.BytesIO(log))['status'], 'complete')
                    else:
                        self.invalid(log)
                    self.invalid(log.replace(b'err=none', b'err=invalid'))

    def test_maximum_batch(self):
        rows = b''.join(FIRST.replace(b'slot=1', b'slot=%d' % n) for n in range(1, 31))
        result = parse(io.BytesIO(rows + b'TEEI load requests=30 failed=30\n'))
        self.assertEqual(result['stage_counts'], {'open': 30})
        self.invalid(rows + FIRST.replace(b'slot=1', b'slot=31') + SUMMARY)

    def test_redacted_errors(self):
        self.assertEqual(self.cli(b'TEEI load PRIVATE\n', 1, '-')['status'], 'invalid')
        self.assertEqual(self.cli(b'', 1, 'PRIVATE/missing')['reason'], 'input')
        self.assertEqual(self.cli(b'', 2, '--PRIVATE', '-')['reason'], 'arguments')


if __name__ == '__main__':
    unittest.main()
