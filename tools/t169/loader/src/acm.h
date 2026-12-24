#ifndef T164_ACM_H
#define T164_ACM_H

/* Integration ABI consumed by the T164 PID1 supervisor. */
enum t164_acm_events {
    T164_EV_NONE = 0,
    T164_EV_ARM = 1,
    T164_EV_STOP = 2,
    T164_EV_FATAL = -1
};

/* Fixed campaign serial: 18 ASCII bytes, within USB iSerial's 32-byte limit. */
#define T164_ACM_SERIAL  "DAND168VNCRAW"
#define T164_ACM_PRODUCT "T168 Redroid VNC Raw Bridge"

/*
 * One-shot per boot. Configures the T164 gadget, binds the single UDC, and
 * generates the boot nonce with T125's bounded random_token construction,
 * then sends (or queues on EAGAIN/partial write) the first T164 READY.
 * Returns 0 on success and a negative value on failure. EAGAIN/EINTR/partial
 * first writes still return success with the READY retained; a fatal write
 * error fails begin(). Any failed attempt is cleaned up and cannot be retried.
 */
int t164_acm_begin(long start_ms);

/*
 * Non-blocking pump; now_ms is the supervisor's current BOOTTIME millisecond
 * reading. Returns T164_EV_NONE, T164_EV_ARM, T164_EV_STOP, both bits ORed
 * when a GO followed by RECOVER is consumed in the same call, or
 * T164_EV_FATAL (-1) for fatal link/clock failure (then inspect the getter).
 * ARM is returned only for the first valid same-boot-nonce GO; duplicates
 * are ignored. STOP is returned for every valid RECOVER, before/after GO.
 * Throttled status: READY about every 1 s before ARM; ACTIVE about every 1 s
 * after ARM and before STOP. No blocking reads, writes, or host waits.
 */
int t164_acm_poll(long now_ms);

/* Cleanup only before authorization (neither ARM nor STOP was observed). */
void t164_acm_close(void);

/*
 * T164 best-effort guest serial emission, only after GO/ARM and after the
 * queued handshake bytes were flushed. Bounded to 750 ms; does not retry the
 * protocol, modify link state, or write after timeout. Returns bytes sent or
 * a negative error. The host must still rely on the independent kernel uplink.
 */
int t164_acm_emit(const char *buf, unsigned long len);

/* Diagnostic getter: first fatal negative error, or 0. */
int t164_acm_link_error(void);

/* Lab-boot telemetry: arm the link without host RX so the diagnostic relay can start. */
void t164_acm_self_arm(long now_ms);

#endif
