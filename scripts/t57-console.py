#!/usr/bin/env python3
"""Read the 6.12 console ring from dandelion expdb, including runs without panic."""
import argparse
import re
import runpy
import struct
from pathlib import Path

payload = runpy.run_path(str(Path(__file__).with_name('decode-bringup-ladder.py')))['payload']
PANIC = b'Kernel panic - not syncing: Attempted to kill init! exitcode=0x00000000'


def console(expdb):
    matches = []
    for pos in range(0x28, min(len(expdb), 4096) - 63, 64):
        if expdb[pos + 32:pos + 64].split(b'\0')[0] == b'SYS_PSTORE_RAW':
            matches.append(struct.unpack_from('<4I', expdb, pos + 4))
    if len(matches) != 1:
        raise ValueError('expected exactly one SYS_PSTORE_RAW entry')
    exists, offset, size, saved = matches[0]
    if exists != 1 or size != 0xe0000 or saved != size or offset + size > len(expdb):
        raise ValueError('incomplete or incompatible pstore')
    # T56 reserves 0xd0000 for ramoops, with a 4 KiB ftrace buffer after console.
    start = offset + 0xd0000 - 0x1000 - 0x40000
    ring = expdb[start:start + 0x40000]
    if ring[:4] != b'DBGC':
        raise ValueError('missing 6.12 console header')
    return payload(ring, capacity=len(ring))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('expdb', type=Path)
    ap.add_argument('--save-local', type=Path, help='new private console file, may contain identifiers')
    ap.add_argument('--capture-exit', action='store_true', help='require T57 DONE/HOLD then an intentional PID 1 exit panic')
    ap.add_argument('--android-foundations', action='store_true',
                    help='require T59 binderfs, permissive SELinux and Device Mapper control evidence')
    args = ap.parse_args()
    if args.android_foundations and not args.capture_exit:
        ap.error('--android-foundations requires --capture-exit')
    log = console(args.expdb.read_bytes())
    if args.save_local:
        with args.save_local.open('xb') as f:
            f.write(log)
    print('console bytes', len(log), 'lines', len(log.splitlines()))
    boot = log.rfind(b'Booting Linux on physical CPU')
    latest = log[boot:] if boot >= 0 else log
    markers = re.findall(rb'^\[ *[0-9.]+\] T57: ([A-Za-z0-9 =_.-]{1,160})$', latest, re.M)
    if b'ENTER pid=1' not in markers:
        raise SystemExit('no T57 PID 1 evidence in the active console')
    for line in markers:
        print('T57:', line.decode('ascii'))
    if any(tag in latest for tag in (b'Internal error: Oops', b'BUG:')):
        raise SystemExit('kernel fault in the captured boot')
    if args.capture_exit:
        panics = [line for line in latest.splitlines() if b'Kernel panic' in line]
        if not panics or any(PANIC not in line for line in panics):
            raise SystemExit('missing or unexpected kernel panic')
    elif b'Kernel panic' in latest:
        raise SystemExit('kernel fault in the captured boot')
    if any(line.startswith(b'REJECT ') for line in markers):
        raise SystemExit('probe refused storage or encountered an error')
    expected = [b'ENTER pid=1', b'LAYOUT confirmed=5']
    for name in (b'system', b'vendor', b'product', b'system_ext', b'odm'):
        if not any(re.fullmatch(b'MOUNT ' + name + rb' ro=1 bytes=[1-9][0-9]*', m) for m in markers):
            raise SystemExit('missing read-only mount evidence for ' + name.decode())
        expected.append(b'UMOUNT ' + name + b' ret=0')
    expected += [b'INIT elf64=1', b'DONE mounted=5 init=1']
    if args.android_foundations:
        expected += [b'FOUNDATION binderfs=1 control=1 binder=1 hwbinder=1 vndbinder=1',
                     b'FOUNDATION selinuxfs=1 enforce=0', b'FOUNDATION dm_control=1']
    expected.append(b'HOLD pid=1')
    if args.capture_exit:
        expected.append(b'EXIT pid1 reason=diagnostic-complete after_s=2')
    else:
        expected.append(b'ALIVE seconds=2')
    for token in expected:
        if markers.count(token) != 1:
            raise SystemExit('missing or ambiguous evidence: ' + token.decode())
    if args.capture_exit:
        suffix = ', T59 Binder/SELinux/Device Mapper foundations' if args.android_foundations else ''
        print('PASS: five read-only mounts and unmounts, Android init header, intentional PID 1 exit for evidence' + suffix)
    else:
        print('PASS: five read-only mounts and unmounts, Android init header, resident PID 1')


if __name__ == '__main__':
    main()
