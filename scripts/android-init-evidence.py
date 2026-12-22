#!/usr/bin/env python3
"""Summarize one dandelion diagnostic boot; exit 0 means coherent evidence, not Android success."""
import argparse
import json
import re
import runpy
from pathlib import Path

de_window = runpy.run_path(str(Path(__file__).with_name('de-read-evidence.py')))['de_window']

BOOT = re.compile(rb'^\[ *0\.000000\] Booting Linux on physical CPU 0x[0-9a-f]+ \[0x[0-9a-f]+\]\r?$', re.M)
LINE = re.compile(rb'\[ *(\d{1,9})\.(\d{6})\] (.*)')
BANNER = re.compile(rb'Linux version ((\d{1,2}\.\d{1,3}\.\d{1,4})\S*) .* #([1-9]\d{0,5})(?: .*)?')
PHASES = ('second-stage', 'early-init', 'init', 'late-init', 'early-fs', 'fs', 'post-fs',
          'late-fs', 'post-fs-data', 'early-boot', 'boot')
ACTION = re.compile(rb'init: processing action \(([a-z-]+)\) from \(/[\w./-]+:\d+\)')
PANIC = b'Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000'
END = b'---[ end ' + PANIC + b' ]---'
FAULT = re.compile(rb'(?:Internal error:|Oops:|BUG:|Unable to handle kernel |KASAN:|general protection fault:)')
SERVICE = rb"init: Service '%s' \(pid [1-9]\d*\) exited with status (\d{1,3})(?: waiting took [0-9.]+ seconds)?"
VDC = rb'exec (?P<job>\d+) \(/system/bin/vdc --wait cryptfs %s\)'
START = rb"init: starting service '%s'\.\.\."
MOUNT = rb"init: Command 'mount_all /[\w./-]+ --%s' action=%s \(/[\w./-]+:\d+\) took \d+ms and (succeeded|failed.*)"
EXITS = ('apexd-bootstrap', 'enablefilecrypto', 'keystore2', 'init_user0')
EVENTS = {
    'outer_init': rb'T57: ENTER pid=1',
    'dm_five_ro': rb'T61Y: DM_SUMMARY created=5 loaded=5 resumed=5 active_ro=5 expected=5',
    'diagnostic': rb'T61I: MODE selinux_setup wait_rounds=\d+ timeout_ms=\d+',
    'child': rb'T61E: CLONE mode=newns_newpid pid=[1-9]\d*',
    'enforcing': rb'audit: type=1404 audit\([0-9.:]+\): enforcing=1 .*',
    'second-stage': rb'init: init second stage started!',
    'mount_early': MOUNT % (b'early', b'fs'),
    'mount_late': MOUNT % (b'late', b'late-fs'),
    'data_f2fs': rb'init: \[libfs_mgr\]__mount\(source=/dev/block/[\w./-]+/userdata,target=/data,type=f2fs\)=(0: Success|-\d+: .+)',
    'file_encrypted': rb'init: \[libfs_mgr\]/data is file encrypted',
    'early_boot_ended_error': rb'vold: keystore2 Communication with Keystore earlyBootEnded failed error: -129',
    'maintenance_start': START % rb'exec (?P<job>\d+) \(/system/bin/vdc keymaster earlyBootEnded\)',
    'maintenance': SERVICE % rb'exec (?P<job>\d+) \(/system/bin/vdc keymaster earlyBootEnded\)',
    'fsverity_init': SERVICE % rb'exec \d+ \(/system/bin/fsverity_init --load-verified-keys\)',
    'version_mismatch': rb'vold: Version mismatch, expected 1 got .*',
    'recovery_request': rb'init: Exec service failed, status (\d{1,3}): Rebooting into recovery, reason: init_user0_failed',
    'recovery_setup_failed': rb'init: Could not reboot into recovery: .+',
    'panic': rb'Kernel panic - not syncing: .*',
    'panic_end': re.escape(END),
}
for service in EXITS:
    name = service.encode() if service in ('apexd-bootstrap', 'keystore2') else VDC % service.encode()
    EVENTS[service + '_start'] = START % name
    EVENTS[service] = SERVICE % name
EVENTS = {key: re.compile(pattern) for key, pattern in EVENTS.items()}
CHAIN = ('outer_init', 'dm_five_ro', 'diagnostic', 'child', 'second-stage', 'early-init',
         'apexd-bootstrap_start', 'apexd-bootstrap', 'init', 'late-init', 'early-fs', 'fs', 'mount_early',
         'post-fs', 'late-fs', 'data_f2fs', 'file_encrypted', 'mount_late', 'post-fs-data',
         'enablefilecrypto_start', 'enablefilecrypto', 'init_user0_start', 'init_user0',
         'recovery_request', 'recovery_setup_failed', 'panic', 'panic_end')


def invalid(reason, conflict=False):
    return {'evidence': 'contradictory' if conflict else 'insufficient', 'reason': reason}


RELEASE = re.compile(rb'binder: release [1-9]\d*:[1-9]\d* transaction ([1-9]\d*) in, still active(?: t98_ks2=([01]))?')
REPLY = re.compile(rb'binder: send failed reply for transaction ([1-9]\d*) to [1-9]\d*:[1-9]\d*(?: t98_vold=([01]))?')


def maintenance_window(lines, seen, values):
    if not {'maintenance_start', 'maintenance'} <= seen.keys():
        return None
    start, end = seen['maintenance_start'], seen['maintenance']
    period = lines[start + 1:end]
    releases = [(i, RELEASE.fullmatch(line)) for i, line in enumerate(period)
                if line.startswith(b'binder: release ') and (b' in,' in line or b't98_' in line)]
    replies = [(i, REPLY.fullmatch(line)) for i, line in enumerate(period)
               if line.startswith(b'binder: send failed reply for transaction ')]
    pair = (len(releases) == len(replies) == 1 and releases[0][0] < replies[0][0]
            and releases[0][1] is not None and replies[0][1] is not None
            and releases[0][1][1] == replies[0][1][1])
    result = {'vdc_exit': values['maintenance'], 'one_matched_inflight_release': pair,
              'keystore2_exit_in_window': start < seen.get('keystore2', -1) < end,
              'minus_129_in_window': start < seen.get('early_boot_ended_error', -1) < end}
    if pair:
        server, client = releases[0][1][2], replies[0][1][2]
        if server is not None and client is not None:
            result['opener_comm_matches'] = {'keystore2': server == b'1', 'vold': client == b'1'}
    return result


def keymaster_startup(lines):
    unlock = next((i for i, line in enumerate(lines) if line == b'TEEI BOOT Keymaster Unlocked'), None)
    missing_wait = re.compile(rb"init: Command 'exec_start wait_for_keymaster' action=late-fs "
                              rb"\(/[\w./-]+:\d+\) took \d+ms and failed: Service not found")

    def interface_misses(interface, manager):
        pattern = re.compile(rb"init: Control message: Could not find '%s' for ctl\.interface_start "
                             rb"from pid: [1-9]\d* \(/system/bin/%s\)" % (re.escape(interface), manager))
        misses = [i for i, line in enumerate(lines) if pattern.fullmatch(line)]
        return {'count': len(misses), 'all_before_kernel_unlock':
                misses[-1] < unlock if misses and unlock is not None else None}

    return {
        'teei_daemon_start_requested': b"init: starting service 'teei_daemon'..." in lines,
        'beanpod_start_requested': b"init: starting service 'vendor.keymaster-4-0-beanpod'..." in lines,
        'wait_for_keymaster_not_found': any(missing_wait.fullmatch(line) for line in lines),
        'keymaster_interface_start_unmatched': interface_misses(
            b'android.hardware.keymaster@4.0::IKeymasterDevice/default', b'hwservicemanager'),
        'keystore2_interface_start_unmatched': interface_misses(
            b'aidl/android.system.keystore2.IKeystoreService/default', b'servicemanager'),
        'kernel_keymaster_unlocked_seen': unlock is not None,
        'teei_boot_ok_seen': b'TEEI_BOOT_OK' in lines,
    }


def active_boot(log, *, expected_build=None):
    if len(log) > 0x40000 or b'\0' in log:
        return invalid('invalid_console')
    boots = list(BOOT.finditer(log))
    if not boots:
        return invalid('no_active_boot')
    if not log.endswith(b'\n'):
        return invalid('truncated_record')
    lines = []
    last = (0, 0)
    for line in log[boots[-1].start():].splitlines():
        match = LINE.fullmatch(line)
        if not match:
            return invalid('broken_record')
        now = int(match[1]), int(match[2])
        if now < last or (len(lines) > 1 and match[3].startswith((b'Booting Linux', b'Linux version '))):
            return invalid('mixed_boot', True)
        last = now
        lines.append(match[3])
    banner = BANNER.fullmatch(lines[1]) if len(lines) > 1 else None
    if not banner:
        return invalid('missing_build')
    observed = int(banner[3])
    if expected_build is not None and observed != expected_build:
        return {**invalid('build_mismatch'), 'expected_build': expected_build, 'observed_build': observed}
    return lines, banner


def analyze(log, *, expected_build=None):
    boot = active_boot(log, expected_build=expected_build)
    if isinstance(boot, dict):
        return boot
    lines, banner = boot
    seen, values, jobs = {}, {}, {}
    phase = None
    fault = False
    for i, line in enumerate(lines):
        if FAULT.match(line):
            fault = True
        action = ACTION.fullmatch(line)
        if action and action[1].decode() in PHASES[1:]:
            name = action[1].decode()
            if phase and PHASES.index(name) < PHASES.index(phase):
                return invalid('phase_order', True)
            # Several rc files can legitimately handle the same init action.
            phase = name
            seen.setdefault(name, i)
        for key, pattern in EVENTS.items():
            match = pattern.fullmatch(line)
            if not match:
                continue
            if key in seen:
                return invalid('duplicate_' + key, True)
            seen[key] = i
            if 'job' in pattern.groupindex:
                jobs[key] = match['job']
            if key == 'second-stage':
                phase = key
            elif key in EXITS or key in ('recovery_request', 'maintenance', 'fsverity_init'):
                values[key] = int(match.groups()[-1])
                if values[key] > 255:
                    return invalid('invalid_status')
            elif key in ('mount_early', 'mount_late', 'data_f2fs'):
                values[key] = match[1] in (b'succeeded', b'0: Success')
            break

    for order in (CHAIN, ('second-stage', 'keystore2_start', 'keystore2', 'panic'),
                  ('second-stage', 'maintenance_start', 'maintenance', 'panic'),
                  ('post-fs-data', 'early-boot', 'boot', 'panic')):
        positions = [seen[key] for key in order if key in seen]
        if positions != sorted(positions):
            return invalid('event_order', True)
    for key in ('init_user0', 'enablefilecrypto', 'maintenance'):
        if key in jobs and key + '_start' in jobs and jobs[key] != jobs[key + '_start']:
            return invalid('mixed_service', True)
    if 'recovery_request' in values and (not values['recovery_request'] or
            'init_user0' in values and values['recovery_request'] != values['init_user0']):
        return invalid('recovery_status', True)
    if 'panic_end' in seen and seen['panic_end'] != len(lines) - 1:
        return invalid('records_after_panic', True)
    missing = (set(CHAIN) | {'keystore2_start', 'keystore2'}) - {'recovery_request', 'recovery_setup_failed'} - seen.keys()
    if values.get('init_user0') and 'recovery_request' not in seen:
        missing.add('recovery_request')
    mismatch = None
    if {'init_user0_start', 'init_user0', 'version_mismatch'} <= seen.keys():
        mismatch = seen['init_user0_start'] < seen['version_mismatch'] < seen['init_user0']

    panic = 'not_seen'
    if 'panic' in seen:
        pos = seen['panic']
        context = lines[pos + 1] if pos + 1 < len(lines) else b''
        comm = re.fullmatch(rb'CPU: \d+ UID: \d+ PID: 1 Comm: iS01 .* (\S+) #(\d+)', context)
        if lines[pos] != PANIC:
            panic, fault = 'unexpected', True
        elif not comm or not {'outer_init', 'diagnostic', 'child', 'panic_end'} <= seen.keys():
            panic = 'unverified'
            missing.add('outer_exit_proof')
        elif comm.groups() != (banner[1], banner[3]):
            return invalid('mixed_build', True)
        else:
            panic = 'outer_exit_sighup'
    reads = de_window(lines, seen)
    if reads is not None and reads['status'] == 'invalid':
        return invalid('de_read_' + reads['reason'], True)
    return {
        **({'de_read_window': reads} if reads is not None else {}),
        'evidence': 'insufficient' if missing else 'sufficient', 'missing': sorted(missing),
        'kernel': {'version': banner[2].decode(), 'build': int(banner[3]), 'panic': panic, 'fault': fault},
        'stage': phase, 'enforcing_seen': 'enforcing' in seen, 'dm_five_ro_seen': 'dm_five_ro' in seen,
        'mounts': {key: values.get(key) for key in ('mount_early', 'data_f2fs', 'mount_late')},
        'file_encrypted_seen': 'file_encrypted' in seen,
        'exits': {key: values.get(key) for key in EXITS},
        'fsverity_init_exit': values.get('fsverity_init'),
        'keymaster_startup': keymaster_startup(lines),
        'early_boot_ended_window': maintenance_window(lines, seen, values),
        'early_boot_ended_minus_129_seen': 'early_boot_ended_error' in seen,
        'version_mismatch_seen': 'version_mismatch' in seen, 'version_mismatch_during_init_user0': mismatch,
        'init_user0_recovery_requested': 'recovery_request' in seen,
        'recovery_setup_failed_seen': 'recovery_setup_failed' in seen,
    }


class Parser(argparse.ArgumentParser):
    def error(self, message):
        raise ValueError


def main(argv=None):
    ap = Parser(description=__doc__, allow_abbrev=False)
    ap.add_argument('file', type=Path, help='saved active console (default) or expdb')
    ap.add_argument('--expdb', action='store_true', help='extract the active console from a saved expdb')
    ap.add_argument('--expect-build', type=int, metavar='N', help='require kernel build #N in the last boot')
    try:
        args = ap.parse_args(argv)
        if args.expect_build is not None and not 1 <= args.expect_build <= 999999:
            raise ValueError
        if not args.file.is_file() or (not args.expdb and args.file.stat().st_size > 0x40000):
            raise ValueError
        log = args.file.read_bytes()
        if args.expdb:
            console = runpy.run_path(str(Path(__file__).with_name('t57-console.py')))['console']
            log = console(log)
        result = analyze(log, expected_build=args.expect_build)
    except (OSError, ValueError):
        result = invalid('invalid_input')
    print(json.dumps(result, sort_keys=True))
    return int(result['evidence'] != 'sufficient' or result['kernel']['fault'])


if __name__ == '__main__':
    raise SystemExit(main())
