#!/bin/bash
set -euo pipefail

scripts=$(cd "$(dirname "$0")" && pwd)
cd "${1:?Pass a disposable copy of the configured dandelion ACK 6.12 tree}"
test -f .config
python3 "$scripts/install-bringup-ladder.py" "$PWD"
python3 "$scripts/install-t40-trace.py" "$PWD"

required=(COMMON_CLK_MT6765 MEDIATEK_WATCHDOG PINCTRL_MT6765 MTK_PMIC_WRAP
          MFD_MT6397 REGULATOR_MT6357 MMC_MTK MTK_SCPSYS_PM_DOMAINS
          SERIAL_8250_MT6577 MTK_TIMER PSTORE PSTORE_RAM PSTORE_CONSOLE)
for symbol in "${required[@]}"; do
    scripts/config --enable "$symbol"
done
# These fixed-address consoles overlap pstore or depend on a live vendor framebuffer.
scripts/config --disable MTK_RAM_CONSOLE_EARLY --disable MTK_SPLASHLOG --disable MTK_KMSG_DUMP
# T41: armv8_pmuv3 hangs on dandelion. T42: cpu_latency_qos_init (CONFIG_CPU_IDLE) hangs next.
scripts/config --disable ARM_PMU --disable ARM_PMUV3 --disable CPU_IDLE
make ARCH=arm64 LLVM=1 olddefconfig
for symbol in "${required[@]}"; do
    if ! grep -qx "CONFIG_${symbol}=y" .config; then
        echo "Missing built-in CONFIG_${symbol}" >&2
        exit 1
    fi
done
if grep -qx 'CONFIG_ARM_PMU=y' .config || grep -qx 'CONFIG_ARM_PMUV3=y' .config || grep -qx 'CONFIG_CPU_IDLE=y' .config; then
    echo 'CONFIG_ARM_PMU/ARM_PMUV3/CPU_IDLE unexpectedly enabled' >&2
    exit 1
fi
make ARCH=arm64 LLVM=1 -j"${JOBS:-$(nproc)}" Image.gz dtbs
sha256sum .config arch/arm64/boot/Image.gz arch/arm64/boot/dts/mediatek/dandelion.dtb
