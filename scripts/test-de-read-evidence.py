#!/usr/bin/env python3
"""In-memory checks for the T97 read evidence parser."""
import io
import itertools
import json
from pathlib import Path
import runpy
import unittest
from contextlib import redirect_stderr, redirect_stdout


de_window = runpy.run_path(str(Path(__file__).with_name('de-read-evidence.py')))['de_window']
START = b'begin'
END = b'end'
MISMATCH = b'mismatch PRIVATE /example/91234\xff'
READ = b'T97: de-read size=one result=one encrypted=1'
OTHER = b'T97: de-read size=zero result=eof encrypted=0'
LIMIT = b'T97: de-read limit'


def parse(*lines):
    markers = {'init_user0_start': START, 'init_user0': END, 'version_mismatch': MISMATCH}
    return de_window(list(lines), {k: lines.index(v) for k, v in markers.items() if v in lines})


class Evidence(unittest.TestCase):
    def test_no_diagnostics(self):
        self.assertIsNone(parse())
        self.assertIsNone(parse(START, b'T97: binder', b'T96: de-read', MISMATCH, END))

    def test_one_before_mismatch(self):
        self.assertEqual(parse(START, READ, MISMATCH, END), {
            'status': 'observed', 'count': 1, 'inside': 1, 'outside': 0, 'mismatch': 'inside',
            'before_mismatch': 1, 'after_mismatch': 0, 'limit': 'not_seen',
            'classes': [{'position': 'before_mismatch', 'size': 'one', 'result': 'one',
                         'encrypted': 1, 'count': 1}]})

    def test_multiple_and_outside(self):
        result = parse(READ, START, OTHER, OTHER, MISMATCH, READ, END, READ)
        self.assertEqual((result['count'], result['inside'], result['outside']), (5, 3, 2))
        self.assertEqual((result['before_mismatch'], result['after_mismatch']), (2, 1))
        self.assertEqual({(r['position'], r['result']): r['count'] for r in result['classes']}, {
            ('before_mismatch', 'eof'): 2, ('after_mismatch', 'one'): 1, ('outside', 'one'): 2})
        result = parse(START, MISMATCH, END, READ)
        self.assertEqual((result['inside'], result['outside'], result['after_mismatch']), (0, 1, 0))

    def test_no_local_mismatch(self):
        for lines, scope in [((START, READ, END), 'not_seen'), ((MISMATCH, START, READ, END), 'outside'),
                             ((START, READ, END, MISMATCH), 'outside')]:
            result = parse(*lines)
            self.assertEqual((result['mismatch'], result['inside']), (scope, 1))
            self.assertEqual(result['classes'][0]['position'], 'inside')
            self.assertIsNone(result['before_mismatch'])
            self.assertIsNone(result['after_mismatch'])

    def test_missing_window(self):
        for lines in ((READ,), (START, READ, MISMATCH), (MISMATCH, READ, END), (LIMIT, END)):
            result = parse(*lines)
            self.assertEqual(result['status'], 'missing_window')
            for field in ('inside', 'outside', 'before_mismatch', 'after_mismatch'):
                self.assertIsNone(result[field])
            self.assertTrue(all(row['position'] == 'unknown' for row in result['classes']))

    def test_invalid_window(self):
        for start, end, mismatch in ((2, 0, 3), (0, 0, 2), (-1, 2, 3), (0, 4, 2), (0, 2, 1),
                                     (0, 2, 2), (1, 2, 3), (0, 2, -1), (False, 2, 3)):
            seen = {'init_user0_start': start, 'init_user0': end, 'version_mismatch': mismatch}
            self.assertEqual(de_window([START, READ, END, MISMATCH], seen),
                             {'status': 'invalid', 'reason': 'invalid_window'})

    def test_allowed_fields(self):
        for size, result, encrypted in itertools.product(('zero', 'one', 'many'),
                                                        ('error', 'eof', 'one', 'many'), (0, 1)):
            line = f'T97: de-read size={size} result={result} encrypted={encrypted}'.encode()
            self.assertEqual(parse(START, MISMATCH, line, END)['classes'], [{
                'position': 'after_mismatch', 'size': size, 'result': result,
                'encrypted': encrypted, 'count': 1}])

    def test_mapping_classes(self):
        for slot, layer in itertools.product(('address', 'hole', 'reserved', 'unknown'),
                                             ('block', 'fs', 'unknown')):
            line = READ + f' first={slot} layer={layer}'.encode()
            result = parse(START, line, line, MISMATCH, END)
            self.assertEqual(result['classes'], [{'position': 'before_mismatch', 'size': 'one',
                             'result': 'one', 'encrypted': 1, 'first': slot, 'layer': layer, 'count': 2}])
        events = [READ + b' first=' + tag + b' layer=block' for tag in (b'address', b'hole')]
        result = parse(START, *events, MISMATCH, OTHER, END)
        self.assertEqual([row.get('first') for row in result['classes']], [None, 'address', 'hole'])
        self.assertEqual(result['before_mismatch'], 2)
        self.assertEqual(parse(START, *events * 4, LIMIT, END)['status'], 'limited')
        self.assertEqual(parse(START, *events * 4, OTHER, END)['reason'], 'sample_overflow')

    def test_mapping_rejects_malformed_fields(self):
        suffix = b' first=address layer=block'
        for bad in (OTHER + suffix, READ[:-1] + b'0' + suffix, READ.replace(b'one', b'many', 1) + suffix,
                    READ.replace(b'result=one', b'result=eof') + suffix, READ + b' first=address',
                    READ + b' layer=fs', READ + b' first=91234 layer=block', READ + b' first=hole layer=x',
                    READ + suffix + b' PRIVATE', READ + suffix + suffix, READ + suffix + b'\x00'):
            self.assertEqual(parse(START, bad, END), {'status': 'invalid', 'reason': 'malformed_record'})

    def test_io_classes(self):
        base = READ + b' first=address layer=block'
        for fmt, pre, io_class in itertools.product(
                ('v1-4k', 'v2-4k', 'v2-512', 'v2-iv32-4k', 'v2-iv64-4k', 'other', 'unknown'),
                ('absent', 'ready', 'pending', 'unknown'),
                ('none', 'noctx-ok', 'ctx-noprofile-ok', 'ctx-profile-ok', 'pending', 'error', 'ambiguous', 'unknown')):
            tag = base + f' format={fmt} pre={pre} io={io_class}'.encode()
            result = parse(START, tag, tag, base, MISMATCH, END)
            self.assertEqual(result['classes'][1], {'position': 'before_mismatch', 'size': 'one', 'result': 'one',
                             'encrypted': 1, 'first': 'address', 'layer': 'block', 'format': fmt,
                             'pre': pre, 'io': io_class, 'count': 2})
            self.assertNotIn('io', result['classes'][0])
        cold = base + b' format=v1-4k pre=absent io=ctx-noprofile-ok'
        hot = base + b' format=v1-4k pre=ready io=none'
        self.assertEqual(len(parse(START, cold, hot, MISMATCH, hot, END)['classes']), 3)

    def test_io_fields_must_be_complete_and_redacted(self):
        base = READ + b' first=address layer=block'
        fields = b' format=v2-4k pre=absent io=ctx-noprofile-ok'
        for bad in (READ + fields, OTHER + fields, base + fields * 2, base + fields + b' PRIVATE',
                    base + fields.replace(b'v2-4k', b'91234'), base + fields.replace(b' pre=absent', b''),
                    base + fields.replace(b' format=v2-4k', b''), base + fields.split(b' io=')[0],
                    base + fields.replace(b'ctx-noprofile-ok', b'key'), base + fields + b'\x00'):
            self.assertEqual(parse(START, bad, END), {'status': 'invalid', 'reason': 'malformed_record'})

    def test_limit_interleaving(self):
        samples = [READ] * 8
        self.assertEqual(parse(START, *samples, END)['status'], 'observed')
        for i in range(9):
            result = parse(START, *samples[:i], LIMIT, *samples[i:], MISMATCH, END)
            self.assertEqual((result['status'], result['limit'], result['inside']),
                             ('limited', 'before_mismatch', 8))
            self.assertEqual(result['classes'][0]['count'], 8)
        self.assertEqual(parse(START, MISMATCH, LIMIT, END)['limit'], 'after_mismatch')
        self.assertEqual(parse(LIMIT, START, READ, END)['limit'], 'outside')
        self.assertEqual(parse(START, LIMIT, END)['status'], 'limited')

    def test_global_budget(self):
        for lines in ([READ] * 9, [READ] * 4 + [START, LIMIT] + [OTHER] * 4 + [END, READ]):
            self.assertEqual(parse(*lines), {'status': 'invalid', 'reason': 'sample_overflow'})
        self.assertEqual(parse(LIMIT, START, READ, LIMIT, END),
                         {'status': 'invalid', 'reason': 'duplicate_limit'})

    def test_malformed_fails_closed(self):
        for bad in (READ + b' PRIVATE', b'app: ' + READ, READ + b'\n', READ + b'\x00', READ[:-1],
                    READ.replace(b'one', b'PRIVATE', 1), READ.replace(b'result=one', b'result=\xff'),
                    READ.replace(b'1', b'01'), READ.replace(b'1', b'2'), READ.replace(b': ', b':\t'),
                    READ.replace(b'T97:', b'T97'), READ.upper(), LIMIT + b' 91234',
                    b'T97: de-read size=one encrypted=1 result=one', b'T97: de-read /example/91234'):
            self.assertEqual(parse(START, READ, MISMATCH, END, bad),
                             {'status': 'invalid', 'reason': 'malformed_record'})

    def test_pure_serializable_and_redacted(self):
        lines = [START, READ, MISMATCH, END]
        seen = {'init_user0_start': 0, 'init_user0': 3, 'version_mismatch': 2, 'PRIVATE': 91234}
        original = lines.copy(), seen.copy()
        output = io.StringIO()
        with redirect_stdout(output), redirect_stderr(output):
            for result in (de_window(lines, seen), parse(READ + MISMATCH), parse(READ), parse(LIMIT)):
                self.assertNotRegex(json.dumps(result), r'PRIVATE|91234|/|xff|T97')
        self.assertEqual(output.getvalue(), '')
        self.assertEqual((lines, seen), original)


if __name__ == '__main__':
    unittest.main()
