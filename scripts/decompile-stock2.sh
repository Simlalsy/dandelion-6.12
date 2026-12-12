#!/bin/bash
set -u
SRC=/mnt/e/dandelion-6.12/out/stock.dtb
TMP=/root/src/stock-decompiled.dts
DEST=/mnt/e/dandelion-6.12/out/stock-decompiled.dts

dtc -I dtb -O dts -o "$TMP" "$SRC" >/dev/null 2>/tmp/dtc-stock.err
echo "dtc rc=$?"
echo "错误行数: $(grep -c 'Error' /tmp/dtc-stock.err 2>/dev/null || echo 0)"

if [ -s "$TMP" ]; then
  cp "$TMP" "$DEST"
  echo "产物: $(stat -c %s "$TMP") 字节, $(wc -l < "$TMP") 行"
  echo
  echo "=== memory ==="
  grep -A6 -E '^\s*memory \{' "$TMP" | head -10
  echo
  echo "=== chosen ==="
  grep -A8 -E '^\s*chosen \{' "$TMP" | head -14
  echo
  echo "=== model / 顶层 compatible ==="
  grep -E '^\s*(model|compatible) =' "$TMP" | head -5
  echo
  echo "=== 顶层节点名（前 60）==="
  grep -oE '^\t[a-z0-9_]+(@[0-9a-f]+)?' "$TMP" | sed 's/^\t//' | head -60
else
  echo "未生成，错误："
  head -20 /tmp/dtc-stock.err
fi
