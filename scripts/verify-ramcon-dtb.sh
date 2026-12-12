#!/bin/bash
set -u
OUT=/mnt/e/dandelion-6.12/out
cp /root/src/dtb-ramcon/out.dtb "$OUT/stock-ramcon.dtb" || exit 1
echo "=== reserved-memory 全部子节点 ==="
dtc -I dtb -O dts "$OUT/stock-ramcon.dtb" 2>/dev/null | awk '/reserved-memory \{/,/^\t\};/' | grep -E '^		[a-z0-9_-]+(@[0-9a-f]+)? \{|reg = |no-map|compatible'
echo
echo "=== 校验 mtk-ram-console 节点 ==="
if dtc -I dtb -O dts "$OUT/stock-ramcon.dtb" 2>/dev/null | grep -q 'mtk-ram-console'; then
  echo "  OK 节点存在"
else
  echo "  FAILED 节点不存在"
fi
echo
echo "=== 与原始 dtb 大小对比 ==="
ls -l "$OUT/stock.dtb" "$OUT/stock-ramcon.dtb" | awk '{printf "  %-50s %s\n", $9, $5}'
