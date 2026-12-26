#!/usr/bin/env bash
set -uo pipefail
T=/root/src/t170-kernel-rtc
W=/mnt/e/9a/work/t170-bt
cd "$T"
export LC_ALL=C
{
  echo "T170/T151 MT6357 RTC + alarmtimer enablement build start: $(date -Iseconds)"
  echo "tree=$T tree_is_symlink=$(test -L "$T" && echo yes || echo no)"
  echo "command: make ARCH=arm64 LLVM=1 KBUILD_BUILD_VERSION=151 -j12 Image.gz"
  make ARCH=arm64 LLVM=1 KBUILD_BUILD_VERSION=151 -j12 Image.gz
  rc=$?
  echo "BUILD_RC=$rc"
  echo "build end: $(date -Iseconds)"
  exit $rc
} > "$W/build-151.log" 2>&1
