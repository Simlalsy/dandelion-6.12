#!/usr/bin/env python3
"""Synthetic, in-memory regression cases for android-init-evidence.py."""
import io
import json
import runpy
import struct
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from unittest.mock import patch

script = runpy.run_path(str(Path(__file__).with_name('android-init-evidence.py')))
analyze = script['analyze']


def action(name):
    return b'init: processing action (' + name + b') from (/private/init.rc:12345)'


def log(rows):
    return b''.join(b'[    %d.000000] %s\n' % (max(0, i - 1), row) for i, row in enumerate(rows))


USER = b'exec 92341 (/system/bin/vdc --wait cryptfs init_user0)'
MISMATCH = b'vold: Version mismatch, expected 1 got \xffsecret'
PANIC = b'Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000'
ROWS = [
    b'Booting Linux on physical CPU 0x0000 [0x1234]',
    b'Linux version 6.12.97-private (secret@private) #79 SMP',
    b'T57: ENTER pid=1',
    b'T61Y: DM_SUMMARY created=5 loaded=5 resumed=5 active_ro=5 expected=5',
    b'T61I: MODE selinux_setup wait_rounds=230 timeout_ms=23000',
    b'T61E: CLONE mode=newns_newpid pid=91234',
    b'init: init second stage started!', action(b'early-init'), action(b'early-init'),
    b"init: starting service 'apexd-bootstrap'...",
    b"init: Service 'apexd-bootstrap' (pid 91234) exited with status 0 waiting took 0.1 seconds",
    action(b'init'), action(b'late-init'), action(b'early-fs'), action(b'fs'),
    b"init: Command 'mount_all /private/fstab --early' action=fs (/private/init.rc:12345) took 3ms and succeeded",
    action(b'post-fs'), action(b'late-fs'), b"init: starting service 'keystore2'...",
    b'init: [libfs_mgr]__mount(source=/dev/block/by-name/userdata,target=/data,type=f2fs)=0: Success',
    b'init: [libfs_mgr]/data is file encrypted',
    b"init: Command 'mount_all /private/fstab --late' action=late-fs (/private/init.rc:12345) took 3ms and succeeded",
    action(b'post-fs-data'),
    b"init: starting service 'exec 91234 (/system/bin/vdc --wait cryptfs enablefilecrypto)'...",
    b"init: Service 'exec 91234 (/system/bin/vdc --wait cryptfs enablefilecrypto)' (pid 91234) exited with status 0",
    b"init: Service 'keystore2' (pid 91234) exited with status 1",
    b'vold: keystore2 Communication with Keystore earlyBootEnded failed error: -129',
    b"init: starting service '" + USER + b"'...", MISMATCH,
    b"init: Service '" + USER + b"' (pid 91234) exited with status 25",
    b'init: Exec service failed, status 25: Rebooting into recovery, reason: init_user0_failed',
    b'init: Could not reboot into recovery: /private/secret',
    PANIC, b'CPU: 1 UID: 0 PID: 1 Comm: iS01 Not tainted 6.12.97-private #79',
    b'---[ end ' + PANIC + b' ]---',
]
GOOD = log(ROWS)


def cli(data, *args):
    output = io.StringIO()
    with patch.object(Path, 'read_bytes', return_value=data), redirect_stdout(output):
        code = script['main']([*args, __file__])
    return code, json.loads(output.getvalue())


class Evidence(unittest.TestCase):
    def test_diagnostic_not_boot_success(self):
        rc, result = cli(GOOD)
        self.assertEqual((rc, result['evidence'], result['stage']), (0, 'sufficient', 'post-fs-data'))
        self.assertEqual(result['kernel'], {'version': '6.12.97', 'build': 79, 'panic': 'outer_exit_sighup', 'fault': False})
        self.assertEqual(result['exits'], {'apexd-bootstrap': 0, 'enablefilecrypto': 0, 'keystore2': 1, 'init_user0': 25})
        self.assertTrue(all(result['mounts'].values()))
        self.assertTrue(result['init_user0_recovery_requested'] and result['recovery_setup_failed_seen'])
        self.assertTrue(result['version_mismatch_during_init_user0'])
        self.assertNotRegex(json.dumps(result), r'private|secret|91234|92341|12345|/|iS01')

    def test_expected_build(self):
        other = GOOD.replace(b'#79', b'#80')
        self.assertEqual(cli(GOOD, '--expect-build', '79'), cli(GOOD))
        self.assertEqual(cli(GOOD + other, '--expect-build', '80'), cli(other))
        rejected = {'evidence': 'insufficient', 'reason': 'build_mismatch',
                    'expected_build': 80, 'observed_build': 79}
        self.assertEqual(analyze(GOOD, expected_build=80), rejected)
        self.assertEqual(cli(other + GOOD, '--expect-build', '80'), (1, rejected))
        self.assertEqual(cli(GOOD + log(ROWS[:1]), '--expect-build', '79')[1]['reason'], 'missing_build')
        for value in ('0', '-1', '1000000', 'secret'):
            self.assertEqual(cli(GOOD, '--expect-build', value),
                             (1, {'evidence': 'insufficient', 'reason': 'invalid_input'}))

    def test_latest_only(self):
        old = log(ROWS[:-3] + [action(b'boot'), b'BUG: stale'] + ROWS[-3:])
        self.assertEqual(analyze(old + GOOD), analyze(GOOD))
        current = analyze(old + log(ROWS[:7]))
        self.assertEqual((current['evidence'], current['stage']), ('insufficient', 'second-stage'))
        self.assertIsNone(current['exits']['init_user0'])
        self.assertFalse(current['kernel']['fault'])

    def test_truncation(self):
        for sample in (GOOD[5:], GOOD[:-1], GOOD + log(ROWS[:1]), log(ROWS[:-1]),
                       GOOD + log(ROWS[1:]), GOOD + log(ROWS[7:]), GOOD + b'partial\n', b''):
            self.assertNotEqual(cli(sample)[0], 0)

    def test_contradictions(self):
        for sample in (GOOD.replace(MISMATCH, MISMATCH + b'\n[   27.000000] ' + MISMATCH),
                       GOOD.replace(b'private #79', b'private #78'), GOOD.replace(b'failed, status 25', b'failed, status 0'),
                       GOOD.replace(b'92341', b'98765', 1), GOOD.replace(action(b'fs'), action(b'late-fs')),
                       GOOD.replace(b'10.000000]', b'0.000000]'), log(ROWS[:-5] + ROWS[-6:])):
            self.assertNotEqual(sample, GOOD)
            self.assertEqual(analyze(sample)['evidence'], 'contradictory')

    def test_boot_action_only(self):
        for prefix in (b'init: starting service \'bootanim\'...', b'init: TEEI_BOOT_OK', b'app: ' + action(b'boot')):
            self.assertEqual(analyze(log(ROWS[:-3] + [prefix] + ROWS[-3:]))['stage'], 'post-fs-data')
        self.assertEqual(analyze(log(ROWS[:-3] + [action(b'boot')] + ROWS[-3:]))['stage'], 'boot')

    def test_unrelated_and_out_of_window(self):
        noise = [b'app: ' + line for line in ROWS[2:] + [action(b'boot'), b'BUG: fake']]
        result = analyze(log(ROWS[:2] + noise))
        self.assertEqual(result['evidence'], 'insufficient')
        self.assertIsNone(result['stage'])
        self.assertFalse(result['version_mismatch_seen'] or result['kernel']['fault'])
        rows = ROWS.copy()
        rows.remove(MISMATCH)
        rows.insert(9, MISMATCH)
        self.assertFalse(analyze(log(rows))['version_mismatch_during_init_user0'])
        self.assertFalse(analyze(GOOD.replace(b'expected 1', b'expected 2'))['version_mismatch_seen'])

    def test_keymaster_startup(self):
        daemon = b"init: starting service 'teei_daemon'..."
        beanpod = b"init: starting service 'vendor.keymaster-4-0-beanpod'..."
        wait = (b"init: Command 'exec_start wait_for_keymaster' action=late-fs "
                b"(/private/init.rc:12345) took 0ms and failed: Service not found")
        keymaster = (b"init: Control message: Could not find 'android.hardware.keymaster@4.0::IKeymasterDevice/default' "
                     b"for ctl.interface_start from pid: 91234 (/system/bin/hwservicemanager)")
        keystore = (b"init: Control message: Could not find 'aidl/android.system.keystore2.IKeystoreService/default' "
                    b"for ctl.interface_start from pid: 92341 (/system/bin/servicemanager)")
        unlock = b'TEEI BOOT Keymaster Unlocked'
        ok = b'TEEI_BOOT_OK'
        events = [daemon, beanpod, wait, keymaster, keymaster, keystore, unlock, ok]
        i = ROWS.index(b"init: starting service 'keystore2'...")

        def sample(markers):
            return log(ROWS[:i] + markers + ROWS[i:])

        rc, result = cli(sample(events))
        self.assertEqual(rc, 0)
        self.assertEqual(result['keymaster_startup'], {
            'teei_daemon_start_requested': True, 'beanpod_start_requested': True,
            'wait_for_keymaster_not_found': True,
            'keymaster_interface_start_unmatched': {'count': 2, 'all_before_kernel_unlock': True},
            'keystore2_interface_start_unmatched': {'count': 1, 'all_before_kernel_unlock': True},
            'kernel_keymaster_unlocked_seen': True, 'teei_boot_ok_seen': True})
        self.assertNotRegex(json.dumps(result), r'private|secret|91234|92341|12345|/|IKeymasterDevice')
        self.assertEqual(analyze(sample(events) + GOOD), analyze(GOOD))
        noise = ([b'app: ' + event for event in events] + [event + b' secret' for event in events] +
                 [keymaster.replace(b'4.0', b'4.1'), keystore.replace(b'interface_start', b'interface_stop'),
                  wait.replace(b'Service not found', b'Permission denied'), b'TEEI BOOT Decrypt Unlocked'])
        self.assertEqual(analyze(sample(noise)), analyze(GOOD))

        for markers, count, before in (([keymaster], 1, None), ([unlock], 0, None),
                                       ([unlock, keymaster], 1, False),
                                       ([keymaster, unlock, keymaster, unlock], 2, False)):
            with self.subTest(markers=markers):
                result = analyze(sample(markers))
                self.assertEqual(result['evidence'], 'sufficient')
                startup = result['keymaster_startup']
                self.assertEqual(startup['keymaster_interface_start_unmatched'],
                                 {'count': count, 'all_before_kernel_unlock': before})
                self.assertIsNone(startup['keystore2_interface_start_unmatched']['all_before_kernel_unlock'])
                self.assertEqual(startup['kernel_keymaster_unlocked_seen'], unlock in markers)
                self.assertFalse(startup['teei_boot_ok_seen'])
        startup = analyze(sample([daemon, daemon, ok]))['keymaster_startup']
        self.assertTrue(startup['teei_daemon_start_requested'] and startup['teei_boot_ok_seen'])
        self.assertFalse(startup['beanpod_start_requested'] or startup['kernel_keymaster_unlocked_seen'])

    def test_maintenance_window(self):
        command = b'exec 77 (/system/bin/vdc keymaster earlyBootEnded)'
        start = b"init: starting service '" + command + b"'..."
        end = b"init: Service '" + command + b"' (pid 51) exited with status 0"
        active = b'binder: release 502:388 transaction 7331 in, still active'
        reply = b'binder: send failed reply for transaction 7331 to 377:378'
        i = ROWS.index(b"init: Service 'keystore2' (pid 91234) exited with status 1")
        sample = log(ROWS[:i] + [start, active, reply] + ROWS[i:i+2] + [end] + ROWS[i+2:])
        result = analyze(sample)
        self.assertEqual(result['early_boot_ended_window'], {
            'vdc_exit': 0, 'keystore2_exit_in_window': True,
            'minus_129_in_window': True, 'one_matched_inflight_release': True})
        self.assertNotRegex(json.dumps(result), '7331|502:388|377:378')
        for bad in (sample.replace(b'7331', b'7332', 1), sample.replace(b'in, still', b'out, still'),
                    sample.replace(active, reply),
                    log(ROWS[:i] + [start, reply, active, end] + ROWS[i:])):
            self.assertFalse(analyze(bad)['early_boot_ended_window']['one_matched_inflight_release'])
        self.assertEqual(analyze(sample.replace(b'exec 77', b'exec 78', 1))['evidence'], 'contradictory')
        self.assertIsNone(analyze(GOOD)['early_boot_ended_window'])
        self.assertTrue(analyze(GOOD.replace(MISMATCH, b'vold: Version mismatch, expected 1 got '))[
            'version_mismatch_during_init_user0'])

    def test_opener_comm_bits(self):
        command = b'exec 77 (/system/bin/vdc keymaster earlyBootEnded)'
        start = b"init: starting service '" + command + b"'..."
        end = b"init: Service '" + command + b"' (pid 51) exited with status 0"
        release = b'binder: release 502:388 transaction 7331 in, still active'
        reply = b'binder: send failed reply for transaction 7331 to 377:378'
        i = ROWS.index(b"init: Service 'keystore2' (pid 91234) exited with status 1")

        def window(*events):
            result = analyze(log(ROWS[:i] + [start, *events] + ROWS[i:i+2] + [end] + ROWS[i+2:]))
            self.assertNotRegex(json.dumps(result), r'7331|502:388|377:378|PRIVATE|secret|t98_')
            return result['early_boot_ended_window']

        for server in (0, 1):
            for client in (0, 1):
                a = release + b' t98_ks2=%d' % server
                b = reply + b' t98_vold=%d' % client
                result = window(a, b)
                self.assertTrue(result['one_matched_inflight_release'])
                self.assertEqual(result['opener_comm_matches'],
                                 {'keystore2': bool(server), 'vold': bool(client)})
        for events in [(a, reply), (release, b), (release, reply)]:
            result = window(*events)
            self.assertTrue(result['one_matched_inflight_release'])
            self.assertNotIn('opener_comm_matches', result)
        for events in [(b, a), (a, a, b), (a, b, b), (a, b.replace(b'7331', b'7332')),
                       (a, b + b' PRIVATE'), (a + b' PRIVATE', a, b), (a, b[:-1] + b'01'),
                       (a.replace(b'in,', b'out,'), b), (a, b.replace(b'vold', b'ks2'))]:
            result = window(*events)
            self.assertFalse(result['one_matched_inflight_release'])
            self.assertNotIn('opener_comm_matches', result)

    def test_de_read_window(self):
        event = b'T97: de-read size=one result=one encrypted=1'
        i = ROWS.index(MISMATCH)
        sample = log(ROWS[:i] + [event] + ROWS[i:])
        rc, result = cli(sample)
        self.assertEqual(rc, 0)
        reads = result['de_read_window']
        self.assertEqual((reads['inside'], reads['before_mismatch'], reads['after_mismatch']), (1, 1, 0))
        self.assertNotRegex(json.dumps(result), r'secret|private|91234|92341|/|iS01')
        self.assertNotIn('de_read_window', analyze(sample + GOOD))
        mapped = sample.replace(event, event + b' first=address layer=block')
        rc, result = cli(mapped)
        self.assertEqual(rc, 0)
        self.assertEqual(result['de_read_window']['classes'], [dict(reads['classes'][0], first='address', layer='block')])
        self.assertNotRegex(json.dumps(result), r'secret|private|91234|92341|/|iS01')
        observed = mapped.replace(b'layer=block', b'layer=block format=v1-4k pre=absent io=ctx-noprofile-ok')
        rc, result = cli(observed)
        self.assertEqual(rc, 0)
        self.assertEqual(result['de_read_window']['classes'], [dict(reads['classes'][0], first='address',
                         layer='block', format='v1-4k', pre='absent', io='ctx-noprofile-ok')])
        self.assertEqual(analyze(observed.replace(b'pre=absent', b'pre=91234'))['reason'], 'de_read_malformed_record')
        self.assertEqual(analyze(mapped.replace(b'first=address', b'first=91234'))['reason'], 'de_read_malformed_record')
        self.assertEqual(analyze(sample.replace(event, event + b' PRIVATE')),
                         {'evidence': 'contradictory', 'reason': 'de_read_malformed_record'})
        self.assertEqual(analyze(sample.replace(b'92341', b'92342', 1))['reason'], 'mixed_service')
        self.assertEqual(analyze(log(ROWS[:i] + [event]))['de_read_window']['status'], 'missing_window')
        self.assertEqual(analyze(log(ROWS[:i] + [event] * 9 + ROWS[i:]))['reason'], 'de_read_sample_overflow')

    def test_outer_panic_and_faults(self):
        for marker in (b'BUG: genuine', b'Internal error: Oops'):
            rc, result = cli(log(ROWS[:-3] + [marker] + ROWS[-3:]))
            self.assertTrue(rc and result['kernel']['fault'])
        self.assertEqual(analyze(GOOD.replace(b'iS01', b'init'))['kernel']['panic'], 'unverified')
        self.assertTrue(analyze(GOOD.replace(PANIC, b'Kernel panic - not syncing: other'))['kernel']['fault'])

    def test_explicit_expdb(self):
        image = bytearray(0xe1000)
        struct.pack_into('<4I', image, 0x2c, 1, 0x1000, 0xe0000, 0xe0000)
        image[0x48:0x56] = b'SYS_PSTORE_RAW'
        struct.pack_into('<4sII', image, 0x90000, b'DBGC', 10, len(GOOD))
        image[0x9000c:0x9000c + len(GOOD)] = GOOD[-10:] + GOOD[:-10]
        self.assertEqual(cli(bytes(image), '--expdb'), cli(GOOD))
        for build in ('79', '80'):
            self.assertEqual(cli(bytes(image), '--expdb', '--expect-build', build),
                             cli(GOOD, '--expect-build', build))
        for data, args in ((image, ()), (image, ('--exp',)), (image[:-1], ('--expdb',)),
                           (GOOD, ('--expdb',)), (GOOD, ('--secret',))):
            rc, result = cli(bytes(data), *args)
            self.assertTrue(rc)
            self.assertNotRegex(json.dumps(result), r'private|secret|/|\\\\')


if __name__ == '__main__':
    unittest.main()
