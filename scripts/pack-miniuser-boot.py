#!/usr/bin/env python3
"""Build a 2-entry newc initramfs from the T45 self-test ELF and repack it into boot v2.

Only the ramdisk payload and header lengths/digest change. Kernel, cmdline, DTB and load addresses stay intact.
"""
import argparse
import gzip
import hashlib
import struct
from pathlib import Path


def page_align(n, page):
    return (n + page - 1) // page * page


def newc_entry(ino, name, mode, nlink, data=b''):
    namesize = len(name) + 1
    fields = [ino, mode, 0, 0, nlink, 0, len(data), 0, 0, 0, 0, namesize, 0]
    out = b'070701' + b''.join(f'{v:08x}'.encode() for v in fields) + name.encode() + b'\0'
    out += b'\0' * (-len(out) % 4)
    out += data + b'\0' * (-len(data) % 4)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('template', type=Path)
    ap.add_argument('init_elf', type=Path)
    ap.add_argument('--prefix', type=Path, required=True, help='output prefix, e.g. out/t45-miniuser')
    ap.add_argument('--boot', type=Path, required=True)
    args = ap.parse_args()
    elf = args.init_elf.read_bytes()
    if elf[:4] != b'\x7fELF' or elf[4] != 2 or elf[5] != 1:
        raise SystemExit('init is not ELF64 little-endian')
    if int.from_bytes(elf[16:18], 'little') != 2 or int.from_bytes(elf[18:20], 'little') != 183:
        raise SystemExit('init is not a static AArch64 EXEC')
    cpio = newc_entry(1, 'dev', 0o040755, 2) + newc_entry(2, 'init', 0o100755, 1, elf)
    cpio += newc_entry(0, 'TRAILER!!!', 0, 1)
    if len(cpio) % 4:
        raise SystemExit('newc archive misaligned')
    gz = gzip.compress(cpio, compresslevel=9, mtime=0)
    Path(str(args.prefix) + '.cpio').write_bytes(cpio)
    Path(str(args.prefix) + '.cpio.gz').write_bytes(gz)

    blob = args.template.read_bytes()
    if blob[:8] != b'ANDROID!':
        raise SystemExit('not an Android boot image')
    page, version = struct.unpack_from('<II', blob, 36)
    if page != 2048 or version != 2:
        raise SystemExit('expected page=2048 boot header v2')
    ksize, kaddr, rsize, raddr, ssize, saddr = struct.unpack_from('<6I', blob, 8)
    off = page
    kernel = blob[off:off + ksize]
    off += page_align(ksize, page)
    ramdisk = blob[off:off + rsize]
    off += page_align(rsize, page)
    second = blob[off:off + ssize]
    off += page_align(ssize, page)
    rec_size = struct.unpack_from('<I', blob, 1632)[0]
    rec_offset = struct.unpack_from('<Q', blob, 1636)[0]
    dtb_size = struct.unpack_from('<I', blob, 1648)[0]
    rec = b''
    if rec_size:
        if rec_offset != off:
            raise SystemExit('unexpected recovery_dtbo offset')
        rec = blob[rec_offset:rec_offset + rec_size]
        off += page_align(rec_size, page)
    dtb = blob[off:off + dtb_size]
    if dtb[:4] != bytes.fromhex('d00dfeed'):
        raise SystemExit('template dtb missing at computed offset')
    if ramdisk[:2] != b'\x1f\x8b' or not ramdisk.startswith(b'\x1f\x8b'):
        raise SystemExit('template ramdisk is not gzip')

    header = bytearray(blob[:page])
    struct.pack_into('<I', header, 16, len(gz))
    digest = hashlib.sha1(kernel + gz + second).digest()
    struct.pack_into('<32s', header, 576, digest + b'\0' * (32 - len(digest)))
    out = bytearray(header)
    new_offsets = {}
    for name, payload in [('kernel', kernel), ('ramdisk', gz), ('second', second), ('recovery_dtbo', rec)]:
        if payload:
            new_offsets[name] = len(out)
            out += payload + b'\0' * (-len(payload) % page)
    if rec:
        struct.pack_into('<Q', out, 1636, new_offsets['recovery_dtbo'])
    new_offsets['dtb'] = len(out)
    out += dtb + b'\0' * (-len(dtb) % page)
    args.boot.write_bytes(out)
    print('ELF:', len(elf), 'B sha256', hashlib.sha256(elf).hexdigest())
    print('newc:', len(cpio), 'B sha256', hashlib.sha256(cpio).hexdigest())
    print('gzip:', len(gz), 'B sha256', hashlib.sha256(gz).hexdigest())
    print('old ramdisk:', rsize, 'B @', page + page_align(ksize, page), '; new @', new_offsets['ramdisk'])
    print('payload offsets:', new_offsets, 'dtb size', dtb_size)
    print('boot:', len(out), 'B sha256', hashlib.sha256(out).hexdigest())
    print('kernel preserved:', out[page:page + ksize] == blob[page:page + ksize])
    print('dtb preserved:', out[new_offsets['dtb']:new_offsets['dtb'] + dtb_size] == dtb)


if __name__ == '__main__':
    main()
