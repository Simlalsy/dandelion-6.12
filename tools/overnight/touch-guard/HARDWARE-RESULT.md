# t195 guarded touch-node rootfs — offline build and hardware observations

> **Public archival copy (2026-12-25).** Ephemeral boot-handshake identifiers and lab COM-port assignments are redacted. Observed timings, counts, conclusions and artifact SHA-256 values are unchanged. Raw logs, binaries, and private lab configuration are not redistributed.

## What is new

t195 is a NEW image copied from the hardware-tested t192 raw (SHA `ccbdb06e…2b852f`). Only two uniquely named files were added: `/vendor/bin/t195-touch-repair.sh` inode5058 and `/vendor/etc/init/t195-touch-repair.rc` inode5059. No existing uinputd, VNC, init, keyboard, or ipconfigstore binary was changed. The vendor original uinputd readback after building was SHA `e684de67…7277e8`; patched ipconfigstore remained `9ecabfe1…203114`; t185 auto-keyboard binary readback was present unchanged. The new oneshot runs only on `sys.boot_completed=1`:

- If `/dev/input/event0` is already a character device, it logs the observed ownership/major/minor and exits without touching anything.
- If missing but uinputd's likely pre-rename node `/dev/event0` is present as a character device, it chowns root:input (0:1004), chmod0660, creates `/dev/input` if needed, and renames it into `/dev/input/event0`.
- If that parked node is absent but `/sys/class/input/event0/dev` exists, it reads major:minor and uses mknod at the target, then applies ownership/mode.
- If unresolved it retries briefly and prints diagnostics; it never restarts uinputd or zygote. These fallback branches are offline-designed and not hardware-exercised.

Artifacts: raw `t195-touch-guarded-root.img` 3,444,244,480 bytes SHA `b5f1e430ac7667d32d9d38fddb65674e0164e47095f7bb573c76a4d39e9bc6f9`; gzip `t195-touch-guarded-root.img.gz` 775,787,937 bytes SHA `4c267e24bdac492d0be802e649afdcb52ccc96baf5041e25a05f4462e6a043fa`. Lead independently rehashed both. Helper SHA `6d52192c…578f23`, rc SHA `f074ed90…4872eb`; debugfs readback identical, e2fsck clean, gzip test/decompressed stream matched raw. Script shell syntax checked. Full build evidence under `artifacts/`.

## Static root-cause finding from offline agent touch-race-fixer

uinputd calls libevdev UI_DEV_CREATE, computes `/dev/input/event0`, then derives source `/dev/event0`, clearing `/dev/input` and performing one chown/chmod plus one rename. It does not retry or reopen the node; afterward it still serves the RFB socket using the original fd. On the failing t192 second boot, rename hit ENOENT and Android EventHub never saw the virtual device. The actual parked node at `/dev/event0` was inferred, not directly observed in the failed runtime snapshot, so t195's repair path must be tested on a naturally failing boot before claiming it works. Alternative agent candidate t194 (same base, simpler late move-only helper) was not deployed.

## Hardware trial of t195

Staged deploy from recovery matched gzip, wrote raw and read back full device SHA `b5f1e430…9bc6f9`: `deploy-hardware.log`3,530 bytes SHA `1962088dc97fb943553ffa7017c3aee6167e221c38721c5c84af6b6bca154305`. Diagnostic DDR #152 boot already flashed remained unchanged.

Five consecutive normal boots of t195 were observed. On each, t020/t045/t105 snapshots showed `/dev/input/event0` as character13,64 with root:input and mode0660. Serial storage/T188/EXT4/init/recovery/fatal-signal counters were zero on all observed runs. One trial (fifth) had late capture attach due ephemeral port enumeration; its t105–t180 runtime is from `fifth-boot-late.log`.

| Trial | Host boot→end | Result |
|---|---|---|
| 1 | 06:21:36→RECOVER06:25:21 (~225s) | healthy input node; pointer tap opened WebView Browser Tester |
| 2 | 06:26:13→06:28:30 (~137s) | healthy input node through t045 |
| 3 | 06:28:53→06:31:13 (~140s) | healthy input node through t045 |
| 4 | 06:31:26→06:33:37 (~131s) | healthy input node; late-attached serial only from post-t020 |
| 5 | 06:33:50→RECOVER06:51:27 (~1055s,17m35s) | healthy node through t480 and live pointer+auto keyboard verified; final serial all fault counters zero |

| 6 | 06:53:02→still running at host06:55:13 elapsed132s | t020/t045/t105 all show healthy node, `sys.boot_completed=1`, zero observed faults; monitoring continues |

Logs: `first-boot.log`301,090B SHA`e55b07c8…9b4666`; `second-boot.log`230,091B SHA`75605e41…e8da6`; `third-boot.log`228,791B SHA`91945a7a…aa90dd`; `fourth-boot.log`172,187B SHA`fd3d0184…470f4`; `fifth-boot-late.log`56,800B SHA`ed626583…a6bce`.

- **Guard actually ran on healthy path:** full on-device `evidence/logcat-t105.txt` (2,011,267B, SHA`7ea64a99…db155f`) from trial1 contains exactly `T195_TOUCH healthy attempt=0 crw-rw---- 1 root input 13,64 … /dev/input/event0`. It also shows Android `redroid vinput` InputReader device, `T185_IME_DEFAULT seeded=1`, Bluetooth ON, eight `IpConfigStore` invalid-config warning mirrors, and **zero Fatal signal/SIGSEGV**. Plain stdout-to-kmsg guard markers were not forwarded in the error-oriented serial stream; full device logcat is authoritative.
- **Fresh pointer input preserved:** `first-boot-browser.png`34,351B SHA`67a8fe8e…535565` shows actual WebView opened from one pointer tap.
- **Rebooted input and keyboard preserved:** on trial5 pure pointer taps opened WebView and focused its URL; `fifth-boot-auto-keyboard.png`61,781B SHA`0a55ecb5…92a549` visibly shows focused `about:blank` plus the full AOSP keyboard automatically.
- **Fifth trial final runtime and full snapshot:** controlled RECOVER at host06:51:27, recovery ADB06:51:40; runtime about1055s. Serial `fifth-boot-late.log`79,106B SHA`67cf9f4c9171f9861e32b10e26364384fa80def83980049367557b6cf85e9c8d`; zero T188/msdc/mmc/EXT4/journal/init/recovery/fatal markers. Read-only `evidence-fifth/logcat-t480.txt`1,870,964B/14,487 lines SHA`7d929933d1dafabfa852959bf05a3032307cb34387a1118874ecb0adbe5bcee2` again records `T195_TOUCH healthy attempt=0 crw-rw----1 root input13,64`, `redroid vinput` InputReader registration8 lines, `T185_IME_DEFAULT already_seeded`, BT ON with zero HALdied/CFI/SIGABRT, Fatal signal/SIGSEGV/SIGABRT0, kernel#152+DDR, VncShim normalized217 times and zero RfbServer EGLImage errors. `evidence-fifth/status-t480.txt`5,549B SHA`3f89ed36…c7e8` shows live Bluetooth, Launcher, LatinIME, SurfaceFlinger/uinputd and input event node. `screen-t480.png`78,915B SHA`f365234d…986a6` on-device visual. This proves the healthy guard path ran on the rebooted fifth trial too, not only trial1. The recovery branches still never fired. A sixth normal boot started host06:53:02 READY `[redacted]`, monitor pid12844 `sixth-boot.log`, after evidence retrieval.

## Interpretation / remaining uncertainty

t192 showed one good then two consecutive failing boots before t195. t195 with the additional uniquely named init service/files showed **six consecutive healthy runs** (fifth completed1055s with full device evidence, sixth healthy through t105 at host06:55:13 and continuing), including real pointer and keyboard use on the first and fifth. This supports the candidate as empirically more reliable and is consistent with a startup-timing shift, but is not a randomized causal proof. The intended bad-boot recovery branch did not fire in these six trials, so **late chown/move/mknod successful repair is not yet hardware-validated**. Nor did we observe `/dev/event0` on a failed boot. Longer repeated cold-boot testing and, if failure recurs, device-logcat inspection are required. Storage/crash/keyboard/BT claims are scoped to the listed trials; physical LCD black, Internet invalid/unavailable, audio/camera unresolved. t195 is a provisional candidate not yet in frozen t193.
