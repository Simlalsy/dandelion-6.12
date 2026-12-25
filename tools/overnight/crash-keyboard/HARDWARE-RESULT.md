# t192 combined rootfs — first hardware trial

> **Public archival copy (2026-12-25).** Ephemeral boot-handshake identifiers and lab COM-port assignments are redacted. Observed timings, counts, conclusions and artifact SHA-256 values are unchanged. Raw logs, binaries, and private lab configuration are not redistributed.

## Result

The new t192 image removes the lone fatal process crash seen on t185 while preserving automatic keyboard seeding, Bluetooth ON, software VNC and storage stability under the DDR #152 kernel. It is a stronger provisional candidate, not final daily-ready firmware. The patched network-config parser avoids the original null-pointer crash but still logs invalid Ethernet configuration as ignored; no Internet connectivity exists.

## Artifact and offline provenance

- Raw `t192-crash-keyboard-root.img`, 3,444,244,480 bytes, SHA-256 `ccbdb06e147b189d1d99a442d36676004839f7272bd9f3e586080522422b852f`.
- Gzip `t192-crash-keyboard-root.img.gz`, 775,787,336 bytes, SHA-256 `63b81c92a13f8d6b8e9dd2402e730c64a36cbe4486f225e3217267cd142ae654`; `gzip -t` passed and decompressed stream matched raw. Lead independently rehashed both.
- Derived from t185 raw `d775ae70…c072f`; only `/vendor/bin/ipconfigstore` inode4476 was changed in place to the patched t184 binary SHA `9ecabfe10a51e4d9e63b927053be3dacb3554fd4412feca841ec7d88a1203114`, 15,400 bytes. Exactly 68 raw byte positions differ from t185, all equal the original→patched embedded differences. Existing inode/extents `(0-3):357841-357844`, mode/owner/timestamps/xattrs unchanged. Added t185 oneshot files remain byte-identical with unchanged inodes. `e2fsck -fn` exited 0. Offline details: `build-candidate.sh`, `compare_raw.py`, `artifacts/`, `REPORT.md`.

## Deployment and runtime identity

- Isolated deploy copy under `deploy/` pinned only to t192; original t185/t183/t184/t191 artifacts not modified. `deploy-hardware.log` 3,568 bytes SHA `9617ec43c678b452dcb856728cc9d56c8cdd44d98b518b29916aef4647f1423a`: staged gzip SHA matched; full raw write3444244480 bytes; `ROOTFS_VERIFY_OK` device readback840880×4096 blocks raw SHA `ccbdb06e…2b852f`; cleanup OK. Host05:22:58 recovery, deployment finished05:26:27.
- Booted from recovery at host05:26:37 under already-flashed diagnostic boot image #152 SHA `ebcfc0e8…d88d37`; new serial READY `[redacted]`; monitor pid9076. Device snapshot confirms `#152 SMP PREEMPT Fri Dec 25 01:22:15 CST 2026` and `mmc0: new DDR MMC card at address0001`.

## Evidence of fixed crash and preserved input

- Pure pointer taps opened WebView Browser Tester and focused the URL on fresh installed userdata. Full AOSP keyboard appeared automatically with no manual toggle. `t192-auto-keyboard.png`,720×1600,61,925 bytes SHA `e933b6f032d6c428096b5712f1fbe238a0f7e95bb8e57dfa5607235c8dd21414`.
- Read-only mounted userdata after recovery confirmed `/data/misc/t185_ime_default_seeded` exists. Full logcat contains `T185_IME_DEFAULT seeded=1`, proving the first-boot oneshot ran and its readback succeeded.
- Full `evidence/logcat-t480.txt`,2,168,565 bytes /17,015 lines SHA `d61c9db2da4971e7af3531443647c015641c89fd446f984c63bffcc1b661dcfc`: **Fatal signal 0, SIGSEGV 0, SIGABRT 0, SIGBUS 0, DEBUG tombstone frames 0**, and no `ipconfigstore` crash entries. This contrasts with t185 full snapshot, which recorded `Fatal signal11 (SIGSEGV)` in `vendor/bin/ipconfigstore`. Patched Android framework instead logs eight `T164`/`IpConfigStore` mirror lines corresponding to four `Ignore invalid address while reading / Not a numeric address` and `Ignore unknown key while reading` warnings; they show parser returning invalid data rather than crashing. Network remains invalid/unavailable.
- BluetoothManager state again reaches `TURNING_ON > ON`; vendor `HAL died`, `__cfi_check_fail`, SIGABRT all zero. Status shows live `com.android.bluetooth`, Launcher, LatinIME and WebView processes, SurfaceFlinger/vncserver/uinputd running.
- `VncShim normalized Redroid gralloc handle…720x1600 pitch2880 stride720` recorded107 times, zero `RfbServer: error creating EGLImage`. Two startup prime-fd warning lines existed but real frames were captured correctly; not an EGLImage loop.

## Stability scope and current state

- Controlled RECOVER at host05:37:21, recovery ADB05:37:34: **642 seconds** runtime. `hardware-trial.log`323,932 bytes SHA `e2a1b2bfcee0ac32f5b3114a837f9a04e47f7722d35eae408eea8ce929ac2545`: t020/t045/t105/t180/t270/t360/t480 snapshots, `sys.boot_completed=1`; zero `T188_MMC`, generic msdc timeout, block mmc I/O, EXT4 error/warning, aborted journal, init exit, auto/host recovery or ACM_FATAL.
- Other retrieved evidence: `evidence/status-t480.txt`5,809 bytes SHA `72f28059c3fa78726b3417c93cbae34426900ebea74b00fb4af78d99ebb88aea`; `evidence/screen-t480.png`78,980 bytes SHA `5550c814334f7d26bc83226570780bca4c2c1dce45bacb0d9866c9e2d3f76bc2`.
- Claims scoped to this one ~10.7 min trial under DDR. Physical LCD still black: `/dev/graphics/fb0` absent, only simple framebuffer. Real Internet/accounts/audio/camera remain unresolved. t192 needs more soak/replication before promotion; verified t191/t185 and original production rollback remain untouched.
