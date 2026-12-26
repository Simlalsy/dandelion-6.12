#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail

ROOT=/mnt/f/9a/work/t172-init-harden
SRC="$ROOT/src"
OUT="$ROOT/artifacts"
INCLUDE=/mnt/f/9a/work/t157-device/input/include
cd "$SRC"
mkdir -p "$OUT"
umask 022
export LC_ALL=C TZ=UTC SOURCE_DATE_EPOCH=0

COMMON=(
  --target=aarch64-linux-gnu
  -I "$INCLUDE" -I .
  -std=gnu11 -Wall -Wextra -Werror -Os
  -ffreestanding -fno-stack-protector -fno-pic -fno-pie -fno-ident
  -nostdlib -static -fuse-ld=lld
  -Wl,-e,_start -Wl,--build-id=none -Wl,-z,max-page-size=4096
)

# Production: no T164_LAB_WATCHDOG, so every watchdog arming path is compiled out.
clang "${COMMON[@]}" init.c acm.c t168_vnc.c -o "$OUT/t172-init-production"
# Optional disposable-lab variant: explicit 15-minute native-watchdog recovery.
clang "${COMMON[@]}" -DT164_LAB_WATCHDOG init.c acm.c t168_vnc.c -o "$OUT/t172-init-lab-watchdog"
chmod 0755 "$OUT/t172-init-production" "$OUT/t172-init-lab-watchdog"

llvm-nm-18 -u "$OUT/t172-init-production"
llvm-nm-18 -u "$OUT/t172-init-lab-watchdog"
sha256sum "$OUT/t172-init-production" "$OUT/t172-init-lab-watchdog"
