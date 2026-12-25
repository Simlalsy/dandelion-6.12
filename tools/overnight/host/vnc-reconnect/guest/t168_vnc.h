#ifndef T168_VNC_H
#define T168_VNC_H

/* Non-blocking raw ACM (ttyGS1) <-> guest 127.0.0.1:5900 bridge. Hardware-only no-op in QEMU fixtures.
 * T168VNC1\n is a session delimiter in every state: while active it retires only the TCP client and
 * both rings, keeping ttyGS1 open for the new viewer. It is never forwarded to RFB. */
void t168_vnc_poll(long now_ms);

/* Counters: 0 tty opens, 1 host preambles, 2 tcp connects, 3 forwarded tty->tcp bytes,
 * 4 forwarded tcp->tty bytes, 5 TCP/transport resets, 6 tty open/io errors, 7 tcp errors,
 * 8 max upstream fill, 9 max downstream fill, 10 wake markers that reconnected an active session. */
unsigned long t168_vnc_stat(unsigned index);

#endif
