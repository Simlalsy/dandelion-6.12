# T169 lab tools — loader, VNC tunnel, framebuffer capture and rootfs helpers

These are the December 24 sources behind the Redroid 13 desktop milestone on Redmi 9A (`dandelion`) with Linux 6.12.97 `#150`. The overview, evidence and limitations are in [the T169 report](../../docs/81-t169-android13-redroid-desktop.md). Tools are supplied for review and controlled lab reuse, not as a ROM installer.

No target executable, rootfs, boot image, firmware or third-party Redroid binary is stored here. Everything below is source, test code or device-side text configuration. Building creates local binaries; do not commit them.

## Directory map

| Path | Purpose | Notes |
|---|---|---|
| [loader/src/init.c](loader/src/init.c), [acm.c](loader/src/acm.c), [acm.h](loader/src/acm.h) | Final T169 freestanding PID 1, USB CDC-ACM launch channel and log relay. | GPL-2.0/GPL-2.0-only per SPDX headers. Source is unchanged from the final build. `init.c` disables the earlier automatic timer/return path and calls the raw VNC bridge. |
| [loader/guest/t168_vnc.c](loader/guest/t168_vnc.c), [t168_vnc.h](loader/guest/t168_vnc.h) | Hardware guest bridge between the second ACM tty `/dev/ttyGS1` and loopback TCP port 5900. | GPL-2.0. Bounded nonblocking rings; compiled as a no-op in the injected QEMU fixture variant. T164 protocol log labels are historical. |
| [loader/include/qemu-probe.h](loader/include/qemu-probe.h) | Exact shared freestanding syscall/fixture header used by the final build. | GPL-2.0; historical common probe header. Bundled here for reproducibility, leaving the historical public copy untouched. |
| [loader/build.sh](loader/build.sh) | Rebuilds `loader/build/t164-init` and the fixture variant. | Publication-adapted to use paths relative to itself and optional environment overrides. **Does not build or alter a kernel.** |
| [host/t168_vnc_host.py](host/t168_vnc_host.py) | Windows COM-to-loopback TCP helper; sends the 9-byte `T168VNC1\n` wake preamble, then forwards bytes. | Standard-library only. Windows API path is not exercised by the Linux pty test. |
| [host/test_posix_bridge.py](host/test_posix_bridge.py) | Smoke test of the real helper using a POSIX pty in place of a COM port. | Offline byte-integrity check; no phone or Windows serial driver involved. |
| [host/rfb_control.py](host/rfb_control.py), [host/rfb_session.py](host/rfb_session.py) | Minimal loopback RFB clients for key/pointer experiments and scripted sessions. | Experimental scripts used during input bring-up; syntax checked, no dedicated unit tests. RFB None security only. Not remote-administration tools. |
| [cap2fb/src/cap2fb.c](cap2fb/src/cap2fb.c), [tests/test_cap2fb.py](cap2fb/tests/test_cap2fb.py), [build.sh](cap2fb/build.sh) | Freestanding Android `screencap` raw input to inherited Linux simplefb presenter, host-compiled logic tests and target build. | Target on `/dev/fb0`; host binary is test-only. Captures are from source at publication. |
| [rootfs/](rootfs) | Four text helpers intended for a disposable Redroid rootfs copy. | The first two match the actual final-rootfs manifest entries. No Android libraries or binaries are included here; `cap2fb` must be built separately. |

## Loader rebuild

Tested from the clean clone on 2026-12-24 in WSL Ubuntu 24.04 with `/usr/bin/clang` 18.1.3, LLD and `llvm-nm-18`. The binary output is deterministic for that toolchain here and matches the ELF embedded in the final boot artifact.

```sh
bash tools/t169/loader/build.sh
```

The script uses `CLANG_BIN` (default `clang`) and `NM_BIN` (default `llvm-nm-18`, falling back to `llvm-nm`). The source needs ARM64 Linux exported UAPI headers for `<asm/ioctls.h>`, `<asm/termbits.h>`, `<linux/random.h>` and the headers included by `qemu-probe.h`. In this workspace the historical exported-header directory is automatically used; elsewhere set it explicitly:

```sh
UAPI_INCLUDE=/path/to/exported/arm64/uapi/include bash tools/t169/loader/build.sh
```

Expected rebuilt identities:

| Output | Bytes | SHA-256 |
|---|---:|---|
| `build/t164-init` (final target) | 28,664 | `0b9356be2179fa0b091869121610b11f116c3bd6bdec5e1b4cd5a52ac947294a` |
| `build/t164-init-virt` (QEMU fixture/no-op bridge variant) | 21,008 | `bd5d54496ebe16c3e1e12c38ff60e0178f9ee02e16f06c0f1818547f5b439bb5` |

Both are static little-endian AArch64 ELFs with no undefined symbols. The target is designed for the lab boot only. The historical `qemu_fixture.py` and older `pack.py` were intentionally not published: they depend on maintainer-local images and paths and are not reusable standalone tools. Final boot-image packing and phone booting are also not automated here.

## Host bridge and RFB input

On Windows, with a phone exposing the lab composite gadget's second ACM port, the helper can be started on an explicit port. It listens on loopback by default; the TCP viewer side is local `:5901`, while the raw guest-side TCP destination is port 5900.

```powershell
python tools\t169\host\t168_vnc_host.py --port COM_PORT --listen 127.0.0.1:5901 --once
```

`COM_PORT` is a placeholder for the data interface, not the existing log interface. Discovery options `--log-port` and `--serial` exist in `--help`; do not pass a device's hardware serial in logs or issues. This Windows COM path was not rerun in publication. The helper forwards arbitrary bytes in both directions; the guest expects the host preamble first. There is no authentication, encryption or rate policy beyond bounded backpressure. Keep both ends on trusted local hardware.

Offline POSIX pty check (this passed):

```sh
python3 tools/t169/host/test_posix_bridge.py
```

The test asserts exact forwarding of the 9-byte wake preamble, a 12-byte RFB greeting, a 524,304-byte request and a 524,303-byte reply whose bytes span all 256 values including NUL/CR/LF. It is a transport test, not proof of a particular VNC server, Android app or phone screen.

The two experimental RFB clients assume no-authentication RFB 3.x and connect to loopback port 5901, where a raw tunnel connects to Redroid's VNC server. With the T169 desktop workaround, VNC video is still black; only the input path is useful.

```sh
# One-off keysym/tap injection; ff50 is an example X11 keysym, not required for touch.
python3 tools/t169/host/rfb_control.py --host 127.0.0.1 --port 5901 --tap 220 1165

# Scripted client: commands file has lines such as "tap 220 1165", "key ff50", "quit".
python3 tools/t169/host/rfb_session.py --commands /path/to/commands.txt --port 5901
```

The Gallery launch coordinates above are an example of the captured touch (`x=220`, `y=1165` on the 720x1600 Redroid display), not a universal launcher location. Using these scripts against other systems without authorization is out of scope.

## cap2fb build and tests

The tested build path uses WSL with the maintainer's Windows Android NDK r29 and Linux GCC. Override `NDK_BIN` if the NDK is elsewhere; it must point to the directory containing `clang.exe` for the Windows-host NDK as used by the original script. The script compiles the freestanding AArch64 target and a statically linked x86-64 host test variant, then runs six test groups.

```sh
bash tools/t169/cap2fb/build.sh
```

A fresh clean-clone run succeeded on 2026-12-24. The target is **13,624 bytes**, SHA-256 `c6dc15803450970e483588bee77e75f930397ed4bd57ee181f99488760be7236`, matching the `vendor/bin/cap2fb` entry in the local final-rootfs hash manifest. The host logic tests reported `ALL 6/6 TESTS PASSED`: RGBA/RGBX/BGRA handling and alpha clear; header/dataspace rejection without writes; truncated-row EOF leaving unfinished/later bytes untouched; live streaming before EOF; CLI errors; and strict fbdev-open guards. No phone or real target fbdev ioctl was executed by these host tests. An ASAN host build was recorded in the original worker's notes but is not produced by this script or reasserted as a fresh publication test.

The intended lab sequence is `screencap` raw output piped to `cap2fb` on the inherited framebuffer; output logs and exact readback evidence are in the [T169 report](../../docs/81-t169-android13-redroid-desktop.md). Target binaries created under `cap2fb/build/` are deliberately untracked.

## Rootfs helpers are stage scripts, not an installer

These four files are text-only materials from the actual T164/T167/T168 lab experiments. They live in [rootfs/](rootfs). They are **not** automatically run by any host installer, and no ext4 image is included.

| File | Role |
|---|---|
| [t164-cap2fb.sh](rootfs/t164-cap2fb.sh) | Android `/system/bin/sh` root service loop: `/system/bin/screencap | /vendor/bin/cap2fb --fb /dev/fb0 --width 720 --height 1600 --stride 2944 --input-order auto`. Writes `cap2fb` stderr to `/data/local/tmp/t164/cap2fb.log`. |
| [t164cap2fb.rc](rootfs/t164cap2fb.rc) | Vendor init service `vendor.t164cap`, class main, disabled until `sys.boot_completed=1`. Requires the wrapper at `/vendor/bin/t164-cap2fb.sh` and target binary at `/vendor/bin/cap2fb`. |
| [t164-demo-kernel.sh](rootfs/t164-demo-kernel.sh) | Lab-only direct Settings firmware-version activity launch, UI dump and `screencap` demo used to obtain the kernel-version evidence. It is optional and not required for the desktop path. |
| [t164-snap-v4.sh](rootfs/t164-snap-v4.sh) | Lab-only timed read-only evidence helper: samples properties/processes, `dd` from `/dev/fb0`, and `screencap -p` under `/data/local/tmp/t164`. Its output (especially logcat, process/network snapshots, raw framebuffers) is private by default and must not be uploaded wholesale. |

The first two files' SHA-256 values equal the `vendor/bin/t164-cap2fb.sh` and `vendor/etc/init/t164cap2fb.rc` hashes in the local final-rootfs manifest: `0445ef19d7aebb27dc236c75d08fbd21a8f285590124e0ec6a926c4901634c0c` and `5d94b9f121f26c8dbc1870dd9478589b7449ba4304868d093c64658fd86875dc`. The `cap2fb` binary itself is not committed; its expected hash is listed above. Older `fb-relay` sources, vendor VNC libraries and Redroid rootfs binaries were explored on December 24 but are not part of the final presentation path or this publication.

If staging a **disposable copy** of your own compatible rootfs, place those files in the corresponding vendor locations with executable permissions on the shell wrapper and `cap2fb`, init-rc mode `0644`, owners matching the surrounding vendor files, and inspect the image offline afterward. Do not edit a production/personal userdata image. The paths and service names are Redroid-lab conventions, not a general Android flashing recipe, and on-device executability of these text snippets is not a standalone security certification. The historic [flash-safety guidance](../../docs/15-flash-safety.md) still applies.
