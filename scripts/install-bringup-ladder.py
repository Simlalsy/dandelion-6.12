#!/usr/bin/env python3
"""Install the dandelion diagnostic ladder into an explicit ACK 6.12 build tree."""
import argparse
import hashlib
from pathlib import Path


STAGES = (
    'early_ioremap_init();', 'setup_machine_fdt(__fdt_pointer);',
    'parse_early_param();', 'dynamic_scs_init();', 'cpu_uninstall_idmap();',
    'efi_init();', 'arm64_memblock_init();', 'paging_init();',
)


def install(root):
    arch = root / 'arch/arm64/kernel'
    misc = root / 'drivers/misc'
    setup = arch / 'setup.c'
    driver = misc / 'bringup_ladder.c'
    makefile = misc / 'Makefile'
    source = (Path(__file__).resolve().parents[1] / 'patches/bringup_ladder.c').read_text()
    head = (arch / 'head.S').read_text()
    if 'SYM_CODE_START(primary_entry)\n\tbl\trecord_mmu_state\n\tbl\tpreserve_boot_args' not in head:
        raise SystemExit('Unexpected primary_entry: use the original ACK head.S, without physical probes')
    if driver.exists() and driver.read_text() != source:
        known = {
            'a2eb60ee8cadff115e56816c5d8d2c43c07071db4645dcb23bf2ccf070f49b4f',  # earlier bring-up ladder
            '3209e4811433f23bf2fdc8aa9df0ed84dba0e98110cb97abb678efa4a3b8dda0',  # T39, verified on hardware
        }
        if hashlib.sha256(driver.read_bytes()).hexdigest() not in known:
            raise SystemExit('Unrecognized driver, refusing to overwrite local changes')
    text = setup.read_text()
    anchor = 'void __init __no_sanitize_address setup_arch(char **cmdline_p)'
    if text.count(anchor) != 1:
        raise SystemExit('Unexpected setup_arch signature')
    prefix, body = text.split(anchor)
    if 'extern void bringup_setup_mark(int stage);' not in prefix:
        prefix += 'extern void bringup_setup_mark(int stage);\n\n'
    for n, call in enumerate(STAGES, 1):
        line = '\n\t' + call + '\n'
        marker = f'\tbringup_setup_mark({n});\n'
        if body.count(line) != 1:
            raise SystemExit(f'Unexpected setup_arch anchor: {call}')
        if line + marker not in body:
            body = body.replace(line, line + marker)
    if body.count('bringup_setup_mark(') != len(STAGES):
        raise SystemExit('Unexpected extra setup_arch markers')
    mk = makefile.read_text()
    if 'bringup_ladder.o' not in mk:
        mk += '\nobj-y += bringup_ladder.o\n'
    for path, data in [(driver, source), (makefile, mk), (setup, prefix + anchor + body)]:
        if not path.exists() or path.read_text() != data:
            path.write_text(data)
            print('updated', path)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('tree', type=Path)
    install(parser.parse_args().tree.resolve())
