/* T49 memory-only bring-up diagnostics: raw AArch64 syscalls, no libc or storage mounts. */
typedef unsigned long u64;
typedef long s64;
typedef unsigned short u16;

#define AT_FDCWD (-100)
#define O_RDONLY 0
#define O_WRONLY 1
#define O_CLOEXEC 0x80000
#define O_DIRECTORY 0x4000

static s64 sys6(s64 nr, s64 a, s64 b, s64 c, s64 d, s64 e, s64 f)
{
    register s64 x0 __asm__("x0") = a;
    register s64 x1 __asm__("x1") = b;
    register s64 x2 __asm__("x2") = c;
    register s64 x3 __asm__("x3") = d;
    register s64 x4 __asm__("x4") = e;
    register s64 x5 __asm__("x5") = f;
    register s64 x8 __asm__("x8") = nr;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x8) : "memory");
    return x0;
}

static s64 xopen(const char *p, s64 flags) { return sys6(56, AT_FDCWD, (s64)p, flags, 0, 0, 0); }
static s64 xread(s64 fd, void *b, u64 n) { return sys6(63, fd, (s64)b, (s64)n, 0, 0, 0); }
static s64 xwrite(s64 fd, const void *b, u64 n) { return sys6(64, fd, (s64)b, (s64)n, 0, 0, 0); }
static s64 xclose(s64 fd) { return sys6(57, fd, 0, 0, 0, 0, 0); }
static s64 xmkdir(const char *p) { return sys6(34, AT_FDCWD, (s64)p, 0755, 0, 0, 0); }
static s64 xmount(const char *src, const char *tgt, const char *fs) { return sys6(40, (s64)src, (s64)tgt, (s64)fs, 0, 0, 0); }
static s64 xmknod(const char *p, s64 mode, s64 dev) { return sys6(33, AT_FDCWD, (s64)p, mode, dev, 0, 0); }

static s64 kfd;
static char msg[896];
static int mlen;
static int records;

static void mputs(const char *s);

static void mreset(void) { mlen = 0; mputs("<6>T49DIAG: "); }
static void mputc(char c) { if (mlen < 860) msg[mlen++] = c; }
static void mputs(const char *s) { while (*s) mputc(*s++); }
static void mputu(u64 v)
{
    char t[24];
    int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) mputc(t[--n]);
}
static void mputd(s64 v)
{
    if (v < 0) { mputc('-'); mputu((u64)(-v)); } else mputu((u64)v);
}
static void msend(void)
{
    msg[mlen++] = '\n';
    if (kfd >= 0) {
        xwrite(kfd, msg, (u64)mlen);
        records++;
    }
    mlen = 0;
}
static void note1(const char *a, s64 v) { mreset(); mputs(a); mputd(v); msend(); }
static void note2(const char *a, const char *b, s64 v) { mreset(); mputs(a); mputs(b); mputs(" ret="); mputd(v); msend(); }

static char linebuf[700];

static void data_line(const char *s, int n)
{
    int i;
    mreset();
    mputs("| ");
    for (i = 0; i < n; i++) {
        char c = s[i];
        if (c == '\t') c = ' ';
        if ((unsigned char)c < 0x20 || c == 0x7f) c = ' ';
        mputc(c);
    }
    msend();
}

static void dump_file(const char *path, int max_lines)
{
    s64 fd, r, i;
    int used = 0, lines = 0, trunc = 0;
    static char rbuf[2048];

    mreset(); mputs("FILE "); mputs(path); msend();
    fd = xopen(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) { note2("OPENFAIL ", path, fd); return; }
    while (!trunc) {
        r = xread(fd, rbuf, sizeof(rbuf));
        if (r < 0) { note2("READFAIL ", path, r); break; }
        if (r == 0) break;
        for (i = 0; i < r; i++) {
            char c = rbuf[i];
            if (c == '\r' || c == 0) continue;
            if (c == '\n') {
                if (used > 0) data_line(linebuf, used);
                used = 0;
                lines++;
                if (max_lines > 0 && lines >= max_lines) { trunc = 1; break; }
            } else if (used < (int)sizeof(linebuf)) {
                linebuf[used++] = c;
            } else {
                data_line(linebuf, used);
                used = 0;
                lines++;
                if (max_lines > 0 && lines >= max_lines) { trunc = 1; break; }
                linebuf[used++] = c;
            }
        }
    }
    if (used > 0) { data_line(linebuf, used); lines++; }
    xclose(fd);
    mreset(); mputs("END "); mputs(path); mputs(" lines="); mputd(lines);
    if (trunc) mputs(" TRUNCATED"); msend();
}

static u64 dirbuf[512];

static s64 dir_open(const char *path)
{
    s64 fd = xopen(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    mreset(); mputs("DIR "); mputs(path); msend();
    if (fd < 0) note2("OPENFAIL ", path, fd);
    return fd;
}

static void list_names(const char *path)
{
    s64 fd = dir_open(path), n;
    int count = 0;
    if (fd < 0) return;
    while ((n = sys6(61, (s64)fd, (s64)dirbuf, sizeof(dirbuf), 0, 0, 0)) > 0) {
        s64 off = 0;
        while (off < n) {
            char *e = (char *)dirbuf + off;
            u16 reclen = *(u16 *)(e + 16);
            char *name = e + 19;
            if (reclen < 20 || off + reclen > n) break;
            if (!(name[0] == '.' && (name[1] == 0 || (name[1] == '.' && name[2] == 0)))) {
                mreset(); mputs("NAME "); mputs(path); mputc('/'); mputs(name); msend();
                count++;
            }
            off += reclen;
        }
    }
    if (n < 0) note2("GETDENTSFAIL ", path, n);
    xclose(fd);
    mreset(); mputs("ENDDIR "); mputs(path); mputs(" entries="); mputu((u64)count); msend();
}

static char pathbuf[512];
static void path_set(const char *a, const char *b, const char *c)
{
    int i = 0;
    while (*a && i < 500) pathbuf[i++] = *a++;
    while (*b && i < 500) pathbuf[i++] = *b++;
    while (*c && i < 500) pathbuf[i++] = *c++;
    pathbuf[i] = 0;
}

static void platform_bindings(void)
{
    s64 fd = dir_open("/sys/bus/platform/devices"), n;
    int total = 0, bound = 0;
    if (fd < 0) return;
    while ((n = sys6(61, (s64)fd, (s64)dirbuf, sizeof(dirbuf), 0, 0, 0)) > 0) {
        s64 off = 0;
        while (off < n) {
            char *e = (char *)dirbuf + off;
            u16 reclen = *(u16 *)(e + 16);
            char *name = e + 19;
            if (reclen < 20 || off + reclen > n) break;
            if (!(name[0] == '.' && (name[1] == 0 || (name[1] == '.' && name[2] == 0)))) {
                char lbuf[256];
                s64 r;
                path_set("/sys/bus/platform/devices/", name, "/driver");
                r = sys6(78, AT_FDCWD, (s64)pathbuf, (s64)lbuf, 240, 0, 0);
                mreset(); mputs("PLAT "); mputs(name); mputs(" -> ");
                if (r > 0) {
                    s64 j = r - 1, start = 0;
                    while (j >= 0) { if (lbuf[j] == '/') { start = j + 1; break; } j--; }
                    while (start < r && lbuf[start]) mputc(lbuf[start++]);
                    bound++;
                } else {
                    mputs("[unbound]");
                }
                msend();
                total++;
            }
            off += reclen;
        }
    }
    xclose(fd);
    mreset(); mputs("PLATSUMMARY total="); mputd(total); mputs(" bound="); mputd(bound); mputs(" unbound="); mputd(total - bound); msend();
}

struct timespec_min { s64 tv_sec; s64 tv_nsec; };

__attribute__((noreturn, used)) void _start(void)
{
    struct timespec_min ts;
    s64 r_dev, r_proc, r_sys, r_dbg, r_mkproc, r_mksys, r_mkdbg, r_sleep;
    s64 pid = sys6(172, 0, 0, 0, 0, 0, 0);
    s64 uid = sys6(174, 0, 0, 0, 0, 0, 0);

    r_dev = xmount("devtmpfs", "/dev", "devtmpfs");
    kfd = xopen("/dev/kmsg", O_WRONLY | O_CLOEXEC);
    if (kfd < 0) { xmknod("/dev/kmsg", 0020600, 267); kfd = xopen("/dev/kmsg", O_WRONLY | O_CLOEXEC); }
    if (kfd < 0) kfd = xopen("/dev/console", O_WRONLY | O_CLOEXEC);

    mreset(); mputs("0001 ENTER-EL0 pid="); mputd(pid); mputs(" uid="); mputd(uid); mputs(" kmsg_fd="); mputd(kfd); mputs(" devtmpfs="); mputd(r_dev); msend();

    r_mkproc = xmkdir("/proc");
    r_mksys = xmkdir("/sys");
    r_proc = xmount("proc", "/proc", "proc");
    r_sys = xmount("sysfs", "/sys", "sysfs");
    r_mkdbg = xmkdir("/sys/kernel/debug");
    r_dbg = xmount("debugfs", "/sys/kernel/debug", "debugfs");
    {
        s64 ctl = xopen("/proc/sys/kernel/printk_devkmsg", O_WRONLY | O_CLOEXEC);
        if (ctl >= 0) { xwrite(ctl, "on\n", 3); xclose(ctl); }
    }
    mreset(); mputs("0002 MOUNTS mkproc="); mputd(r_mkproc); mputs(" mksys="); mputd(r_mksys); mputs(" proc="); mputd(r_proc); mputs(" sysfs="); mputd(r_sys); mputs(" mkdebug="); mputd(r_mkdbg); mputs(" debugfs="); mputd(r_dbg); msend();

    ts.tv_sec = 2;
    ts.tv_nsec = 0;
    r_sleep = sys6(101, (s64)&ts, 0, 0, 0, 0, 0);
    mreset(); mputs("0003 SLEPT 2s ret="); mputd(r_sleep); msend();

    dump_file("/sys/firmware/devicetree/base/model", 4);
    platform_bindings();
    list_names("/sys/bus/mmc/devices");
    list_names("/sys/class/mmc_host");
    list_names("/sys/class/block");
    list_names("/sys/class/regulator");
    list_names("/sys/class/pwm");
    list_names("/sys/class/drm");
    list_names("/sys/bus/i2c/devices");
    list_names("/sys/bus/spi/devices");
    list_names("/sys/kernel/debug/pinctrl");
    dump_file("/sys/kernel/debug/devices_deferred", 120);
    dump_file("/sys/kernel/debug/pm_genpd/pm_genpd_summary", 100);
    dump_file("/sys/kernel/debug/regulator/regulator_summary", 140);
    dump_file("/sys/kernel/debug/clk/clk_summary", 280);
    dump_file("/sys/kernel/debug/gpio", 140);
    dump_file("/proc/interrupts", 120);
    dump_file("/proc/devices", 120);
    dump_file("/proc/partitions", 40);

    mreset(); mputs("9999 DONE records="); mputd(records); mputs(" storage_mounted=no exiting-pid1"); msend();
    ts.tv_sec = 1;
    ts.tv_nsec = 0;
    sys6(101, (s64)&ts, 0, 0, 0, 0, 0);
    sys6(93, 0, 0, 0, 0, 0, 0);
    for (;;) __asm__ volatile("wfi");
}
