# T188 hardware run: diagnostic kernel #152 at DDR speed

> **Public archival copy (2026-12-25).** Ephemeral boot-handshake identifiers and lab COM-port assignments are redacted. Observed timings, counts, conclusions and artifact SHA-256 values are unchanged. Raw logs, binaries, and private lab configuration are not redistributed.

## Result in one line

One controlled hardware boot of the diagnostic kernel completed **1212 s (20 min 12 s)** with `sys.boot_completed=1`, no block I/O errors, no EXT4 errors, and no custom `T188_MMC` error record. This is a useful positive signal for the low-speed hypothesis, **not yet proof of a fix**. The original production boot was restored afterwards.

## What actually ran

1. Starting from the already-installed production firmware, lead requested `T164 RECOVER [redacted]` on the authorized lab control port (01:41:48); stock recovery ADB returned at 01:42:03.
2. From fastboot at 01:42:18, `fastboot flash boot t188-mmc-diag-ramboot-boot.img` reported Sending OKAY, Writing boot OKAY, Finished. Log: `diag-flash-host.log`. This temporarily wrote boot only; userdata was not rewritten. The candidate's SHA-256 was `ebcfc0e834b2880667fda916be3515b7ba8acd95c43751e8713d5a42e3d88d37` (67,108,864 bytes).
3. Fastboot reboot at 01:42:21; USB ACM returned at 01:42:31 with new READY `[redacted]`, production init markers and t164snap.
4. After ending the run, lead mounted userdata **read-only** in recovery and retrieved the Android logs. `evidence/diag152-kernel-provenance.txt` records from t020/t045/t105/t180:
   - `Linux version 6.12.97-gf9211ef4472f-dirty … #152 SMP PREEMPT Fri Dec 25 01:22:15 CST 2026`
   - `mmc0: new DDR MMC card at address 0001`

   Compared with the control boot's `#151 … Thu Dec 24 18:13:45` and `new HS200 MMC card`, this directly confirms the new kernel executed and the card negotiated the lower DDR mode instead of HS200.

## Observation window

- Serial capture `diag-boot-serial.log`: 296,602 bytes, 2,443 lines, SHA-256 `f296ccec1bd450d1f603555c30f5da3f1c310fbab9d4a385065ecffcf6ee82da`.
- Boot start host 01:42:21; passive monitor pid23812 attached 01:42:31. Controlled RECOVER sent 02:02:48; recovery ADB returned 02:03:02. Last runtime observation was at least **1212 s** after boot.
- t020, t045, t105, t180, t270, t360 and t480 snapshots all reported `sys.boot_completed=1` where checked. USB ports remained present and the phone stayed responsive to serial throughout. Log activity became quiet after the last stored snapshots/background cleanup, so late quiet minutes are liveness/error-counter evidence rather than continuous UI assertions.
- Counts at end: `T188_MMC` 0; `I/O error, dev mmcblk0` 0; `EXT4-fs warning` 0; `EXT4-fs error` 0; `Detected aborted journal` 0; `INIT_EXIT` 0; `RECOVERY_REBOOT` 0; `HOST_RECOVERY` 0; `ACM_FATAL` 0. The old filesystem superblock last-error timestamp is historical and is not counted as a new event.
- `diag-live.png` (720×1600 VNC capture at host 01:45:17, 779,455 bytes, SHA-256 `f2212b267f389537b82b3910e012ca50f4cfedc68d25853910c3b86094f33b71`) shows a clean Launcher. No physical-panel improvement is implied: the diagnostic did not change display code. A test tap intended to open Gallery did not visibly change that later capture, so no new interactive acceptance is claimed from this run.
- The `T188_MMC` instrumentation logs only on errors. Zero records means none of its instrumented mtk-sd failure paths executed during this run; it does not prove that every possible lower-level error would be logged. No error occurred here that needed decoding.

## Rollback

- Read-only recovery mount detached; `adb reboot bootloader`.
- The verified original `F:\9a\work\t172-init-harden\artifacts\t172-production-boot.img` was hashed locally before writing: SHA-256 `2c08f6d8dc7c36603ffa238e86cbe32d82359c714803613b2edc2a70a032769c`, 67,108,864 bytes.
- `fastboot flash boot` reported Sending OKAY, Writing boot OKAY, Finished at 02:03:43. Log: `rollback-production-flash.log`; reboot exited 0.
- New serial capture `rollback-production-serial.log` attached 02:03:53, new READY `[redacted]`, and by 02:05:17 had reached t020/t045/BOOT_COMPLETED with zero mmc I/O, EXT4 error, init exit or auto-recovery markers. Passive monitor pid22552 continued observation.

## Interpretation and limits

- Lowering the negotiated MMC interface from HS200 to DDR was associated with a clean boot where the installed HS200 firmware had just failed on the control boot. This is consistent with a high-speed timing/signal-integrity contribution.
- It does **not** prove causation or a durable remedy: baseline #151 also completed multiple 18–36 minute runs before intermittent failures, and this is a single #152 run. It does not distinguish max clock cap from removal of HS200 as the relevant change, nor rule out temperature, power or accumulating load effects. The diagnostic was not adopted as production, not published as final firmware, and no storage partition was repaired.
- A next controlled step, if authorized, would be repeated randomized cold boots at DDR versus HS200 with identical workload and persistent telemetry, followed by long-run validation. No GitHub repository was modified.

## Repeated cold-boot follow-up (same night)

After the first #152 run, production was rolled back and observed cleanly for 638 s, reaching t480 with boot completion and zero fault counters (`rollback-production-serial.log`). This was another reminder that HS200 can also run cleanly, so a single success on either side is not decisive.

The same already-verified diagnostic boot image (SHA `ebcfc0e8…8d37`) was then flashed again temporarily to obtain independent cold-boot samples without rewriting userdata:

- **DDR trial 2:** flashed at 02:15:05 (`trial2-flash-host.log`, OKAY), boot at 02:15:05, serial READY `[redacted]`. Reached t020/t045/t105/t180/t270/t360/t480 and `sys.boot_completed=1`; ended by controlled RECOVER at 02:25:27, recovery ADB back 02:25:40. Duration at least 622 s. `trial2-ddr-serial.log`: 258,429 bytes, 2,153 lines, SHA-256 `5043a95d78eaa8b5639bd85d7a104314be8f3a1a7af8c960c74a0b4d90e3d746`. Counters at end: T188_MMC 0, mmc I/O 0, EXT4 warning/error 0, journal abort 0, init exit/auto recovery 0.
- **DDR trial 3:** recovery `adb reboot` at 02:25:50 re-used the already-flashed diagnostic; serial READY `[redacted]`, captured as `trial3-ddr-serial.log`. It again reached t020 through t480 with boot completion and the same all-zero error counters. At 02:36:23 a pointer tap on the Launcher robot icon opened WebView Browser Tester; `trial3-after-browser-tap.png` (720×1600, 34,208 bytes, SHA-256 `0ed7f5a9a0d076476d337ae67a32999e38181e4d80a96d5364813c687ea7ccb2`) visibly shows its about:blank page. At 02:37:10, elapsed 680 s, there were still no storage or recovery errors after this real app launch. The ongoing serial log was 277,967 bytes / 2,296 lines at 02:37:27, SHA-256 `ADBCF2DDA905774289D078341BFA11B9E45C4EA459B096D35873A80ED08AB15F`; that hash is a snapshot and will change as more telemetry is appended. Capture pid27464 was continuing passive observation and the diagnostic remained temporarily flashed at that snapshot.

Cumulative observed DDR runtime across these three independent boots: at least 1212 + 622 + 680+ seconds, with **three consecutive clean cold boots** and one confirmed real UI app launch. This increases confidence that the DDR-mode change is worth pursuing as a stabilization candidate, but samples remain few, workload is light, and HS200 also intermittently runs cleanly. Neither long-duration reliability nor the production-ready rollback state should be claimed until more cycles and heavier workload are evaluated. At the time of this follow-up the phone is still running the diagnostic, not the long-term final firmware.

## Trial 3 continuation with real UI workload

The same DDR-booted system (no reboot or reflash) was exercised further through the proven pointer path:

- A return-home tap followed by a tap on the Gallery icon opened Gallery's dark **Albums** screen showing a Camera album. `trial3-after-gallery-launch.png` (720×1600, 21,917 bytes, SHA-256 `23ce02ccaecd975ed322f53e49712675831cc80e5715973551d22d64dca6a5f4`) is the actual VNC readback. The earlier trial-1 tap that did not visibly switch is superseded for trial 3 by this confirmed app launch.
- Afterward, Back to Home, tap on the Launcher robot icon and tap on the browser URL opened WebView Browser Tester with the address focused and the full AOSP software keyboard visible without re-toggling any setting. `trial3-keyboard-persisted.png` (720×1600, 61,804 bytes, SHA-256 `5f5a2acb8cd871829cfc7720e64b49943f707cb70c60920ba92964010894dffb`) confirms the keyboard setting saved in userdata survived the controlled recovery cycles and both subsequent DDR cold boots. This run did not re-enter/type another URL; the typing and navigation proof remains the earlier hardware evidence.
- At host 02:46:16 the app-exercised diagnostic run had been up **1226 s (20 min 26 s)** since the 02:25:50 reboot. The serial log at its 02:44:41 quiescent snapshot was 324,750 bytes / 2,637 lines, SHA-256 `efbe70f9008dcc86c8d9f027e7e5584f0dcf56edb9fc324f74a90a3eb99e7489`. It contained zero `T188_MMC` records and also zero generic `msdc_request_timeout`, `aborting cmd`, `CMD CRC`, `DATA TIMEOUT`, block I/O error, buffer I/O error, EXT4 warning/error, journal abort, init exit, auto recovery or ACM fatal messages. Capture pid27464 remained active with its original 1800 s window. This is still a light interactive workload, not sustained bulk I/O or multi-hour endurance.

Updated cumulative DDR evidence from three successive clean diagnostic cold boots: at least 1212 + 622 + 1226 = **3060 s (51 min)** with real app launch and keyboard interaction on the third. The provisional promising hypothesis is stronger; the firmware is still a diagnostic, not yet a production promotion or proof of hardware repair.

### Trial 3 completed its first monitoring window

The passive Capture-ACM process for trial 3 ended normally at its configured 1800 s timeout (host **02:55:57**), not from a device fault. The complete first-window serial log was 325,674 bytes / 2,645 lines, SHA-256 `fc222beacc0204fda7e76bee747d1c6ae78cf63935871a34b7d33cc741a5ba61`. Final counts remained zero for `T188_MMC`, generic `msdc_request_timeout`, `aborting cmd`, `CMD CRC`, `DATA TIMEOUT`, `I/O error, dev mmcblk0`, `Buffer I/O error on dev mmcblk0p41`, EXT4 warning/error, journal abort, init exit, recovery reboot, host recovery and ACM fatal. Its measured TTY capture window gives a lower bound of **1792 s (29 min 52 s)** from boot at 02:25:50. The last event was ordinary `NetworkStats`/`system_server` noise; the timeout was a capture-script limit.

A fresh passive capture pid26584 attached mid-run at 02:56:54 to confirm continued liveness (its new file initially contains only the TTY attach header). ADB remained empty and the ACM ports stayed present. At host 02:57:46 elapsed runtime was 1917 s (~31 m 57 s); the old trial-3 serial file was no longer being modified. Cumulative measured across the three DDR cold boots: at least 1212 + 622 + 1792 = **3626 s (60 min 26 s)** without any recorded storage error. This remains an interrupted/controlled test environment, not a final production claim.

## Additional independent DDR cold boots (rounds 9–10, host 03:51–04:14)

The restored production firmware was left running for **1255 s (20 min 55 s)** from 03:29:35 until a controlled recovery request at 03:50:30; `rollback-production-after-ddr-serial.log` (341,536 bytes, SHA-256 `ef70b600418f5b4e15460aa9d42ac0ceaade50df85921a18aad15def418aad0f`) reached t020–t480 boot-complete snapshots. It recorded **one nonfatal READ I/O error** at device03:24:31 for mmcblk0 sector14267664 but no EXT4 error/warning, journal abort, init exit or auto recovery. Thus HS200 can stay usable despite a low-level error; this is not deterministic corruption of a specific image.

The same static #152 artifact was then flashed again (source SHA rechecked `ebcfc0e8…8d37`, `trial4-flash-host.log` OKAY at03:51:03) and trialled through fresh restored t183 userdata:

- **DDR trial 4:** boot03:51:03, serial READY `[redacted]`, captured `trial4-ddr-serial.log` pid16824. Reached t020/t045/t105/t180/t270/t360/t480 with `boot_completed=1`; at least **659 s** clean until controlled recovery at04:02:04. Final log257,729 bytes/2,147 lines SHA `72d5fccb1649d2d751148b0f27243da345e245fd35e210c8685bd1b425f7aa85`. All storage/T188/EXT4/recovery counters zero.
- **DDR trial 5:** recovery `adb reboot` at04:02:29 re-used the already-flashed diagnostic. New serial READY `[redacted]`, `trial5-ddr-serial.log` pid980. Reached t020/t045/t105/t180/t270/t360/t480 boot-complete; at least **637 s** last sampled before controlled recovery. Final captured log256,768 bytes/2,138 lines SHA `c3796ffddba0caab784c874f2ce8c694afc5f4e7a03bc9d0ac7b0e300a818b46`. All storage/T188/EXT4/recovery counters zero. Two harmless PowerShell enum typos delayed one RECOVER send; corrected send at04:14:02 returned recovery ADB at04:14:15 without affecting the device boot.

Production was restored again from the original hash-verified image via fastboot (`final-rollback-production-flash.log`, Sending/Writing/Finished OKAY at04:14:37). `final-rollback-production-serial.log` monitor pid10628 attached04:14:51 with new READY `[redacted]`. Cumulative across diagnostic trials1–5: at least 1212 + 622 + 1792 + 659 + 637 = **4922 s (82 min 02 s)** on clean DDR cold boots. Including the separate t184-rootfs DDR boot of1206 s, total observed DDR runtime without any recorded storage fault is at least **6128 s (102 min 08 s)** across six DDR cold boots. The strength of association has increased: five consecutive clean diagnostic cold boots and six clean DDR boots total versus intermittent low-level or fatal errors on HS200. However total clean HS200 runtime is also substantial (~638 s + ~1255 s plus earlier long runs), sample remains non-randomized, and the lower-speed setting has not been installed as final. It is a strong stabilization candidate, not yet a proven hardware repair or daily-ready firmware.
