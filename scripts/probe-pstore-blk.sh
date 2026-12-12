#!/bin/bash
set -u
A=/root/src/ack-6.12
cd "$A" || exit 1
echo "=== fs/pstore/blk.c 是否支持设备迟到（defer）==="
grep -n -E 'blkdev_get_by_path|ENODEV|defer|register_device|zone|pstore_blk_init|late_initcall|module_init|best_effort' fs/pstore/blk.c | head -40

echo
echo "=== pstore_blk 的模块参数 ==="
grep -n -E 'module_param|MODULE_PARM' fs/pstore/blk.c | head -20

echo
echo "=== Kconfig 里 PSTORE_BLK 的选项 ==="
sed -n '91,140p' fs/pstore/Kconfig

echo
echo "=== 分区号 ==="
echo "expdb = mmcblk0p4 (20 MB)"
