#!/usr/bin/env bash
set -euo pipefail
ROOT=/mnt/f/9a/work/t172-bt-hal
IMG="$ROOT/rootfs/t172-bt-hal-root.img"
P='/vendor/bin/hw/android.hardware.bluetooth@1.1-service.sim'
mkdir -p "$ROOT/verification"
debugfs -R "dump $P $ROOT/verification/hal-extracted-from-candidate.sim" "$IMG" >/tmp/t172-bt-hal-dump.log 2>&1
cat /tmp/t172-bt-hal-dump.log
sha256sum "$ROOT/verification/hal-extracted-from-candidate.sim" "$ROOT/patched/bin/android.hardware.bluetooth@1.1-service.sim" "$ROOT/extracted/bin/android.hardware.bluetooth@1.1-service.sim" "$IMG"
cmp "$ROOT/verification/hal-extracted-from-candidate.sim" "$ROOT/patched/bin/android.hardware.bluetooth@1.1-service.sim"
echo 'cmp candidate extraction vs patched binary: OK'
debugfs -R "stat $P" "$IMG" 2>&1 | tee "$ROOT/verification/candidate-hal.stat.txt" | grep -E 'Inode:|User:|Group:|Size:|Blockcount:|Inode checksum:|EXTENTS|\(0-843\)'
e2fsck -fn "$IMG" 2>&1 | tee "$ROOT/verification/e2fsck-candidate.txt"
