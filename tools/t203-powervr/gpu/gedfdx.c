/* T203 GED shim. gralloc.rogue calls ge_alloc(handle) and stores the returned
 * descriptor at handle+12. Redroid's HWC/VNC reads that slot as the pixel
 * buffer fd. On mainline there is no /proc/ged, so return a dup of the real
 * buffer descriptor already present in the vendor handle instead of /dev/null. */
static inline long sys6(long n, long a, long b, long c, long d, long e, long f) {
    register long x0 __asm__("x0") = a;
    register long x1 __asm__("x1") = b;
    register long x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d;
    register long x4 __asm__("x4") = e;
    register long x5 __asm__("x5") = f;
    register long x8 __asm__("x8") = n;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x8) : "memory");
    return x0;
}
static long s_openat(long dfd, const char *p, long fl, long mode) { return sys6(56, dfd, (long)p, fl, mode, 0, 0); }
static long s_write(long fd, const void *p, long n) { return sys6(64, fd, (long)p, n, 0, 0, 0); }
static long s_readlinkat(long dfd, const char *p, char *b, long n) { return sys6(78, dfd, (long)p, (long)b, n, 0, 0); }
static long s_fcntl(long fd, long cmd) { return sys6(25, fd, cmd, 0, 0, 0, 0); }
static long s_dup(long fd) { return sys6(23, fd, 0, 0, 0, 0, 0); }
static long s_close(long fd) { return sys6(57, fd, 0, 0, 0, 0, 0); }
static long s_getpid(void) { return sys6(172, 0, 0, 0, 0, 0, 0); }

static char lbuf[768];
static int llen;
static void putc1(char c) { if (llen < 760) lbuf[llen++] = c; }
static void puts1(const char *s) { while (*s) putc1(*s++); }
static void hex1(unsigned long v, int digits) {
    for (int i = digits - 1; i >= 0; i--) {
        int d = (v >> (i * 4)) & 0xf;
        putc1((char)(d < 10 ? '0' + d : 'a' + d - 10));
    }
}
static void flush1(void) {
    if (!llen) return;
    long fd = s_openat(-100, "/data/local/tmp/t202-ge-dx.log", 1 | 0x40 | 0x400, 0666);
    if (fd >= 0) { s_write(fd, lbuf, llen); s_close(fd); }
    llen = 0;
}
static void make_fdpath(char *p, int fd) {
    const char *pre = "/proc/self/fd/";
    int i = 0; while (pre[i]) { p[i] = pre[i]; i++; }
    char tmp[12]; int n = 0;
    if (fd == 0) tmp[n++] = '0';
    while (fd > 0 && n < 11) { tmp[n++] = (char)('0' + fd % 10); fd /= 10; }
    while (n > 0) p[i++] = tmp[--n];
    p[i] = 0;
}
static int contains(const char *s, const char *sub) {
    for (; *s; s++) { const char *a = s, *b = sub; while (*b && *a == *b) { a++; b++; } if (!*b) return 1; }
    return 0;
}

int ge_alloc(const unsigned int *h) {
    static volatile int calls;
    int seq = ++calls;
    int ret = -1;
    int chosen = -1;
    if (h && seq <= 24) {
        puts1("GE pid="); hex1((unsigned)s_getpid(), 4); puts1(" n="); hex1((unsigned)seq, 2);
        puts1(" hdr=");
        for (int i = 0; i < 10; i++) { hex1(h[i], 8); putc1(' '); }
        puts1("\n");
    }
    if (h) {
        for (int i = 4; i < 10; i++) {
            int fd = (int)h[i];
            if (fd < 0 || s_fcntl(fd, 1) < 0) continue;
            if (seq <= 24) {
                char path[40], target[96]; make_fdpath(path, fd);
                long n = s_readlinkat(-100, path, target, 95);
                puts1("  slot+"); hex1((unsigned long)i * 4, 2); puts1(" fd="); hex1((unsigned)fd, 4); puts1(" -> ");
                if (n > 0) { target[n] = 0; puts1(target); } else puts1("(readlink failed)");
                puts1("\n"); flush1();
            }
            if (chosen < 0) chosen = fd;
        }
    }
    if (chosen >= 0) {
        long d = s_dup(chosen);
        if (d >= 0) ret = (int)d;
    }
    if (ret < 0) ret = (int)s_openat(-100, "/dev/null", 2 | 0x80000, 0);
    if (seq <= 24) {
        puts1("  chosen="); hex1((unsigned)chosen, 4); puts1(" ret="); hex1((unsigned)ret, 4); puts1("\n"); flush1();
    }
    return ret;
}

int ged_ge_alloc(int count, const char *name) {
    (void)count; (void)name;
    return (int)s_openat(-100, "/dev/null", 2 | 0x80000, 0);
}
