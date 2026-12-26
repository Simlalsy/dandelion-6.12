// SPDX-License-Identifier: GPL-2.0
/* T168 rv3 add-on: bounded, non-blocking CDC-ACM <-> loopback TCP bridge. */
#include "qemu-probe.h"
#include <linux/errno.h>
#include <linux/poll.h>
#include <linux/time.h>
#include <asm/ioctls.h>
#include <asm/termbits.h>
#include "t168_vnc.h"

#ifndef T120_QEMU

#define T168_CAP 65536U
#define T168_MASK (T168_CAP - 1U)
#define T168_TTY "/dev/ttyGS1"
#define T168_PORT 5900U
#define T168_RETRY_MS 250L
#define T168_READ_CHUNK 512L
#define T168_RING_LIMIT 32

struct t168_ring { unsigned char data[T168_CAP]; unsigned head, tail; };
struct t168_sockaddr {
    unsigned short family;
    unsigned short port;
    unsigned int address;
    unsigned char zero[8];
};
static struct t168_ring up_ring, down_ring;
static unsigned char t168_scratch[T168_RING_LIMIT * T168_READ_CHUNK];
static int t168_tty = -1;
static int t168_sock = -1;
static int t168_active, t168_pending, t168_connected;
static unsigned char t168_magic_index;
static long t168_next_open, t168_next_connect;
static unsigned long t168_stats[11];
static const char t168_magic[] = "T168VNC1\n";
#define T168_MAGIC_BYTES (sizeof(t168_magic) - 1U)

static unsigned t168_count(const struct t168_ring *r) { return r->tail - r->head; }
static void t168_clear(struct t168_ring *r) { r->head = r->tail = 0; }
static void t168_mark(unsigned index, unsigned value)
{
    if (value > t168_stats[index]) t168_stats[index] = value;
}
static unsigned t168_push(struct t168_ring *r, const unsigned char *p, unsigned n)
{
    unsigned room = T168_CAP - t168_count(r);
    if (n > room) n = room;
    for (unsigned i = 0; i < n; i++) { r->data[r->tail++ & T168_MASK] = p[i]; }
    return n;
}
static unsigned t168_peek(struct t168_ring *r, unsigned char *p, unsigned max)
{
    unsigned n = t168_count(r);
    if (n > max) n = max;
    for (unsigned i = 0; i < n; i++) p[i] = r->data[r->head++ & T168_MASK];
    return n;
}

static void t168_reset_client(void)
{
    if (t168_sock >= 0) { close(t168_sock); t168_sock = -1; }
    t168_pending = t168_connected = 0;
    t168_clear(&up_ring); t168_clear(&down_ring);
}

static void t168_start_session(long now, int reconnect)
{
    t168_reset_client();
    t168_active = 1;
    t168_magic_index = 0;
    t168_next_connect = now;
    t168_stats[1]++;
    if (reconnect) { t168_stats[5]++; t168_stats[10]++; }
}

static void t168_drop_all(void)
{
    if (t168_tty >= 0) { close(t168_tty); t168_tty = -1; }
    t168_reset_client();
    t168_active = 0;
    t168_magic_index = 0;
    t168_stats[5]++;
}

static int t168_raw(int fd)
{
    struct termios t;
    if (call(ioctl, fd, TCGETS, &t, 0, 0)) return -1;
    t.c_iflag = t.c_oflag = t.c_lflag = 0;
    t.c_cflag = B115200 | CS8 | CREAD | CLOCAL;
    t.c_cc[VMIN] = 1; t.c_cc[VTIME] = 0;
    if (call(ioctl, fd, TCSETS, &t, 0, 0) || call(ioctl, fd, TCGETS, &t, 0, 0) ||
        t.c_iflag || t.c_oflag || t.c_lflag || t.c_line || t.c_cc[VMIN] != 1 || t.c_cc[VTIME]) return -1;
    return 0;
}

static void t168_try_open(long now)
{
    if (t168_tty >= 0 || now < t168_next_open) return;
    t168_next_open = now + T168_RETRY_MS;
    long fd = call(openat, AT_FDCWD, T168_TTY, O_RDWR | O_NOCTTY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC, 0, 0);
    if (fd < 0) { t168_stats[6]++; return; }
    if (t168_raw((int)fd)) { close(fd); t168_stats[6]++; return; }
    t168_tty = (int)fd; t168_stats[0]++;
}

static void t168_try_connect(long now)
{
    if (!t168_active || t168_sock >= 0 || now < t168_next_connect) return;
    t168_next_connect = now + T168_RETRY_MS;
    long fd = call(socket, 2, 1 | 0x800 | 0x80000, 0, 0, 0);
    if (fd < 0) { t168_stats[7]++; return; }
    struct t168_sockaddr sa = {2, 0x0c17, 0x0100007f, {0}};
    long ret = call(connect, fd, &sa, sizeof(sa), 0, 0);
    if (ret == 0) {
        t168_sock = (int)fd; t168_connected = 1; t168_pending = 0; t168_stats[2]++;
        return;
    }
    if (ret == -EINPROGRESS || ret == -EAGAIN) {
        t168_sock = (int)fd; t168_pending = 1; t168_connected = 0;
        return;
    }
    close(fd); t168_stats[7]++;
}

static void t168_check_pending(void)
{
    if (t168_sock < 0 || !t168_pending) return;
    struct pollfd p = {t168_sock, POLLOUT, 0};
    struct __kernel_timespec zero = {0, 0};
    long n = call(ppoll, &p, 1, &zero, 0, 0);
    if (n <= 0) return;
    /* A refused/unreachable vncserver is transient during Android boot: retain the viewer/COM link and retry. */
    if (p.revents & (POLLERR | POLLHUP | POLLNVAL)) { close(t168_sock); t168_sock = -1; t168_pending = 0; t168_stats[7]++; return; }
    if (!(p.revents & POLLOUT)) return;
    int err = 0; unsigned len = sizeof(err);
    if (call(getsockopt, t168_sock, 1, 4, &err, &len) || err) { close(t168_sock); t168_sock = -1; t168_pending = 0; t168_stats[7]++; return; }
    t168_pending = 0; t168_connected = 1; t168_stats[2]++;
}

/* Return 0 healthy/progress, -1 if the host-side transport or TCP session must reset. */
static int t168_flush(int fd, struct t168_ring *r, int is_tty)
{
    unsigned spins = 0;
    while (t168_count(r)) {
        unsigned char *temp = t168_scratch;
        unsigned n = t168_peek(r, temp, sizeof(t168_scratch));
        long w = call(write, fd, temp, n, 0, 0);
        if (w > 0) {
            /* peek advanced head; restore any unwritten suffix. */
            if ((unsigned long)w < n) {
                for (unsigned i = (unsigned)w; i < n; i++) r->head--;
                /* Undoing in reverse restores original order and position. */
            }
            t168_stats[is_tty ? 4 : 3] += (unsigned long)w;
            if (++spins >= 128) break;
            continue;
        }
        for (unsigned i = 0; i < n; i++) r->head--;
        if (w == -EINTR) continue;
        if (w == -EAGAIN || w == -EWOULDBLOCK) return 0;
        return -1;
    }
    return 0;
}

static int t168_read_tty(long now)
{
    unsigned char *temp = t168_scratch;
    for (unsigned spins = 0; spins < 128; spins++) {
        unsigned room = T168_CAP - t168_count(&down_ring);
        /* Leave room to release a held, non-matching prefix of the wake marker. */
        if (room < T168_MAGIC_BYTES) { t168_mark(9, t168_count(&down_ring)); break; }
        long want = room < sizeof(temp) ? (long)room : (long)sizeof(temp);
        long n = call(read, t168_tty, temp, want, 0, 0);
        if (n > 0) {
            for (long offset = 0; offset < n; offset++) {
                unsigned char c = temp[offset];
                if (c == (unsigned char)t168_magic[t168_magic_index]) {
                    if (++t168_magic_index == T168_MAGIC_BYTES) {
                        /* A new viewer opened the COM: retire only the old TCP client. */
                        t168_start_session(now, t168_active);
                        continue;
                    }
                } else {
                    /* A partial marker was just payload: release it before this byte. */
                    if (t168_active && t168_magic_index)
                        t168_push(&down_ring, (const unsigned char *)t168_magic, t168_magic_index);
                    if (c == (unsigned char)t168_magic[0]) {
                        t168_magic_index = 1;
                    } else {
                        t168_magic_index = 0;
                        if (t168_active) t168_push(&down_ring, &c, 1);
                    }
                }
            }
            t168_mark(9, t168_count(&down_ring));
            if ((long)n < want) return 0;
        } else if (n == -EINTR) {
            continue;
        } else if (n == -EAGAIN || n == -EWOULDBLOCK) {
            return 0;
        } else {
            t168_stats[6]++;
            return t168_active ? -1 : 0;
        }
    }
    return 0;
}

static int t168_read_tcp(void)
{
    unsigned char *temp = t168_scratch;
    for (unsigned spins = 0; spins < 128; spins++) {
        unsigned room = T168_CAP - t168_count(&up_ring);
        if (!room) { t168_mark(8, t168_count(&up_ring)); return 0; }
        long want = room < sizeof(temp) ? (long)room : (long)sizeof(temp);
        long n = call(read, t168_sock, temp, want, 0, 0);
        if (n > 0) {
            t168_push(&up_ring, temp, (unsigned)n);
            t168_mark(8, t168_count(&up_ring));
            if ((long)n < want) return 0;
        } else if (n == -EINTR) {
            continue;
        } else if (n == -EAGAIN || n == -EWOULDBLOCK) {
            return 0;
        } else {
            return -1;
        }
    }
    return 0;
}

void t168_vnc_poll(long now_ms)
{
    long now = now_ms >= 0 ? now_ms : 0;
    t168_try_open(now);
    if (t168_tty < 0) return;
    /* Scan the wake marker in every session state; never forward it into RFB traffic. */
    if (t168_read_tty(now) < 0) { t168_drop_all(); return; }
    if (!t168_active) return;
    t168_try_connect(now);
    if (t168_sock < 0) return;
    t168_check_pending();
    if (t168_sock < 0 || !t168_connected) return;
    if (t168_flush(t168_sock, &down_ring, 0) < 0) { t168_drop_all(); return; }
    if (t168_read_tcp() < 0) { t168_drop_all(); return; }
    if (t168_flush(t168_tty, &up_ring, 1) < 0) { t168_drop_all(); return; }
}
#else
void t168_vnc_poll(long now_ms) { (void)now_ms; }
static unsigned long t168_stats[1];
#endif

unsigned long t168_vnc_stat(unsigned index)
{
    return index < sizeof(t168_stats) / sizeof(t168_stats[0]) ? t168_stats[index] : 0;
}
