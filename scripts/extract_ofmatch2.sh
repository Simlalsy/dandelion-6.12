#!/bin/bash
# Extract every quoted "vendor,device" candidate from driver sources + bindings.
# Raw grep output is parsed in Python (no fragile sed).
set -u
K=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/scripts
cd "$K" || exit 1

# 1) of_device_id / i2c / platform id lines that carry a .compatible = "x"
grep -rHnoE '\.compatible[[:space:]]*=[[:space:]]*"[^"]+"' \
     --include=*.c drivers/ sound/ arch/ 2>/dev/null > "$OUT/raw_compat_c.txt"
wc -l < "$OUT/raw_compat_c.txt"

# 2) short-form of_device_id entries:  { "vendor,device", (uintptr_t)data },
grep -rHnoE '\{[[:space:]]*"[a-zA-Z0-9_.+-]+,[a-zA-Z0-9_.+-]+"' \
     --include=*.c drivers/ sound/ arch/ 2>/dev/null > "$OUT/raw_shortform_c.txt"
wc -l < "$OUT/raw_shortform_c.txt"

# 3) any quoted vendor string in the mediatek-relevant driver dirs (comments included)
grep -rHnoE '"[a-zA-Z0-9_.+-]+,[a-zA-Z0-9_.+-]+"' \
     --include=*.c --include=*.h \
     drivers/soc/mediatek drivers/clk/mediatek drivers/iommu drivers/mmc/host \
     drivers/tty/serial drivers/i2c/busses drivers/pinctrl/mediatek drivers/spi \
     drivers/watchdog drivers/thermal drivers/mailbox drivers/nvmem drivers/rtc \
     drivers/regulator drivers/usb sound/soc/mediatek drivers/gpu/drm/mediatek \
     drivers/phy/mediatek drivers/devfreq drivers/memory drivers/power/supply \
     drivers/dma drivers/iio drivers/extcon drivers/mfd drivers/clocksource \
     drivers/perf drivers/firmware 2>/dev/null > "$OUT/raw_any_c.txt"
wc -l < "$OUT/raw_any_c.txt"

# 4) dt bindings yaml: list documented compatibles
grep -rHnoE '"[a-zA-Z0-9_.+-]+,[a-zA-Z0-9_.+-]+"' \
     --include=*.yaml --include=*.txt Documentation/devicetree/bindings/ \
     2>/dev/null > "$OUT/raw_bindings.txt"
wc -l < "$OUT/raw_bindings.txt"
echo done
