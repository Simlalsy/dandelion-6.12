#!/bin/bash
# Extract every of_device_id compatible entry in the tree (file + string).
set -u
K=/root/src/ack-6.12
OUT=/mnt/e/dandelion-6.12/scripts
cd "$K" || exit 1

# .compatible = "x" style (modern tables)
grep -rHoE '\.compatible[[:space:]]*=[[:space:]]*"[^"]+"' \
     --include=*.c drivers/ sound/ arch/ 2>/dev/null \
 | sed -E 's/^(.*):[^"]*"([^"]+)"$/\1\t\2/' \
 > "$OUT/ofmatch.txt"
wc -l < "$OUT/ofmatch.txt"

# old-style tables:  { "vendor,foo", ... }  inside of_device_id blocks -> keep raw list
grep -rHoE '\{[[:space:]]*"[a-zA-Z0-9_.+-]+,[a-zA-Z0-9_.+-]+"' \
     --include=*.c drivers/ sound/ arch/ 2>/dev/null \
 | sed -E 's/^(.*):[^{]*\{[[:space:]]*"([^"]+)"$/\1\t\2/' \
 > "$OUT/ofmatch_old.txt"
wc -l < "$OUT/ofmatch_old.txt"

# also: i2c_device_id / platform device name tables that use mt strings
grep -rHoE '"[a-zA-Z0-9_.+-]+,[a-zA-Z0-9_.+-]+"' \
     --include=*.c --include=*.h drivers/soc/mediatek drivers/clk/mediatek \
     drivers/iommu drivers/mmc/host drivers/tty/serial drivers/i2c/busses \
     drivers/pinctrl/mediatek drivers/spi drivers/watchdog drivers/thermal \
     drivers/mailbox drivers/nvmem drivers/rtc drivers/regulator drivers/usb \
     sound/soc/mediatek drivers/gpu/drm/mediatek 2>/dev/null \
 | sed -E 's/^(.*):[^"]*"([^"]+)"$/\1\t\2/' \
 > "$OUT/any_str.txt"
wc -l < "$OUT/any_str.txt"
echo done
