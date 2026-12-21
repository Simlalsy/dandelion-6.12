// SPDX-License-Identifier: GPL-2.0
#include <linux/errno.h>
#include <linux/fsverity.h>
#include "qemu-probe.h"

#define say(s) call(write, logfd, "<5>T71: " s "\n", sizeof("<5>T71: " s "\n") - 1, 0, 0)
#define require(test, label) do { if (!(test)) { say("failed: " label); poweroff(); } } while (0)
#define open(path, flags) call(openat, AT_FDCWD, path, (flags) | O_NOFOLLOW, 0600, 0)
#define mount_fs(type) call(mount, "/dev/vda", "/mnt", type, MS_NOSUID | MS_NODEV | MS_NOEXEC, 0)
#define enable(fd, arg) call(ioctl, fd, FS_IOC_ENABLE_VERITY, arg, 0, 0)

static int logfd;
static char body[4096], expected[32], cert[4096], sig[4096];
static long body_size;

static long read_file(const char *path, char *buf, long capacity)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) return fd;
    long used = 0;
    while (used < capacity) {
        long n = call(read, fd, buf + used, capacity - used, 0, 0);
        if (!n) break;
        if (n < 0) { used = n; break; }
        used += n;
    }
    close(fd);
    return used;
}

static int match(const char *p, const char *q, long n)
{
    for (long i = 0; i < n; i++) if (p[i] != q[i]) return 0;
    return 1;
}

static int empty_ring(void)
{
    static char buf[8192];
    const char suffix[] = " keyring   .fs-verity: empty";
    long n = read_file("/proc/keys", buf, sizeof(buf));
    require(n >= 0 && n < (long)sizeof(buf), "keyring listing");
    long start = 0;
    for (long i = 0; i < n; i++) {
        if (buf[i] != '\n') continue;
        if (i - start >= 8 + (long)sizeof(suffix) - 1 &&
            match(buf + i - (sizeof(suffix) - 1), suffix, sizeof(suffix) - 1)) {
            unsigned int id = 0;
            for (int j = 0; j < 8; j++) {
                unsigned char b = buf[start + j];
                if (b >= '0' && b <= '9') id = id * 16 + b - '0';
                else if (b >= 'a' && b <= 'f') id = id * 16 + b - 'a' + 10;
                else return -1;
            }
            return id;
        }
        start = i + 1;
    }
    return 0;
}

static int create(const char *path)
{
    int fd = open(path, O_CREAT | O_EXCL | O_WRONLY);
    require(fd >= 0 && call(write, fd, body, body_size, 0, 0) == body_size, "create");
    require(!call(fsync, fd, 0, 0, 0, 0) && !close(fd), "sync");
    fd = open(path, O_RDONLY);
    require(fd >= 0, "reopen");
    return fd;
}

static void verify(void)
{
    char data[4096];
    struct { __u16 algorithm, size; char bytes[32]; } digest = {.size = 32};
    int fd = open("/mnt/verified", O_RDONLY);
    require(fd >= 0, "verified open");
    require(!call(ioctl, fd, FS_IOC_MEASURE_VERITY, &digest, 0, 0), "measure");
    require(digest.algorithm == FS_VERITY_HASH_ALG_SHA256 && digest.size == 32 &&
            match(digest.bytes, expected, 32), "digest");
    require(call(read, fd, data, sizeof(data), 0, 0) == body_size &&
            match(data, body, body_size), "readback");
    close(fd);
    require(open("/mnt/verified", O_RDWR) == -EPERM, "write protection");
}

void _start(void)
{
    call(mount, "devtmpfs", "/dev", "devtmpfs", 0, 0);
    logfd = open("/dev/kmsg", O_WRONLY);
    require(!call(mount, "sysfs", "/sys", "sysfs", MS_RDONLY, 0), "sysfs");
    if (!fixture_present("t71-verity-fixture")) {
        say("fixture rejected");
        poweroff();
    }
    require(!call(mount, "proc", "/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC, 0), "proc");
    int ring = empty_ring();
    int policy = open("/proc/sys/fs/verity/require_signatures", O_WRONLY);
    if (!ring && policy == -ENOENT) {
        say("keyring and policy unavailable");
        poweroff();
    }
    require(ring > 0 && policy >= 0, "keyring or policy");
    require(call(write, policy, "1\n", 2, 0, 0) == 2, "enforce");
    close(policy);
    body_size = read_file("/payload", body, sizeof(body));
    long cert_len = read_file("/cert.der", cert, sizeof(cert));
    long sig_len = read_file("/sig.der", sig, sizeof(sig));
    require(body_size > 0 && cert_len > 0 && sig_len > 0 &&
            read_file("/expected", expected, sizeof(expected)) == 32, "input");
    const char *fs = "ext4";
    if (!mount_fs(fs)) say("ext4");
    else {
        fs = "f2fs";
        require(!mount_fs(fs), "fixture mount");
        say("f2fs");
    }
    struct fsverity_enable_arg arg = {.version = 1, .hash_algorithm = FS_VERITY_HASH_ALG_SHA256,
                                      .block_size = 4096, .sig_ptr = (long)sig, .sig_size = sig_len};
    int fd = create("/mnt/untrusted");
    require(enable(fd, &arg) == -ENOKEY, "untrusted signature");
    close(fd);
    say("empty ring=ENOKEY");
    require(call(add_key, "asymmetric", 0, cert, cert_len, ring) > 0, "add test certificate");
    struct fsverity_enable_arg blank = {.version = 1, .hash_algorithm = FS_VERITY_HASH_ALG_SHA256,
                                        .block_size = 4096};
    fd = create("/mnt/unsigned");
    require(enable(fd, &blank) == -EPERM, "require signature");
    close(fd);
    say("unsigned=EPERM");
    fd = create("/mnt/verified");
    require(!enable(fd, &arg), "signed enable");
    close(fd);
    verify();
    say("verified and measured");
    require(!call(umount2, "/mnt", 0, 0, 0, 0) && !mount_fs(fs), "remount");
    verify();
    say("remount verified");
    require(!call(umount2, "/mnt", 0, 0, 0, 0), "unmount");
    say("done");
    poweroff();
}
