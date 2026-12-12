#!/bin/bash
set -u
SRC=/mnt/e/dandelion-6.12/out/stock.dtb
OUT=/mnt/e/dandelion-6.12/out/stock-decompiled.dts

echo "=== 源文件 ==="
ls -lh "$SRC"

echo
echo "=== FDT 头信息 ==="
dtc -I dtb -O dts -o "$OUT" "$SRC" 2>&1 | grep -vE 'unit_address_vs_reg|simple_bus_reg|node has a reg' | head -20
echo "rc=$?"

echo
echo "=== 产物 ==="
ls -lh "$OUT" 2>/dev/null && wc -l "$OUT"

echo
echo "=== 关键节点 ==="
if [ -s "$OUT" ]; then
  echo "--- memory ---"
  grep -A6 'memory {' "$OUT" | head -10
  echo "--- chosen/bootargs ---"
  grep -A6 'chosen' "$OUT" | head -12
  echo "--- model/compatible ---"
  grep -E 'model =|compatible = "mediatek' "$OUT" | head -5
fi
