#!/bin/bash
# Read-only scan of ACK android16-6.12 for compatible strings from mt6765.dts.
# Writes plain text reports under /mnt/e/dandelion-6.12/scripts/
set -u
K=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/scripts
cd "$K" || exit 1

echo "== kernel version =="
grep -E '^(VERSION|PATCHLEVEL|SUBLEVEL) =' Makefile

echo "== scan: driver sources (.c/.h) =="
grep -rHoF -f "$OUT/patterns.txt" \
     --include=*.c --include=*.h \
     drivers/ sound/ arch/arm/ arch/arm64/ 2>/dev/null \
  > "$OUT/hits_c.txt"
wc -l < "$OUT/hits_c.txt"

echo "== scan: Kconfig / Makefile / bindings =="
grep -rHoF -f "$OUT/patterns.txt" \
     --include=Kconfig --include=Makefile --include=*.yaml --include=*.txt \
     drivers/ sound/ arch/arm/ arch/arm64/ Documentation/devicetree/bindings/ 2>/dev/null \
  > "$OUT/hits_cfg.txt"
wc -l < "$OUT/hits_cfg.txt"

echo "== scan: dts bindings usage outside our file =="
grep -rHoF -f "$OUT/patterns.txt" \
     --include=*.dts --include=*.dtsi arch/arm64/boot/dts/ arch/arm/boot/dts/ 2>/dev/null \
  > "$OUT/hits_dts.txt"
wc -l < "$OUT/hits_dts.txt"

echo "== mediatek SoC support files mentioning mt6765 / mt6761 / mt6768 =="
grep -rIli -E 'mt6765|mt6761|mt6768' --include=*.c --include=*.h --include=Kconfig \
     drivers/ sound/ arch/arm/ arch/arm64/ 2>/dev/null | sort

echo "== done =="
