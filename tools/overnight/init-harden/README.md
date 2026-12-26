# T172 hardened init — Redroid Redmi9A MT6762G port

Offline-only work. Everything new lives under `F:\9a\work\t172-init-harden`. The original r4 sources, r4 init ELF and r4 boot image retain their baseline SHA-256 values, verified by `scripts/audit.py`. No flash, phone, COM, USB, ADB, GitHub, or network operation was performed.

## Deliverables

| Role | Init ELF (bytes) | Init ELF SHA-256 | Boot image (67,108,864 bytes) | Boot SHA-256 |
|---|---|---|---|---|
| **Production, no native watchdog** | `artifacts\t172-init-production` (30,608) | `7584d06290fc326fcdbc3e043a77f7ceb15ed528b6ff339a7266b0b7ecc60699` | `artifacts\t172-production-boot.img` | `2c08f6d8dc7c36603ffa238e86cbe32d82359c714803613b2edc2a70a032769c` |
| **LAB ONLY, 15-minute native watchdog** | `artifacts\t172-init-lab-watchdog` (31,136) | `332a9056794bfbecfd31e2200d593076980eb6f9a0129bb87f4908ff844d75c6` | `artifacts\t172-lab-watchdog-boot.img` | `57e4361344a09f6777b2cad365793ca8377810967e510a8d0e3d24531394a5cd` |

Partial-image SHA-256: production `95ef553a64ef5cf0364c58966f43159d974afe210099e1c6fc3295cebfa4d641` (`artifacts\t172-production-partial.img`); lab `818967905099b2c3a1f98a627004b5ba76b49179613ab67bcc8afd66659f18b9` (`artifacts\t172-lab-watchdog-partial.img`). Each image has a matching `.json` packing record under `artifacts`.

`pack_kernel.py` at this directory's root is a verbatim copy (SHA-256 `50c9af54b6106fa6c9d06c0616618bbddcfec3aa64b3203d7220fbd3f56380df`) of the existing packer. Running the copy is what keeps its `ROOT/artifacts` outputs in this new directory. It reads the existing #151 kernel gz and t169 template read-only.

## Hardened behavior

- **Sticky authorization:** `src/acm.c:359` accepts an exact nonce-bearing RECOVER once, sets `stopped`, queues exactly one 49-byte `T164 RECOVERING <token>\n`, and returns STOP. Duplicate valid frames return STOP without queueing more bytes. `src/acm.c:546` returns sticky STOP immediately after RX/TX service, regardless of link or TX error. The supervisor now tests STOP first (`src/init.c:760`), then logs the drain result and unconditionally calls host recovery. STOP also wins when GO and RECOVER arrive in the same poll.
- **Best-effort ACK:** `src/acm.c:557` drains queued handshake bytes after RECOVER for a 50 ms budget (`src/init.c:18`), retrying EAGAIN and retaining partial-write offsets. `src/acm.c:313` treats queue capacity as non-latching; line drops never set `link_error`/`tx_error`. No ENOSPC fatal path remains. Hard/clock failure ends draining and recovery still proceeds; ACK delivery is not guaranteed.
- **Degraded transport:** TX write failures use `tx_error` (`src/acm.c:328,333`), separate from RX/clock diagnostics. After successful `begin`, `t164_acm_poll()` never returns FATAL for a transport/clock error: it continues reading RX so a later exact RECOVER is still recognized. `T164_EV_FATAL` is only for an uninitialized channel. RX parsing is no longer gated by prior link error; GO still requires a healthy link.
- **Variants:** `src/build.sh:24` compiles production without `T164_LAB_WATCHDOG`, so arming/clone state is absent at preprocessing and in ELF strings; it logs `production_watchdog_ms=0` and `SOFT_WATCHDOG_DISABLED build=production`. `src/build.sh:26` passes `-DT164_LAB_WATCHDOG` only to the separately named lab ELF; it logs `lab_watchdog_ms=900000`, forks the native watchdog, and waits 900,000 ms before retrying recovery. **Do not put the lab image on production hardware.**
- **Lab watchdog lifetime:** `src/init.c:128` cancels the child with SIGKILL and reaps it with wait4 (retrying EINTR). `recover_or_halt()` calls this before every host-recovery or init-exit RESTART2 attempt (`src/init.c:186`); `halt_value()` calls it before terminal ACM-FATAL or failed-recovery halt (`src/init.c:158`). Early boot `stage_value()` deliberately leaves the lab watchdog alive so it can auto-recover a late lab boot stall. Production's cancel stub compiles to a no-op/empty body.
- **Preserved init-exit path:** `_start` still observes the Android init child exit via `wait4`, logs `RECOVERY_REBOOT reason=android_init_exit`, and calls `recover_or_halt("recovery-reboot")` with up to eight RESTART2 requests. That logic is unchanged apart from lab-watchdog cancellation. It is not host-authorized and was not hardware-tested in r4.

## Offline verification

Run inside the new directory only:

```powershell
wsl.exe -d Ubuntu-24.04 -u root -- bash /mnt/f/9a/work/t172-init-harden/src/build.sh
wsl.exe -d Ubuntu-24.04 -u root -- bash /mnt/f/9a/work/t172-init-harden/tests/run_host_tests.sh
wsl.exe -d Ubuntu-24.04 -u root -- python3 /mnt/f/9a/work/t172-init-harden/scripts/audit.py
wsl.exe -d Ubuntu-24.04 -u root -- python3 /mnt/f/9a/work/t172-init-harden/scripts/audit_boot.py
```

- `src/build.sh` produced the same two init hashes on repeated builds. Both are ELF64 LSB AArch64 executables, static, with no `PT_INTERP`, `PT_DYNAMIC`, dynamic table, writable-executable load, or undefined symbols. Toolchain: clang 18.1.3/lld, `-Os -ffreestanding -fno-stack-protector -fno-pic -fno-pie -fno-ident -nostdlib -static`, build ID disabled.
- `tests/run_host_tests.sh`: **PASS, 10 mock-syscall ACM scenarios**. Covers hard TX error after RECOVER, partial write then EAGAIN completion, bounded EAGAIN timeout (50 ms nominal, both time and retry caps), partial write then hard error in drain, 20 repeated RECOVER frames -> exactly one 49-byte ACK and zero error latch, GO+RECOVER in one poll, earlier TX fault then RECOVER, earlier RX error then RECOVER+ACK, wrong nonce rejected, uninitialized FATAL.
- `scripts/audit.py`: **PASS, 57 offline ELF/source/provenance checks**; machine-readable `artifacts\audit.json`. Production strings contain only `production_watchdog_ms=`, `SOFT_WATCHDOG_DISABLED`, and recovery markers; watchdog arming strings, `watchdog_pid`, and `wait_ms(900000L)` are absent from its preprocessed init. Lab contains the expected arming and cancellation markers. Original source/build/r4 hashes remain baseline.
- `scripts/audit_boot.py`: **PASS, 30 independent container checks**; `artifacts\boot-audit.json`. Both boot images are 64 MiB, header version 2, page 2048, kernel addr `0x40080000`, ramdisk addr `0x51b00000`. Kernel gzip is the unchanged #151 artifact: 12,726,443 bytes, SHA-256 `a59b4d69363a54ffc703cb1edd0fd6e77970d55959f9b5405f05183595e2b88c`; uncompressed 34,633,736 bytes, SHA-256 `554ae1b1511b509ff706b73cff277528391b982ca2db4f21fe97d219b6e16577`. DTB/tail 129,024 bytes is unchanged from r4, SHA-256 `fd9c93e77f4a5f822a5f6c2f8bbd2b2a0efbed8feff94f1ed46dc123a918fce4`; cmdline/address/platform header bytes are unchanged outside the ramdisk size and boot-v2 ID. The CPIO init member byte-equals the listed ELF. Boot-v2 IDs: production `b0d1decdcc9b478913f31af0dc9cb129873e3556000000000000000000000000`, lab `50a20023c87fa32a962dd932f5f0211581b93023000000000000000000000000`. Each epilogue is zero-padded and deterministic. Packing twice with the same Windows Python produced identical boot and partial hashes; Windows Python emits gzip header OS byte `0x0a`, WSL Python emits `0x03`, but the mtime/flags and deflate payload are identical.

Source SHA-256: `src\init.c` `cef710ac0c477532defd42c1021871f2675cb618615b34204c6641f3c44cb47e`; `src\acm.c` `0c5943a1660c5e2d99d3ac4b5531055a0390bd064d07fbcba5bcd343f35f20a3`; `src\acm.h` `f69fe93be8178c093b6796d7adf32f63a2a668cd357d1043861f61a459df94d6`; `src\build.sh` `f892a5235d354ffa0edd64b7819c67db7db06d1f3a082813954004dc1527a8b6`.

## Residual risks and validation boundary

1. **No new behavior has been run on hardware.** These are offline builds only; the lead must validate them. r4 hardware proved only host RECOVER -> direct RESTART2 recovery; the newly added 50 ms drain, degraded-transport behavior, and lab SIGKILL/wait4 cancellation remain hardware-unvalidated.
2. **Init-exit automatic recovery is preserved but unproven.** If `/system/bin/init` exits for any reason, PID1 autonomously requests recovery, up to eight attempts, without host authorization. Combined with an untested reboot path this can cause an unexpected recovery cycle; production has no software watchdog to stop/retry a hang.
3. **ACK remains best effort.** EAGAIN beyond the 50 ms budget, a hard TX error, or a clock error may reboot with no RECOVERING delivered. If TX was already broken before READY reached the host, the host lacks the nonce and cannot authorize recovery; there is no alternate control channel. Android stays alive in degraded mode by design.
4. **Production deliberately has no autonomous recovery.** Healthy phones do not reboot at 15 minutes, but boot-stage stalls/ACM initialization failure will not self-recover. The lab binary retains the 900,000 ms child for boot-stage stalls; it is disposable-lab-only and not production firmware.
