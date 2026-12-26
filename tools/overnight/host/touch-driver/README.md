# t171 touch driver

Host-only, Python-standard-library automation for an authorized Redmi9A / Redroid13 lab. `rfb_do.py` launches the existing host proxy as a child process on a fresh ephemeral `127.0.0.1` port for every attempt, waits for its ready line, connects a built-in RFB client, sends a left-button-only touch plan, releases the button, and cleans up the child process tree. The existing proxy and old client are read-only dependencies and are not modified.

No test invokes the real proxy against COM, a phone, ADB, USB, or GitHub. Tests use only `tests/mock_proxy.py` on loopback.

## Commands for the lead

Run from any directory on the lab host. Defaults use the current Python and the existing `F:\9a\work\t168-vnc-tunnel\host\t168_vnc_host.py`. The `--port` value is passed to that proxy unchanged.

```powershell
# One tap (default: up to 4 total attempts, a new loopback port/proxy per attempt)
python F:\9a\work\t171-touch-driver\rfb_do.py --port COMx --tap 540 960
```

```powershell
# One swipe: x1 y1 x2 y2 seconds
python F:\9a\work\t171-touch-driver\rfb_do.py --port COMx --swipe 540 1400 540 400 0.30

# One hold: x y seconds
python F:\9a\work\t171-touch-driver\rfb_do.py --port COMx --hold 540 960 1.0

# Multiple ordered actions from a UTF-8 JSON plan
python F:\9a\work\t171-touch-driver\rfb_do.py --port COMx --plan F:\9a\work\t171-touch-driver\plans\example.json

# Validate configuration/plan and print the planned child command; launches nothing
python F:\9a\work\t171-touch-driver\rfb_do.py --port COMx --tap 540 960 --dry-run
```

`plans\example.json` is a syntax sample only; its coordinates are not a claim about the current device. Replace them with coordinates verified for the current framebuffer. `--plan -` reads stdin. `--attempts 4` is the default total number of execute attempts (initial attempt plus up to three fresh-port retries).

The child command is built as an argument list, with no shell:

```text
<python> <proxy> --port <LABEL> --listen 127.0.0.1:<fresh-port> --once [--proxy-arg ...]
```

`--python PATH` chooses the Python that runs the proxy. `--proxy PATH` replaces the proxy script for offline testing. `--port LABEL` is mockable (for example `MOCK7`); the driver never discovers or opens a port itself. Repeat `--proxy-arg=--name=value` to pass mock/adapter arguments to the proxy. Use the equals form so argparse does not consume a leading `--name` as one of this driver's options. Other timing/limit flags are listed by `--help`.

## Plan format

A strict action object, a non-empty array, or `{"actions":[...]}` is accepted. Unknown or missing fields are rejected before a proxy is launched.

```json
{
  "actions": [
    {"type": "tap",  "x": 360, "y": 800},
    {"type": "swipe", "x1": 360, "y1": 1100, "x2": 360, "y2": 500, "seconds": 0.30},
    {"type": "hold", "x": 360, "y": 800, "seconds": 0.50}
  ]
}
```

Coordinates must be integers in `0..65535`; after ServerInit every point must also be inside the reported framebuffer (`x < width`, `y < height`). Swipe seconds must be `> 0`, hold seconds `>= 0`; durations are finite and at most 120 seconds. Only touch actions are supported; there is deliberately no key/button/adapter command facility.

Swipe interpolation and timing follow the old client: `steps = max(2, int(seconds * 60))`, rounded linear motion points, then a release at the endpoint. Defaults: tap down-to-up `0.08 s`, swipe last-motion-to-release `0.06 s`, post-release settle `0.30 s` per action. Override with `--tap-seconds`, `--swipe-release-gap`, `--settle-seconds` if needed.

## Retry and release safety

Each execute attempt allocates an unused ephemeral loopback port, starts a new proxy, and requires an exact ready line before connecting:

```text
T168_HOST_LISTEN 127.0.0.1:<announced-port> port=<LABEL>
```

Retryable failures are confined to the pre-touch phase: proxy ready timeout/early exit, connection failure, or a timeout/EOF/I/O error during the initial RFB handshake. A timeout with zero guest bytes and a timeout after a partial greeting are both retried because no pointer packet has been sent. The result records `guest_bytes` for each attempt. Malformed RFB data, unsupported security, and security refusal are not retried.

**After the first pointer packet is sent, the plan is never retried or replayed.** Partial delivery is reported, not duplicated. Before stopping a failed session, the driver sends `PointerEvent(mask=0)` at the last touched coordinate. If that same-socket release cannot be written, it launches fresh proxies for a release-only session that performs the None-auth handshake and sends only `mask=0` at that coordinate (clamped to the new framebuffer if needed); it sends no plan actions. Every release retry uses a new port and proxy. The result distinguishes the original delivery attempt from `release.recovery`.

Only button mask `1` (single left button) and mask `0` (no buttons) are emitted: `struct.pack("!BBHH", 5, mask, x, y)`. A down/motion packet is treated as potentially held before its write, so even an error during or immediately after that write triggers release handling. The forwarder's graceful exit is awaited; a living proxy process tree is then forcibly terminated with `taskkill /T /F` on Windows or its process group on POSIX. Success, stale retries, protocol failures, invalid targets, and injected action errors are all checked for surviving proxy PIDs in the tests.

A release is a transmitted RFB zero-mask event, not a guest-side acknowledgement. This driver gives at-most-once action delivery and best-effort release on catchable failures; it cannot guarantee a packet was applied by Android or release hardware after uncatchable termination, power loss, or a physically severed link. Use separate lab verification for what appeared on screen.

## Outputs and result codes

- **stdout:** exactly one JSON result, also written atomically as `result.json`.
- **stderr:** timestamped human progress/events, mirrored as JSON Lines in `events.jsonl`.
- **run directory:** by default `F:\9a\work\t171-touch-driver\logs\<run-id>\`, or under `--log-dir`. The result's `logs.dir`, `logs.events`, and `logs.result` are absolute paths. Each attempt's raw proxy stdout/stderr is in `attempt-NN-proxy.log`; release recovery uses `release-NN-proxy.log`.

Example result fields: `ok`, `exit_code`, `status`, `message`, `actions`, `attempts[]`, `release_attempts[]`, `release`, `guest_bytes_total`. Each attempt records `status`, `reason`, `listen_address`, `proxy_pid`, `guest_bytes`, `release`, `pointer_packets`, `proxy_stop` (`forced`, `returncode`), and `elapsed_ms`. `attempts` contains only execute attempts; `release_attempts` contains emergency release-only sessions. A successful plan has `release.required=true`, `release.delivered=true`, and the final release coordinate.

| Exit code | Meaning |
|---:|---|
| `0` | All actions sent and final release delivered; or `--dry-run` validation succeeded. |
| `1` | Internal driver error, including failure to launch the configured proxy executable. |
| `2` | CLI/config/plan error, including out-of-framebuffer target. Runtime plan errors still produce a logged `result.json`. |
| `3` | All execute attempts failed before input; `status` is `stale_exhausted`. No touch was sent. |
| `4` | RFB protocol/security incompatibility; `status` is `protocol_error`, not retried. No touch was sent. |
| `5` | Error after pointer input began (`touch_error`), including a release that could not be delivered (`release_failed` only if also interrupted). Inspect `release` before deciding how to recover. |
| `130` | Catchable interrupt (`Ctrl+C` / SIGTERM translated to keyboard interrupt); `status` is `interrupted` when the plan stopped mid-touch. Inspect `release.delivered`. If recovery could not release, exit is `5`. |

Typical diagnostic statuses inside `attempts`: `stale` with reasons such as `rfb_greeting_timeout`, `rfb_greeting_eof`, `rfb_connect_failed`, `proxy_ready_timeout`; `ok`; `protocol_error`; `invalid_target`; `touch_error`; `interrupted`. `release.original_delivery` appears when same-socket release failed; `release.recovery` reports each fresh-session release-only attempt.

## Offline verification

The built-in RFB client accepts standard None-auth RFB `003.008`, `003.007`, and `003.003`, sends ClientInit shared=1, and performs no GUI or framebuffer decoding. The tests exercise all three versions against the mock and capture raw pointer packets, timing, child liveness, logs, results, and exit codes.

```powershell
$env:PYTHONDONTWRITEBYTECODE = '1'
python -m unittest discover -s F:\9a\work\t171-touch-driver\tests -p test_rfb_do.py -v
```

Tests create unique offline state/log directories under `tests`, never under the proxy's real log or target work directories. The 18 tests cover tap/swipe/hold in one plan, RFB 003.007/003.003 None-auth compatibility, stale zero-byte timeout then success on a distinct port/PID, stale EOF, partial-greeting timeout, exhausted retries, proxy ready timeout then kill/retry, invalid greeting/no-None non-retry, zero-touch framebuffer rejection, dry-run, catchable interrupt and injected runtime-error release, and RST-after-down release-only recovery. The mock also offers `--scenario`, `--stale-count`, `--stale-mode`, `--stale-delay`, `--never-ready-count`, `--drop-first-after`, `--rfb-minor`, `--width`, `--height`, and `--state-dir=<absolute test directory>` as proxy arguments for additional fake-adapter scenarios.

Mock example, entirely loopback and offline:

```powershell
python F:\9a\work\t171-touch-driver\rfb_do.py --proxy F:\9a\work\t171-touch-driver\tests\mock_proxy.py --port MOCK7 --tap 100 200 --proxy-arg=--state-dir=F:\9a\work\t171-touch-driver\tests\mock-state --proxy-arg=--stale-count=1 --proxy-arg=--stale-mode=timeout --rfb-timeout 0.3
```

Do not point `--state-dir` at the real proxy logs. For lab use, omit `--proxy` and all mock `--proxy-arg` options and give the actual explicit second-interface `--port COMx` as authorized by the lead.
