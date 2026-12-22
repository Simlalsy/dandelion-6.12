#!/usr/bin/env python3
"""Check atomic SHMEM presentation into one synthetic LK frame, entirely in QEMU RAM."""
import argparse
import gzip
from hashlib import sha256
import json
from pathlib import Path
import runpy
import signal
import socket
import struct
import subprocess as sp
import tempfile

HERE = Path(__file__).resolve().parent
LK = runpy.run_path(str(HERE / 'qemu-lkfb.py'))
PHASES = ('test-only', 'frame-a', 'frame-b', 'frame-a-again')
PRIME_PHASES = (*PHASES, 'prime-test-only', 'frame-prime', 'frame-restored')
CASES = (*LK['CASES'], 'drm-off')


def verify_window(data, state):
    if len(data) != LK['RESERVE'] or data[LK['FRAME']:] != b'\xa5' * (LK['RESERVE'] - LK['FRAME']):
        raise ValueError(f'{state}: touched bytes outside single scanout frame')
    if state == 'test-only':
        if data[:LK['FRAME']] != b'\x5a' * LK['FRAME']:
            raise ValueError('test-only commit changed inherited contents')
    else:
        tint = 0x00ffffff if state == 'frame-b' else 0
        for y in range(1600):
            if state == 'frame-prime':
                pixels = b''.join(struct.pack('<I', 0xff000000 | (i * 0x110319 ^ (y << 8))) * 90
                                  for i in range(1, 9))
            else:
                pixels = b''.join(struct.pack('<I', 0xff000000 | ((i * 0x1b0701 | (y & 255)) ^ tint)) * 90
                                  for i in range(1, 9))
            if data[y * 2944:(y + 1) * 2944] != pixels + b'\x5a' * 64:
                raise ValueError(f'{state}: incorrect pixels or changed padding at row {y}')
    return sha256(data).hexdigest()


def capture(tmp, cmd, phases=PHASES):
    def expired(*_):
        raise TimeoutError('KMS guest deadline')

    qmp = LK['T39']['qmp']
    uart = tmp / 'uart.sock'
    cmd[cmd.index('file:serial.log')] = 'unix:' + str(uart)
    frames = []
    lines = []
    with socket.socket(socket.AF_UNIX) as listener:
        listener.bind(str(uart))
        listener.listen(1)
        with sp.Popen([*cmd, '-qmp', 'stdio', '-S'], cwd=tmp, text=True, stdin=sp.PIPE, stdout=sp.PIPE) as vm:
            handler = signal.signal(signal.SIGALRM, expired)
            try:
                signal.alarm(55)
                if 'QMP' not in json.loads(vm.stdout.readline()):
                    raise ValueError('missing QMP greeting')
                qmp(vm, 'qmp_capabilities')
                conn, _ = listener.accept()
                with conn, conn.makefile('rb') as serial:
                    qmp(vm, 'cont')
                    for raw in serial:
                        line = raw.decode(errors='replace').rstrip()
                        lines.append(line)
                        if 'LKTEST: ' not in line:
                            continue
                        step = line.split('LKTEST: ', 1)[1]
                        if len(frames) >= len(phases) or step != phases[len(frames)]:
                            raise ValueError(f'unexpected KMS phase: {step}')
                        # The guest waits for a UART ack between commits; do not race the next flip.
                        qmp(vm, 'stop')
                        name = f'frame-{len(frames)}.bin'
                        qmp(vm, 'pmemsave', val=LK['BASE'], size=LK['RESERVE'], filename=name)
                        frames.append(verify_window((tmp / name).read_bytes(), step))
                        qmp(vm, 'cont')
                        conn.sendall(f'{len(frames) - 1}\n'.encode())
                if vm.wait(timeout=8):
                    raise ValueError('KMS guest did not exit cleanly')
            finally:
                signal.alarm(0)
                signal.signal(signal.SIGALRM, handler)
                if vm.poll() is None:
                    vm.terminate()
    if len(frames) != len(phases) or frames[1] != frames[3] or len(set(frames[:4])) != 3:
        raise ValueError(f'incomplete or inconsistent KMS snapshots ({len(frames)})')
    if phases == PRIME_PHASES and (frames[4] != frames[1] or frames[5] in frames[:4] or frames[6] != frames[1]):
        raise ValueError('external framebuffer was not presented and restored independently')
    return '\n'.join(lines), frames


def run(tmp, image, board, rd, case, *, prime=False):
    cmd = LK['prepare'](tmp, image, board, rd, case)
    phases = PRIME_PHASES if prime else PHASES
    positive = case in LK['POSITIVE']
    if positive:
        log, hashes = capture(tmp, cmd, phases)
    else:
        sp.run(cmd, cwd=tmp, stdin=sp.DEVNULL, check=True, timeout=45)
        log = (tmp / 'serial.log').read_text(errors='replace')
        hashes = []
    marks = [line.split('LKTEST: ', 1)[1] for line in log.splitlines() if 'LKTEST: ' in line]
    errors = [s for s in (*LK['T57']['FATAL'], LK['T57']['FALLBACK'], 'fb0: simplefb registered!',
                          'Unable to acquire aperture') if s in log]
    supplied = log.count('LKFB: validated one-frame device supplied')
    registered = log.count('LKDRM: validated one-frame KMS registered')
    initialized = log.count('Initialized simpledrm')
    if (marks != (list(phases) if positive else ['no KMS device']) or errors or
            supplied != int(positive or case in ('video-off', 'drm-off')) or
            registered != int(positive) or initialized != int(positive) or
            'T47FDT: keep ' not in log or 'reboot: Power down' not in log):
        raise ValueError(f'{case=} {marks=} {errors=} {supplied=} {registered=} {initialized=}')
    print('PASS', case, ' '.join(hashes) if hashes else 'no KMS device', flush=True)
    return hashes


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--tree', type=Path, required=True, help='trusted T103 ARM64 build with exported UAPI')
    parser.add_argument('--prime', action='store_true', help='add external system heap and sync_file steps to LK rates')
    parser.add_argument('cases', nargs='*')
    args = parser.parse_args()
    allowed = LK['POSITIVE'] if args.prime else CASES
    if not set(args.cases).issubset(allowed):
        parser.error('expected 6070 or 6089 with --prime' if args.prime else 'unknown case')
    tree = args.tree.resolve()
    config = set((tree / '.config').read_text().splitlines())
    required = {'CONFIG_DRM=y', 'CONFIG_DRM_SIMPLEDRM=y', 'CONFIG_DRM_GEM_SHMEM_HELPER=y',
                'CONFIG_APERTURE_HELPERS=y'}
    exclusive = ('FB_SIMPLE', 'FRAMEBUFFER_CONSOLE', 'DRM_FBDEV_EMULATION')
    if not required <= config or any(f'CONFIG_{k}={v}' in config for k in exclusive for v in ('y', 'm')):
        parser.error('unexpected DRM configuration')
    board = LK['BOARD'].read_bytes()
    if sha256(board).hexdigest() != 'a816ff4ea6ba1432ba42c1a207ffd8f0940d9564cd324f6a12faf5f93566a08b':
        parser.error('unexpected board')
    kernel = (tree / 'arch/arm64/boot/Image.gz').read_bytes()
    digest = sha256(kernel).hexdigest()
    if args.prime:
        if digest != '52533ae94bc418aae2170d31ea7ab7e53627f1e99a7decafd23311fca37acdd8':
            parser.error('expected reviewed T103 #99 kernel for PRIME')
        if not {'CONFIG_DMABUF_HEAPS_SYSTEM=y', 'CONFIG_SYNC_FILE=y'} <= config:
            parser.error('missing system heap or sync_file support')
    print('Image.gz', digest, flush=True)
    image = gzip.decompress(kernel)
    with tempfile.TemporaryDirectory(prefix='lkdrm-') as folder:
        work = Path(folder)
        files = (('t103-prime', b''),) if args.prime else ()
        rd = LK['T57']['build_probe'](work, tree / 'usr/include', HERE / 'qemu-lkdrm-init.c', ('dev', 'sys'),
                                      files=files)
        previous = None
        for case in args.cases or allowed:
            with tempfile.TemporaryDirectory(dir=work) as d:
                hashes = run(Path(d), image, board, rd, case, prime=args.prime)
                if hashes:
                    if previous and hashes != previous:
                        raise ValueError('inconsistent snapshots across LK rates')
                    previous = hashes


if __name__ == '__main__':
    main()
