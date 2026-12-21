#!/usr/bin/env python3
"""Validate the raw vmlinux .BTF section and exercise the shared C parser on fixtures."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess as sp
import sys
import tempfile

sys.dont_write_bytecode = True

KINDS = (
    "UNKN", "INT", "PTR", "ARRAY", "STRUCT", "UNION", "ENUM", "FWD",
    "TYPEDEF", "VOLATILE", "CONST", "RESTRICT", "FUNC", "FUNC_PROTO",
    "VAR", "DATASEC", "FLOAT", "DECL_TAG", "TYPE_TAG", "ENUM64",
)
KFLAG_KINDS = {4, 5, 6, 7, 19}
REQUIRED_KINDS = {1, 2, 3, 4, 12, 13, 14, 15}


class BtfError(ValueError):
    def __init__(self, code, detail):
        self.code = code
        self.detail = detail
        super().__init__(f"{code}: {detail}")


def extract_btf_section(blob, label="input"):
    if len(blob) < 64 or blob[:4] != b"\x7fELF":
        raise ValueError(f"{label}: not an ELF file")
    if blob[4] != 2 or blob[5] not in (1, 2) or blob[6] != 1:
        raise ValueError(f"{label}: expected an ELF64 file with version 1")
    endian = "<" if blob[5] == 1 else ">"
    fields = struct.unpack_from(endian + "HHIQQQIHHHHHH", blob, 16)
    (e_type, e_machine, e_version, _entry, _phoff, shoff, _flags,
     ehsize, _phentsize, _phnum, shentsize, shnum, shstrndx) = fields
    if e_type not in (2, 3) or e_machine != 183 or e_version != 1:
        raise ValueError(f"{label}: expected an AArch64 vmlinux ELF image")
    if ehsize != 64 or shentsize != 64 or not shoff or shoff + 64 > len(blob):
        raise ValueError(f"{label}: invalid ELF64 section-header geometry")
    first = struct.unpack_from(endian + "IIQQQQIIQQ", blob, shoff)
    if shnum == 0:
        shnum = first[5]
    if shstrndx == 0xffff:
        shstrndx = first[6]
    if shnum < 2 or shnum > 1_000_000 or shoff + shnum * 64 > len(blob):
        raise ValueError(f"{label}: invalid ELF64 section count")
    sections = [struct.unpack_from(endian + "IIQQQQIIQQ", blob, shoff + i * 64) for i in range(shnum)]
    if shstrndx >= shnum:
        raise ValueError(f"{label}: invalid section-name table index")
    shstr = sections[shstrndx]
    if shstr[1] != 3 or shstr[4] + shstr[5] > len(blob):
        raise ValueError(f"{label}: invalid ELF section-name table")
    names = blob[shstr[4]:shstr[4] + shstr[5]]

    def section_name(offset):
        if offset >= len(names):
            raise ValueError(f"{label}: section name outside .shstrtab")
        end = names.find(b"\0", offset)
        if end < 0:
            raise ValueError(f"{label}: unterminated section name")
        try:
            return names[offset:end].decode("ascii")
        except UnicodeDecodeError as exc:
            raise ValueError(f"{label}: non-ASCII ELF section name") from exc

    found = []
    for index, section in enumerate(sections):
        if section_name(section[0]) != ".BTF":
            continue
        sh_type, sh_offset, sh_size = section[1], section[4], section[5]
        if sh_type == 8 or not sh_size or sh_offset + sh_size > len(blob):
            raise ValueError(f"{label}: malformed .BTF section {index}")
        found.append((index, sh_offset, sh_size, sh_type))
    if len(found) != 1:
        raise ValueError(f"{label}: expected exactly one .BTF section, found {len(found)}")
    index, offset, size, sh_type = found[0]
    section = {
        "index": index, "offset": offset, "size": size, "type": sh_type,
        "elf_endianness": "little" if endian == "<" else "big",
    }
    return blob[offset:offset + size], section


def parse_btf(blob):
    raw = blob if isinstance(blob, bytes) else bytes(blob)
    total = len(raw)
    if total < 24:
        raise BtfError("truncated", f"{total} bytes is shorter than the BTF header")
    if raw[:2] == b"\x9f\xeb":
        endian, fmt = "little", "<"
    elif raw[:2] == b"\xeb\x9f":
        endian, fmt = "big", ">"
    else:
        raise BtfError("magic", f"got {raw[:2].hex()}, expected 9feb or eb9f")
    magic, version, flags, hdr_len, type_off, type_len, str_off, str_len = struct.unpack_from(
        fmt + "HBBIIIII", raw, 0)
    if magic != 0xEB9F:
        raise BtfError("magic", f"decoded 0x{magic:04x}")
    if version != 1:
        raise BtfError("version", f"unsupported version {version}")
    if flags != 0:
        raise BtfError("flags", f"reserved flags are 0x{flags:x}")
    if hdr_len != 24:
        raise BtfError("hdr_len", f"got {hdr_len}, expected 24")
    if not type_len or not str_len:
        raise BtfError("empty", f"type_len={type_len} str_len={str_len}")
    type_start, type_end = hdr_len + type_off, hdr_len + type_off + type_len
    str_start, str_end = hdr_len + str_off, hdr_len + str_off + str_len
    if type_end > str_start or str_end != total:
        raise BtfError(
            "layout",
            f"bytes={total} type=[{type_start},{type_end}) strings=[{str_start},{str_end})")
    if any(raw[type_end:str_start]):
        raise BtfError("layout", "non-zero bytes in the inter-section padding")
    if raw[str_start] != 0:
        raise BtfError("str_first", "string table does not start with the empty string")
    if raw[str_end - 1] != 0:
        raise BtfError("str_last", "string table is not NUL-terminated")

    unpack3 = struct.Struct(fmt + "III").unpack_from
    unpack2 = struct.Struct(fmt + "II").unpack_from
    counts = [0] * len(KINDS)
    offset = type_start
    max_ref = 0
    first_kind = None
    first_name_off = None
    while offset < type_end:
        if type_end - offset < 12:
            raise BtfError("type_truncated", f"only {type_end - offset} bytes left at type offset {offset - type_start}")
        name_off, info, size_type = unpack3(raw, offset)
        if info & 0x60FF0000:
            raise BtfError("info", f"reserved info bits set in type at offset {offset - type_start}: 0x{info:08x}")
        kind, vlen, kflag = (info >> 24) & 0x1F, info & 0xFFFF, info >> 31
        if not 1 <= kind <= 19:
            raise BtfError("kind", f"unknown kind {kind} at type offset {offset - type_start}")
        if kflag and kind not in KFLAG_KINDS:
            raise BtfError("kflag", f"kind {KINDS[kind]} cannot use kind_flag")
        if name_off >= str_len:
            raise BtfError("name", f"name offset {name_off} outside {str_len}-byte string table")

        payload = 0
        if kind in (1, 2, 7, 8, 9, 10, 11, 16, 18):
            if vlen:
                raise BtfError("vlen", f"{KINDS[kind]} must have vlen 0, got {vlen}")
            if kind == 1:
                payload = 4
        elif kind == 3:
            if vlen:
                raise BtfError("vlen", f"ARRAY must have vlen 0, got {vlen}")
            payload = 12
        elif kind in (4, 5):
            payload = 12 * vlen
        elif kind == 6:
            payload = 8 * vlen
        elif kind == 12:
            if vlen > 2:
                raise BtfError("vlen", f"FUNC linkage {vlen} is invalid")
        elif kind == 13:
            payload = 8 * vlen
        elif kind == 14:
            if vlen:
                raise BtfError("vlen", f"VAR must have vlen 0, got {vlen}")
            payload = 4
        elif kind == 15:
            payload = 12 * vlen
        elif kind == 17:
            if vlen:
                raise BtfError("vlen", f"DECL_TAG must have vlen 0, got {vlen}")
            payload = 4
        elif kind == 19:
            payload = 12 * vlen
        base = offset + 12
        end = base + payload
        if end > type_end:
            raise BtfError(
                "type_truncated",
                f"{KINDS[kind]} at type offset {offset - type_start} needs {12 + payload} bytes")

        if kind == 2:
            max_ref = max(max_ref, size_type)
        elif kind == 3:
            elem, index, _nelems = unpack3(raw, base)
            if not elem or not index:
                raise BtfError("ref", "ARRAY has a zero element or index type")
            max_ref = max(max_ref, elem, index)
        elif kind in (4, 5):
            for i in range(vlen):
                member_name, member_type, _member_offset = unpack3(raw, base + 12 * i)
                if member_name >= str_len:
                    raise BtfError("name", f"{KINDS[kind]} member name offset {member_name} outside string table")
                if not member_type:
                    raise BtfError("ref", f"{KINDS[kind]} member has type id 0")
                max_ref = max(max_ref, member_type)
        elif kind == 6:
            for i in range(vlen):
                enum_name, _value = unpack2(raw, base + 8 * i)
                if enum_name >= str_len:
                    raise BtfError("name", f"ENUM member name offset {enum_name} outside string table")
        elif kind in (8, 9, 10, 11, 18):
            # Modifiers may wrap type id 0 (for example, const void).
            max_ref = max(max_ref, size_type)
        elif kind in (12, 14, 17):
            if not size_type:
                raise BtfError("ref", f"{KINDS[kind]} has type id 0")
            max_ref = max(max_ref, size_type)
            if kind == 14 and struct.unpack_from(fmt + "I", raw, base)[0] > 2:
                raise BtfError("vlen", "VAR linkage is invalid")
        elif kind == 13:
            max_ref = max(max_ref, size_type)
            for i in range(vlen):
                param_name, param_type = unpack2(raw, base + 8 * i)
                if param_name >= str_len:
                    raise BtfError("name", f"FUNC_PROTO parameter name offset {param_name} outside string table")
                max_ref = max(max_ref, param_type)
        elif kind == 15:
            for i in range(vlen):
                var_type, _var_offset, _var_size = unpack3(raw, base + 12 * i)
                if not var_type:
                    raise BtfError("ref", "DATASEC entry has type id 0")
                max_ref = max(max_ref, var_type)
        elif kind == 19:
            for i in range(vlen):
                enum_name, _lo, _hi = unpack3(raw, base + 12 * i)
                if enum_name >= str_len:
                    raise BtfError("name", f"ENUM64 member name offset {enum_name} outside string table")
        if first_kind is None:
            first_kind, first_name_off = kind, name_off
        counts[kind] += 1
        offset = end
    if offset != type_end:
        raise BtfError("type_truncated", "type section ends inside a record")
    type_count = sum(counts)
    if max_ref > type_count:
        raise BtfError("ref", f"type id {max_ref} exceeds type count {type_count}")
    if any(not counts[k] for k in REQUIRED_KINDS):
        missing = [KINDS[k] for k in sorted(REQUIRED_KINDS) if not counts[k]]
        raise BtfError("required", f"missing required kernel BTF kinds: {', '.join(missing)}")
    first_name = raw[str_start + first_name_off:str_end].split(b"\0", 1)[0].decode("utf-8", "replace")
    return {
        "magic": magic, "version": version, "flags": flags, "hdr_len": hdr_len,
        "type_off": type_off, "type_len": type_len, "str_off": str_off, "str_len": str_len,
        "endianness": endian, "bytes": total, "types": type_count,
        "kind_counts": {KINDS[k]: counts[k] for k in range(1, len(KINDS))},
        "type1_kind": KINDS[first_kind], "type1_name": first_name,
    }


def read_vmlinux(path):
    path = Path(path)
    raw = path.read_bytes()
    btf, section = extract_btf_section(raw, path.name)
    info = parse_btf(btf)
    info["section"] = section
    return btf, info


def external_btf_check(path):
    pahole, bpftool = shutil.which("pahole"), shutil.which("bpftool")
    if pahole:
        name = "pahole -F btf"
        cmd = [pahole, "-F", "btf", str(path)]
    elif bpftool:
        name = "bpftool btf dump format raw"
        cmd = [bpftool, "btf", "dump", "file", str(path), "format", "raw"]
    else:
        return None
    try:
        done = sp.run(cmd, stdin=sp.DEVNULL, stdout=sp.DEVNULL, stderr=sp.PIPE, timeout=180)
    except sp.TimeoutExpired as exc:
        raise ValueError(f"external {name} timed out after {exc.timeout}s") from exc
    if done.returncode:
        tail = done.stderr.decode("utf-8", "replace").strip().splitlines()[-3:]
        raise ValueError(f"external {name} failed with exit {done.returncode}: {' | '.join(tail)}")
    return name


def report_text(path, info, external=None):
    lines = [
        f"PASS BTF: {path} .BTF offset={info['section']['offset']} size={info['section']['size']} sha256="
        + hashlib.sha256(Path(path).read_bytes()).hexdigest(),
        f"BTF header: magic=0x{info['magic']:04x} version={info['version']} flags={info['flags']} "
        f"hdr_len={info['hdr_len']} endianness={info['endianness']}",
        f"BTF layout: type_off={info['type_off']} type_len={info['type_len']} "
        f"str_off={info['str_off']} str_len={info['str_len']} section_bytes={info['bytes']}",
        f"BTF strings: first_byte=0 last_byte=0 NUL-terminated=1",
        f"BTF types: total={info['types']} type_id_1={info['type1_kind']} name={info['type1_name']!r}",
        "BTF kinds: " + " ".join(f"{kind}={info['kind_counts'][kind]}" for kind in KINDS[1:]),
    ]
    if external:
        lines.append(f"PASS external read-only: {external} decoded {path}")
    return "\n".join(lines)


def _name_interner():
    strings, offsets = bytearray(b"\0"), {"": 0}

    def intern(name):
        if name not in offsets:
            offsets[name] = len(strings)
            strings.extend(name.encode("ascii") + b"\0")
        return offsets[name]

    return strings, intern


def build_synthetic_btf(endian="little"):
    fmt = "<" if endian == "little" else ">"
    strings, name = _name_interner()
    records = []

    def add(expected_id, kind, type_name, vlen, size_type, payload=b"", kflag=0):
        assert len(records) + 1 == expected_id
        info = (kflag << 31) | (kind << 24) | vlen
        records.append(struct.pack(fmt + "III", name(type_name), info, size_type) + payload)
        return expected_id

    def fmt_pack(code, *values):
        return struct.pack(fmt + code, *values)

    add(1, 1, "int", 0, 4, fmt_pack("I", 0x01000020))
    add(2, 1, "unsigned long", 0, 8, fmt_pack("I", 64))
    add(3, 16, "double", 0, 8)
    add(4, 2, "", 0, 0)
    add(5, 2, "", 0, 1)
    add(6, 3, "", 0, 0, fmt_pack("III", 1, 1, 4))
    add(7, 4, "sample", 2, 16, fmt_pack("III", name("a"), 1, 0) + fmt_pack("III", name("b"), 2, 64))
    add(8, 5, "variant", 2, 8, fmt_pack("III", name("a"), 1, 0) + fmt_pack("III", name("b"), 2, 0))
    add(9, 6, "mode", 2, 4, fmt_pack("II", name("MODE_A"), 0) + fmt_pack("II", name("MODE_B"), 1))
    add(10, 7, "opaque", 0, 0)
    add(11, 8, "my_int", 0, 1)
    add(12, 9, "", 0, 1)
    add(13, 10, "", 0, 1)
    add(14, 11, "", 0, 4)
    add(15, 13, "demo_proto", 2, 1,
        fmt_pack("II", name("x"), 1) + fmt_pack("II", name("p"), 4))
    add(16, 12, "demo", 1, 15)
    add(17, 14, "demo_var", 0, 1, fmt_pack("I", 1))
    add(18, 15, ".data", 1, 8, fmt_pack("III", 17, 0, 4))
    add(19, 17, "tag", 0, 17, fmt_pack("I", 0xFFFFFFFF))
    add(20, 18, "user", 0, 1)
    add(21, 19, "wide_mode", 2, 8,
        fmt_pack("III", name("WIDE_A"), 0, 0) + fmt_pack("III", name("WIDE_B"), 1, 0), kflag=1)
    add(22, 1, "char", 0, 1, fmt_pack("I", 0x01000008))
    add(23, 2, "", 0, 7)
    add(24, 13, "void_fn", 0, 0)
    add(25, 12, "void_fn", 0, 24)
    add(26, 1, "bool", 0, 1, fmt_pack("I", 0x04000008))
    add(27, 14, "ro_var", 0, 13, fmt_pack("I", 1))
    types = b"".join(records)
    strings = bytes(strings)
    header = struct.pack(fmt + "HBBIIIII", 0xEB9F, 1, 0, 24, 0, len(types), len(types), len(strings))
    return header + types + strings


def build_synthetic_elf(btf):
    shstr = b"\0.text\0.BTF\0.BTF.ext\0.shstrtab\0"
    elf = bytearray(64)

    def append(data, align):
        elf.extend(b"\0" * (-len(elf) % align))
        offset = len(elf)
        elf.extend(data)
        return offset

    text_offset = append(b"\x1f\x20\x03\xd5" * 4, 8)
    ext_offset = append(b"deliberate .BTF.ext decoy\n", 8)
    btf_offset = append(btf, 8)
    names_offset = append(shstr, 1)
    elf.extend(b"\0" * (-len(elf) % 8))
    shoff = len(elf)
    sections = [
        (0, 0, 0, 0, 0, 0, 0, 0, 0, 0),
        (shstr.index(b".text\0"), 1, 6, 0, text_offset, 16, 0, 0, 16, 0),
        (shstr.index(b".BTF.ext\0"), 1, 0, 0, ext_offset, len(b"deliberate .BTF.ext decoy\n"), 0, 0, 1, 0),
        (shstr.index(b".BTF\0"), 1, 2, 0, btf_offset, len(btf), 0, 0, 8, 0),
        (shstr.index(b".shstrtab\0"), 3, 0, 0, names_offset, len(shstr), 0, 0, 1, 0),
    ]
    for section in sections:
        elf.extend(struct.pack("<IIQQQQIIQQ", *section))
    elf[:16] = b"\x7fELF" + bytes((2, 1, 1, 0, 0)) + bytes(7)
    struct.pack_into("<HHIQQQIHHHHHH", elf, 16, 3, 183, 1, 0, 0, shoff, 0,
                     64, 56, 0, 64, len(sections), 4)
    return bytes(elf)


def _negative_cases(raw):
    magic, version, flags, hdr_len, type_off, type_len, str_off, str_len = struct.unpack_from("<HBBIIIII", raw, 0)
    str_start = 24 + str_off
    first_type = 24 + type_off
    cases = []

    def case(name, code, mutate):
        data = bytearray(raw)
        result = mutate(data)
        cases.append((name, bytes(data if result is None else result), code))

    case("bad_magic", "magic", lambda b: b.__setitem__(0, 0))
    case("bad_version", "version", lambda b: b.__setitem__(2, 2))
    case("reserved_flags", "flags", lambda b: b.__setitem__(3, 1))
    case("hdr_len_too_small", "hdr_len", lambda b: struct.pack_into("<I", b, 4, 20))
    case("hdr_len_too_large", "hdr_len", lambda b: struct.pack_into("<I", b, 4, 28))
    case("type_len_past_section", "layout", lambda b: struct.pack_into("<I", b, 12, type_len + 4))
    case("str_len_past_section", "layout", lambda b: struct.pack_into("<I", b, 20, str_len + 1))
    case("type_offset_nonzero", "layout", lambda b: struct.pack_into("<I", b, 8, 4))
    case("str_offset_overlaps_types", "layout", lambda b: struct.pack_into("<I", b, 16, str_off - 4))
    case("header_truncated", "truncated", lambda b: bytes(b[:23]))
    case("trailing_byte", "layout", lambda b: bytes(b) + b"\0")
    case("string_table_truncated", "layout", lambda b: bytes(b[:-1]))
    case("string_missing_final_nul", "str_last", lambda b: b.__setitem__(-1, ord("X")))
    case("string_first_not_empty", "str_first", lambda b: b.__setitem__(str_start, ord("X")))

    def add_nonzero_padding(b):
        padded = bytearray(b[:24 + type_len]) + bytearray(b"BAD!") + bytearray(b[24 + type_len:])
        struct.pack_into("<I", padded, 16, type_off + type_len + 4)
        return padded

    case("nonzero_padding", "layout", add_nonzero_padding)

    def drop_last_payload(b):
        shortened = bytearray(b[:24 + type_len - 4]) + bytearray(b[24 + type_len:])
        struct.pack_into("<I", shortened, 12, type_len - 4)
        struct.pack_into("<I", shortened, 16, str_off - 4)
        return shortened

    case("record_payload_truncated", "type_truncated", drop_last_payload)

    def set_kind(value):
        def mutate(b):
            info = struct.unpack_from("<I", b, first_type + 4)[0]
            struct.pack_into("<I", b, first_type + 4, (info & ~(0x1F << 24)) | (value << 24))
        return mutate

    case("unknown_kind_31", "kind", set_kind(31))
    case("kind_zero", "kind", set_kind(0))

    def set_info_bit(b):
        info = struct.unpack_from("<I", b, first_type + 4)[0]
        struct.pack_into("<I", b, first_type + 4, info | (1 << 16))

    case("reserved_info_bit", "info", set_info_bit)
    case("dangling_name_offset", "name", lambda b: struct.pack_into("<I", b, first_type, str_len + 1))
    return cases


def _run_c_tests(tmp, cc, raw, big, negatives):
    here = Path(__file__).resolve().parent
    exe = tmp / "btf-parser-host-test"
    compile_cmd = [cc, "-std=gnu11", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
                   "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                   "-fno-omit-frame-pointer", "-no-pie", f"-I{here}",
                   str(here / "test-btf-image.c"), "-o", str(exe)]
    compiled = sp.run(compile_cmd, cwd=tmp, text=True, stdout=sp.PIPE, stderr=sp.STDOUT, timeout=60)
    if compiled.returncode:
        raise ValueError(f"C self-test compile failed:\n{compiled.stdout}")
    env = dict(os.environ, ASAN_OPTIONS="detect_leaks=1:halt_on_error=1", UBSAN_OPTIONS="halt_on_error=1")
    valid = tmp / "synthetic-valid.btf"
    valid.write_bytes(raw)
    big_path = tmp / "synthetic-valid-big-endian.btf"
    big_path.write_bytes(big)
    sp.run([exe, "--accept", str(valid)], cwd=tmp, env=env, check=True, timeout=15)
    sp.run([exe, "--accept-big-endian", str(big_path)], cwd=tmp, env=env, check=True, timeout=15)
    for name, data, code in negatives:
        path = tmp / f"negative-{name}.btf"
        path.write_bytes(data)
        sp.run([exe, "--reject", str(path), code], cwd=tmp, env=env, check=True, timeout=15)


def self_test(cc):
    raw = build_synthetic_btf("little")
    big = build_synthetic_btf("big")
    info = parse_btf(raw)
    if (info["endianness"], info["types"], info["type1_kind"], info["type1_name"],
            info["type_len"] + info["str_len"] + info["hdr_len"]) != ("little", 27, "INT", "int", len(raw)):
        raise ValueError(f"unexpected synthetic summary: {info}")
    if set(k for k, v in info["kind_counts"].items() if v) != set(KINDS[1:]):
        raise ValueError("synthetic BTF did not cover all 19 kinds")
    big_info = parse_btf(big)
    if (big_info["endianness"], big_info["kind_counts"]) != ("big", info["kind_counts"]):
        raise ValueError("big-endian synthetic BTF did not decode identically")
    print(f"PASS python BTF parser: valid synthetic little/big-endian blobs, {info['types']} types, all 19 kinds")

    elf = build_synthetic_elf(raw)
    extracted, section = extract_btf_section(elf, "synthetic-vmlinux")
    if extracted != raw or parse_btf(extracted) != info:
        raise ValueError("ELF .BTF extraction mismatch")
    print(f"PASS python ELF64 parser: selected exact .BTF over decoy .BTF.ext at offset {section['offset']}")

    negatives = _negative_cases(raw)
    for name, data, expected in negatives:
        try:
            parse_btf(data)
        except BtfError as error:
            if error.code != expected:
                raise ValueError(f"negative {name}: expected rejection {expected}, got {error}") from error
            print(f"PASS python BTF parser: rejected {name}: {error.code}")
        else:
            raise ValueError(f"negative {name}: malformed BTF was accepted")
    with tempfile.TemporaryDirectory(prefix="btf-host-test-") as directory:
        _run_c_tests(Path(directory), cc, raw, big, negatives)
    print(f"PASS self-test: python and C rejected all {len(negatives)} independent negative fixtures")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("vmlinux", nargs="?", type=Path, help="raw AArch64 vmlinux ELF64 with .BTF")
    parser.add_argument("--self-test", action="store_true", help="test both parsers using temporary synthetic BTF/ELF fixtures")
    parser.add_argument("--cc", default=os.environ.get("CC", "gcc"), help="host C compiler for --self-test")
    parser.add_argument("--no-external-check", action="store_true", help="skip optional read-only pahole/bpftool decode")
    args = parser.parse_args()
    if args.self_test:
        if args.vmlinux:
            parser.error("--self-test does not take a vmlinux argument")
        self_test(args.cc)
        return
    if not args.vmlinux:
        parser.error("a raw vmlinux file is required (or use --self-test)")
    _btf, info = read_vmlinux(args.vmlinux)
    external = None if args.no_external_check else external_btf_check(args.vmlinux.resolve())
    print(report_text(args.vmlinux, info, external))
    if external is None and not args.no_external_check:
        print("SKIP external read-only check: neither pahole nor bpftool is installed")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, struct.error, sp.SubprocessError) as error:
        sys.exit(f"FAIL BTF: {error}")
