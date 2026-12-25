// SPDX-License-Identifier: GPL-2.0-only
/* T164 CDC-ACM launch gate and recovery request channel, derived from T125 acm.c. */
#include "qemu-probe.h"
#include "acm.h"
#include <asm/ioctls.h>
#include <asm/termbits.h>
#include <linux/errno.h>
#include <linux/poll.h>
#include <linux/random.h>
#include <linux/time.h>

#define T164_TOKEN_BYTES 16
#define T164_LINE_CAP 64
#define T164_TX_CAP 256
#define T164_STATUS_MS 1000L
#define T164_RANDOM_WAIT_MS 70000
#define T164_RX_READS 4

#define T164_READY  "T164 READY "
#define T164_ACCEPT "T164 ACCEPT "
#define T164_ACTIVE "T164 ACTIVE "
#define T164_GO     "T164 GO "
#define T164_RECOVER "T164 RECOVER "
#define T164_RECOVERING "T164 RECOVERING "

/* Implemented by the T164 init/supervisor: stage UI/log hook, no return value. */
extern void t164_stage(int n);

#ifdef T120_QEMU
#define T164_TTY "/dev/hvc0"
#else
#define T164_TTY "/dev/ttyGS0"
#define T164_CONFIGFS "/sys/kernel/config"
#define T164_GADGET T164_CONFIGFS "/usb_gadget/t164"
#define T164_ACM_FN T164_GADGET "/functions/acm.usb0"
#define T168_VNC_FN T164_GADGET "/functions/acm.usb1"
#define T164_CONFIG T164_GADGET "/configs/c.1"
#define T164_STRINGS T164_GADGET "/strings/0x409"
#endif

enum {
    T164_ONCE = -1, T164_CLOCK_ERROR = -2, T164_ENTROPY = -3,
    T164_MOUNT = -4, T164_DESCRIPTORS = -5, T164_UDC = -6,
    T164_FUNCTION = -7, T164_OPEN = -8, T164_RAW = -9, T164_BIND = -10,
    T164_SIGCHLD = 17, T164_SIGKILL = 9
};

struct t164_acm_state {
    int attempted, initialized, fd, bound, armed_once, stopped;
    int link_error, tx_error;
    unsigned char token[T164_TOKEN_BYTES];
    unsigned char rx[T164_LINE_CAP];
    unsigned rx_len, rx_discard;
    unsigned char tx[T164_TX_CAP];
    unsigned tx_len;
    long last_status_ms;
};

static struct t164_acm_state t164_acm;

static void t164_wipe(void *ptr, unsigned long len)
{
    volatile unsigned char *p = ptr;
    while (len--) *p++ = 0;
}

static void t164_copy(void *dst, const void *src, unsigned long len)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    while (len--) *d++ = *s++;
}

static int t164_equal(const void *a, const void *b, unsigned long len)
{
    const unsigned char *x = a, *y = b;
    while (len--) if (*x++ != *y++) return 0;
    return 1;
}

static long t164_now_ms(void)
{
    struct __kernel_timespec ts;
    if (call(clock_gettime, CLOCK_BOOTTIME, &ts, 0, 0, 0)) return T164_CLOCK_ERROR;
    return ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

#ifndef T120_QEMU
static int t164_attribute(const char *path, const char *value)
{
    long len = 0, n, status;
    while (value[len]) len++;
    long fd = call(openat, AT_FDCWD, path, O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0, 0);
    if (fd < 0) return (int)fd;
    do {
        n = call(write, fd, value, len, 0, 0);
    } while (n == -EINTR);
    status = close(fd);
    if (n != len) return n < 0 ? (int)n : -EIO;
    return status ? (int)status : 0;
}

static int t164_directory(const char *path)
{
    long ret = call(mkdirat, AT_FDCWD, path, 0700, 0, 0);
    return ret ? (int)ret : 0;
}

static int t164_gadget(void)
{
    int ret;
    if (call(mount, "configfs", T164_CONFIGFS, "configfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, 0))
        return T164_MOUNT;
#define T164_ATTR(path, value) do { ret = t164_attribute((path), (value)); if (ret) return ret; } while (0)
#define T164_DIR(path) do { ret = t164_directory((path)); if (ret) return ret; } while (0)
    T164_DIR(T164_GADGET);
    T164_ATTR(T164_GADGET "/idVendor", "0x1d6b");
    T164_ATTR(T164_GADGET "/idProduct", "0x0104");
    T164_ATTR(T164_GADGET "/bcdUSB", "0x0200");
    T164_ATTR(T164_GADGET "/bcdDevice", "0x0137");
    T164_ATTR(T164_GADGET "/bDeviceClass", "0xef");
    T164_ATTR(T164_GADGET "/bDeviceSubClass", "0x02");
    T164_ATTR(T164_GADGET "/bDeviceProtocol", "0x01");
    T164_DIR(T164_STRINGS);
    T164_ATTR(T164_STRINGS "/serialnumber", T164_ACM_SERIAL);
    T164_ATTR(T164_STRINGS "/manufacturer", "Dandelion Lab");
    T164_ATTR(T164_STRINGS "/product", T164_ACM_PRODUCT);
    T164_DIR(T164_CONFIG);
    T164_ATTR(T164_CONFIG "/MaxPower", "100");
    T164_DIR(T164_ACM_FN);
    ret = call(symlinkat, T164_ACM_FN, AT_FDCWD, T164_CONFIG "/acm.usb0", 0, 0);
    if (ret) return (int)ret;
    /* T168: second ACM instance must be created and linked before the single UDC bind. */
    T164_DIR(T168_VNC_FN);
    ret = call(symlinkat, T168_VNC_FN, AT_FDCWD, T164_CONFIG "/acm.usb1", 0, 0);
    if (ret) return (int)ret;
#undef T164_ATTR
#undef T164_DIR
    long fd = call(openat, AT_FDCWD, T164_ACM_FN "/port_num", O_RDONLY | O_NOFOLLOW | O_CLOEXEC, 0, 0);
    if (fd < 0) return (int)fd;
    char port[3];
    long n = call(read, fd, port, sizeof(port), 0, 0);
    long closed = close(fd);
    if (closed) return (int)closed;
    if (n != 2 || port[0] != '0' || port[1] != '\n') return T164_FUNCTION;
    fd = call(openat, AT_FDCWD, T168_VNC_FN "/port_num", O_RDONLY | O_NOFOLLOW | O_CLOEXEC, 0, 0);
    if (fd < 0) return T164_FUNCTION;
    n = call(read, fd, port, sizeof(port), 0, 0);
    closed = close(fd);
    if (closed || n != 2 || port[0] != '1' || port[1] != '\n') return T164_FUNCTION;
    return 0;
}

struct t164_dirent64 {
    unsigned long ino, off;
    unsigned short reclen;
    unsigned char type;
    char name[];
};

static int t164_single_udc(int fd, char name[256])
{
    unsigned char data[512] __attribute__((aligned(8)));
    unsigned count = 0;
    name[0] = 0;
    for (;;) {
        long n = call(getdents64, fd, data, sizeof(data), 0, 0);
        if (n < 0) return T164_UDC;
        if (!n) return name[0] ? 0 : T164_UDC;
        for (long pos = 0; pos < n;) {
            const struct t164_dirent64 *d = (const void *)(data + pos);
            if (++count > 3 || n - pos < 24 || d->reclen < 24 ||
                d->reclen % 8 || d->reclen > n - pos) return T164_UDC;
            pos += d->reclen;
            const char *s = d->name;
            if (s[0] == '.' && (!s[1] || (s[1] == '.' && !s[2]))) continue;
            if (name[0] || !s[0]) return T164_UDC;
            unsigned i = 0;
            while (i + __builtin_offsetof(struct t164_dirent64, name) < d->reclen && s[i]) {
                char c = s[i];
                if (i == 255 || !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.' || c == ':'))
                    return T164_UDC;
                name[i++] = c;
            }
            if (i + __builtin_offsetof(struct t164_dirent64, name) == d->reclen) return T164_UDC;
            name[i] = 0;
            if (i == 255) return T164_UDC;
        }
    }
}
#endif

static int t164_raw(int fd)
{
    struct termios t;
    if (call(ioctl, fd, TCGETS, &t, 0, 0)) return T164_RAW;
    t.c_iflag = t.c_oflag = t.c_lflag = 0;
    t.c_cflag = B115200 | CS8 | CREAD | CLOCAL;
    t.c_cc[VMIN] = 1;
    t.c_cc[VTIME] = 0;
    if (call(ioctl, fd, TCSETS, &t, 0, 0) || call(ioctl, fd, TCGETS, &t, 0, 0) ||
        t.c_iflag || t.c_oflag || t.c_lflag || t.c_line ||
        t.c_cc[VMIN] != 1 || t.c_cc[VTIME]) return T164_RAW;
    return 0;
}

/* Same bounded, fork/getrandom construction as T125; all failures wipe token. */
static int t164_random_token(unsigned char token[T164_TOKEN_BYTES], long start)
{
    int pipefd[2] = {-1, -1};
    int status = 0;
    unsigned char buf[T164_TOKEN_BYTES] = {0};
    if (start < 0) return T164_CLOCK_ERROR;
    if (call(pipe2, pipefd, O_CLOEXEC, 0, 0, 0)) {
        t164_wipe(token, T164_TOKEN_BYTES);
        return T164_ENTROPY;
    }
    long child = call(clone, T164_SIGCHLD, 0, 0, 0, 0);
    if (child < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        t164_wipe(token, T164_TOKEN_BYTES);
        return T164_ENTROPY;
    }
    if (child == 0) {
        close(pipefd[0]);
        unsigned char fresh[T164_TOKEN_BYTES];
        long n;
        do {
            n = call(getrandom, fresh, T164_TOKEN_BYTES, 0, 0, 0);
        } while (n == -EINTR);
        long sent = 0;
        if (n == T164_TOKEN_BYTES) {
            while (sent < T164_TOKEN_BYTES) {
                long w = call(write, pipefd[1], fresh + sent, T164_TOKEN_BYTES - sent, 0, 0);
                if (w > 0) sent += w;
                else if (w != -EINTR) break;
            }
        }
        t164_wipe(fresh, sizeof(fresh));
        close(pipefd[1]);
        call(exit_group, sent == T164_TOKEN_BYTES ? 0 : 101, 0, 0, 0, 0);
        __builtin_unreachable();
    }
    close(pipefd[1]);
    pipefd[1] = -1;
    long limit = start + T164_RANDOM_WAIT_MS;
    unsigned used = 0;
    for (;;) {
        long now = t164_now_ms();
        if (now < 0) { status = T164_CLOCK_ERROR; break; }
        if (now >= limit) { status = T164_ENTROPY; break; }
        long left = limit - now;
        struct __kernel_timespec delay = {left / 1000, left % 1000 * 1000000L};
        struct pollfd p = {pipefd[0], POLLIN | POLLHUP, 0};
        long n = call(ppoll, &p, 1, &delay, 0, 0);
        if (n < 0) {
            if (n == -EINTR) continue;
            status = T164_ENTROPY;
            break;
        }
        if (n == 0) continue;
        long checked = t164_now_ms();
        if (checked < 0) { status = T164_CLOCK_ERROR; break; }
        if (checked >= limit) { status = T164_ENTROPY; break; }
        if (!(p.revents & (POLLIN | POLLHUP))) { status = T164_ENTROPY; break; }
        long got = call(read, pipefd[0], buf + used, T164_TOKEN_BYTES - used, 0, 0);
        if (got > 0) {
            if ((unsigned long)got > T164_TOKEN_BYTES - used) { status = T164_ENTROPY; break; }
            used += (unsigned)got;
            if (used == T164_TOKEN_BYTES) break;
        } else if (got != -EINTR) {
            status = T164_ENTROPY;
            break;
        }
    }
    if (used == T164_TOKEN_BYTES) {
        long confirmed = t164_now_ms();
        if (confirmed < 0) status = T164_CLOCK_ERROR;
        else if (confirmed >= limit) status = T164_ENTROPY;
    }
    if (used != T164_TOKEN_BYTES && status == 0) status = T164_ENTROPY;
    if (used != T164_TOKEN_BYTES) call(kill, child, T164_SIGKILL, 0, 0, 0);
    int ws = 0;
    long reaped;
    do {
        reaped = call(wait4, child, &ws, 0, 0, 0);
    } while (reaped == -EINTR);
    if ((reaped != child || (ws & 0x7f) || ((ws >> 8) & 0xff)) && status == 0) status = T164_ENTROPY;
    close(pipefd[0]);
    if (status == 0 && used == T164_TOKEN_BYTES) t164_copy(token, buf, T164_TOKEN_BYTES);
    else t164_wipe(token, T164_TOKEN_BYTES);
    t164_wipe(buf, sizeof(buf));
    return status;
}

static unsigned t164_format_line(unsigned char out[T164_LINE_CAP], const char *prefix,
                                 const unsigned char token[T164_TOKEN_BYTES])
{
    static const char hex[] = "0123456789abcdef";
    unsigned n = 0;
    while (*prefix) out[n++] = (unsigned char)*prefix++;
    for (unsigned i = 0; i < T164_TOKEN_BYTES; i++) {
        out[n++] = (unsigned char)hex[token[i] >> 4];
        out[n++] = (unsigned char)hex[token[i] & 15];
    }
    out[n++] = '\n';
    return n;
}

/* Queue pressure is never a link failure; control frames remain best effort. */
static int t164_queue(struct t164_acm_state *s, const char *prefix)
{
    unsigned char line[T164_LINE_CAP];
    unsigned len = t164_format_line(line, prefix, s->token);
    if (len > T164_TX_CAP - s->tx_len) return 0;
    t164_copy(s->tx + s->tx_len, line, len);
    s->tx_len += len;
    return 1;
}

static void t164_link_error(struct t164_acm_state *s, long error)
{
    if (!s->link_error && !s->tx_error) s->link_error = error < 0 ? (int)error : -EIO;
}

static void t164_tx_error(struct t164_acm_state *s, long error)
{
    if (!s->tx_error && !s->link_error) s->tx_error = error < 0 ? (int)error : -EIO;
}

static void t164_tx_flush(struct t164_acm_state *s)
{
    while (s->initialized && s->fd >= 0 && s->tx_len && !s->tx_error) {
        long n = call(write, s->fd, s->tx, s->tx_len, 0, 0);
        if (n > 0) {
            if ((unsigned long)n > s->tx_len) { t164_tx_error(s, -EPROTO); return; }
            /* Keep byte order for partial writes and later ACCEPT. */
            for (unsigned i = (unsigned)n; i < s->tx_len; i++) s->tx[i - (unsigned)n] = s->tx[i];
            s->tx_len -= (unsigned)n;
        } else if (n == -EINTR || n == -EAGAIN || n == -EWOULDBLOCK) {
            return;
        } else {
            t164_tx_error(s, n == 0 ? -EIO : n);
            return;
        }
    }
}

static int t164_is_line(const unsigned char *line, unsigned len, const char *prefix,
                        const unsigned char token[T164_TOKEN_BYTES])
{
    unsigned char want[T164_LINE_CAP];
    unsigned n = t164_format_line(want, prefix, token);
    return n == len + 1 && t164_equal(line, want, len);
}

static int t164_handle_line(struct t164_acm_state *s, unsigned len, long now)
{
    int event = T164_EV_NONE;
    if (t164_is_line(s->rx, len, T164_RECOVER, s->token)) {
        if (!s->stopped) {
            s->stopped = 1;
            (void)t164_queue(s, T164_RECOVERING);
        }
        return T164_EV_STOP;
    } else if (!s->armed_once && !s->stopped && !s->link_error && !s->tx_error &&
               t164_is_line(s->rx, len, T164_GO, s->token)) {
        s->armed_once = 1;
        if (now >= 0) s->last_status_ms = now;
        (void)t164_queue(s, T164_ACCEPT);
        event |= T164_EV_ARM;
        t164_stage(5);
    }
    return event;
}

static int t164_rx_pump(struct t164_acm_state *s, long now)
{
    unsigned char data[64];
    int event = T164_EV_NONE;
    for (int reads = 0; reads < T164_RX_READS; reads++) {
        long n = call(read, s->fd, data, sizeof(data), 0, 0);
        if (n > 0) {
            if ((unsigned long)n > sizeof(data)) { t164_link_error(s, -EPROTO); return event; }
            for (long i = 0; i < n; i++) {
                unsigned char c = data[i];
                if (c == '\n') {
                    if (!s->rx_discard)
                        event |= t164_handle_line(s, s->rx_len, now);
                    s->rx_len = 0;
                    s->rx_discard = 0;
                } else if (s->rx_discard) {
                    continue;
                } else if (c >= 32 && c <= 126) {
                    if (s->rx_len < T164_LINE_CAP) s->rx[s->rx_len++] = c;
                    else { s->rx_len = 0; s->rx_discard = 1; }
                } else {
                    s->rx_len = 0;
                    s->rx_discard = 1;
                }
            }
        } else if (n == -EINTR) {
            continue;
        } else if (n == -EAGAIN || n == -EWOULDBLOCK) {
            return event;
        } else {
            t164_link_error(s, n == 0 ? -ENODEV : n);
            return event;
        }
    }
    return event;
}

int t164_acm_begin(long start_ms)
{
    struct t164_acm_state *s = &t164_acm;
    int ret;
    if (s->attempted) return -EALREADY;
    s->attempted = 1;
    s->fd = -1;
    if (start_ms < 0) return T164_CLOCK_ERROR;
    t164_stage(1);
#ifndef T120_QEMU
    char udc[256];
    ret = t164_gadget();
    if (ret) goto fail;
    long dir = call(openat, AT_FDCWD, "/sys/class/udc", O_RDONLY | O_DIRECTORY | O_CLOEXEC, 0, 0);
    if (dir < 0) { ret = T164_UDC; goto fail; }
    ret = t164_single_udc((int)dir, udc);
    long closed = close(dir);
    if (ret || closed) { ret = T164_UDC; goto fail; }
#endif
    t164_stage(2);
    s->fd = (int)call(openat, AT_FDCWD, T164_TTY, O_RDWR | O_NOCTTY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC, 0, 0);
    if (s->fd < 0) { ret = T164_OPEN; s->fd = -1; goto fail; }
    ret = t164_raw(s->fd);
    if (ret) goto fail;
#ifndef T120_QEMU
    ret = t164_attribute(T164_GADGET "/UDC", udc);
    if (ret) { ret = T164_BIND; goto fail; }
    s->bound = 1;
#endif
    t164_stage(3);
    ret = t164_random_token(s->token, start_ms);
    if (ret) goto fail;
    t164_stage(4);
    s->initialized = 1;
    s->last_status_ms = t164_now_ms();
    if (s->last_status_ms < 0) s->last_status_ms = start_ms;
    if (!t164_queue(s, T164_READY)) { ret = -ENOSPC; goto fail; }
    t164_tx_flush(s); /* EAGAIN/partial leaves the READY queued for poll(). */
    if (s->tx_error) {
        ret = s->tx_error;
        goto fail;
    }
    return 0;

fail:
    t164_acm_close();
    return ret;
}

void t164_acm_close(void)
{
    struct t164_acm_state *s = &t164_acm;
    if (!s->attempted || s->armed_once || s->stopped) return;
#ifndef T120_QEMU
    if (s->bound) {
        (void)t164_attribute(T164_GADGET "/UDC", "\n");
        s->bound = 0;
    }
#endif
    if (s->fd >= 0) {
        close(s->fd);
        s->fd = -1;
    }
    s->initialized = 0;
    s->tx_len = 0;
    s->rx_len = 0;
    s->rx_discard = 0;
    s->link_error = 0;
    s->tx_error = 0;
    t164_wipe(s->rx, sizeof(s->rx));
    t164_wipe(s->tx, sizeof(s->tx));
    t164_wipe(s->token, sizeof(s->token));
}

void t164_acm_self_arm(long now_ms)
{
    struct t164_acm_state *s = &t164_acm;
    if (!s->initialized || s->armed_once || s->stopped) return;
    s->armed_once = 1;
    s->last_status_ms = now_ms;
}

int t164_acm_emit(const char *buf, unsigned long len)
{
    struct t164_acm_state *s = &t164_acm;
    if (!buf || !len || len > 131072UL) return -EINVAL;
    if (!s->initialized || s->fd < 0 || !s->armed_once || s->stopped) return -EPERM;
    long started = t164_now_ms();
    if (started < 0) return T164_CLOCK_ERROR;
    long deadline = started + 40;
    unsigned long off = 0;
    /* Never overtake ACCEPT or a still-queued READY. Same owner/thread. */
    while (s->tx_len && !s->tx_error) {
        t164_tx_flush(s);
        if (s->tx_error) return s->tx_error;
        if (!s->tx_len) break;
        long now = t164_now_ms();
        if (now < 0) return T164_CLOCK_ERROR;
        if (now >= deadline) return -ETIMEDOUT;
        struct __kernel_timespec nap = {0, 500000L};
        call(nanosleep, &nap, 0, 0, 0, 0);
    }
    while (off < len) {
        if (s->tx_error) return s->tx_error;
        long n = call(write, s->fd, buf + off, (long)(len - off), 0, 0);
        if (n > 0) {
            if ((unsigned long)n > len - off) return -EPROTO;
            off += (unsigned long)n;
            continue;
        }
        if (n == -EINTR) continue;
        if (n != -EAGAIN && n != -EWOULDBLOCK) return (int)(n == 0 ? -EIO : n);
        long now = t164_now_ms();
        if (now < 0) return T164_CLOCK_ERROR;
        if (now >= deadline) return -ETIMEDOUT;
        struct __kernel_timespec nap = {0, 500000L};
        call(nanosleep, &nap, 0, 0, 0, 0);
    }
    return (int)len;
}

int t164_acm_poll(long now_ms)
{
    struct t164_acm_state *s = &t164_acm;
    int event;
    if (!s->initialized) return T164_EV_FATAL;
    if (now_ms < 0) t164_link_error(s, T164_CLOCK_ERROR);
    event = t164_rx_pump(s, now_ms);
    t164_tx_flush(s);
    /* Authorization is sticky: broken or pending TX can never mask STOP. */
    if (s->stopped || (event & T164_EV_STOP)) return event | T164_EV_STOP;
    /* Once GO is accepted, the channel is reserved for the kernel's snapshot uplink. */
    if (!s->link_error && !s->tx_error && now_ms >= 0 && !s->armed_once && !s->stopped &&
        s->tx_len == 0 && now_ms >= s->last_status_ms &&
        now_ms - s->last_status_ms >= T164_STATUS_MS) {
        s->last_status_ms = now_ms;
        if (t164_queue(s, T164_READY)) t164_tx_flush(s);
    }
    return event;
}

int t164_acm_drain_recovery_ack(long budget_ms)
{
    struct t164_acm_state *s = &t164_acm;
    if (!s->initialized || !s->stopped) return -EPERM;
    if (budget_ms < 0) budget_ms = 0;
    if (budget_ms > 60000) budget_ms = 60000;
    t164_tx_flush(s);
    if (s->tx_error) return s->tx_error;
    if (!s->tx_len) return 0;
    long started = t164_now_ms();
    if (started < 0) return T164_CLOCK_ERROR;
    long deadline = started + budget_ms;
    /* Bound retries independently of clock progress; sleep is 0.5 ms per try. */
    long max_tries = budget_ms * 4 + 8;
    for (long tries = 0; s->tx_len && !s->tx_error && tries < max_tries; tries++) {
        long now = t164_now_ms();
        if (now < 0) return T164_CLOCK_ERROR;
        if (now >= deadline) break;
        struct __kernel_timespec nap = {0, 500000L};
        call(nanosleep, &nap, 0, 0, 0, 0);
        t164_tx_flush(s);
    }
    if (s->tx_error) return s->tx_error;
    return s->tx_len ? -ETIMEDOUT : 0;
}

int t164_acm_link_error(void)
{
    return t164_acm.link_error ? t164_acm.link_error : t164_acm.tx_error;
}
