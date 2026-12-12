#!/bin/bash
# 取原厂 msdc0 pinmux 精确走线 + pinctrl 节点结构
set +e
S=/mnt/e/dandelion-6.12/out/stock-decompiled.dts

echo "=== 原厂 pinctrl@1000b000 下 msdc0@default 全文 (760-800) ==="
sed -n '760,800p' $S

echo
echo "=== msdc0@hs400 / hs200 / register_default (794-880) ==="
sed -n '794,880p' $S

echo
echo "=== msdc0_top@11cd0000 全文 ==="
sed -n '3114,3130p' $S

echo
echo "=== 原厂 pin 名映射（gpio 编号 -> pin 名）==="
grep -nE '^\t\t\tpins_cmd_dat|^\t\t\tpins_clk|^\t\t\tpins_ds|^\t\t\tpins_rst' $S | head -30
