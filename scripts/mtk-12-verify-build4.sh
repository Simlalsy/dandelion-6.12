#!/bin/bash
# Verify the scpsys header adaptation produced valid 6.12 data (comments ignored),
# then build the four affected objects.
DST=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/notes/mtk-verify1.txt
: > "$OUT"
log() { echo "$@" | tee -a "$OUT"; }

H="$DST/drivers/pmdomain/mediatek/mt6765-pm-domains.h"
log "=== header: real code lines only (comments stripped) ==="
sed 's://.*::' "$H" | grep -v '^\s*\*' | grep -v '^\s*/\*' > /tmp/nc.txt
log "-- any 7.3.8-only field/cap left in code? (expect none) --"
grep -n "ext_sram_iso\|MODEM_LEGACY_PWRSEQ\|MTK_SCPD_EXT_SRAM_ISO\|bus_prot_blocks\|BUS_PROT_BLOCK_" /tmp/nc.txt | sed 's/^/  LEFT: /' | tee -a "$OUT"
log "-- the adapted caps / bp_cfg / soc data lines --"
grep -n "caps =\|_BUS_PROT(\|domains_data\|num_domains\|num_bus" /tmp/nc.txt | sed 's/^/  /' | tee -a "$OUT"
log "-- line count / CR check --"
wc -l < "$H" | sed 's/^/  lines: /' | tee -a "$OUT"
printf '  CR bytes: ' | tee -a "$OUT"; tr -cd '\r' < "$H" | wc -c | tee -a "$OUT"

log ""
log "=== build the 4 affected objects ==="
cd "$DST" || exit 1
for obj in drivers/watchdog/mtk_wdt.o \
           drivers/mailbox/mtk-cmdq-mailbox.o \
           drivers/mmc/host/mtk-sd.o \
           drivers/pmdomain/mediatek/mtk-pm-domains.o; do
  log "--- $obj ---"
  make ARCH=arm64 LLVM=1 W=1 "$obj" >>"$OUT" 2>&1
  rc=$?
  if [ $rc -eq 0 ]; then log "  BUILD OK"; else log "  BUILD FAILED rc=$rc"; fi
done
log ""
log "=== tail of any warnings/errors mentioning our files ==="
grep -n "mt6765\|error:\|warning:" "$OUT" | grep -v "^.*=== " | tail -30 | tee -a "$OUT"
echo "WROTE $OUT"
