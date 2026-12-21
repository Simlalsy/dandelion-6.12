#!/usr/bin/env python3
"""Compare the guest /sys/kernel/btf/vmlinux export with the raw vmlinux .BTF on diskless QEMU."""
import argparse
import gzip
import hashlib
from pathlib import Path
import runpy
import subprocess as sp
import sys
import tempfile

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
BTF = runpy.run_path(str(HERE / "test-btf-image.py"))
T57 = runpy.run_path(str(HERE / "qemu-t57.py"))
MACHINE = [
    "qemu-system-aarch64", "-accel", "tcg", "-cpu", "cortex-a53", "-smp", "1",
    "-m", "1024M", "-display", "none", "-nic", "none", "-no-reboot", "-nodefaults",
]
RAMDISK_ADDR = 0x51B00000


def expected_events(info):
    counts = " ".join(f"{kind}={info['kind_counts'][kind]}" for kind in BTF["KINDS"][1:])
    return [
        f"HEADER magic=0x{info['magic']:04x} version={info['version']} flags={info['flags']} "
        f"hdr_len={info['hdr_len']} endianness={info['endianness']}",
        f"LAYOUT bytes={info['bytes']} type_off={info['type_off']} type_len={info['type_len']} "
        f"str_off={info['str_off']} str_len={info['str_len']}",
        f"TYPES total={info['types']} {counts}",
        f"IDENT type1_kind={info['type1_kind']} type1_name={info['type1_name']}",
        f"SYSFS path=/sys/kernel/btf/vmlinux bytes={info['bytes']}",
        f"COMPARE expected={info['bytes']} actual={info['bytes']} identical=1",
        "DONE parsed=2 identical=1",
    ]


def check_log(log, info):
    lines = [line.rstrip("\r") for line in log.splitlines()]
    faults = [line for line in lines if any(fault in line for fault in T57["FATAL"])]
    failed = [line for line in lines if "BTF: failed:" in line]
    actual = [line.partition("BTF: ")[2] for line in lines if "BTF: " in line]
    expected = expected_events(info)
    missing_boot = [marker for marker in (T57["FALLBACK"], "reboot: Power down") if marker not in log]
    if faults or failed or actual != expected or missing_boot:
        relevant = [line for line in lines if "BTF: " in line or any(f in line for f in T57["FATAL"])][-16:]
        raise ValueError(
            f"faults={faults[:3]} failed={failed[:3]} missing_boot={missing_boot}\n"
            f"expected_events={expected}\nactual_events={actual}\nserial_tail:\n" + "\n".join(relevant))
    return actual


def run(tmp, cmd, info):
    serial = tmp / "serial.log"
    sp.run(cmd, cwd=tmp, stdin=sp.DEVNULL, check=True, timeout=90)
    log = serial.read_text(errors="replace")
    return check_log(log, info)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path, help="trusted ARM64 Image.gz with the board DTB")
    parser.add_argument("--vmlinux", type=Path, required=True, help="raw vmlinux whose .BTF is the expected export")
    parser.add_argument("--embedded-dtb", type=Path, required=True, help="exact board DTB embedded once in Image.gz")
    parser.add_argument("--headers", type=Path, required=True, help="exported ARM64 UAPI headers (tree/usr/include)")
    args = parser.parse_args()

    blob = args.image.read_bytes()
    btf, info = BTF["read_vmlinux"](args.vmlinux)
    print(f"Image.gz sha256={hashlib.sha256(blob).hexdigest()}", flush=True)
    print(f"vmlinux .BTF offset={info['section']['offset']} bytes={info['bytes']} "
          f"sha256={hashlib.sha256(btf).hexdigest()} types={info['types']}", flush=True)
    with tempfile.TemporaryDirectory(prefix="btf-virt-") as directory:
        tmp = Path(directory)
        rd = T57["build_probe"](
            tmp, args.headers.resolve(), HERE / "qemu-btf-init.c", ("dev", "sys"),
            files=(("expected.btf", btf),),
        )
        cmd = T57["prepare_image"](
            tmp, MACHINE, gzip.decompress(blob), rd, RAMDISK_ADDR, T57["T39"]["LK"], args.embedded_dtb,
        )
        events = run(tmp, cmd, info)
    for event in events:
        print(f"GUEST BTF: {event}")
    print(f"PASS BTF QEMU: /sys/kernel/btf/vmlinux exists, bytes={info['bytes']}, "
          f"matches vmlinux .BTF byte-for-byte; parsed types={info['types']}; poweroff clean")


if __name__ == "__main__":
    try:
        main()
    except (OSError, EOFError, ValueError, sp.SubprocessError) as error:
        sys.exit(f"FAIL BTF QEMU: {error}")
