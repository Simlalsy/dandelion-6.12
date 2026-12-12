#!/bin/bash
F=/mnt/e/dandelion-6.12/refs/anvil/mt6765.dts
echo "=== 1100 开头地址的节点 ==="
grep -n -E '1100[0-9a-f]{4}' "$F" | head -20
echo
echo "=== 含 uart 的行 ==="
grep -n -i 'uart' "$F" | head -20
echo
echo "=== 6.12 里 8250_mtk 的 compatible ==="
grep -n 'of_device_id' -A12 /root/src/ack-6.12/drivers/tty/serial/8250/8250_mtk.c | head -25
echo
echo "=== 6.12 里 mtk-sd 的 compatible ==="
grep -n 'of_device_id' -A20 /root/src/ack-6.12/drivers/mmc/host/mtk-sd.c | head -30
echo
echo "=== 6.12 里 mtk_wdt 的 compatible ==="
grep -n 'of_device_id' -A14 /root/src/ack-6.12/drivers/watchdog/mtk_wdt.c | head -20
echo
echo "=== 6.12 里 i2c-mt65xx 的 compatible ==="
grep -n 'of_device_id' -A20 /root/src/ack-6.12/drivers/i2c/busses/i2c-mt65xx.c | head -30
