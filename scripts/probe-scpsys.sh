#!/bin/bash
set -u
A=/root/src/ack-6.12
P="$A/drivers/pmdomain/mediatek"

echo "=== 6.12 scpsys 的 compatible 表 ==="
grep -nE '\.compatible = "mediatek,mt[0-9]+-(scpsys|power-controller)"' "$P/mtk-scpsys.c" | head -30
echo "--- SoC data 数量 ---"
grep -c 'static const struct scpsys_soc_data' "$P/mtk-scpsys.c"
echo "--- 是否有 mt6765 ---"
grep -n 'mt6765' "$P/mtk-scpsys.c" || echo "(无 mt6765)"

echo
echo "=== rabbit mt6765.dtsi 里 gce / iommu / scpsys 的 compatible ==="
F=/mnt/e/dandelion-6.12/refs/rabbit-r1-extract/dts/mt6765.dtsi
grep -n -B1 -A2 -E 'gce:|iommu:|scpsys:|m4u@' "$F" | grep -E 'compatible|gce:|iommu:|scpsys:' | head -20

echo
echo "=== mt8365（同族）在 6.12 的 pm-domains 支持 ==="
grep -n 'mt8365' "$P/mtk-pm-domains.c" | head -5
ls "$P" | grep -i 8365

echo
echo "=== 6.12 mtk-pm-domains 支持列表 ==="
grep -nE '\.compatible = "mediatek,mt[0-9]+-power-controller"' "$P/mtk-pm-domains.c" | head -20
