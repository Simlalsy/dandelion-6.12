#!/usr/bin/env python3
from hashlib import sha256
import json
from pathlib import Path

HERE = Path(__file__).resolve().parent


def check(ok, what):
    if not ok:
        raise ValueError(what)


def main():
    data = json.loads((HERE / 'results.json').read_text())
    run = data['T161']
    names = {'linear.c', 'panel.c', 'display.h', 'test.c', 'fbdev.h', 'fbdev.c', 'fb_format.c', 'fb_format.h', 'init.c'}
    check(set(run['sources']) == names, 'source list')
    for name in sorted(names):
        content = (HERE / name).read_bytes().replace(b'\r\n', b'\n')
        check(sha256(content).hexdigest() == run['sources'][name], name)
    width, height, pitch = run['width'], run['height'], run['pitch']
    check((width, height, pitch) == (720, 1600, 2944), 'geometry')
    row = width * 4
    check(row == run['row_bytes'] and row * height == run['visible_bytes'], 'visible bytes')
    check(pitch * height == run['frame_bytes'] and (pitch - row) * height == run['padding_bytes'], 'frame size')
    check(run['tail_bytes'] == 0xfb0000 - pitch * height, 'reservation size')
    check(data['T160']['visible_bytes'] == row * height and not data['T160']['android_started'], 'phone scope')
    check(not data['T162']['runtime_verified'], 'adapter test scope')
    visible, memory, seed = sha256(), sha256(), sha256()
    for y in range(height):
        pixels = bytearray(row)
        pixels[0::4] = bytes((x + 3*y + 17) & 255 for x in range(width))
        pixels[1::4] = bytes((5*x + y + 23) & 255 for x in range(width))
        pixels[2::4] = bytes((x ^ y ^ 0xa7) & 255 for x in range(width))
        pixels[3::4] = b'\xff' * width
        visible.update(pixels)
        memory.update(pixels + b'\x5a' * (pitch - row))
        seed.update(b'\x5a' * pitch)
    for h in (memory, seed):
        h.update(b'\xa5' * run['tail_bytes'])
    positive, negative = run['cases']['pixels'], run['cases']['missing']
    for case in (positive, negative):
        check(case['passed'] and case['block_devices'] == [] and case['outside_board_slot_identical'], 'VM scope')
        check(case['padding_unchanged'] and case['tail_unchanged'], 'sentinels')
    check(positive['verified_pixels'] == width * height, 'pixel count')
    check(visible.hexdigest() == run['expected_visible_sha256'] == positive['qmp_visible_sha256'], 'visible digest')
    check(memory.hexdigest() == positive['qmp_after_shutdown_sha256'], 'positive reservation digest')
    check(negative['reservation_unchanged'] and seed.hexdigest() == run['seed_sha256'] == negative['qmp_after_shutdown_sha256'], 'negative reservation digest')
    print('PASS: 9 source hashes and both recorded T161 reference digests. No VM or hardware run.')


if __name__ == '__main__':
    main()
