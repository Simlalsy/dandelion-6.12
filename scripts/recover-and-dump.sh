#!/bin/bash
# 设备回到 recovery 后：先把原始 boot 恢复（保证可再启动），再尝试捞新内核的崩溃日志
# 用法：wsl -d Ubuntu-24.04 -u root -- bash /mnt/e/dandelion-6.12/scripts/recover-and-dump.sh
set -u
ADB=/mnt/e/9a/ADB/adb.exe
OUT=/mnt/e/dandelion-6.12/out

echo "================ 1) 设备状态 ================"
"$ADB" devices -l 2>&1

echo
echo "================ 2) 先看 recovery 自己的 pstore ================"
"$ADB" shell 'ls -la /sys/fs/pstore/ 2>&1'
echo "--- 若有内容，全部导出 ---"
"$ADB" shell 'for f in /sys/fs/pstore/*; do echo "=== $f ==="; cat "$f"; done' 2>&1 | head -200

echo
echo "================ 3) 从物理内存 0xb0000000 抓 ramoops（我们内核写的位置）================"
"$ADB" shell 'dd if=/dev/mem of=/cache/ramoops_b0000000.bin bs=4096 count=1024 2>&1 | tail -2' 2>&1
"$ADB" pull /cache/ramoops_b0000000.bin "$OUT/ramoops_b0000000.bin" 2>&1 | tail -1

echo
echo "================ 4) 也从 0x47c90000 抓一份（LK 传的位置）================"
"$ADB" shell 'dd if=/dev/mem of=/cache/ramoops_47c90000.bin bs=4096 count=256 2>&1 | tail -2' 2>&1
"$ADB" pull /cache/ramoops_47c90000.bin "$OUT/ramoops_47c90000.bin" 2>&1 | tail -1

echo
echo "================ 5) 恢复原始 boot 分区 ================"
"$ADB" shell 'ls -l /cache/ 2>/dev/null | head'
