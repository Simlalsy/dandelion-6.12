#!/usr/bin/env python3
"""Summarize T97 read observations in one already selected, timestamp-stripped boot."""
from collections import Counter
import re


SAMPLE = re.compile(rb'T97: de-read size=(zero|one|many) result=(error|eof|one|many) encrypted=([01])'
                    rb'(?: first=(address|hole|reserved|unknown) layer=(block|fs|unknown)'
                    rb'(?: format=(v1-4k|v2-4k|v2-512|v2-iv32-4k|v2-iv64-4k|other|unknown)'
                    rb' pre=(ready|pending|absent|unknown)'
                    rb' io=(none|noctx-ok|ctx-noprofile-ok|ctx-profile-ok|pending|error|ambiguous|unknown))?)?')
MARKER = re.compile(rb'T97(?:\s*:\s*|\s+)de(?:\b|_?read)', re.I)
LIMIT = b'T97: de-read limit'


def de_window(lines, seen):
    samples = []
    limit = None
    for i, line in enumerate(lines):
        if line == LIMIT:
            if limit is not None:
                return {'status': 'invalid', 'reason': 'duplicate_limit'}
            # Budget allocation is atomic, but a pending sample may print after the limit.
            limit = i
        elif match := SAMPLE.fullmatch(line):
            if len(samples) == 8:
                return {'status': 'invalid', 'reason': 'sample_overflow'}
            size, result, encrypted, *details = match.groups()
            if details[0] and (size, result, encrypted) != (b'one', b'one', b'1'):
                return {'status': 'invalid', 'reason': 'malformed_record'}
            samples.append((i, size, result, encrypted, tuple((v or b'').decode() for v in details)))
        elif MARKER.search(line):
            return {'status': 'invalid', 'reason': 'malformed_record'}
    if not samples and limit is None:
        return None

    start = seen.get('init_user0_start')
    end = seen.get('init_user0')
    mismatch = seen.get('version_mismatch')
    window = start is not None and end is not None
    anchors = [i for i in (start, end, mismatch) if i is not None]
    if (any(type(i) is not int or not 0 <= i < len(lines) for i in anchors)
            or len(set(anchors)) != len(anchors) or (window and start >= end)
            or limit in anchors or any(row[0] in anchors for row in samples)):
        return {'status': 'invalid', 'reason': 'invalid_window'}

    if mismatch is None:
        scope = 'not_seen'
    elif not window:
        scope = 'unknown'
    else:
        scope = 'inside' if start < mismatch < end else 'outside'

    def position(i):
        if not window:
            return 'unknown'
        if not start < i < end:
            return 'outside'
        if scope != 'inside':
            return 'inside'
        return 'before_mismatch' if i < mismatch else 'after_mismatch'

    counts = Counter()
    classes = Counter()
    for i, size, result, encrypted, details in samples:
        where = position(i)
        counts[where] += 1
        classes[where, size.decode(), result.decode(), int(encrypted), details] += 1

    return {
        'status': 'missing_window' if not window else 'limited' if limit is not None else 'observed',
        'count': len(samples),
        'inside': len(samples) - counts['outside'] if window else None,
        'outside': counts['outside'] if window else None,
        'mismatch': scope,
        'before_mismatch': counts['before_mismatch'] if scope == 'inside' else None,
        'after_mismatch': counts['after_mismatch'] if scope == 'inside' else None,
        'limit': position(limit) if limit is not None else 'not_seen',
        'classes': [
            {'position': where, 'size': size, 'result': result, 'encrypted': encrypted, 'count': n,
             **{key: value for key, value in zip(('first', 'layer', 'format', 'pre', 'io'), details) if value}}
            for (where, size, result, encrypted, details), n in sorted(classes.items())
        ],
    }
