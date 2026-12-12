#!/bin/bash
REF=/mnt/e/dandelion-6.12/refs/rabbit-r1
DST=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/notes/mtk-crlf.txt
: > "$OUT"
log() { echo "$@" | tee -a "$OUT"; }

log "=== line endings of ref mt6765-pm-domains.h ==="
file "$REF/drivers/pmdomain/mediatek/mt6765-pm-domains.h" | tee -a "$OUT"
log "=== CR count ==="
printf 'CR bytes: ' | tee -a "$OUT"
tr -cd '\r' < "$REF/drivers/pmdomain/mediatek/mt6765-pm-domains.h" | wc -c | tee -a "$OUT"
log "=== first 3 lines with cat -A ==="
head -3 "$REF/drivers/pmdomain/mediatek/mt6765-pm-domains.h" | cat -A | tee -a "$OUT"
log "=== the caps lines with cat -A ==="
grep -n "caps = MTK_SCPD_MODEM" -A 1 "$REF/drivers/pmdomain/mediatek/mt6765-pm-domains.h" | cat -A | tee -a "$OUT"
log "=== the ext_sram_iso lines with cat -A ==="
grep -n "ext_sram_iso" "$REF/drivers/pmdomain/mediatek/mt6765-pm-domains.h" | cat -A | tee -a "$OUT"

log ""
log "=== current state of dst header (was partially written) ==="
grep -n "ext_sram_iso\|MODEM_LEGACY\|bus_prot_blocks" "$DST/drivers/pmdomain/mediatek/mt6765-pm-domains.h" | tee -a "$OUT"
log "=== git status of the tree ==="
cd "$DST" && git status --porcelain | head -20 | tee -a "$OUT"
echo "WROTE $OUT"
