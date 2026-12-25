# T171 — VNC raw-bridge reconnect fix and host-only recovery

**Status: offline implementation and verification complete; not tested on the phone, a real Windows COM port, or a flashed boot image.** All new files are under `F:\9a\work\t171-vnc-reconnect\`. No existing source was edited, no boot image was packaged/flashed, and `t170-integrate` artifacts, COM ports, ADB, USB, GitHub, and the network were not used. The original T168 guest/host files were read and copied as baselines; their hashes were rechecked unchanged.

## What was wrong

The original guest (`t168-vnc-tunnel/guest/t168_vnc.c`) scanned for the 9-byte `T168VNC1\n` wake **only while `t168_active == 0`**. Once active, every byte from `ttyGS1` went into `down_ring` and was forwarded to the existing loopback TCP socket. Closing a viewer only closed the host's viewer connection/COM handle; the guest still held an open TCP connection to Redroid's VNC server. A subsequent attachment sent a new wake into that old, supposedly active session, so it was forwarded as input to the old RFB connection rather than starting a fresh TCP connection/greeting.

The original host also started its COM reader before sending the wake and had no automatic recovery: a zero-byte or stale startup stayed on the viewer socket until the viewer gave up, then the host closed the COM. This is consistent with the observed alternating stale-first/fresh-second behavior. The untouched baseline guest compiled with the offline fixture reproduces that pattern (details below).

The observed alternation also fits the old VNC server treating the wake's first `T` byte (84, not a valid client-to-server RFB message type) as an error and closing the old TCP connection. That lets the guest detect EOF, drop all, and accept the next fresh proxy. The exact vendor-server response on real hardware was **not** instrumented; the fixture models this observed reset behavior.

## Guest fix — `guest/t168_vnc.c`, `guest/t168_vnc.h`

- `t168_read_tty()` now runs one streaming delimiter scanner in **both** inactive and active states (`guest/t168_vnc.c:168`). The protocol marker is unchanged: exactly `T168VNC1\n`, never forwarded as payload.
- When a marker completes while active, `t168_start_session(now, t168_active)` calls `t168_reset_client()` (`guest/t168_vnc.c:60`, `:67`):
  - closes only `t168_sock` (whether connecting, pending, or connected) and sets it to `-1`;
  - clears `t168_pending`/`t168_connected` and **both** 64 KiB rings;
  - keeps `t168_active == 1`, the existing `ttyGS1` file descriptor, and the existing retry timer state for opening the TTY;
  - sets `t168_next_connect = now`, so the next loop pass starts a fresh non-blocking loopback connect immediately through the existing retry logic.
- A marker may be split across any number of TTY reads. Up to eight incomplete marker-prefix bytes are held; if the next byte mismatches, exactly those held bytes are released in order before the mismatching byte. Ordinary marker-like binary payload is therefore not lost or reordered. TTY reading pauses when the downstream ring has fewer than nine bytes free, reserving enough room to release a held prefix.
- Bytes following the new marker in the same read go only to the new session. Already-buffered old `up_ring`/`down_ring` bytes are discarded. Bytes already written by the guest into the kernel/USB TX FIFO cannot be recalled; host-side greeting screening/retry covers residual output.
- Physical TTY errors and post-connect TCP errors retain the original behavior (`t168_drop_all()` closes both sides). Only the active-marker path is client-only.
- Counter changes (diagnostics only, no wire/API change): `t168_stats` now has 11 entries. Index 10 counts active-session preambles that caused a reconnect; index 5 counts those reconnects plus transport drops. Also fixed an existing double count: indices 3/4 now count bytes actually flushed in each direction, not the same bytes again when read into a ring. Original counters 0–9 retain their meanings otherwise. The `t168_vnc_poll(long)` signature, QEMU no-op, and header API are unchanged.

### Protocol compatibility

- The only wire delimiter is still `T168VNC1\n`. There is no new negotiation, acknowledgment, flag byte, or frame format.
- Fixed guest accepts the same wake from a `#150`/T168-era host; old host and new host both send only that preamble before viewer payload. No `init.c` or `acm.c` call-site change is needed.
- A fixed guest can reset on the preamble an old host sends for its next viewer. The new host with automatic retry is what makes the already-flashed, unpatched guest recover without another manual launch. The guest improvement itself requires booting an image rebuilt with the patched source.

## Host-only recovery — `host/t168_vnc_host.py` (ready for already-flashed `#150`)

This is the standalone host-side deliverable; it changes no guest protocol and needs no boot/flash. The original CLI remains (`--port`, `--log-port`, `--serial`, `--listen`, `--once`, `--quiet`). New options are additive:

| Option | Default | Meaning |
|---|---:|---|
| `--max-attempts` | `4` | Total COM attachments for one accepted viewer. The first `max-1` are timed probes; the final allowed attempt waits indefinitely, preserving the original tolerance for a slow Android/VNC boot. `1` disables automatic startup retry. |
| `--startup-timeout` | `1.5` s | Time on each non-final attachment to receive a complete valid first greeting. Override to tune against viewer startup tolerance and device speed. |
| `--retry-delay` | `0.25` s | Wait after closing a stale COM attachment before reopening it in the same host process. |
| `--no-rfb-check` | off | Raw-peer opt-out: commit on any first nonempty guest bytes instead of requiring an RFB greeting. Zero-byte startup timeouts are still retried. For VNC keep the default screening. |

What one accepted viewer now does inside `serve_one()` / `run_viewer()` (`host/t168_vnc_host.py:326`, `:490`):

1. Open the COM, write the normal 9-byte wake **before** starting the COM reader, then buffer guest startup bytes. Nothing is forwarded to the viewer yet.
2. With the default check, wait for a complete 12-byte RFB ProtocolVersion greeting matching `RFB ddd.ddd\n` (the actual bytes are kept, not rewritten). Partial valid greetings are buffered. Empty startup is classified `no_data`; a byte sequence that cannot be that greeting is classified `bad_greeting` and rejected before any of it reaches the viewer.
3. For either retryable startup result, close the COM handle, sleep `retry_delay`, open the same port again in the **same process** (no re-exec or second viewer needed), send a fresh wake, and keep the original viewer TCP socket open. `--once` still means one viewer, not one COM attachment; the helper may reopen the COM several times for that viewer. Without `--once`, the listener also serves later viewers and performs the same recovery for each.
4. Once a valid greeting is committed, forward it and all subsequent bytes unchanged. A later EOF/transport error ends the session as before; there is **no** mid-session replay/retry and delivered bytes are not duplicated.
5. `SESSION_DONE` totals count only the committed attachment. Rejected stale startup bytes are not included; guest-to-viewer includes the 12-byte greeting.

New always-on diagnostics (stdout, including with `--quiet` for these high-level events):

```text
T168_HOST_ATTEMPT attempt=1/4 probe_timeout=1.5 rfb_check=1
T168_HOST_RETRY attempt=1/4 reason=no_data wait=0.25s; reopening COMx for the same viewer
T168_HOST_ATTEMPT attempt=2/4 ...
```

Use the new helper directly, for example:

```powershell
python F:\9a\work\t171-vnc-reconnect\host\t168_vnc_host.py --port COMx
```

`COMx` means the already-identified second raw ACM interface under the lead's proven procedure; no port is opened or guessed by this work. Stop an old helper before launching this copy on the same listener. **On an already-flashed `#150`, this host-only change is all that is needed to get automatic stale-attempt retries.** When a stale first attachment produces zero bytes, the viewer normally waits up to the probe timeout, then the reopened attachment supplies its greeting; the viewer is not asked to reconnect. The final attempt deliberately has no timeout so a temporarily unavailable guest/VNC server can still come up as in the original helper.

`--no-rfb-check` restores raw first-byte forwarding for an actual non-RFB peer. With it, stale **nonempty** bytes cannot be distinguished from valid raw data and will be accepted; that risk is why RFB screening is the default for this VNC helper. The Windows COM routines are structurally unchanged; wake/reader ordering, threading/retry, banner gating, and socket handling are shared Python code.

## Lead integration steps

### A. Immediate host-only mitigation (no reboot, works with `#150`)

1. Stop the old host proxy for the raw tunnel.
2. Launch `F:\9a\work\t171-vnc-reconnect\host\t168_vnc_host.py` with the same explicit second-ACM `--port`/`--listen` arguments you already use (or copy this single file into the host-side T170 package in place of the old copy; no dependency changed—stdlib only).
3. Connect a viewer and inspect logs for `T168_HOST_RETRY ... reason=no_data` or `bad_greeting` followed by `T168_HOST_ATTEMPT attempt=2/...` and a normal `SESSION_DONE`. Start with defaults. If a viewer gives up sooner than `1.5 s + 0.25 s`, lower `--startup-timeout`/`--retry-delay`; if the device is slow to produce a legitimate first greeting, increase the timeout or attachment count. Keep a nonzero final unlimited attempt (i.e. don't lower `--max-attempts` below 2 unless intentionally disabling this fallback).
4. If testing guest recovery, leave the helper running (omit `--once`) between viewers so the same process exercises multi-viewer recovery.

### B. Durable guest fix in the next boot (lead packaging/flash remains the lead's step)

1. Apply `patches/guest-active-preamble-reset.patch` to a copy of the T168/T169/T170 source tree, or simply use the complete patched `guest/t168_vnc.c` and `guest/t168_vnc.h` in that build's guest include path. Only those two files differ. Keep the existing `t168_vnc_poll(stamp)` call in the actual integrated init; do not replace the lead's T169/T170 `init.c`/`acm.c` with T168 snapshots. My link check used the preserved T168 integration files only to prove the add-on still compiles/links unchanged.
2. Rebuild the actual integrated hardware ELF with the lead's pinned freestanding flags/toolchain. Expected references/symbols include the existing `t168_vnc_poll`, `t168_vnc_stat`, `/dev/ttyGS1`, `T168VNC1`, and the new 11th counter storage; there are no new external dependencies.
3. Package/flash only through the lead's controlled boot-image procedure, then retest viewer close → reopen. I did not package or flash anything or touch `t170-integrate`.
4. Use the patched host helper alongside the patched guest (recommended defense in depth). Wire compatibility means either component can be tested independently: patched host + old guest, or old-compatible wake from host + patched guest.

For reference, a review of the delivered patch can be done with `git -c core.autocrlf=false apply --check patches/guest-active-preamble-reset.patch` from the T168 source root; the host patch is `patches/host-auto-retry.patch`.

## Executed offline verification and evidence

All commands/fixtures below ran locally in this session. Logs and binaries are in `tests/build/`.

### 1. Real patched C source compiled for the target and for an executable fixture

- **Target compile/link check:** local Android NDK r29 Clang 21, `--target=aarch64-linux-gnu`, `-std=gnu11 -Wall -Wextra -Werror -Os -ffreestanding -fno-stack-protector -fno-pic -fno-pie -nostdlib -static -fuse-ld=lld -Wl,-e,_start -Wl,--build-id=none -Wl,-z,max-page-size=4096`, using read-only T168 integration `init.c`/`acm.c` plus the patched guest and T157 kernel headers.
  - `tests/build/t168-fixed-device.elf`: **28,912 bytes**, SHA-256 `3d5b08d87657732a910df674afba7a37fb20e0b17be6b320e34ad365d35a6809`; `llvm-nm -u` empty (0 undefined).
  - `tests/build/t168-fixed-qemu.elf` (existing no-op variant): SHA-256 `9308430e9619b41598e5c06feb49f625a58108dfda8ab76619300781f3a0ea36`.
  - `tests/build/t168-baseline-device.elf` (untouched guest reference with same local toolchain): 28,856 bytes, SHA-256 `f58a96954298342c1e3bbf7d98c61fcf0fd061b847192354a856cf3ca7032eb5`. These ELFs are compile/link evidence, not boot images and not the T169/T170 integrated init.
- **Executed guest fixture:** `tests/guest_native_fixture.c` + `tests/shim/qemu-probe.h` compile the actual patched `guest/t168_vnc.c` as native WSL/Linux code (`-Wall -Wextra -Werror`) with libc wrappers for the raw syscall shim: a real PTY backs `ttyGS1`, a real loopback listener backs the fake VNC server, and syscall errno returns are normalized. `tests/run_guest_fixtures.sh` rebuilds both variants; three consecutive repetitions passed (`fixed=0 legacy=0` ×3).
  - Fixed fixture `tests/build/guest-fixed.log`: **PASS**. Verified initial session greeting/binary request/reply; second wake sent in fragments (`T16`, `8`, `VNC`, `1`, newline) while TCP1 was live; old TCP got EOF, never received the marker or trailing payload, and new TCP2 was accepted. False prefixes `T168VNC1y` in a binary payload were preserved exactly; a held `T168VNC1` prefix crossing a read was released as `T168VNC1!` on mismatch without reset. TCP2 queued stale server bytes were absent from viewer3; `PREAMBLE + trailing` put only `trailing` on TCP3. Final counters: `s0=1` (one TTY open across three sessions), `s1=3` (preambles accepted), `s2=3` (TCP connects), `s3=61` viewer→guest bytes forwarded, `s4=53` guest→viewer bytes forwarded, `s5=2`, `s6=0`, `s7=1`, `s8=17`, `s9=18`, `s10=2` active-session reconnects.
  - Untouched baseline fixture `tests/build/guest-legacy.log`: **PASS / reproduces alternation**. First wake gets a greeting; next fresh proxy's wake is forwarded to old TCP as client bytes (`legacy_stale_wake_polluted_old_rfbtcp=19` = prior 10-byte request + 9-byte marker), no new TCP accept and **zero** viewer bytes on that attempt. With the fake server closing the invalid old TCP session and the old guest reopening its TTY, the following fresh proxy succeeds again. Counters: `s0=2 s1=2 s2=2 s3=53 s4=53 s5=1 s6=0 s7=1 s8=12 s9=10 s10=0`. This is an offline reproduction using the real untouched C source, not hardware telemetry.

### 2. Real helper process through POSIX PTYs

`tests/test_host_retry_posix.py` launches the actual patched Python helper as a subprocess, passes `/dev/pts/N` as `--port`, connects real loopback TCP viewers, and drives the master side as the guest. Tests use shortened probe timeouts (0.25–0.30 s) and delays (0.03–0.04 s) for speed; defaults were not hardware-tested. Result: **5/5 pass** (`tests/build/host-tests.log`).

1. **Zero-byte stale first attachment:** viewer received no bytes/EOF during the timed probe; host reopened the COM itself and sent a second wake on the same viewer socket. Valid greeting was sent in two fragments and appeared only once, intact. Full-duplex binary request/reply then passed byte-exact. Log `tests/build/host-zero-byte-retry.log` shows `ATTEMPT 1/3`, `GUEST_GREETING` not involved, `RETRY ... reason=no_data`, `ATTEMPT 2/3`, committed counts `viewer_to_guest=277 guest_to_viewer=1051`, rc 0, empty stderr.
2. **Non-RFB stale bytes:** attachment 1 emitted stale binary; helper reported `GUEST_GREETING_REJECTED`, forwarded none of it, reopened, and attachment 2's clean greeting plus arbitrary binary server data matched viewer bytes exactly. Counts excluded discarded stale bytes: `viewer_to_guest=21 guest_to_viewer=542`, one retry classified `bad_greeting`, rc 0. Log `tests/build/host-bad-greeting-retry.log`.
3. **Post-commit EOF:** after greeting and some server payload were delivered, COM disappeared/EOF. Viewer saw only the already-delivered bytes then EOF; helper did not reopen or replay; exactly one `ATTEMPT`, no `RETRY`, `guest_to_viewer=26`, rc 0. Log `tests/build/host-committed-eof.log`.
4. **One long-lived helper, two viewers:** launched once, no `--once`. Viewer1 succeeded normally. Viewer2's first attachment yielded zero bytes; the same process auto-reopened and recovered, both viewers' binary request/reply were exact, stdout had two `VIEWER_CONNECTED`, three `ATTEMPT`s total, one `RETRY ... reason=no_data`; final SIGINT cleanup rc 0. Log `tests/build/host-one-process-two-viewers.log`.
5. **Raw opt-out:** `--no-rfb-check` accepted a non-RFB first payload and forwarded viewer bytes unchanged in one attachment, `rfb_check=0`, no retry. Log `tests/build/host-raw-no-rfb-check.log`.

The original unmodified PTY smoke test (`host/test_posix_bridge.py`) also passes against the patched helper in `tests/build/host-original-pty-smoke.log`: full-duplex **524,304 viewer→guest** and **524,303 guest→viewer payload bytes** were byte-exact; helper stdout `guest_to_viewer=524315` adds the 12-byte greeting; rc 0. Windows Python 3.12 compiled the helper/test and passed direct checks of `_rfb_greeting_prefix_ok` on valid/partial/invalid strings.

### 3. Patch application check

Generated with unified diffs against the untouched T168 originals (also preserved under `tests/baseline/`). Applied with `git -c core.autocrlf=false apply` to disposable copies inside this work tree; resultant SHA-256 matched delivered sources exactly:

| Delivered file | SHA-256 |
|---|---|
| `guest/t168_vnc.c` | `450bc76803dfddab8ff5bd1d32df6a90d0c80145d4497133fa42e5fa48a0f7eb` |
| `guest/t168_vnc.h` | `e4ea46295f3ae302f3a71607b5a6af14f2ee5b5d151f4c29b926c6e98f566e6db` |
| `host/t168_vnc_host.py` | `f17fd4c9c4569da7d049a0a1857942419ffb8a8c97f273c0b5dab3d79c84d591` |
| `patches/guest-active-preamble-reset.patch` | `b5734d91625fcfb7d075b4f91ad130ff7a3798fbf23f07edf10fc8a17b2997fb` |
| `patches/host-auto-retry.patch` | `5634c9447d444486ad941d59bf89646ca1a0f645885f0f5f47f42770e68ae233` |

## Risks, limits, and non-claims

- **No hardware evidence yet.** No phone, USB, ADB, real Windows `CreateFileW`/`ReadFile`/`WriteFile`, WinUSB/usbser, or actual Redroid VNC server was exercised. The Windows ctypes path is inherited unchanged; only its OS-independent orchestration was tested with POSIX PTYs. Actual Windows cancellation of a blocked `ReadFile` during a timed probe, handle-close/reopen latency, and USB FIFO purge behavior remain to be validated by the lead on hardware.
- **Host-only recovery depends on the stale guest releasing its old session after failed attachments.** The fixture reproduces the observed behavior (invalid client bytes on old RFB connection → EOF/reset → next wake fresh). Defaults allow three timed reopen cycles then one unlimited final attachment. If the real server ignored every stale wake and never reset, or a stale stream happened to begin with a syntactically valid complete RFB banner, host-only logic could still block or miscommit; only the guest patch fixes the underlying active-state handling deterministically. The new guest is the durable solution.
- **Guest kernel/UART path not executed.** The freestanding ELF compile/link is verified, and the same C was executed under a libc shim, but AArch64 syscall semantics, timing, TTY error behavior, and USB gadget FIFO behavior were not emulated. Bytes already handed to `ttyGS1` TX before reset cannot be retracted; host PurgeComm plus RFB banner rejection/retry is the mitigation, and residual old bytes that form a valid greeting remain a theoretical edge. Rebuild/flash validation on the lab device is required.
- **In-band delimiter ambiguity.** `T168VNC1\n` is a raw byte sequence with no escaping/framing. An exact occurrence inside arbitrary viewer→guest payload (possible in a non-RFB raw protocol, extremely unlikely but not impossible in binary RFB client traffic) will be interpreted as a new session and reset TCP. Marker prefixes are only withheld for up to eight bytes until resolved; a client payload ending in such a prefix waits until the next byte releases it (or completes a marker by coincidence). False prefixes with a mismatching next byte were verified lossless. Changing framing would break `#150` compatibility, so this residual is documented rather than altered.
- **RFB startup screening changes default first-byte behavior.** Default helper now withholds up to the first 12 bytes and requires the standard version greeting before forwarding; non-RFB raw peers need `--no-rfb-check`. An RFB server that delays a legitimate greeting beyond a probe timeout on early attachments can be reset/retried; the final allowed attachment is unlimited, and `--startup-timeout` is tunable. Viewers that transmit before receiving a greeting are not expected for VNC and are not buffered/replayed by the startup wait.
- **Diagnostic counter compatibility:** old logs for indices 3/4 overcounted; patched guest values are forwarded bytes only. Index 10 is new and old guest returns 0 for out-of-range diagnostic queries. No existing boot log path or init-to-guest API was changed by me.

## Deliverables and files

- `guest/t168_vnc.c`, `guest/t168_vnc.h` — patched guest source copies.
- `host/t168_vnc_host.py` — patched single-file helper, usable immediately with `#150`; `host/test_posix_bridge.py` — original smoke test copy unchanged.
- `patches/guest-active-preamble-reset.patch`, `patches/host-auto-retry.patch` — unified patches against untouched T168 originals.
- `tests/guest_native_fixture.c`, `tests/shim/qemu-probe.h`, `tests/run_guest_fixtures.sh` — executable C fixture/shim and runner. `tests/test_host_retry_posix.py` — helper retry PTY tests.
- `tests/baseline/` — untouched original guest/header/host snapshots used for diffs and differential fixture compilation.
- `tests/build/` — target ELF compile checks (`t168-fixed-device.elf`, `t168-fixed-qemu.elf`, `t168-baseline-device.elf`), native executable fixtures (`guest_fixed_fixture`, `guest_legacy_fixture`), and all logs named above. No boot/ramdisk image is present or was generated.
