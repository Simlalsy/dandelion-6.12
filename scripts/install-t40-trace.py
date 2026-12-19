#!/usr/bin/env python3
"""Install the T40 persistent initcall tracer hooks into init/main.c."""
import argparse
from pathlib import Path


DECL = '/* T40: persistent initcall trace into the reserved pmsg region. */\nextern void bringup_trace(unsigned long tag);\n\n'

PATCHES = [
    (
        'int __init_or_module do_one_initcall(initcall_t fn)\n{\n',
        'int __init_or_module do_one_initcall(initcall_t fn)\n{\n',
        DECL,
        'before',
    ),
    (
        '\tif (initcall_blacklisted(fn))\n\t\treturn -EPERM;\n\n\tdo_trace_initcall_start(fn);\n',
        '\tif (initcall_blacklisted(fn))\n\t\treturn -EPERM;\n\n\tbringup_trace((unsigned long)fn);\n\tdo_trace_initcall_start(fn);\n',
        None,
        'replace',
    ),
    (
        '\tfor (fn = initcall_levels[level]; fn < initcall_levels[level+1]; fn++)\n\t\tdo_one_initcall(initcall_from_entry(fn));\n}\n',
        '\tfor (fn = initcall_levels[level]; fn < initcall_levels[level+1]; fn++)\n\t\tdo_one_initcall(initcall_from_entry(fn));\n\tbringup_trace(0xE1000000UL | level);\n}\n',
        None,
        'replace',
    ),
    (
        '\ttrace_initcall_level("early");\n\tfor (fn = __initcall_start; fn < __initcall0_start; fn++)\n\t\tdo_one_initcall(initcall_from_entry(fn));\n}\n',
        '\ttrace_initcall_level("early");\n\tfor (fn = __initcall_start; fn < __initcall0_start; fn++)\n\t\tdo_one_initcall(initcall_from_entry(fn));\n\tbringup_trace(0xE10000EEUL);\n}\n',
        None,
        'replace',
    ),
    (
        '\tdo_ctors();\n\tdo_initcalls();\n}\n',
        '\tdo_ctors();\n\tdo_initcalls();\n\tbringup_trace(0xE1E1B451UL);\n}\n',
        None,
        'replace',
    ),
    (
        '\tdo_basic_setup();\n\n\tkunit_run_all_tests();\n',
        '\tdo_basic_setup();\n\tbringup_trace(0xE1B451C5UL);\n\n\tkunit_run_all_tests();\n',
        None,
        'replace',
    ),
    (
        '\twait_for_initramfs();\n\tconsole_on_rootfs();\n',
        '\twait_for_initramfs();\n\tbringup_trace(0xE1F00D00UL);\n\tconsole_on_rootfs();\n\tbringup_trace(0xE1E1F00DUL);\n',
        None,
        'replace',
    ),
    (
        '\tkernel_init_freeable();\n\t/* need to finish all async __init code before freeing the memory */\n\tasync_synchronize_full();\n',
        '\tkernel_init_freeable();\n\tbringup_trace(0xE1E1F1E1UL);\n\t/* need to finish all async __init code before freeing the memory */\n\tasync_synchronize_full();\n\tbringup_trace(0xE1A511C1UL);\n',
        None,
        'replace',
    ),
    (
        '\tdo_sysctl_args();\n\n\tif (ramdisk_execute_command) {\n',
        '\tdo_sysctl_args();\n\tbringup_trace(0xE1E1A11AUL);\n\n\tif (ramdisk_execute_command) {\n',
        None,
        'replace',
    ),
]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('tree', type=Path)
    args = ap.parse_args()
    path = args.tree.resolve() / 'init/main.c'
    text = path.read_text()
    if 'bringup_trace(' in text:
        print('init/main.c already carries the T40 trace hooks')
        return
    for old, new, ins, mode in PATCHES:
        count = text.count(old)
        if count != 1:
            raise SystemExit(f'anchor count {count} for: {old[:70]!r}')
        if mode == 'replace':
            text = text.replace(old, new, 1)
        else:
            text = text.replace(old, ins + old, 1)
    if text.count('bringup_trace(') != 11:  # 10 calls + the extern declaration
        raise SystemExit(f'unexpected hook count {text.count("bringup_trace(")}')
    path.write_text(text)
    print('patched', path)


if __name__ == '__main__':
    main()
