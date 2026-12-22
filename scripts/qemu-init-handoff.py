#!/usr/bin/env python3
"""Exercise the real PID 1 handoff to a static reader, not Android or its policy, on QEMU virt."""
import argparse
import gzip
import hashlib
from pathlib import Path
import re
import runpy
import subprocess as sp
import sys
import tempfile
import time

HERE = Path(__file__).resolve().parent
sys.dont_write_bytecode = True
DM = runpy.run_path(str(HERE / 'qemu-dm-linear.py'))
T57 = DM['T57']
FLAGS = tuple(f for f in DM['FLAGS'] if f != 'T58_CAPTURE_EXIT') + (
    'T61_INIT_SELINUX_SETUP', 'T61_INIT_SELINUXFS', 'T61_READONLY_SUID_ROOTS',
    'T61_INIT_DEVPTY', 'T60_LIVE_ANDROID_AUDIT', 'T61_INIT_ALLOW_SUID',
    'T61_VENDOR_MNT_DIRS', 'T61_UEVENT_ZERO_OWN')
READY = 'T72: reader pid1 five_ro=1 runtime=1 names=1'
ALIVE = 'T72: resident pid=1 argv=selinux_setup elapsed_s=30'
HOLD = 'T57: ALIVE seconds=2'
MOUNT_FAILURES = {
    f'{error}-{name}': f'T62: INVALID mount_target=/newroot/{name}'
    for name in ('apex', 'mnt', 'proc', 'sys', 'dev') for error in ('missing', 'symlink')
}
MOUNT_FAILURES['missing-runtime'] = 'T57: STAGE t61_apex mounted=0 stage=apex_open_nomatch err=-2'
TOYBOX_FAILURES = {
    'toybox-missing': ('T61: EXEC ret=-2 ', 127, 0),
    'toybox-noexec': ('T61: EXEC ret=-13', 127, 0),
    'toybox-nonzero': ('T72: toybox fixture exit=42', 42, 0),
    'toybox-timeout': ('T72: toybox fixture sleeping', 0, 9),
}
# The guest overlays /dev and /mnt with fresh tmpfs after toybox, so disk fixtures cannot corrupt them.
LATE_FAILURES = {
    'device-missing': ('device-dirs', 'T61G: MKDIR path=/dev/socket ret=-2',
                       'mkdirat, AT_FDCWD, "/dev/socket", 0755', 'mkdirat, AT_FDCWD, "/dev/missing/socket", 0755'),
    'device-mode': ('device-dirs', 'T61G: MKDIR path=/dev/shm ret=0',
                    'mkdirat, AT_FDCWD, "/dev/shm", 0755', 'mkdirat, AT_FDCWD, "/dev/shm", 0700'),
    'devpts-mount': ('devpts', 'T61L: DEVPTY mount=-2 ptmx=0 open=-1',
                     'mount, "devpts", "/dev/pts"', 'mount, "devpts", "/dev/missing"'),
    'ptmx-node': ('devpts', 'T61L: DEVPTY mount=0 ptmx=-17 open=-1',
                  'mknodat, AT_FDCWD, "/dev/ptmx"', 'mknodat, AT_FDCWD, "/dev/null"'),
    'ptmx-open': ('devpts', 'T61L: DEVPTY mount=0 ptmx=0 open=-2',
                  'openat, AT_FDCWD, "/dev/ptmx"', 'openat, AT_FDCWD, "/dev/missing"'),
    'vendor-missing': ('vendor-dirs', 'T61T: VENDOR_MKDIR path=/mnt/missing/persist mode=505 ret=-2 chmod=-1',
                       '{"/mnt/vendor/persist", 0771}', '{"/mnt/missing/persist", 0771}'),
    'vendor-chmod': ('vendor-dirs', 'T61T: VENDOR_MKDIR path=/mnt/vendor/persist mode=505 ret=0 chmod=-13',
                     'chmod_ret = call(fchmodat,', 'chmod_ret = i == 5 ? -EACCES : call(fchmodat,'),
    'vendor-mode': ('vendor-dirs', 'T61T: VENDOR_MKDIR path=/mnt/vendor/persist mode=505 ret=0 chmod=0',
                    'fchmodat, AT_FDCWD, t61t_dirs[i].path, t61t_dirs[i].mode',
                    'fchmodat, AT_FDCWD, t61t_dirs[i].path, i == 5 ? 0700 : t61t_dirs[i].mode'),
    'init-noexec': ('exec-init', 'T61E: EXEC ret=-13', None, None),
}
DIAG_FAILURES = {
    # CLONE_FS is incompatible with CLONE_NEWNS; exercise the real clone error path.
    'diag-clone': ('T61E: CLONE mode=newns_newpid err=-22',
                   'T61_SIGCHLD | T61_CLONE_NEWNS | T61_CLONE_NEWPID',
                   'T61_SIGCHLD | T61_CLONE_NEWNS | T61_CLONE_NEWPID | 0x200L'),
    'diag-pid': ('T61E: SKIP reason=not-pid1',
                 'long pid = call(getpid, 0, 0, 0, 0, 0, 0);\n    put("<5>T61E: START pid=");',
                 'long pid = 2;\n    put("<5>T61E: START pid=");'),
    'diag-proc-detach': ('T61E: SKIP reason=proc-detach ret=-2',
                         'umount2, "/proc", T61_MNT_DETACH', 'umount2, "/absent-proc", T61_MNT_DETACH'),
    'diag-proc-mount': ('T61E: SKIP reason=proc-mount',
                        'long m_proc = call(mount, "proc", "/proc"', 'long m_proc = call(mount, "proc", "/absent-proc"'),
}
FAULTS = (*T57['FATAL'], 'T72: reader mismatch', 'T72: alias mismatch', 'T61E: EXEC ret=', 'T62: STOP',
          'T61E: CLONE mode=newns_only')


def ordered(log, *markers):
    pos = 0
    for marker in markers:
        index = log.find(marker, pos)
        if index < 0:
            raise ValueError(f'missing or out of order: {marker}')
        pos = index + len(marker)


def fault(log, case):
    if case in LATE_FAILURES:
        reason = LATE_FAILURES[case][0]
        log = re.sub(r'T62: STOP(?:_ALIVE pid=1)? reason=' + re.escape(reason) + r'$', '', log, flags=re.M)
        if case == 'init-noexec':
            log = re.sub(r'T61E: EXEC ret=-13$', '', log, flags=re.M)
    return next((f for f in FAULTS if f in log), None)


def check_late_stop(log, case):
    reason, marker, _, _ = LATE_FAILURES[case]
    stop = f'T62: STOP reason={reason}'
    pulse = f'T62: STOP_ALIVE pid=1 reason={reason}'
    before = ['T61E: EXEC name=init pid=1'] if case == 'init-noexec' else []
    after = ['T61T: VENDOR_DIRS ok=5 expected=6'] if reason == 'vendor-dirs' else []
    ordered(log, 'T76: BYNAME verified=8', 'T62: HANDOFF global_pid=1 ', 'T61E: START pid=1 newpid=0 ',
            'T61E: CHROOT pid=1 ret=0', 'T61E: PRIVATE ret=0', *before, marker, *after, stop, pulse)
    if (log.count('T62: HANDOFF') != 1 or log.count('T61E: START') != 1 or
            log.count('T61E: EXEC name=') != len(before) or log.count('T61E: EXEC ret=') != len(before)):
        raise ValueError('unexpected init execution or retry')
    for unwanted in ('T61E: CLONE', 'T61E: WAIT', 'T61E: TIMEOUT', 'T61E: KILL', 'T61E: REAP', 'T62: SKIP',
                     'T57: STAGE t61_umount', 'T57: DISC diag_umount', 'T72: DM op=remove', 'T57: HOLD',
                     'T57: EXIT', 'T57: ALIVE', 'T72: aliases verified', READY, ALIVE):
        if unwanted in log:
            raise ValueError(f'unexpected fallback, cleanup or init after late failure: {unwanted}')
    times = re.findall(r'\[\s*(\d+\.\d+)\] T62: STOP(?:_ALIVE pid=1)? reason=', log)
    if len(times) != 2 or not 1.99 <= float(times[1]) - float(times[0]) <= 4:
        raise ValueError(f'missing, duplicated or mistimed STOP heartbeat: {times}')
    return f'STOP {reason}; PID 1 heartbeat after {float(times[1]) - float(times[0]):.3f}s; no fallback/cleanup'


def check_diagnostic_rejection(log, case):
    marker = DIAG_FAILURES[case][0]
    ordered(log, 'T76: BYNAME verified=8', 'T61I: MODE selinux_setup wait_rounds=230 timeout_ms=23000', marker)
    for unwanted in ('T62: HANDOFF', 'T61E: EXEC', 'T61E: TIMEOUT', 'T61E: KILL', 'T61E: REAP',
                     'T61H: MNT', 'T61J: MOUNT', READY, ALIVE):
        if unwanted in log:
            raise ValueError(f'continued after diagnostic isolation failure: {unwanted}')
    pids = re.findall(r'T61E: CLONE mode=newns_newpid pid=(\d+)', log)
    if case == 'diag-clone':
        if pids or 'T61E: START' in log or 'T61E: WAIT' in log or log.count('T61E: CLONE mode=') != 1:
            raise ValueError('retried or entered a child after failed clone')
        done = 'T61E: CLONE failed=1 action=skip'
    else:
        if len(pids) != 1 or int(pids[0]) <= 1 or log.count('T61E: START') != 1:
            raise ValueError('missing or ambiguous isolated child')
        if case == 'diag-pid':
            ordered(log, 'T61E: START pid=2 newpid=1 ', marker)
            if 'T61E: CHROOT' in log:
                raise ValueError('invalid PID entered chroot')
        else:
            ordered(log, 'T61E: START pid=1 newpid=1 ', 'T61E: CHROOT pid=1 ret=0', 'T61E: PRIVATE ret=0', marker)
            if case == 'diag-proc-mount':
                ordered(log, 'T61E: PROC umount=0 mount=-2', marker)
            elif 'T61E: PROC umount=' in log:
                raise ValueError('attempted proc mount after failed detach')
        done = f'T61E: WAIT pid={pids[0]} exited=1 code=126 signal=0 '
    ordered(log, marker, done, *(f'T57: STAGE t61_umount name={n} ret=0 ' for n in reversed(DM['NAMES'])),
            *(f'T72: DM op=remove name={n} ret=0' for n in reversed(DM['NAMES'])), 'T57: HOLD pid=1', HOLD)
    return 'diagnostic rejected; no fallback or init exec; roots and maps released'


def check(log, case):
    error = fault(log, case)
    if error:
        raise ValueError(error)
    ordered(log, T57['FALLBACK'], 'T57: ENTER pid=1', 'T57: DONE mounted=5 init=1',
            'T61Y: DM_SUMMARY created=5 loaded=5 resumed=5 active_ro=5 expected=5')
    if case in MOUNT_FAILURES:
        ordered(log, MOUNT_FAILURES[case], 'T62: SKIP reason=handoff-mounts',
                *(f'T57: STAGE t61_umount name={n} ret=0 ' for n in reversed(DM['NAMES'])),
                *(f'T72: DM op=remove name={n} ret=0' for n in reversed(DM['NAMES'])),
                'T57: HOLD pid=1', HOLD)
        if any(x in log for x in ('T62: HANDOFF', 'T61E:', 'T61: EXEC', 'T72: reader', ALIVE)):
            raise ValueError('probe or init attempted on incomplete mounts')
        return 'rejected before toybox and init; five roots and maps released'
    if case in TOYBOX_FAILURES:
        marker, code, sig = TOYBOX_FAILURES[case]
        pids = re.findall(r'T61: EXEC name=toybox pid=(\d+)', log)
        if len(pids) != 1 or int(pids[0]) <= 1:
            raise ValueError('missing or ambiguous toybox child')
        pid = pids[0]
        killed = [f'T62: TOYBOX_TIMEOUT pid={pid} timeout_ms=5000 kill_ret=0'] if sig else []
        if log.count('T62: TOYBOX_TIMEOUT') != len(killed) or log.count('T61: WAIT pid=') != 1:
            raise ValueError('unexpected toybox kill or wait count')
        ordered(log, f'T61: EXEC name=toybox pid={pid}', marker, *killed,
                f'T61: WAIT pid={pid} exited={int(not sig)} code={code} signal={sig}',
                'T62: SKIP reason=toybox', 'T57: STAGE t61_umount name=apex ret=0 ',
                'T57: STAGE t61_umount name=apex_tmpfs ret=0 ',
                *(f'T57: DISC diag_umount fs={n} ret=0' for n in ('dev', 'sys', 'proc')),
                *(f'T57: STAGE t61_umount name={n} ret=0 ' for n in reversed(DM['NAMES'])),
                *(f'T72: DM op=remove name={n} ret=0' for n in reversed(DM['NAMES'])),
                'T57: HOLD pid=1', HOLD)
        if sig:
            stamps = re.findall(r'\[\s*(\d+\.\d+)\] (?:T61: EXEC name=toybox|T62: TOYBOX_TIMEOUT)', log)
            if len(stamps) != 2 or not 4.5 <= float(stamps[1]) - float(stamps[0]) <= 6:
                raise ValueError(f'wrong toybox timeout: {stamps}')
        if any(x in log for x in ('T62: HANDOFF', 'T61E:', 'T76: BYNAME links=', READY, ALIVE)):
            raise ValueError('init attempted after failed toybox probe')
        return f'reaped code={code} signal={sig}; no handoff, mounts and maps released'
    ordered(log, 'T72: reader chroot five_ro=1 runtime=1 names=1', 'T61: WAIT pid=', 'exited=1 code=0 signal=0')
    namespaces = re.findall(r'T72: pid1 namespaces (\d+) (\d+)', log)
    if case in DIAG_FAILURES:
        if len(namespaces) != 1:
            raise ValueError('unexpected reader execution after diagnostic failure')
        return check_diagnostic_rejection(log, case)
    if case in LATE_FAILURES:
        if len(namespaces) != 1:
            raise ValueError('unexpected reader execution around late STOP')
        return check_late_stop(log, case)
    if case in DM['INVALID_ROLES']:
        DM['check'](log, case)
        ordered(log, 'T76: SKIP reason=unverified-byname', 'T57: HOLD pid=1', HOLD)
        if len(namespaces) != 1 or any(x in log for x in ('T62: HANDOFF', 'T61E: START', READY, ALIVE)):
            raise ValueError('init attempted despite invalid device identity')
        return 'rejected before handoff; five maps released'
    diagnostic = case == 'diagnostic'
    mode = ('T61I: MODE selinux_setup wait_rounds=230 timeout_ms=23000' if diagnostic else
            'T62: HANDOFF global_pid=1 root_nosuid=0 ro=1 nodev=1')
    ordered(log, 'T76: BYNAME verified=8', mode, f'T61E: START pid=1 newpid={int(diagnostic)} ',
            'T61E: CHROOT pid=1 ret=0', 'T61E: PRIVATE ret=0', 'T61L: DEVPTY mount=0 ptmx=0 open=',
            'T76: BYNAME links=8', 'T61Q: ZERO owner=ueventd mknod=skipped',
            'T61H: MNT path=/mnt flags=nodev_noexec_nosuid size=67108864 ret=0',
            'T61T: VENDOR_DIRS ok=6 expected=6',
            'T61J: MOUNT source=selinuxfs target=/sys/fs/selinux ret=0 errno=0',
            'T61E: EXEC name=init pid=1', 'T72: aliases verified=8', READY)
    if not re.search(r'T61L: DEVPTY mount=0 ptmx=0 open=\d+\s*$', log, re.MULTILINE):
        raise ValueError('devpts open failed')
    if diagnostic:
        ordered(log, 'T61E: CLONE mode=newns_newpid pid=', 'T61E: TIMEOUT pid=',
                'waited_ms=23000 action=kill', 'T61E: REAP pid=', 'signal=9 waited_ms=23000',
                'T57: HOLD pid=1', HOLD)
        if ('T62: HANDOFF' in log or ALIVE in log or len(namespaces) != 2 or
                any(a == b for a, b in zip(*namespaces))):
            raise ValueError('diagnostic child did not run in separate PID and mount namespaces')
        return 'separate PID/mount namespaces; timeout=23000ms signal=9 reaped'
    for unwanted in ('T61E: CLONE', 'T61E: WAIT', 'T61E: TIMEOUT', 'T61E: KILL', 'T61E: REAP',
                     'T57: STAGE t61_umount', 'T72: DM op=remove', 'T57: HOLD', 'T57: EXIT', 'T57: ALIVE'):
        if unwanted in log:
            raise ValueError(f'unexpected after handoff: {unwanted}')
    if len(namespaces) != 3 or len(set(namespaces)) != 1:
        raise ValueError(f'PID/mount namespaces changed across exec: {namespaces}')
    times = re.findall(r'\[\s*(\d+\.\d+)\] (?:' + re.escape(READY) + '|' + re.escape(ALIVE) + r')\s*$',
                       log, re.MULTILINE)
    ordered(log, READY, ALIVE)
    if len(times) != 2 or float(times[1]) - float(times[0]) < 29.99:
        raise ValueError(f'missing or premature PID 1 heartbeat: {times}')
    return (f'global PID=1 pidns={namespaces[0][0]} mntns={namespaces[0][1]} five_ro=1 aliases=8 '
            f'elapsed={float(times[1]) - float(times[0]):.3f}s; no clone/reap')


def run(tmp, cmd, case):
    serial = tmp / 'serial.log'
    serial.write_bytes(b'')
    target = ALIVE if case == 'handoff' else HOLD
    if case in LATE_FAILURES:
        target = 'T62: STOP_ALIVE pid=1 reason=' + LATE_FAILURES[case][0]
    deadline = time.monotonic() + 65
    with sp.Popen(cmd, cwd=tmp, stdin=sp.DEVNULL, stdout=sp.DEVNULL) as vm:
        try:
            while True:
                log = serial.read_text(errors='replace')
                if vm.poll() is not None or fault(log[:log.rfind('\n') + 1], case):
                    raise ValueError('guest failed or exited before validation')
                if target + '\n' in log:
                    return check(log, case)
                if time.monotonic() >= deadline:
                    raise ValueError(f'timeout awaiting {target}')
                time.sleep(0.1)
        except ValueError:
            print('\n'.join(log.splitlines()[-35:]), file=sys.stderr)
            raise
        finally:
            if vm.poll() is None:
                vm.terminate()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--headers', type=Path, required=True)
    parser.add_argument('--embedded-dtb', type=Path, required=True)
    parser.add_argument('image', type=Path, help='trusted ACK Image.gz')
    args = parser.parse_args()
    blob = args.image.read_bytes()
    print('Image.gz', hashlib.sha256(blob).hexdigest(), flush=True)
    print('Static reader only: no Android userspace or SELinux policy load.', flush=True)
    image = gzip.decompress(blob)
    head = DM['synthetic_head']()
    layout = DM['parse_layout'](head)
    with tempfile.TemporaryDirectory(prefix='init-handoff-') as directory:
        work = Path(directory)
        (work / 't57-layout.h').write_text(DM['emit_header'](head))
        headers = args.headers.resolve()
        T57['compile_elf'](work / 'reader', headers, HERE / 'qemu-dm-reader.c', ('QEMU_INIT_HANDOFF',))
        reader = (work / 'reader').read_bytes()
        source = HERE / 'user-storage-init.c'
        handoff_flags = FLAGS + ('T62_REAL_INIT_HANDOFF',)
        diagnostic_flags = FLAGS + ('T61_DIAG_WINDOW_23S',)
        handoff = T57['build_probe'](work, headers, source, ('dev',), defines=handoff_flags)
        diagnostic = T57['build_probe'](work, headers, source, ('dev',), defines=diagnostic_flags)
        cases = (*DIAG_FAILURES, *LATE_FAILURES, *TOYBOX_FAILURES, *MOUNT_FAILURES,
                 'handoff', 'wrong-tag', 'swapped-roles', 'diagnostic')
        for case in cases:
            with tempfile.TemporaryDirectory(prefix=case + '-', dir=work) as path:
                tmp = Path(path)
                roles = list(DM['ROLES'])
                if case == 'swapped-roles':
                    roles[-2:] = [(40, 'userdata'), (41, 'cache')]
                T57['make_disk'](tmp, head, layout, extra_partitions=roles,
                                 populate=lambda n, r: DM['populate'](n, r, reader, case))
                rd = diagnostic if case == 'diagnostic' else handoff
                if case in DIAG_FAILURES or (case in LATE_FAILURES and case != 'init-noexec'):
                    if case in DIAG_FAILURES:
                        old, new = DIAG_FAILURES[case][1:]
                        flags = diagnostic_flags
                    else:
                        old, new = LATE_FAILURES[case][2:]
                        flags = handoff_flags
                    text = source.read_text()
                    if text.count(old) != 1:
                        raise ValueError(f'{case}: expected exactly one fault site')
                    fixture = work / (case + '.c')
                    fixture.write_text(text.replace(old, new, 1))
                    rd = T57['build_probe'](work, headers, fixture, ('dev',), defines=flags)
                cmd = T57['prepare_image'](tmp, DM['MACHINE'], image, rd, 0x51b00000,
                                           T57['T39']['LK'], args.embedded_dtb)
                tag = 'unexpected' if case == 'wrong-tag' else 't76-super-fixture'
                cmd.extend([*T57['DISK'][:-1], T57['DISK'][-1] + ',serial=' + tag])
                result = run(tmp, cmd, case)
                print(f'PASS {case}: {result}', flush=True)


if __name__ == '__main__':
    main()
