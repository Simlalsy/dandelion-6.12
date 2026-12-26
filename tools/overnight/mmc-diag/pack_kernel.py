#!/usr/bin/env python3
"""Repack a verified gzip kernel over the hardware-tested t169 boot-v2 container.

Keeps the final t169 loader/ramdisk, cmdline, addresses, DTB and page layout
unchanged; recomputes kernel_size and boot-v2 SHA-1 ID with strict assertions.
"""
from pathlib import Path
from hashlib import sha1, sha256
import argparse
import gzip
import json
import struct

ROOT = Path(__file__).resolve().parent
BASE = Path('/mnt/f/9a/work/t169-final/artifacts/t169-final-fuse150-full.img')
BASE_SHA = 'bbe8da3efa2f4b2f2cc9fdb187997fad82c6b5ea762f9bbc5fa7afaf8afc57db'
BASE_KERNEL_SHA = '0c030f53999f1c8d38ae4855d5ed23575150c826ed4894878ee80c8109bf5043'
BASE_RAMDISK_SHA = 'd4a74ce11353731a34c641cbef5279cda6bdb43e44f601f3ac6400dc9b699120'
PAGE = 2048
FULL = 67108864


def align(n):
    return (n + PAGE - 1) // PAGE * PAGE


def digest(data):
    return sha256(data).hexdigest()


def newc(ino, name, mode, nlink, data=b''):
    fields = [ino, mode, 0, 0, nlink, 0, len(data), 0, 0, 0, 0, len(name) + 1, 0]
    out = b'070701' + b''.join(f'{v:08x}'.encode() for v in fields) + name.encode() + b'\0'
    out += b'\0' * (-len(out) % 4)
    return out + data + b'\0' * (-len(data) % 4)


def main():
    if not __debug__:
        raise RuntimeError('assertions required')
    ap = argparse.ArgumentParser()
    ap.add_argument('--kernel', required=True, type=Path)
    ap.add_argument('--init', type=Path, default=ROOT / 'src/build/t164-init')
    ap.add_argument('--name', required=True, help='output stem, e.g. t170-rtc151')
    ap.add_argument('--role', required=True)
    args = ap.parse_args()
    tpl = BASE.read_bytes()
    assert len(tpl) == FULL and digest(tpl) == BASE_SHA and tpl[:8] == b'ANDROID!'
    old_ks, ka, old_rs, ra, _, sa, _, page, version = struct.unpack_from('<9I', tpl, 8)
    assert (ka, old_rs, ra, page, version) == (0x40080000, 14056, 0x51b00000, PAGE, 2)
    old_kernel = tpl[PAGE:PAGE + old_ks]
    assert digest(old_kernel) == BASE_KERNEL_SHA
    old_roff = PAGE + align(old_ks)
    gz = tpl[old_roff:old_roff + old_rs]
    assert digest(gz) == BASE_RAMDISK_SHA and gz[:2] == b'\x1f\x8b'
    raw = gzip.decompress(gz)
    assert raw.startswith(b'070701') and len(raw) == 29020
    tail_start = old_roff + align(old_rs)
    tail = tpl[tail_start:tail_start + 129024]
    assert len(tail) == 129024 and tail[:4] == b'\xd0\x0d\xfe\xed'
    old_id = sha1(old_kernel + gz).digest()
    assert tpl[576:596] == old_id and tpl[596:608] == b'\0' * 12

    elf = args.init.read_bytes()
    assert elf[:6] == b'\x7fELF\x02\x01' and int.from_bytes(elf[16:18], 'little') == 2
    assert int.from_bytes(elf[18:20], 'little') == 183 and len(elf) > 20000
    raw = newc(1, 'dev', 0o040755, 2) + newc(2, 'init', 0o100755, 1, elf) + newc(0, 'TRAILER!!!', 0, 1)
    old_gz = gz
    gz = gzip.compress(raw, compresslevel=9, mtime=0)
    assert gzip.decompress(gz) == raw and len(gz) < 65536
    ramdisk_unchanged = gz == old_gz

    new = args.kernel.read_bytes()
    assert new[:2] == b'\x1f\x8b' and len(new) > 1000000
    inflate = gzip.decompress(new)
    assert len(inflate) > 1000000
    # Preserve the tested parser's gzip integrity check through recompression.
    assert gzip.decompress(gzip.compress(inflate, compresslevel=1, mtime=0)) == inflate
    new_roff = PAGE + align(len(new))
    header = bytearray(tpl[:PAGE])
    struct.pack_into('<I', header, 8, len(new))
    struct.pack_into('<I', header, 16, len(gz))
    new_id = sha1(new + gz).digest()
    struct.pack_into('<32s', header, 576, new_id + b'\0' * 12)
    out = (bytes(header) + new + b'\0' * (align(len(new)) - len(new)) + gz
           + b'\0' * (align(len(gz)) - len(gz)) + tail)
    assert out[:8] == b'ANDROID!' and out[PAGE:PAGE + len(new)] == new
    assert out[new_roff:new_roff + len(gz)] == gz
    assert out[-len(tail):] == tail
    assert out[64:576] == tpl[64:576] and out[608:PAGE] == tpl[608:PAGE]
    assert out[576:596] == new_id and out[596:608] == b'\0' * 12
    assert all(b == 0 for b in out[PAGE + len(new):new_roff])
    assert all(b == 0 for b in out[new_roff + len(gz):new_roff + align(len(gz))])
    fields = struct.unpack_from('<9I', out, 8)
    old_fields = struct.unpack_from('<9I', tpl, 8)
    assert fields == (len(new), ka, len(gz), ra) + old_fields[4:]
    assert fields[7:] == (PAGE, 2) and fields[2] == len(gz) and fields[6] == old_fields[6]
    assert struct.unpack_from('<I', out, 1644)[0] == 1660
    assert struct.unpack_from('<IQ', out, 1632) == (0, 0)
    assert struct.unpack_from('<IQ', out, 1648) == (126985, 0x47880000)
    assert len(out) <= FULL
    full = out + b'\0' * (FULL - len(out))
    assert len(full) == FULL and full[:len(out)] == out
    artifacts = ROOT / 'artifacts'
    artifacts.mkdir(exist_ok=True)
    partial_path = artifacts / f'{args.name}-partial.img'
    full_path = artifacts / f'{args.name}-boot.img'
    partial_path.write_bytes(out)
    full_path.write_bytes(full)
    meta = {
        'role': args.role,
        'base_t169_image': str(BASE), 'base_t169_sha256': BASE_SHA,
        'kernel_source': str(args.kernel), 'kernel_gzip_bytes': len(new), 'kernel_gzip_sha256': digest(new),
        'kernel_uncompressed_bytes': len(inflate), 'kernel_uncompressed_sha256': digest(inflate),
        'boot_image': full_path.name, 'boot_bytes': len(full), 'boot_sha256': digest(full),
        'partial_image': partial_path.name, 'partial_bytes': len(out), 'partial_sha256': digest(out),
        'ramdisk_gzip_offset': new_roff, 'ramdisk_gzip_bytes': len(gz), 'ramdisk_gzip_sha256': digest(gz),
        'ramdisk_gzip_unchanged_from_t169': ramdisk_unchanged, 'init_bytes': len(elf), 'init_sha256': digest(elf),
        'ramdisk_cpio_bytes': len(raw),
        'dtb_offset': new_roff + align(len(gz)), 'tail_bytes': len(tail), 'tail_sha256': digest(tail),
        'boot_v2_id': bytes(header[576:608]).hex(), 'cmdline_bytes': len(bytes(header[64:576]).rstrip(b'\0')),
        'kernel_addr': hex(ka), 'ramdisk_addr': hex(ra), 'page_size': PAGE, 'header_version': version,
    }
    (artifacts / f'{args.name}.json').write_text(json.dumps(meta, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(meta, indent=2))


if __name__ == '__main__':
    main()
