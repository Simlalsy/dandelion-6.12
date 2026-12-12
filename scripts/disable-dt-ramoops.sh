#!/bin/bash
# 让我们的内核用【和 recovery 完全相同】的 ramoops 配置：
#   1) 把原厂 DTB 里的 ramoops 节点 status 设为 disabled（否则会和 cmdline 参数冲突成两个实例）
#   2) 通过 cmdline 传和 recovery 一模一样的 mem_address / mem_size / console_size / pmsg_size
# 这样 recovery 的 ramoops 驱动能原样解析我们内核写下的记录
set -u
OUT=/mnt/e/dandelion-6.12/out
W=/root/src/dtb-patch
mkdir -p "$W"
cp "$OUT/stock.dtb" "$W/stock-r47c9.dtb"
N=/reserved-memory/ramoops@b0000000

echo "=== 把 ramoops 节点设为 disabled ==="
fdtput -t s "$W/stock-r47c9.dtb" $N status disabled && echo "  ok"
echo "--- 确认 ---"
fdtget -t s "$W/stock-r47c9.dtb" $N status
dtc -I dtb -O dts "$W/stock-r47c9.dtb" >/dev/null 2>&1 && echo "  dtb 合法"

cp "$W/stock-r47c9.dtb" "$OUT/stock-r47c9.dtb"
ls -l "$OUT/stock-r47c9.dtb"

echo
echo "=== 打包 T7 ==="
CMDLINE='bootopt=64S3,32N2,64N2 console=ttyS0,921600n8 earlycon=uart8250,mmio32,0x11002000 loglevel=8 ignore_loglevel androidboot.hardware=mt6765 androidboot.serialconsole=0 kpti=off cgroup_disable=pressure cgroup.memory=nokmem,nosocket nodebugmon noirqdebug kasan=off log_buf_len=4M printk.devkmsg=on rdinit=/nonexistent panic=15 ramoops.mem_address=0x47c90000 ramoops.mem_size=0xe0000 ramoops.console_size=0x40000 ramoops.pmsg_size=0x10000'
echo "  cmdline: $CMDLINE"
