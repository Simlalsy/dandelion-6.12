#!/bin/bash
# Final verification of the clean-build artifacts.
DST=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/notes/mtk-final-verify.txt
: > "$OUT"
log() { echo "$@" | tee -a "$OUT"; }
cd "$DST" || exit 1

log "=== the 5 mt6765 symbols in the freshly built vmlinux ==="
for sym in mt6765_data mt6765_compat mt6765_scpsys_data mt6765_iommu_isr; do
  printf '  %-22s ' "$sym"
  nm vmlinux 2>/dev/null | grep -w "$sym" | head -1 || echo "NOT FOUND"
done | tee -a "$OUT"

log ""
log "=== of_match strings actually present in the built Image ==="
for s in "mediatek,mt6765-wdt" "mediatek,mt6765-gce" "mediatek,mt6765-mmc" \
         "mediatek,mt6765-power-controller" "mediatek,mt6765-m4u"; do
  printf '  %-36s ' "$s"
  if grep -qa "$s" arch/arm64/boot/Image; then echo "in Image"; else echo "(not in Image)"; fi
done | tee -a "$OUT"

log ""
log "=== cmdq module (CONFIG_MTK_CMDQ=m) ==="
ls -l drivers/mailbox/mtk-cmdq-mailbox.ko 2>&1 | sed 's/^/  /' | tee -a "$OUT"
grep -qa "mediatek,mt6765-gce" drivers/mailbox/mtk-cmdq-mailbox.ko 2>/dev/null \
  && log "  mt6765-gce string: present in .ko" || log "  mt6765-gce string: (ko not built by Image dtbs - config has it as =m)"

log ""
log "=== force-rebuild dtbs to prove the dtsi set still compiles ==="
touch arch/arm64/boot/dts/mediatek/mt6765.dtsi
make ARCH=arm64 LLVM=1 dtbs 2>&1 | tail -6 | sed 's/^/  /' | tee -a "$OUT"
log "  dtb: $(ls -l arch/arm64/boot/dts/mediatek/mt6765-nokia-roo.dtb | awk '{print $5" bytes  "$6" "$7" "$8}')"

log ""
log "=== final git status (drivers only) ==="
git status --porcelain -- drivers/ | sed 's/^/  /' | tee -a "$OUT"

log ""
log "=== deliverables ==="
ls -l /mnt/e/dandelion-6.12/out/mt6765-driver-patches.patch \
      /mnt/e/dandelion-6.12/out/mt6765-driver-only.patch \
      /mnt/e/dandelion-6.12/docs/04-driver-patches.md 2>&1 | sed 's/^/  /' | tee -a "$OUT"
echo "WROTE $OUT"
