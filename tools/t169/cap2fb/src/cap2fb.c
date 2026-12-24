#if defined(CAP2FB_HOST)
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <stdint.h>
#include <stddef.h>
#include <sys/ioctl.h>
#include <unistd.h>
#define FB_O_FLAGS (O_RDWR | O_CLOEXEC | O_NOFOLLOW)
#else
#include <linux/fb.h>
#include <stdint.h>
#include <stddef.h>
#define FB_O_FLAGS (2 | 02000000 | 0400000)
#define AT_FDCWD (-100)
#define NR_READ 63
#define NR_WRITE 64
#define NR_OPENAT 56
#define NR_CLOSE 57
#define NR_IOCTL 29
#define NR_PWRITE64 68
#endif

#define DEFAULT_FB "/dev/fb0"
#define DEFAULT_WIDTH 720u
#define DEFAULT_HEIGHT 1600u
#define DEFAULT_STRIDE 2944u
#define MAX_DIM 4096u
#define MAX_STRIDE 65536u
#define RAW_HEADER_BYTES 16u

enum input_order { ORDER_AUTO = 0, ORDER_CORRECT = 1 };

typedef struct options {
    const char *fb_path;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    enum input_order order;
    int nominal_fb;
} options_t;

typedef struct raw_header {
    uint32_t width;
    uint32_t height;
    uint32_t format;
    uint32_t dataspace_code;
} raw_header_t;

static uint8_t g_row[MAX_DIM * 4u];
static options_t g_opt;

#if defined(CAP2FB_HOST)
static long port_read(int fd, void *buf, size_t len)
{
    ssize_t r = read(fd, buf, len);
    return r < 0 ? -(long)errno : (long)r;
}
static long port_write(int fd, const void *buf, size_t len)
{
    ssize_t r = write(fd, buf, len);
    return r < 0 ? -(long)errno : (long)r;
}
static long port_open(const char *path, int flags)
{
    int r = open(path, flags, 0);
    return r < 0 ? -(long)errno : (long)r;
}
static long port_close(int fd)
{
    int r = close(fd);
    return r < 0 ? -(long)errno : 0;
}
static long port_ioctl(int fd, unsigned long req, void *arg)
{
    int r = ioctl(fd, req, arg);
    return r < 0 ? -(long)errno : 0;
}
static long port_pwrite64(int fd, const void *buf, size_t len, uint64_t offset)
{
    ssize_t r = pwrite(fd, buf, len, (off_t)offset);
    return r < 0 ? -(long)errno : (long)r;
}
#else
static inline long sys6(long nr, long a0, long a1, long a2, long a3, long a4, long a5)
{
    register long x0 __asm__("x0") = a0;
    register long x1 __asm__("x1") = a1;
    register long x2 __asm__("x2") = a2;
    register long x3 __asm__("x3") = a3;
    register long x4 __asm__("x4") = a4;
    register long x5 __asm__("x5") = a5;
    register long x8 __asm__("x8") = nr;
    __asm__ __volatile__("svc #0" : "+r"(x0)
                         : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x8)
                         : "memory");
    return x0;
}
static long port_read(int fd, void *buf, size_t len) { return sys6(NR_READ, (long)fd, (long)(uintptr_t)buf, (long)len, 0, 0, 0); }
static long port_write(int fd, const void *buf, size_t len) { return sys6(NR_WRITE, (long)fd, (long)(uintptr_t)buf, (long)len, 0, 0, 0); }
static long port_open(const char *path, int flags) { return sys6(NR_OPENAT, AT_FDCWD, (long)(uintptr_t)path, (long)flags, 0, 0, 0); }
static long port_close(int fd) { return sys6(NR_CLOSE, (long)fd, 0, 0, 0, 0, 0); }
static long port_ioctl(int fd, unsigned long req, void *arg) { return sys6(NR_IOCTL, (long)fd, (long)req, (long)(uintptr_t)arg, 0, 0, 0); }
static long port_pwrite64(int fd, const void *buf, size_t len, uint64_t offset) { return sys6(NR_PWRITE64, (long)fd, (long)(uintptr_t)buf, (long)len, (long)offset, 0, 0); }

__asm__(
    ".global _start\n"
    ".type _start,%function\n"
    "_start:\n"
    "ldr x0, [sp]\n"
    "add x1, sp, #8\n"
    "bl cap2fb_main\n"
    "mov x8, #94\n"
    "svc #0\n"
    ".size _start, .-_start\n");
#endif

static int str_eq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static size_t str_len(const char *s)
{
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

static int parse_u32(const char *s, uint32_t min_v, uint32_t max_v, uint32_t *out)
{
    uint64_t v = 0;
    if (!s || !*s) return -1;
    while (*s) {
        if (*s < '0' || *s > '9') return -1;
        v = v * 10u + (uint64_t)(*s - '0');
        if (v > max_v) return -1;
        s++;
    }
    if (v < min_v) return -1;
    *out = (uint32_t)v;
    return 0;
}

static long write_stream(int fd, const void *buf, size_t len)
{
    const uint8_t *p = (const uint8_t *)buf;
    size_t done = 0;
    while (done < len) {
        long r = port_write(fd, p + done, len - done);
        if (r == -4) continue;
        if (r <= 0) return r < 0 ? r : -5;
        done += (size_t)r;
    }
    return 0;
}

static void e_str(const char *s) { (void)write_stream(2, s, str_len(s)); }
static void e_i64(int64_t v)
{
    char b[32];
    size_t n = 0;
    uint64_t u;
    if (v < 0) { e_str("-"); u = (uint64_t)(-(v + 1)) + 1u; } else { u = (uint64_t)v; }
    do { b[n++] = (char)('0' + (u % 10u)); u /= 10u; } while (u);
    while (n) (void)write_stream(2, &b[--n], 1);
}

static void usage(int fd)
{
    static const char text[] =
        "Usage: cap2fb [--fb /dev/fb0] [--width 720] [--height 1600] [--stride 2944]\n"
        "              [--input-order auto|correct] [--nominal-fb]\n"
        "Read one raw Android screencap frame from stdin and write visible rows to fbdev.\n"
        "  --input-order auto     header-driven: RGBA_8888/RGBX_8888 swap R/B; BGRA_8888 direct\n"
        "  --input-order correct  force RGBA_8888/RGBX_8888 R/B correction, reject other headers\n"
        "  --nominal-fb           skip FBIOGET checks for regular-file tests only\n";
    (void)write_stream(fd, text, sizeof(text) - 1u);
}

static int parse_args(long argc, char **argv, int *help)
{
    long i;
    *help = 0;
    g_opt.fb_path = DEFAULT_FB;
    g_opt.width = DEFAULT_WIDTH;
    g_opt.height = DEFAULT_HEIGHT;
    g_opt.stride = DEFAULT_STRIDE;
    g_opt.order = ORDER_AUTO;
    g_opt.nominal_fb = 0;
    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        const char *v;
        int rc = 0;
        if (str_eq(a, "--help") || str_eq(a, "-h")) { *help = 1; return 0; }
        if (str_eq(a, "--nominal-fb")) { g_opt.nominal_fb = 1; continue; }
        if (str_eq(a, "--fb") || str_eq(a, "--width") || str_eq(a, "--height") ||
            str_eq(a, "--stride") || str_eq(a, "--input-order")) {
            if (i + 1 >= argc) { e_str("[cap2fb] missing value for "); e_str(a); e_str("\n"); return -1; }
            v = argv[++i];
        } else { e_str("[cap2fb] unknown option: "); e_str(a); e_str("\n"); return -1; }
        if (str_eq(a, "--fb")) {
            if (!*v) rc = -1; else g_opt.fb_path = v;
        } else if (str_eq(a, "--width")) rc = parse_u32(v, 1u, MAX_DIM, &g_opt.width);
        else if (str_eq(a, "--height")) rc = parse_u32(v, 1u, MAX_DIM, &g_opt.height);
        else if (str_eq(a, "--stride")) rc = parse_u32(v, 4u, MAX_STRIDE, &g_opt.stride);
        else if (str_eq(a, "--input-order")) {
            if (str_eq(v, "auto")) g_opt.order = ORDER_AUTO;
            else if (str_eq(v, "correct")) g_opt.order = ORDER_CORRECT;
            else rc = -1;
        }
        if (rc != 0) { e_str("[cap2fb] invalid value for "); e_str(a); e_str(": "); e_str(v); e_str("\n"); return -1; }
    }
    if ((uint64_t)g_opt.stride < (uint64_t)g_opt.width * 4u) {
        e_str("[cap2fb] invalid geometry: stride must be >= width*4 = "); e_i64((int64_t)g_opt.width * 4); e_str("\n");
        return -1;
    }
    return 0;
}

static void zero_mem(void *ptr, size_t len)
{
    volatile uint8_t *p = (volatile uint8_t *)ptr;
    while (len--) *p++ = 0;
}

static int open_fb(void)
{
    long fd = port_open(g_opt.fb_path, FB_O_FLAGS);
    if (fd < 0) { e_str("[cap2fb] open "); e_str(g_opt.fb_path); e_str(" failed errno="); e_i64(-fd); e_str("\n"); return -1; }
    if (g_opt.nominal_fb) {
        e_str("[cap2fb] nominal fb output: "); e_str(g_opt.fb_path); e_str(" stride="); e_i64(g_opt.stride); e_str(" (FBIOGET skipped)\n");
        return (int)fd;
    }
    struct fb_var_screeninfo var;
    struct fb_fix_screeninfo fix;
    long rc;
    zero_mem(&var, sizeof(var));
    zero_mem(&fix, sizeof(fix));
    rc = port_ioctl((int)fd, (unsigned long)FBIOGET_VSCREENINFO, &var);
    if (rc < 0) { e_str("[cap2fb] FBIOGET_VSCREENINFO failed errno="); e_i64(-rc); e_str("\n"); (void)port_close((int)fd); return -1; }
    rc = port_ioctl((int)fd, (unsigned long)FBIOGET_FSCREENINFO, &fix);
    if (rc < 0) { e_str("[cap2fb] FBIOGET_FSCREENINFO failed errno="); e_i64(-rc); e_str("\n"); (void)port_close((int)fd); return -1; }
    int valid = 1;
    if (var.xres != g_opt.width || var.yres != g_opt.height ||
        var.xres_virtual != g_opt.width || var.yres_virtual != g_opt.height ||
        var.xoffset != 0 || var.yoffset != 0 || var.bits_per_pixel != 32u ||
        var.grayscale != 0 || var.nonstd != 0 || var.rotate != 0) valid = 0;
    if (var.red.offset != 16u || var.red.length != 8u || var.red.msb_right != 0 ||
        var.green.offset != 8u || var.green.length != 8u || var.green.msb_right != 0 ||
        var.blue.offset != 0u || var.blue.length != 8u || var.blue.msb_right != 0 ||
        var.transp.msb_right != 0 ||
        !(var.transp.length == 0u || (var.transp.offset == 24u && var.transp.length == 8u))) valid = 0;
    uint64_t fb_bytes = (uint64_t)g_opt.stride * (uint64_t)g_opt.height;
    if (fix.line_length != g_opt.stride || fix.type != 0u || fix.visual != 2u || (uint64_t)fix.smem_len < fb_bytes) valid = 0;
    if (!valid) {
        e_str("[cap2fb] unsupported fbdev got ");
        e_i64(var.xres); e_str("x"); e_i64(var.yres); e_str(" bpp="); e_i64(var.bits_per_pixel);
        e_str(" R/G/B="); e_i64(var.red.offset); e_str("/"); e_i64(var.green.offset); e_str("/"); e_i64(var.blue.offset);
        e_str(" line="); e_i64(fix.line_length); e_str(" type="); e_i64(fix.type); e_str(" visual="); e_i64(fix.visual);
        e_str(" smem="); e_i64(fix.smem_len); e_str("; expected XRGB8888 ");
        e_i64(g_opt.width); e_str("x"); e_i64(g_opt.height); e_str(" stride="); e_i64(g_opt.stride);
        e_str(" error=unsupported geometry\n");
        (void)port_close((int)fd);
        return -1;
    }
    e_str("[cap2fb] fbdev validated XRGB8888 "); e_i64(var.xres); e_str("x"); e_i64(var.yres);
    e_str(" stride="); e_i64(fix.line_length); e_str(" smem_len="); e_i64(fix.smem_len); e_str("\n");
    return (int)fd;
}

/* Return 1 complete, 0 premature EOF, or negative errno. */
static long read_full(uint8_t *out, size_t len, size_t *got)
{
    size_t done = 0;
    while (done < len) {
        long r = port_read(0, out + done, len - done);
        if (r > 0) done += (size_t)r;
        else if (r == 0) { *got = done; return 0; }
        else if (r == -4) continue;
        else { *got = done; return r; }
    }
    *got = done;
    return 1;
}

static uint32_t load_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int pwrite_row(int fd, const uint8_t *src, uint32_t len, uint64_t offset)
{
    uint32_t done = 0;
    while (done < len) {
        long r = port_pwrite64(fd, src + done, (size_t)(len - done), offset + done);
        if (r == -4) continue;
        if (r <= 0) return r < 0 ? (int)r : -5;
        done += (uint32_t)r;
    }
    return 0;
}

static const char *format_name(uint32_t f)
{
    if (f == 1u) return "RGBA_8888";
    if (f == 2u) return "RGBX_8888";
    if (f == 5u) return "BGRA_8888";
    return "unsupported";
}

static const char *dataspace_name(uint32_t d)
{
    if (d == 1u) return "sRGB";
    if (d == 2u) return "DISPLAY_P3";
    if (d == 0u) return "other/unknown";
    return "invalid";
}

int cap2fb_main(long argc, char **argv)
{
    int help = 0;
    int prc = parse_args(argc, argv, &help);
    if (help) { usage(1); return 0; }
    if (prc != 0) { usage(2); return 2; }

    int fb_fd = open_fb();
    if (fb_fd < 0) return 3;

    uint8_t hdr[RAW_HEADER_BYTES];
    size_t got = 0;
    long rr = read_full(hdr, sizeof(hdr), &got);
    if (rr != 1) {
        if (rr == 0) {
            e_str("[cap2fb] incomplete/empty raw header: got="); e_i64(got); e_str(" expected=16; framebuffer untouched\n");
        } else { e_str("[cap2fb] stdin read failed during header errno="); e_i64(-rr); e_str("\n"); }
        (void)port_close(fb_fd); return 1;
    }
    raw_header_t raw;
    raw.width = load_le32(hdr);
    raw.height = load_le32(hdr + 4);
    raw.format = load_le32(hdr + 8);
    raw.dataspace_code = load_le32(hdr + 12);

    if (raw.width != g_opt.width || raw.height != g_opt.height) {
        e_str("[cap2fb] raw geometry "); e_i64(raw.width); e_str("x"); e_i64(raw.height);
        e_str(" does not match target "); e_i64(g_opt.width); e_str("x"); e_i64(g_opt.height); e_str("; framebuffer untouched\n");
        (void)port_close(fb_fd); return 1;
    }
    if (raw.format != 1u && raw.format != 2u && raw.format != 5u) {
        e_str("[cap2fb] unsupported raw format="); e_i64(raw.format);
        e_str("; only 32-bit RGBA_8888(1), RGBX_8888(2), BGRA_8888(5) accepted; framebuffer untouched\n");
        (void)port_close(fb_fd); return 1;
    }
    if (raw.dataspace_code > 2u) {
        e_str("[cap2fb] invalid normalized dataspace code="); e_i64(raw.dataspace_code); e_str("; framebuffer untouched\n");
        (void)port_close(fb_fd); return 1;
    }
    int swap_rb;
    if (g_opt.order == ORDER_CORRECT) {
        if (raw.format == 5u) {
            e_str("[cap2fb] --input-order correct expects RGBA/RGBX byte order, header says BGRA_8888; use auto; framebuffer untouched\n");
            (void)port_close(fb_fd); return 1;
        }
        swap_rb = 1;
    } else {
        swap_rb = (raw.format == 1u || raw.format == 2u);
    }

    uint32_t row_bytes = g_opt.width * 4u;
    uint64_t visible_bytes = (uint64_t)row_bytes * (uint64_t)g_opt.height;
    e_str("[cap2fb] raw header accepted: "); e_i64(raw.width); e_str("x"); e_i64(raw.height);
    e_str(" format="); e_i64(raw.format); e_str(" "); e_str(format_name(raw.format));
    e_str(" dataspace_code="); e_i64(raw.dataspace_code); e_str(" "); e_str(dataspace_name(raw.dataspace_code));
    e_str(" bytes/px=4 payload_bytes="); e_i64((int64_t)visible_bytes);
    e_str(swap_rb ? " order=RGBA-in/BGRX-out (swap R/B, clear X)\n" : " order=BGRA-in/BGRX-out (direct BGR, clear X)\n");

    uint32_t y;
    for (y = 0; y < g_opt.height; y++) {
        rr = read_full(g_row, row_bytes, &got);
        if (rr != 1) {
            if (rr == 0) {
                e_str("[cap2fb] truncated raw frame at row="); e_i64(y); e_str(" got="); e_i64(got);
                e_str(" expected_row_bytes="); e_i64(row_bytes); e_str("; prior rows already presented\n");
            } else {
                e_str("[cap2fb] stdin read failed row="); e_i64(y); e_str(" errno="); e_i64(-rr); e_str("\n");
            }
            (void)port_close(fb_fd); return 1;
        }
        if (swap_rb) {
            uint32_t x;
            for (x = 0; x < row_bytes; x += 4u) {
                uint8_t r = g_row[x];
                g_row[x] = g_row[x + 2u];
                g_row[x + 2u] = r;
                g_row[x + 3u] = 0u;
            }
        } else {
            uint32_t x;
            for (x = 3u; x < row_bytes; x += 4u) g_row[x] = 0u;
        }
        int wr = pwrite_row(fb_fd, g_row, row_bytes, (uint64_t)y * (uint64_t)g_opt.stride);
        if (wr != 0) {
            e_str("[cap2fb] pwrite64 failed row="); e_i64(y); e_str(" offset=");
            e_i64((int64_t)((uint64_t)y * (uint64_t)g_opt.stride)); e_str(" bytes="); e_i64(row_bytes);
            e_str(" errno="); e_i64(-wr); e_str("\n");
            (void)port_close(fb_fd); return 1;
        }
    }
    if (g_opt.nominal_fb) {
        e_str("[cap2fb] frame written nominally: rows="); e_i64(y); e_str(" visible_bytes="); e_i64((int64_t)visible_bytes);
        e_str(" stride="); e_i64(g_opt.stride); e_str(" padding untouched\n");
    } else {
        e_str("[cap2fb] frame complete: rows="); e_i64(y); e_str(" visible_bytes="); e_i64((int64_t)visible_bytes);
        e_str(" stride="); e_i64(g_opt.stride); e_str(" padding untouched\n");
    }
    e_str("[cap2fb] presentation done\n");
    (void)port_close(fb_fd);
    return 0;
}

#if defined(CAP2FB_HOST)
int main(int argc, char **argv) { return cap2fb_main((long)argc, argv); }
#endif
