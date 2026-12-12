#!/bin/bash
# 原厂 DTB 的 ramoops 节点在 0xb0000000，recovery 读的是 0x47c90000。
# 用 fdtput 把 reg 挪到 0x47c90000，并把各个子区大小裁到能装进 0xe0000。
set -u
OUT=/mnt/e/dandelion-6.12/out
W=/root/src/dtb-patch
mkdir -p "$W"
cp "$OUT/stock.dtb" "$W/stock-mod.dtb"
N=/reserved-memory/ramoops@b0000000

echo "=== 改前 ==="
fdtget -t x "$W/stock-mod.dtb" $N reg
for p in record-size console-size pmsg-size; do printf '  %-14s ' "$p"; fdtget -t x "$W/stock-mod.dtb" $N $p; done

echo
echo "=== 修改 ==="
fdtput -t x "$W/stock-mod.dtb" $N reg          0x0 0x47c90000 0x0 0xe0000   && echo "  reg ok"
fdtput -t x "$W/stock-mod.dtb" $N record-size  0x10000                       && echo "  record ok"
fdtput -t x "$W/stock-mod.dtb" $N console-size 0x40000                       && echo "  console ok"
fdtput -t x "$W/stock-mod.dtb" $N pmsg-size    0x10000                       && echo "  pmsg ok"

echo
echo "=== 改后 ==="
fdtget -t x "$W/stock-mod.dtb" $N reg
for p in record-size console-size pmsg-size; do printf '  %-14s ' "$p"; fdtget -t x "$W/stock-mod.dtb" $N $p; done

echo
echo "=== 校验 ==="
dtc -I dtb -O dts "$W/stock-mod.dtb" >/dev/null 2>/tmp/dtcchk.err; echo "  dtc rc=$?"
dtc -I dtb -O dts "$W/stock-mod.dtb" 2>/dev/null | grep -A9 'ramoops@b0000000 {' | head -12

cp "$W/stock-mod.dtb" "$OUT/stock-mod-ramoops47c9.dtb"
ls -l "$OUT/stock-mod-ramoops47c9.dtb"
