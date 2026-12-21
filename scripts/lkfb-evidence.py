#!/usr/bin/env python3
"""Extract allowlisted boot events from one 6.12.97 console, never proof of scanout."""
import argparse
import json
from pathlib import Path
import re
import stat

MAX_BYTES = 0x40000
MAX_LINE = 4096
MAX_EVENTS = 256
LINE = re.compile(rb'\[( {0,4}(?:0|[1-9][0-9]{0,8}))\.([0-9]{6})\] ([^\x00-\x08\x0a-\x1f\x7f]*)')
BOOT = re.compile(rb'Booting Linux on physical CPU 0x[0-9a-f]{10} \[0x[0-9a-f]{8}\]')
BANNER = re.compile(rb'Linux version 6\.12\.97(?:[-+.][a-zA-Z0-9._+-]{0,128})? '
                    rb'\([\x20-\x22\x24-\x7e]+\) #([1-9][0-9]{0,5}) SMP(?: [\x20-\x22\x24-\x7e]+)?')
PM = b'mtk-power-controller 10006000.clock-controller:power-controller: T55: '
M4U = b'mtk-iommu 10205000.m4u: '
EVENTS = {
    b'LKFB: validated one-frame device supplied': 'lkfb_supplied',
    PM + b'scpsys probe start': 'scpsys_probe',
    PM + b'scpsys provider added': 'scpsys_provider',
    PM + b'disp power_on enter': 'disp_on_enter',
    PM + b'disp clocks_ready': 'disp_clocks_ready',
    PM + b'disp pwr_ack_ret=0': 'disp_on_ack',
    PM + b'disp power_on done': 'disp_on_done',
    PM + b'disp power_off enter': 'disp_off_enter',
    PM + b'disp power_off ack_ret=0': 'disp_off_ack',
    PM + b'disp power_off done': 'disp_off_done',
    b'clk: Not disabling unused clocks': 'clk_cleanup_skipped',
    b'clk: Disabling unused clocks': 'clk_cleanup_started',
    b'PM: genpd: Not disabling unused power domains': 'genpd_cleanup_skipped',
    b'PM: genpd: Disabling unused power domains': 'genpd_cleanup_started',
    b'regulator: Not disabling unused regulators': 'regulator_cleanup_skipped',
    M4U + b'Failed to alloc io pgtable': 'pgtable_alloc_failed',
    M4U + b'Cannot accommodate DMA translation for IOMMU page tables': 'pgtable_translation_rejected',
    b'Run /init as init process': 'run_init',
    b'T57: ENTER pid=1': 'outer_init',
    b'init: init second stage started!': 'android_second_stage',
    b'LKTEST: embedded virt tree active': 'test_virt_tree',
    b'LKTEST: devtmpfs 0600 and sysfs 29:0 match single frame': 'test_fb0_mode',
    b'LKTEST: inherited bytes preserved': 'test_inherited_bytes',
    b'LKTEST: bars written and next page denied': 'test_bars_and_bounds',
    b'LKTEST: fresh dev empty with sysfs still registered': 'test_fresh_dev',
    b'LKTEST: coldboot add graphics fb0 29:0 delivered': 'test_coldboot_add',
    b'LKTEST: no framebuffer registered': 'test_no_fb',
    b'reboot: Power down': 'power_down',
}
NO_OVL = re.compile(rb'mediatek-drm mediatek-drm\.(?:0|[1-9][0-9]{0,4})\.auto: Need at least one OVL device')
PDEV = b'simple-framebuffer simple-framebuffer: '
TEST = ('test_virt_tree', 'test_fb0_mode', 'test_inherited_bytes', 'test_bars_and_bounds', 'test_fresh_dev')
REGISTRATION = ('lkfb_supplied', 'one_frame_match', 'frame_mode_match', 'fb0_registered', 'run_init')
FB_SIZE = re.compile(rb'framebuffer at 0x[0-9a-f]{1,16}, 0x[0-9a-f]{1,8} bytes')
FB_MODE = re.compile(rb'format=[axrgb0-9]{1,16}, mode=[0-9]{1,5}x[0-9]{1,5}x[0-9]{1,3}, linelength=[0-9]{1,8}')
FB = {
    b'format=a8r8g8b8, mode=720x1600x32, linelength=2944': 'frame_mode_match',
    b'fb0: simplefb registered!': 'fb0_registered',
    b'error -EBUSY: LK framebuffer in use': 'resource_busy',
    b'error -16: LK framebuffer in use': 'resource_busy',
}
REPEATABLE = {'disp_on_enter', 'disp_clocks_ready', 'disp_on_ack', 'disp_on_done',
              'disp_off_enter', 'disp_off_ack', 'disp_off_done', 'pgtable_alloc_failed',
              'pgtable_translation_rejected', 'no_ovl'}


def invalid(reason, contradictory=False):
    return {'evidence': 'contradictory' if contradictory else 'insufficient', 'reason': reason}


def fb_event(body):
    if FB_SIZE.fullmatch(body):
        if body == b'framebuffer at 0x7ec50000, 0x47e000 bytes':
            return 'one_frame_match'
        return 'frame_resource_mismatch'
    if body in FB:
        return FB[body]
    if FB_MODE.fullmatch(body):
        return 'frame_mode_mismatch'
    if re.fullmatch(rb'Unable to (?:register simplefb|acquire aperture): -[1-9][0-9]{0,3}', body):
        return 'fb_probe_failed'
    return None


def analyze(log, *, expected_build=None):
    if not isinstance(log, bytes) or not 0 < len(log) <= MAX_BYTES or not log.endswith(b'\n'):
        return invalid('invalid_console')
    if expected_build is not None and (type(expected_build) is not int or not 1 <= expected_build <= 999999):
        return invalid('invalid_build')
    events = []
    seen = set()
    last = 0
    for index, raw in enumerate(log[:-1].split(b'\n')):
        if len(raw) > MAX_LINE:
            return invalid('line_too_long')
        match = LINE.fullmatch(raw.removesuffix(b'\r'))
        if not match or match[1] != b'%5d' % int(match[1]):
            return invalid('broken_record')
        timestamp = int(match[1]) * 1_000_000 + int(match[2])
        if timestamp < last:
            return invalid('time_regression', True)
        last = timestamp
        message = match[3]
        if index == 0:
            if timestamp or not BOOT.fullmatch(message):
                return invalid('missing_boot')
            continue
        if index == 1:
            banner = BANNER.fullmatch(message)
            if timestamp or not banner:
                return invalid('missing_banner')
            if expected_build is not None and int(banner[1]) != expected_build:
                return invalid('build_mismatch')
            continue
        if message.startswith((b'Booting Linux ', b'Linux version ')):
            return invalid('mixed_boot', True)
        event = EVENTS.get(message)
        if NO_OVL.fullmatch(message):
            event = 'no_ovl'
        if message.startswith(PDEV):
            event = fb_event(message[len(PDEV):])
        if not event:
            if message.startswith(b'LKTEST: '):
                return invalid('unrecognized_test_record')
            continue
        if 'run_init' in seen and (message.startswith(PDEV) or event in {
                'lkfb_supplied', 'clk_cleanup_started', 'clk_cleanup_skipped',
                'genpd_cleanup_started', 'genpd_cleanup_skipped'}):
            return invalid('late_kernel_event', True)
        if event in seen and event not in REPEATABLE:
            return invalid('duplicate_event', True)
        if len(events) >= MAX_EVENTS:
            return invalid('event_limit')
        if 'power_down' in seen:
            return invalid('after_power_down', True)
        events.append({'event': event, 'time_us': timestamp})
        seen.add(event)

    if index < 1:
        return invalid('missing_banner')
    for choices in ({'one_frame_match', 'frame_resource_mismatch'}, {'frame_mode_match', 'frame_mode_mismatch'},
                    {'fb0_registered', 'fb_probe_failed', 'resource_busy', 'test_no_fb'},
                    {'clk_cleanup_started', 'clk_cleanup_skipped'}, {'genpd_cleanup_started', 'genpd_cleanup_skipped'}):
        if len(choices & seen) > 1:
            return invalid('conflicting_events', True)
    positive = TEST + (('test_coldboot_add',) if 'test_coldboot_add' in seen else ())
    if 'test_no_fb' in seen and set(positive[1:]) & seen:
        return invalid('mixed_test', True)
    negative = ('test_virt_tree', 'test_no_fb')
    probe = negative if 'test_no_fb' in seen else positive
    order = [item['event'] for item in events]
    for sequence in (REGISTRATION + probe + ('power_down',), ('run_init', 'outer_init', 'android_second_stage')):
        positions = [order.index(name) for name in sequence if name in seen]
        if positions != sorted(positions):
            return invalid('event_order', True)
    registered = set(REGISTRATION) <= seen
    synthetic = 'not_seen'
    if any(name.startswith('test_') for name in seen):
        if {'outer_init', 'android_second_stage'} & seen:
            return invalid('mixed_test', True)
        synthetic = 'incomplete'
        if set(('run_init', *probe, 'power_down')) <= seen:
            if registered:
                synthetic = 'cpu_frame_verified'
            elif 'test_no_fb' in seen and not set(REGISTRATION[:-1]) & seen:
                synthetic = 'no_framebuffer'
    sufficient = (registered and synthetic != 'incomplete') or synthetic == 'no_framebuffer'
    return {'evidence': 'sufficient' if sufficient else 'insufficient', 'events': events,
            'one_frame_before_init': registered, 'synthetic_test': synthetic,
            'synthetic_coldboot_add': synthetic == 'cpu_frame_verified' and 'test_coldboot_add' in seen,
            'scanout': 'unverified'}


class Parser(argparse.ArgumentParser):
    def error(self, message):
        raise ValueError


def main(argv=None):
    parser = Parser(description=__doc__, allow_abbrev=False, prog='lkfb-evidence.py')
    parser.add_argument('--expect-build', metavar='N')
    parser.add_argument('file', type=Path)
    try:
        args = parser.parse_args(argv)
        if args.expect_build is not None and not re.fullmatch('[1-9][0-9]{0,5}', args.expect_build):
            raise ValueError
        info = args.file.lstat()
        if not stat.S_ISREG(info.st_mode) or not 0 < info.st_size <= MAX_BYTES:
            raise ValueError
        with args.file.open('rb') as stream:
            log = stream.read(MAX_BYTES + 1)
        if len(log) != info.st_size:
            raise ValueError
        result = analyze(log, expected_build=int(args.expect_build) if args.expect_build else None)
    except (OSError, ValueError):
        result = invalid('invalid_input')
    print(json.dumps(result, sort_keys=True, separators=(',', ':')))
    return int(result['evidence'] != 'sufficient')


if __name__ == '__main__':
    raise SystemExit(main())
