#!/usr/bin/env bash
# Rebuild the T169 loader used in the #150 Redroid lab boot. No kernel is built here.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
cd "$ROOT"
mkdir -p build

# Linux exported ARM64 UAPI headers (asm/, linux/, asm-generic/). Override for your checkout.
if [[ -z "${UAPI_INCLUDE:-}" ]]; then
  if [[ -d /mnt/e/9a/work/t157-device/input/include ]]; then
    UAPI_INCLUDE=/mnt/e/9a/work/t157-device/input/include
  elif [[ -d /usr/aarch64-linux-gnu/include ]]; then
    UAPI_INCLUDE=/usr/aarch64-linux-gnu/include
  else
    echo "Set UAPI_INCLUDE to the exported ARM64 Linux UAPI include directory." >&2
    exit 2
  fi
fi

CLANG_BIN="${CLANG_BIN:-clang}"
NM_BIN="${NM_BIN:-llvm-nm-18}"
if ! command -v "$NM_BIN" >/dev/null 2>&1; then NM_BIN="${NM_BIN_FALLBACK:-llvm-nm}"; fi
command -v "$CLANG_BIN" >/dev/null
command -v "$NM_BIN" >/dev/null
COMMON=(--target=aarch64-linux-gnu -I "$UAPI_INCLUDE" -I "$ROOT/include" -I "$ROOT/src" -I "$ROOT/guest" -std=gnu11 -Wall -Wextra -Werror -Os -ffreestanding -fno-stack-protector -fno-pic -fno-pie -nostdlib -static -fuse-ld=lld -Wl,-e,_start -Wl,--build-id=none -Wl,-z,max-page-size=4096)
"$CLANG_BIN" "${COMMON[@]}" src/init.c src/acm.c guest/t168_vnc.c -o build/t164-init
"$CLANG_BIN" "${COMMON[@]}" -DT120_QEMU -DT164_QEMU_FIXTURE src/init.c src/acm.c guest/t168_vnc.c -o build/t164-init-virt
chmod 0755 build/t164-init build/t164-init-virt
"$NM_BIN" -u build/t164-init
"$NM_BIN" -u build/t164-init-virt
sha256sum build/t164-init build/t164-init-virt
