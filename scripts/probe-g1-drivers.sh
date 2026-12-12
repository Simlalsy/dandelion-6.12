#!/bin/bash
# 核对 6.12 里 scpsys / gce / iommu 对 mt6765 的支持情况
set -u
A=/root/src/ack-6.12

echo "=== mtk-scpsys.c 的 of_match ==="
grep -nE '\.compatible = "mediatek,mt[0-9]+-scpsys"|mt_scpsys_of_match|MT6765|mt6765' "$A/drivers/soc/mediatek/mtk-scpsys.c" | head -30
echo "--- 有多少 SoC data ---"
grep -c 'static const struct scpsys_soc_data' "$A/drivers/soc/mediatek/mtk-scpsys.c"

echo
echo "=== GCE (mtk-cmdq-mailbox) of_match ==="
grep -nE '\.compatible = "mediatek,mt[0-9]+-gce"|mt6765' "$A/drivers/mailbox/mtk-cmdq-mailbox.c" | head -20

echo
echo "=== iommu: mtk_iommu.c 与 v1 的 of_match ==="
echo "--- mtk_iommu.c ---"
grep -nE '\.compatible = "mediatek,mt[0-9]+-iommu"|mt6765' "$A/drivers/iommu/mtk_iommu.c" | head -20
echo "--- mtk_iommu_v1.c ---"
grep -nE '\.compatible =|mt2701|mt6765' "$A/drivers/iommu/mtk_iommu_v1.c" | head -10

echo
echo "=== keypad ==="
grep -nE 'mediatek,mt[0-9]+-keypad' "$A/drivers/input/keyboard/mtk-pmic-keys.c" "$A/drivers/input/keyboard/mt6779-keypad.c" 2>/dev/null | head

echo
echo "=== 6.12 是否已有 mt6765 的 dtsi（对照）==="
ls "$A/arch/arm64/boot/dts/mediatek/" | grep -iE '6765|8365' | head
