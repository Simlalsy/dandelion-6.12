#ifndef T168_VNC_H
#define T168_VNC_H

/* Non-blocking raw ACM (ttyGS1) <-> guest 127.0.0.1:5900 bridge. Hardware-only no-op in QEMU fixtures. */
void t168_vnc_poll(long now_ms);

/* Counters: 0 tty opens, 1 host preambles, 2 tcp connects, 3 tty->tcp bytes, 4 tcp->tty bytes,
 * 5 disconnects/resets, 6 tty open/io errors, 7 tcp errors, 8 max upstream fill, 9 max downstream fill. */
unsigned long t168_vnc_stat(unsigned index);

#endif
