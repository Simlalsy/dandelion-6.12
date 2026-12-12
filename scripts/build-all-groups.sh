#!/bin/bash
# 一次性把 A/B/C/D 四个驱动组的内核都编出来，避免来回等
set -u
OUT=/mnt/e/dandelion-6.12/out
for g in A B C D; do
  echo "############################################################"
  echo "## 构建组 $g"
  echo "############################################################"
  bash /mnt/e/dandelion-6.12/scripts/bisect-group.sh "$g" 2>&1 | tail -30
done
echo
echo "=== 产物 ==="
ls -lh "$OUT"/Image-g*.gz
