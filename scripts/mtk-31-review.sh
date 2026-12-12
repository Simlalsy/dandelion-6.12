#!/bin/bash
# Review the actual diffs of the 5 ported drivers (read-only while the build runs).
DST=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/notes/mtk-diff-review.txt
: > "$OUT"
log() { echo "$@" | tee -a "$OUT"; }
cd "$DST" || exit 1

log "=== git diff --stat (tracked) ==="
git diff --stat | tee -a "$OUT"
log ""
log "=== untracked (new files) relevant to this task ==="
git status --porcelain | grep '^??' | grep -i "mt6765\|pm-domains" | tee -a "$OUT"
log ""

for f in drivers/watchdog/mtk_wdt.c \
         drivers/mailbox/mtk-cmdq-mailbox.c \
         drivers/mmc/host/mtk-sd.c \
         drivers/pmdomain/mediatek/mtk-pm-domains.c; do
  log ""
  log "################ $f ################"
  git diff -U3 -- "$f" | sed 's/^/  /' | tee -a "$OUT"
done
echo "WROTE $OUT"
