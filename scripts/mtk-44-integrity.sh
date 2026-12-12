#!/bin/bash
# Final integrity checks: the exported patch must match the current tree.
cd /root/src/ack-6.12 || exit 1
echo "=== git apply --check --reverse on the full patch (proves it matches the tree) ==="
git apply --check --reverse /mnt/e/dandelion-6.12/out/mt6765-driver-patches.patch \
  && echo "  OK: full patch is a faithful representation of the working tree" \
  || echo "  WARN: full patch does not reverse-apply cleanly"

echo
echo "=== git apply --check --reverse on the driver-only patch ==="
git apply --check --reverse /mnt/e/dandelion-6.12/out/mt6765-driver-only.patch \
  && echo "  OK: driver-only patch matches" \
  || echo "  WARN: driver-only patch does not reverse-apply cleanly"

echo
echo "=== the 5 ported files: mt6765 mentions ==="
for f in drivers/watchdog/mtk_wdt.c drivers/mailbox/mtk-cmdq-mailbox.c \
         drivers/mmc/host/mtk-sd.c drivers/pmdomain/mediatek/mtk-pm-domains.c \
         drivers/iommu/mtk_iommu.c drivers/pmdomain/mediatek/mt6765-pm-domains.h; do
  printf '  %-50s %s hits\n' "$f" "$(grep -ci mt6765 "$f")"
done

echo
echo "=== no CRLF anywhere in the new/modified driver files ==="
for f in drivers/pmdomain/mediatek/mt6765-pm-domains.h drivers/iommu/mtk_iommu.c \
         drivers/mmc/host/mtk-sd.c drivers/watchdog/mtk_wdt.c \
         drivers/mailbox/mtk-cmdq-mailbox.c drivers/pmdomain/mediatek/mtk-pm-domains.c; do
  n=$(tr -cd '\r' < "$f" | wc -c)
  printf '  %-50s CR=%s\n' "$f" "$n"
done
