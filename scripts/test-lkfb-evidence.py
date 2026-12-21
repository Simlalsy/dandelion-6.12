#!/usr/bin/env python3
"""Exercise the LKFB whitelist with fabricated in-memory records only."""
import io
import json
from pathlib import Path
import runpy
import stat
import unittest
from contextlib import redirect_stderr, redirect_stdout
from types import SimpleNamespace
from unittest.mock import patch

SCRIPT = runpy.run_path(str(Path(__file__).with_name('lkfb-evidence.py')))
analyze = SCRIPT['analyze']
BOOT = b'Booting Linux on physical CPU 0x0000000000 [0x410fd034]'
BANNER = b'Linux version 6.12.97-private (tester@SECRET) (clang version 18.1.3) #92 SMP PREEMPT'
SUPPLIED = b'LKFB: validated one-frame device supplied'
PREFIX = b'simple-framebuffer simple-framebuffer: '
FRAME = PREFIX + b'framebuffer at 0x7ec50000, 0x47e000 bytes'
MODE = PREFIX + b'format=a8r8g8b8, mode=720x1600x32, linelength=2944'
REGISTERED = PREFIX + b'fb0: simplefb registered!'
INIT = b'Run /init as init process'
KERNEL = [SUPPLIED, FRAME, MODE, REGISTERED, INIT]
TREE = b'LKTEST: embedded virt tree active'
TEST = [TREE, b'LKTEST: devtmpfs 0600 and sysfs 29:0 match single frame',
        b'LKTEST: inherited bytes preserved', b'LKTEST: bars written and next page denied',
        b'LKTEST: fresh dev empty with sysfs still registered', b'reboot: Power down']
NO_FB = b'LKTEST: no framebuffer registered'
PM = b'mtk-power-controller 10006000.clock-controller:power-controller: T55: '
OFF = PM + b'disp power_off done'
CLK = b'clk: Not disabling unused clocks'
GENPD = b'PM: genpd: Not disabling unused power domains'


def stamp(us, message):
    return b'[%5d.%06d] %s\n' % (us // 1000000, us % 1000000, message)


def log(messages):
    return stamp(0, BOOT) + stamp(0, BANNER) + b''.join(stamp(552344 + i, msg) for i, msg in enumerate(messages))


def cli(blob, *options, mode=stat.S_IFREG, size=None):
    fake = SimpleNamespace(st_mode=mode, st_size=len(blob) if size is None else size)
    out, err = io.StringIO(), io.StringIO()
    with patch.object(Path, 'lstat', return_value=fake), patch.object(Path, 'open', return_value=io.BytesIO(blob)), \
            redirect_stdout(out), redirect_stderr(err):
        rc = SCRIPT['main']([*options, 'PRIVATE.log'])
    if err.getvalue():
        raise AssertionError('unexpected diagnostic on stderr')
    return rc, json.loads(out.getvalue())


class LkfbEvidence(unittest.TestCase):
    def test_exact_time_and_redaction(self):
        blob = log(KERNEL + [b'init: SECRET user path /data/UNKNOWN', b'T57: ENTER pid=1',
                            b'init: init second stage started!'])
        rc, result = cli(blob, '--expect-build', '92')
        self.assertEqual(rc, 0)
        self.assertEqual(result['events'][1], {'event': 'one_frame_match', 'time_us': 552345})
        self.assertEqual([e['event'] for e in result['events']], [
            'lkfb_supplied', 'one_frame_match', 'frame_mode_match', 'fb0_registered',
            'run_init', 'outer_init', 'android_second_stage'])
        self.assertTrue(result['one_frame_before_init'])
        self.assertEqual(result['synthetic_test'], 'not_seen')
        self.assertEqual(result['scanout'], 'unverified')
        self.assertNotRegex(json.dumps(result), r'(?i)private|secret|unknown|/|0x|6\.12|clang|tester|pid=')
        self.assertEqual(analyze(blob.replace(b'\n', b'\r\n')), result)
        extra = analyze(blob + stamp(999999999999999, OFF))
        self.assertEqual(extra['events'][-1]['time_us'], 999999999999999)

    def test_synthetic_positive_negative(self):
        rc, good = cli(log(KERNEL + TEST))
        self.assertEqual((rc, good['synthetic_test'], good['one_frame_before_init']), (0, 'cpu_frame_verified', True))
        rc, absent = cli(log([INIT, TREE, NO_FB, TEST[-1]]))
        self.assertEqual((rc, absent['synthetic_test'], absent['one_frame_before_init']), (0, 'no_framebuffer', False))
        self.assertEqual([e['event'] for e in absent['events']], ['run_init', 'test_virt_tree', 'test_no_fb', 'power_down'])
        for i in range(len(TEST)):
            self.assertEqual(cli(log(KERNEL + TEST[:i] + TEST[i + 1:]))[0], 1)
        for extra in ([TREE, NO_FB], [TREE, b'LKTEST: failed SECRET'], [TREE, b'T57: ENTER pid=1'],
                      [TEST[1], TREE], TEST + [OFF]):
            self.assertEqual(cli(log(KERNEL + extra))[0], 1)

    def test_optional_coldboot(self):
        add = b'LKTEST: coldboot add graphics fb0 29:0 delivered'
        good = KERNEL + TEST[:-1] + [add, TEST[-1]]
        rc, result = cli(log(good))
        self.assertEqual(rc, 0)
        self.assertEqual(result['synthetic_test'], 'cpu_frame_verified')
        self.assertTrue(result['synthetic_coldboot_add'])
        self.assertNotIn('ueventd', json.dumps(result))
        self.assertFalse(analyze(log(KERNEL + TEST))['synthetic_coldboot_add'])
        echoed = KERNEL + TEST[:-1] + [b'echo ' + add, TEST[-1]]
        self.assertFalse(analyze(log(echoed))['synthetic_coldboot_add'])
        for bad in (KERNEL + TEST[:-2] + [add] + TEST[-2:], KERNEL + TEST + [add],
                    good[:-1] + [add, TEST[-1]], [INIT, TREE, NO_FB, add, TEST[-1]], KERNEL + [add]):
            self.assertEqual(cli(log(bad))[0], 1)

    def test_power_and_dma(self):
        messages = [PM + b'scpsys probe start', PM + b'disp power_on enter', PM + b'disp clocks_ready',
                    PM + b'disp pwr_ack_ret=0', PM + b'disp power_on done', PM + b'scpsys provider added',
                    b'mediatek-drm mediatek-drm.3.auto: Need at least one OVL device', CLK, GENPD,
                    b'mtk-iommu 10205000.m4u: Cannot accommodate DMA translation for IOMMU page tables',
                    b'mtk-iommu 10205000.m4u: Failed to alloc io pgtable', INIT, PM + b'disp power_off enter',
                    PM + b'disp power_off ack_ret=0', OFF]
        result = analyze(log(messages) + stamp(552358, OFF))
        self.assertEqual(result['evidence'], 'insufficient')
        self.assertEqual([x['event'] for x in result['events']], [
            'scpsys_probe', 'disp_on_enter', 'disp_clocks_ready', 'disp_on_ack', 'disp_on_done',
            'scpsys_provider', 'no_ovl', 'clk_cleanup_skipped', 'genpd_cleanup_skipped',
            'pgtable_translation_rejected', 'pgtable_alloc_failed', 'run_init', 'disp_off_enter',
            'disp_off_ack', 'disp_off_done', 'disp_off_done'])
        self.assertEqual(result['events'][-1]['time_us'], result['events'][-2]['time_us'])
        self.assertFalse(result['one_frame_before_init'])
        for left, right in ((CLK, b'clk: Disabling unused clocks'), (GENPD, b'PM: genpd: Disabling unused power domains')):
            self.assertEqual(analyze(log([left, right]))['evidence'], 'contradictory')

    def test_no_substring_or_echo(self):
        for token in KERNEL + TEST + [OFF, CLK, GENPD, NO_FB]:
            for altered in (b'app: ' + token, b'echo ' + token, b'[    0.123456] ' + token,
                            b' ' + token, token + b' SECRET', b'init: "' + token + b'"'):
                result = analyze(log([altered]))
                self.assertFalse(result.get('events'))
                self.assertEqual(result['evidence'], 'insufficient')
                self.assertNotIn('SECRET', json.dumps(result))
        for i in range(len(KERNEL)):
            self.assertEqual(cli(log(KERNEL[:i] + [b'echo ' + KERNEL[i]] + KERNEL[i + 1:]))[0], 1)
        self.assertEqual(cli(log([REGISTERED[len(PREFIX):], b'other: ' + REGISTERED]))[1]['events'], [])

    def test_layout_mismatch(self):
        for old, new, event in [(b'0x7ec50000', b'0x123abcde', 'frame_resource_mismatch'),
                                (b'0x47e000', b'0xfb0000', 'frame_resource_mismatch'),
                                (b'2944', b'2880', 'frame_mode_mismatch'),
                                (b'a8r8g8b8', b'x8b8g8r8', 'frame_mode_mismatch'),
                                (b'720x1600x32', b'736x1600x32', 'frame_mode_mismatch')]:
            rc, result = cli(log(KERNEL).replace(old, new))
            self.assertEqual(rc, 1)
            self.assertFalse(result['one_frame_before_init'])
            self.assertIn(event, [x['event'] for x in result['events']])
            self.assertNotIn(new.decode(), json.dumps(result))
        busy = analyze(log([SUPPLIED, PREFIX + b'error -EBUSY: LK framebuffer in use', INIT]))
        self.assertIn('resource_busy', [x['event'] for x in busy['events']])

    def test_order_and_duplicate(self):
        for messages in (KERNEL + [SUPPLIED], KERNEL[:2] + [FRAME] + KERNEL[2:],
                         [INIT] + KERNEL[:-1], [FRAME, SUPPLIED, MODE, REGISTERED, INIT],
                         [SUPPLIED, REGISTERED, MODE, FRAME, INIT], KERNEL + [CLK],
                         KERNEL + [b'init: init second stage started!', b'T57: ENTER pid=1']):
            self.assertEqual(analyze(log(messages))['evidence'], 'contradictory')
        self.assertEqual(analyze(log(KERNEL) + stamp(1, OFF))['reason'], 'time_regression')

    def test_bounded_and_malformed(self):
        blob = log(KERNEL)
        for bad in (b'', blob[1:], blob[:-1], blob + blob, stamp(0, BOOT), blob + b'noise\n',
                    blob.replace(b'    0.', b' 0.'), blob.replace(b'.552345', b'.55234'),
                    blob.replace(b'Linux version 6.12.97', b'Linux version 6.12.98'),
                    blob + stamp(600000, b'\0'), blob + stamp(600000, b'\r' + REGISTERED),
                    blob + stamp(600000, b'\x1b[2J'), blob + stamp(600000, b'x' * SCRIPT['MAX_LINE']),
                    blob + b'\n' * SCRIPT['MAX_BYTES'], log([OFF] * (SCRIPT['MAX_EVENTS'] + 1))):
            self.assertNotEqual(analyze(bad)['evidence'], 'sufficient')
        for options in (['--expect-build', '91'], ['--expect-build', 'SECRET'], ['--expect-build', '0'],
                        ['--expect-build', '1000000'], ['--other=SECRET'], ['--expect', '92']):
            rc, result = cli(blob, *options)
            self.assertEqual(rc, 1)
            self.assertNotRegex(json.dumps(result), 'SECRET|PRIVATE|92|91')
        for options in ({'mode': stat.S_IFIFO}, {'mode': stat.S_IFLNK}, {'size': len(blob) + 1},
                        {'size': SCRIPT['MAX_BYTES'] + 1}):
            self.assertEqual(cli(blob, **options)[0], 1)


if __name__ == '__main__':
    unittest.main()
