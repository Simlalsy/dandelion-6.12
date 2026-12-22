#!/usr/bin/env python3
"""Check a private by-name link across node creation and a read-only synthetic userdata mount."""
import argparse
import gzip
from hashlib import sha1, sha256
import importlib.util
import json
from pathlib import Path
import re
import runpy
import shutil
import struct
import subprocess as sp
import tempfile
import time

HERE = Path(__file__).resolve().parent
PLAIN = runpy.run_path(str(HERE / 'qemu-de-read.py'))
HANDOFF = runpy.run_path(str(HERE / 'qemu-init-handoff.py'))
DM = HANDOFF['DM']
T57 = HANDOFF['T57']
MIB = T57['MIB']
FLAGS = HANDOFF['FLAGS'] + ('T58_CAPTURE_EXIT', 'T61_DIAG_STATUS', 'T61_DIAG_WINDOW_23S', 'T61_INIT_PRINTK_GUARD')


def seed(work, headers, board, kernel):
    mkfs = shutil.which('mkfs.f2fs')
    if not mkfs or sha256(Path(mkfs).read_bytes()).hexdigest() != PLAIN['MKFS_SHA256']:
        raise ValueError('expected reviewed mkfs.f2fs')
    disk = work / 'fixture.raw'
    with disk.open('xb') as f:
        f.truncate(128 * MIB)
    sp.run([mkfs, '-O', 'quota', disk.name], cwd=work, check=True, stdin=sp.DEVNULL,
           stdout=sp.DEVNULL, timeout=25)
    rd = PLAIN['build_reader'](work, headers)
    cmd = T57['prepare_image'](work, DM['MACHINE'], kernel, rd, 0x51b00000, T57['T39']['LK'], board)
    PLAIN['run'](work, cmd, disk, 'guard')
    PLAIN['run'](work, cmd, disk, 'control')
    return disk


def build_disk(tmp, head, reader, child, source, case):
    def populate(name, root):
        DM['populate'](name, root, reader, 'clean')
        if name == 'system':
            (root / 'data').mkdir()
            if case == 'redirect':
                (root / 'redirect-stderr').touch()
            (root / 'system/bin/init').write_bytes(child)
            exe = root / ('system/bin/other/vold' if case == 'other' else 'system/bin/vold')
            exe.parent.mkdir(exist_ok=True)
            exe.write_bytes(child)
            exe.chmod(0o755)

    roles = DM['ROLES'][:-1]
    start = MIB + T57['SUPER_BYTES'] + len(roles) * MIB
    disk = T57['make_disk'](tmp, head, DM['parse_layout'](head), populate=populate, extra_partitions=roles)
    if disk.resolve() != tmp / 'vd.raw' or disk.stat().st_size != start + MIB:
        raise ValueError('unexpected temporary GPT layout')
    size = MIB if case == 'short' else 128 * MIB
    with disk.open('r+b') as dst:
        dst.truncate(start + size + MIB)
    label = 'userdata_old' if case == 'label' else 'userdata'
    sp.run(['sgdisk', '--move-second-header', f'--new=41:{start // 512}:{(start + size) // 512 - 1}',
            f'--change-name=41:{label}', 'vd.raw'], cwd=tmp, check=True, stdin=sp.DEVNULL,
           stdout=sp.DEVNULL, timeout=20)
    if case != 'short':
        with source.open('rb') as src, disk.open('r+b') as dst:
            dst.seek(start)
            shutil.copyfileobj(src, dst)
            if dst.tell() != start + size:
                raise ValueError('unexpected F2FS size')
    return disk, start, size


def second_stage_runner():
    # Keep the original runner's argv assertion intact for every existing mode.
    spec = importlib.util.spec_from_file_location('fd_handoff', HERE / 'qemu-init-handoff.py')
    runner = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(runner)
    runner.ALIVE = 'T72: resident pid=1 argv=second_stage elapsed_s=30'
    return runner


def check_fds(log, case, runner, marks, reports):
    snapshots = re.findall(r'FD-CHECK:((?: [1-9]\d*:[1-9]\d*){4})$', log, re.M)
    if (len(snapshots) != 3 or log.count('FD-CHECK:') != 3 or len(set(snapshots)) != 1 or
            log.count('T72: resident') != 1 or log.count('T61E: EXEC name=init') != 1):
        raise ValueError('unexpected exec, heartbeat or descriptor snapshots')
    _, out, err, device = snapshots[0].split()
    if out != err or out.split(':')[0] == device.split(':')[0]:
        raise ValueError('expected inherited stdout and stderr on the original mount')
    before = ['reexec pid=1 from=selinux_setup', 'reexec pid=1 entered=second_stage',
              'alias unresolved before node', 'matched read-only F2FS mount']
    after = ['service reaped status=0', 'four markers checked and unmounted']
    service = ['service ppid=1 mount=same exe=expected', 'two EOF reads at offset zero'] if case == 'clean' else []
    if marks != before + service + after:
        raise ValueError('unexpected second exec or service stderr evidence')
    snapshot = 'FD-CHECK:' + snapshots[0]
    tags = ['T97:' + row for row in reports]
    runner.ordered(log, 'T61E: PROC umount=0 mount=0', 'T61E: EXEC name=init pid=1', snapshot,
                   *before[:2], snapshot, runner.READY, *before[2:], *service[:1], *tags[:3],
                   *service[1:], *tags[3:], *after, snapshot, runner.ALIVE)
    return snapshots[0].strip()


def check(log, case, instrumented, handoff=False, fd_runner=None):
    if handoff:
        if '/misc/vold' in log or 'user_keys' in log:
            raise ValueError('unexpected path in handoff log')
    elif 'T61E: CLONE mode=newns_only' in log or 'T62: HANDOFF' in log or 'T61E: TIMEOUT' in log:
        raise ValueError('unexpected diagnostic path')
    reports = [s.split('T97:', 1)[1] for s in log.splitlines() if 'T97:' in s]
    # The EOF check on an empty file is a second read at offset zero on the same fd.
    expected = [f' de-read size={size} result={result} encrypted=0'
                for size, result in [('one', 'one'), ('zero', 'eof'), ('zero', 'eof'), ('one', 'one'), ('many', 'many')]]
    expect_reads = instrumented and (case == 'clean' or (fd_runner and case == 'redirect'))
    if reports != (expected if expect_reads else []):
        raise ValueError('unexpected read categories')
    marks = [s.split('DE-MOUNT: ', 1)[1] for s in log.splitlines() if 'DE-MOUNT: ' in s]
    if case in ('label', 'serial'):
        DM['check'](log, 'changed-label' if case == 'label' else 'wrong-tag')
        if marks or 'F2FS-fs (vda41)' in log:
            raise ValueError('ran reader after role rejection')
        return
    last = ['rejected size'] if case == 'short' else [
        'matched read-only F2FS mount', 'two EOF reads at offset zero', 'four markers checked and unmounted']
    if not re.search(r'T61N: PRINTK_GUARD open=\d+ write=8 bind=0 ro=0 probe=-30 active=1', log):
        raise ValueError('private printk guard not active')
    if fd_runner:
        return check_fds(log, case, fd_runner, marks, reports)
    if handoff:
        service = 'service ppid=1 mount=same exe=' + ('other' if case == 'other' else 'expected')
        if marks != ['alias unresolved before node', last[0], service, last[1], 'service reaped status=0', last[2]]:
            raise ValueError('unexpected handoff service progression')
        tags = ['T97:' + row for row in reports]
        HANDOFF['ordered'](log, 'T61E: PROC umount=0 mount=0', HANDOFF['READY'], *marks[:3],
                           *tags[:3], marks[3], *tags[3:], *marks[4:], HANDOFF['ALIVE'])
        return
    if marks != ['alias unresolved before node', *last]:
        raise ValueError('unexpected private mount progression')
    if case == 'short' and 'F2FS-fs (vda41)' in log:
        raise ValueError('mounted short partition')
    if reports:
        tags = ['T97:' + row for row in reports]
        HANDOFF['ordered'](log, last[0], *tags[:3], last[1], *tags[3:], last[2])
    HANDOFF['ordered'](log, 'T61Y: DM_SUMMARY created=5 loaded=5 resumed=5 active_ro=5 expected=5',
                       'T72: reader chroot five_ro=1 runtime=1 names=1', 'T76: BYNAME verified=8',
                       'timeout_ms=23000', 'T61E: START pid=1 newpid=1', 'T61E: PRIVATE ret=0',
                       'T76: BYNAME links=8', 'T61E: PROC umount=0 mount=0', 'T61E: EXEC name=init pid=1',
                       marks[0], marks[-1], 'T61E: WAIT pid=', 'exited=1 code=0 signal=0',
                       *(f'T72: DM op=remove name={n} ret=0' for n in reversed(DM['NAMES'])), 'T57: HOLD pid=1')


def package_inputs(files, probe):
    package, layout, symbols = files
    decoder = T57['T39']['DECODER']
    boot = decoder['read_limited'](package, 64 << 20)
    head = decoder['read_limited'](layout, 274432)
    offset = 2048 + ((len(probe) + 2047) & ~2047)
    # T76 has a fixed pstore layout, console arguments, ramdisk and trailing DTB.
    if (sha256(head).hexdigest() != 'bc28ab1303fc64b9356268c01dd9b195c7c35e26bd14b043689d8658c6ee7786' or
            sha256(boot[12:576] + boot[608:2048]).hexdigest() != 'cb34f25bedfcf7dedc9351521bbe1fca2b44acc8c3c5782b24b2b4be9f5a2dfd' or
            sha256(boot[offset:]).hexdigest() != '8915dc954dfa903cb86102c894e1c8c2c18138dc208dfd6d66e1959610ddd2df' or
            boot[:12] != b'ANDROID!' + struct.pack('<I', len(probe)) or boot[2048:2048 + len(probe)] != probe or
            boot[576:608] != sha1(probe + boot[offset:offset + 24858]).digest() + bytes(12) or
            any(boot[2048 + len(probe):offset])):
        raise ValueError('expected a matching T76 diagnostic boot and LP layout')
    bounds, functions = decoder['initcall_symbols'](symbols)
    image = gzip.decompress(probe)
    trace = decoder['expected_trace'](image, bounds, functions)
    pos = bounds['linux_banner'] - bounds['_text']
    banner, sep, _ = image[pos:pos + 512].partition(b'\n\0')
    if not sep or not banner.startswith(b'Linux version '):
        raise ValueError('missing linked banner')
    return boot, head, (banner, trace)


def compare_console(serial, pstore, banner, trace):
    decoder = T57['T39']['DECODER']
    ring = pstore[0x8f000:0xcf000]
    if (len(pstore) != 0xe0000 or not ring.startswith(b'DBGC') or not pstore[0xd0000:].startswith(b'DBGC') or
            decoder['decode_trace'](pstore[0xd0000:]) != trace):
        raise ValueError('missing pstore or mismatched initcall trace')
    data = decoder['payload'](ring, capacity=len(ring))
    if struct.unpack_from('<II', ring, 4) != (len(data), len(data)) or data.count(banner + b'\n') != 1:
        raise ValueError('wrapped console or wrong build')
    console = data.decode(errors='replace')
    for log in (serial, console):
        T57['check_log'](log, None, True, True, False)
        if '/misc/vold' in log or 'user_keys' in log:
            raise ValueError('unexpected path in diagnostic log')
    # The packaged console arguments mirror each complete record on the same virtual UART.
    marker = re.compile(r'\b(?:T57|T61[A-Z]?|T72|T76|T97|DE-MOUNT): ')
    rows = [s for s in console.splitlines() if marker.search(s)]
    if [s for s in serial.splitlines() if marker.search(s)] != [s for s in rows for _ in range(2)]:
        raise ValueError('serial records do not match the independent console pairs')
    print('verified package: init tags', len(trace), 'console records', len(rows), 'serial pairs', len(rows),
          'read events', console.count('T97:'), flush=True)
    return console


def package_console(tmp, cmd, identity):
    qmp = T57['T39']['qmp']
    serial = tmp / 'serial.log'
    serial.write_bytes(b'')
    with sp.Popen([*cmd, '-qmp', 'stdio', '-S'], cwd=tmp, text=True, stdin=sp.PIPE, stdout=sp.PIPE) as vm:
        try:
            if 'QMP' not in json.loads(vm.stdout.readline()):
                raise ValueError('missing QMP greeting')
            qmp(vm, 'qmp_capabilities')
            qmp(vm, 'cont')
            deadline = time.monotonic() + 35
            while T57['PANIC'].encode() not in serial.read_bytes():
                if vm.poll() is not None or time.monotonic() >= deadline:
                    raise ValueError('guest did not reach diagnostic exit')
                time.sleep(0.05)
            qmp(vm, 'stop')
            qmp(vm, 'pmemsave', val=0x47c90000, size=0xe0000, filename='guest-pstore.bin')
            qmp(vm, 'quit')
            if vm.wait(timeout=8):
                raise ValueError('QEMU failed')
        finally:
            if vm.poll() is None:
                vm.terminate()
    return compare_console(serial.read_text(errors='replace'), (tmp / 'guest-pstore.bin').read_bytes(), *identity)


def run(tmp, cmd, disk, start, size, case, instrumented, identity=None, *, handoff=False, fd_runner=None):
    def digest():
        with disk.open('rb') as f:
            f.seek(start)
            return sha256(f.read(size)).digest()

    before = digest()
    tag = 'wrong' if case == 'serial' else 't76-super-fixture'
    cmd = cmd + [*T57['DISK'][:-1], T57['DISK'][-1] + ',serial=' + tag]
    if identity:
        log = package_console(tmp, cmd, identity)
    else:
        if handoff:
            run_handoff = fd_runner.run if fd_runner else HANDOFF['run']
            result = run_handoff(tmp, cmd, 'handoff')
        else:
            T57['run_case'](tmp, cmd, capture_exit=True, foundations=True)
        log = (tmp / 'serial.log').read_text(errors='replace')
    snapshot = check(log, case, instrumented, handoff, fd_runner)
    if before != digest():
        raise ValueError('synthetic partition changed')
    mode = 'probe' if instrumented else 'control'
    if fd_runner:
        print(f'PASS handoff-fds {mode} {case}: {result}; fd0 fd1 fd2 kmsg={snapshot}; '
              f'service reaped=0; read events={log.count("T97:")}; partition unchanged', flush=True)
    elif handoff:
        print(f'PASS handoff {mode} {case}: {result}; reads={log.count("T97:")}; partition unchanged', flush=True)
    else:
        print('PASS private mount:', mode, case, flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--headers', required=True, type=Path)
    parser.add_argument('--embedded-dtb', required=True, type=Path)
    parser.add_argument('--control', required=True, type=Path)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument('--handoff-fds', action='store_true', help='synthetic second exec and service stderr control')
    modes.add_argument('--handoff', action='store_true', help='synthetic PID 1 with a separate service executable')
    modes.add_argument('--package', type=Path, nargs=3, metavar=('BOOT', 'LP_HEAD', 'SYSTEM_MAP'),
                        help='test a trusted T76-based package with independent pstore and serial capture')
    parser.add_argument('probe', type=Path)
    args = parser.parse_args()
    baseline, probe = args.control.read_bytes(), args.probe.read_bytes()
    board = args.embedded_dtb
    if (PLAIN['CONTROLS'].get(sha256(baseline).hexdigest()) != sha256(board.read_bytes()).hexdigest()
            or sha256(probe).hexdigest() in PLAIN['CONTROLS']):
        parser.error('supply a reviewed control and its board, plus a distinct trusted probe')
    headers = args.headers.resolve()
    if args.package:
        boot, head, identity = package_inputs(args.package, probe)
    else:
        head = DM['synthetic_head']()
    with tempfile.TemporaryDirectory(prefix='de-mount-') as directory:
        work = Path(directory)
        (work / 't57-layout.h').write_text(DM['emit_header'](head))
        fd_runner = second_stage_runner() if args.handoff_fds else None
        handoff = args.handoff or args.handoff_fds
        if handoff:
            defines = ('QEMU_INIT_HANDOFF', 'QEMU_DE_HANDOFF')
            if args.handoff_fds:
                defines += ('QEMU_DE_FDS',)
            T57['compile_elf'](work / 'reader', headers, HERE / 'qemu-dm-reader.c', defines)
            reader = child = (work / 'reader').read_bytes()
            flags = HANDOFF['FLAGS'] + ('T62_REAL_INIT_HANDOFF', 'T61_INIT_PRINTK_GUARD')
            cases = ('clean', 'redirect') if args.handoff_fds else ('clean', 'other')
        else:
            T57['compile_elf'](work / 'reader', headers, HERE / 'qemu-dm-reader.c')
            T57['compile_elf'](work / 'child', headers, HERE / 'qemu-de-mount-init.c')
            reader, child = (work / 'reader').read_bytes(), (work / 'child').read_bytes()
            flags = FLAGS
            cases = ('clean', 'short', 'label', 'serial')
        if not args.package:
            rd = T57['build_probe'](work, headers, HERE / 'user-storage-init.c', ('dev',), defines=flags)
        source = seed(work, headers, board, gzip.decompress(baseline))
        for case in cases:
            with tempfile.TemporaryDirectory(dir=work) as path:
                tmp = Path(path)
                disk, start, size = build_disk(tmp, head, reader, child, source, case)
                if args.package:
                    cmd = T57['prepare_boot'](tmp, DM['MACHINE'], boot, board)
                    run(tmp, cmd, disk, start, size, case, True, identity)
                    continue
                for instrumented, blob in enumerate((baseline, probe)):
                    if case == 'other' and not instrumented:
                        continue
                    cmd = T57['prepare_image'](tmp, DM['MACHINE'], gzip.decompress(blob), rd, 0x51b00000,
                                               T57['T39']['LK'], board)
                    run(tmp, cmd, disk, start, size, case, instrumented, handoff=handoff, fd_runner=fd_runner)


if __name__ == '__main__':
    main()
