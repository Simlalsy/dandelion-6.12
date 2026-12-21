#!/usr/bin/env python3
"""Check plain F2FS read(2) boundaries in QEMU, not vold, libbase or encryption."""
import argparse
import gzip
from hashlib import sha256
from pathlib import Path
import runpy
import shutil
import subprocess as sp
import tempfile

HERE = Path(__file__).resolve().parent
VIRT = runpy.run_path(str(HERE / 'qemu-fscrypt.py'))
T57 = VIRT['T57']

PROBE = r'''
#include <linux/errno.h>
#include <linux/fiemap.h>
#include <linux/fs.h>
#include <linux/sched.h>
#include <linux/signal.h>
#include <linux/stat.h>
#include "qemu-probe.h"

#define say(s) call(write, logfd, "<5>VREAD: " s "\n", sizeof("<5>VREAD: " s "\n") - 1, 0, 0)
#define require(ok, text) do { if (!(ok)) { say("failed: " text); poweroff(); } } while (0)
#define open(path, flags) call(openat, AT_FDCWD, path, (flags) | O_NOFOLLOW | O_CLOEXEC, 0600, 0)
#define ONE "/mnt/full/version"
#define EMPTY "/mnt/empty/version"
static int logfd;

static void mount_disk(const char *opts)
{
    require(!call(mount, "/dev/vda", "/mnt", "f2fs", MS_NOSUID | MS_NODEV | MS_NOEXEC, opts), "mount");
}

static void unmount_disk(void)
{
    require(!call(umount2, "/mnt", 0, 0, 0, 0), "unmount");
}

static void create(const char *path, int value)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL);
    require(fd >= 0, "create");
    if (value == 1) require(call(write, fd, "X", 1, 0, 0) == 1, "write");
    if (value == 0) require(!call(ftruncate, fd, 1, 0, 0, 0), "sparse size");
    require(!call(fsync, fd, 0, 0, 0, 0) && !close(fd), "sync");
}

static __u64 identity(int fd, unsigned int size)
{
    struct statx st;
    unsigned mask = STATX_SIZE | STATX_INO | STATX_TYPE;
    require(fd >= 0 && !call(statx, fd, "", AT_EMPTY_PATH, mask, &st), "statx");
    require((st.stx_mask & mask) == mask && (st.stx_mode & S_IFMT) == S_IFREG &&
            st.stx_size == size, "type or size");
    return st.stx_ino;
}

static void check_read(int fd, int value)
{
    unsigned char buf[16];
    long n = call(read, fd, buf, sizeof(buf), 0, 0);
    require(value < 0 ? n == 0 : (n == 1 && buf[0] == value), "first read");
    require(call(read, fd, buf, sizeof(buf), 0, 0) == 0 && !close(fd), "EOF");
}

static void check_layout(const char *path, int inlined, int hole)
{
    union {
        struct fiemap map;
        unsigned char buf[sizeof(struct fiemap) + sizeof(struct fiemap_extent)];
    } u = {0};
    int fd = open(path, O_RDONLY);
    identity(fd, 1);
    u.map.fm_length = FIEMAP_MAX_OFFSET;
    u.map.fm_extent_count = 1;
    require(!call(ioctl, fd, FS_IOC_FIEMAP, &u, 0, 0), "fiemap");
    require(u.map.fm_mapped_extents == (hole ? 0U : 1U), "extent count");
    if (!hole) require(!!(u.map.fm_extents[0].fe_flags & FIEMAP_EXTENT_DATA_INLINE) == inlined,
                       "inline extent");
    check_read(fd, hole ? 0 : 'X');
}

static void namespace_case(void)
{
    int old = open(ONE, O_RDONLY);
    __u64 ino = identity(old, 1);
    int pid = call(clone, CLONE_NEWNS | CLONE_NEWPID | SIGCHLD, 0, 0, 0, 0);
#ifdef VIRT419_CONSOLE
    require(pid == -EINVAL, "unexpected PID namespace support");
    pid = call(clone, CLONE_NEWNS | SIGCHLD, 0, 0, 0, 0);
    const int nested_pid = 0;
#else
    const int nested_pid = 1;
#endif
    require(pid >= 0, "clone");
    if (!pid) {
        require((call(getpid, 0, 0, 0, 0, 0) == 1) == nested_pid, "pid namespace");
        require(!call(mount, 0, "/", 0, MS_REC | MS_PRIVATE, 0), "private");
        int same = open(ONE, O_RDONLY);
        require(identity(same, 1) == ino, "inherited view");
        check_read(same, 'X');
        require(!call(mount, "/mnt/empty", "/mnt/full", 0, MS_BIND, 0), "bind");
        int other = open(ONE, O_RDONLY);
        require(identity(other, 0) != ino && identity(old, 1) == ino, "different inode");
        check_read(other, -1);
        check_read(old, 'X');
        require(!call(umount2, "/mnt/full", 0, 0, 0, 0), "unbind");
        call(exit, 0, 0, 0, 0, 0);
        __builtin_unreachable();
    }
    close(old);
    int status;
    require(call(wait4, pid, &status, 0, 0, 0) == pid && !status, "child");
    int original = open(ONE, O_RDONLY);
    require(identity(original, 1) == ino, "parent view");
    check_read(original, 'X');
    say("private view unchanged; bind changed inode only for new opens");
}

void _start(void)
{
    call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0);
#ifdef VIRT419_CONSOLE
    logfd = open("/dev/ttyAMA0", O_WRONLY | O_NOCTTY);
#else
    logfd = open("/dev/kmsg", O_WRONLY);
#endif
    require(!call(mount, "sysfs", "/sys", "sysfs", MS_RDONLY, 0), "sysfs");
    if (!fixture_present("version-read-fixture")) {
        say("fixture rejected");
        poweroff();
    }
    mount_disk("inline_data");
    require(!call(mkdirat, AT_FDCWD, "/mnt/full", 0700, 0, 0) &&
            !call(mkdirat, AT_FDCWD, "/mnt/empty", 0700, 0, 0), "directories");
    create(ONE, 1);
    create(EMPTY, -1);
    unmount_disk();
    mount_disk("noinline_data");
    check_layout(ONE, 1, 0);
    create("/mnt/block", 1);
    create("/mnt/hole", 0);
    unmount_disk();
    mount_disk("inline_data");
    check_layout("/mnt/block", 0, 0);
    check_layout("/mnt/hole", 0, 1);
    say("inline and block exact; sparse read one zero byte");
    namespace_case();
    int retained = open(ONE, O_RDONLY);
    __u64 ino = identity(retained, 1);
    int writer = open(ONE, O_WRONLY);
    require(identity(writer, 1) == ino && !call(ftruncate, writer, 0, 0, 0, 0) && !close(writer), "truncate");
    require(identity(retained, 0) == ino, "retained size");
    check_read(retained, -1);
    say("same inode truncated before read returned EOF");
    char buf;
    int dir = open("/mnt/full", O_RDONLY | O_DIRECTORY);
    require(dir >= 0 && call(read, dir, &buf, 1, 0, 0) == -EISDIR && !close(dir), "directory read");
    require(open("/mnt/missing", O_RDONLY) == -ENOENT, "missing path");
    unmount_disk();
    say("EISDIR and ENOENT distinct; unmounted");
    poweroff();
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path, help='trusted kernel Image.gz')
    parser.add_argument('--headers', type=Path, required=True)
    kernel = parser.add_mutually_exclusive_group(required=True)
    kernel.add_argument('--embedded-dtb', type=Path)
    kernel.add_argument('--virt419', action='store_true')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='vold-read-') as directory:
        tmp = Path(directory)
        source = tmp / 'probe.c'
        source.write_text(PROBE, encoding='utf-8')
        shutil.copyfile(HERE / 'qemu-probe.h', tmp / 'qemu-probe.h')
        rd = T57['build_probe'](tmp, args.headers.resolve(), source, ('dev', 'sys', 'mnt'),
                                defines=('VIRT419_CONSOLE',) if args.virt419 else ())
        image = gzip.decompress(args.image.read_bytes())
        if args.virt419:
            cmd = VIRT['prepare_virt419'](tmp, image, rd)
        else:
            cmd = T57['prepare_image'](tmp, VIRT['QUOTA']['VIRT'], image, rd, 0x51b00000,
                                       T57['T39']['LK'], args.embedded_dtb)
        disk = tmp / 'fixture.raw'
        with disk.open('xb') as f:
            f.truncate(128 * 1024 * 1024)
        sp.run(['mkfs.f2fs', '-O', 'quota', disk.name], cwd=tmp, stdin=sp.DEVNULL,
               stdout=sp.DEVNULL, check=True, timeout=25)
        before = sha256(disk.read_bytes()).digest()
        for tag in ('wrong', 'version-read-fixture'):
            serial = tmp / 'serial.log'
            serial.write_bytes(b'')
            sp.run(cmd + ['-drive', 'file=fixture.raw,format=raw,if=none,id=sample',
                          '-device', f'virtio-blk-device,drive=sample,serial={tag}'],
                   cwd=tmp, stdin=sp.DEVNULL, check=True, timeout=35)
            log = serial.read_text(errors='replace')
            boot = VIRT['VIRT419'] if args.virt419 else T57['FALLBACK']
            if log.count(boot) != 1 or any(s in log for s in T57['FATAL']):
                raise ValueError('guest boot or kernel health check failed')
            records = [s.split('VREAD: ', 1)[1] for s in log.splitlines() if 'VREAD: ' in s]
            if tag == 'wrong':
                if records != ['fixture rejected'] or 'F2FS-fs (vda)' in log or sha256(disk.read_bytes()).digest() != before:
                    raise ValueError('untrusted fixture was not rejected cleanly')
                print('PASS wrong serial, unchanged synthetic disk', flush=True)
                continue
            expected = ['inline and block exact; sparse read one zero byte',
                        'private view unchanged; bind changed inode only for new opens',
                        'same inode truncated before read returned EOF', 'EISDIR and ENOENT distinct; unmounted']
            if records != expected:
                failed = next((s for s in records if s.startswith('failed: ') and s[8:].isalpha()), None)
                raise ValueError(f'guest read probe failed after {len(records)} records: {failed or "stage mismatch"}')
            _, flags = VIRT['QUOTA']['checkpoint'](disk)
            if not flags & 1 or flags & 0x800:
                raise ValueError('unclean F2FS fixture')
            for record in expected:
                print('PASS', record)


if __name__ == '__main__':
    main()
