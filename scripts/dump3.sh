#!/bin/bash
# Round 3: usb / display / codec / audio / camera / misc + the actual dts nodes.
set -u
K=/root/src/ack-6.12
D=/mnt/e/dandelion-6.12/refs/anvil/mt6765.dts
cd "$K" || exit 1

show() {
	local f="$1"
	if [ -f "$f" ]; then
		echo "### $f"
		grep -nE '\.compatible[[:space:]]*=|TIMER_OF_DECLARE|IRQCHIP_DECLARE|CLK_OF_DECLARE|MODULE_DEVICE_TABLE' "$f" \
			| sed -E 's/^([0-9]+):[[:space:]]*/\1  /' | head -25
		echo
	else
		echo "### $f  <== MISSING"
		echo
	fi
}

echo "======== USB ========"
show drivers/usb/musb/mediatek.c
show drivers/usb/mtu3/mtu3_plat.c
show drivers/extcon/extcon-mtk-usb.c

echo "======== DISPLAY ========"
show drivers/gpu/drm/mediatek/mtk_drm_drv.c
ls drivers/gpu/drm/mediatek/ | head -50

echo "======== VIDEO CODEC / MEDIA ========"
ls drivers/media/platform/mediatek/ 2>/dev/null
show drivers/media/platform/mediatek/vcodec/decoder/mtk_vcodec_dec_drv.c
show drivers/media/platform/mediatek/vcodec/encoder/mtk_vcodec_enc_drv.c
show drivers/media/platform/mediatek/jpeg/mtk_jpeg_core.c
show drivers/media/platform/mediatek/mdp3/mtk-mdp3-core.c

echo "======== AUDIO ========"
ls sound/soc/mediatek/ 2>/dev/null
show sound/soc/mediatek/mt6797/mt6797-afe-pcm.c
show sound/soc/mediatek/common/mtk-afe-fe-dai.c

echo "======== MISC: spmi / dvfsrc / mcdi / xhci / sram ========"
show drivers/soc/mediatek/mtk-mutex.c
show drivers/memory/mtk-smi.c
ls drivers/memory/mediatek/ 2>/dev/null

echo "======== THE DTS NODES THEMSELVES ========"
grep -nE 'compatible[[:space:]]*=' "$D" | grep -iE 'uart|i2c|usb|efuse|spmi|mmc|msdc|thermal|keypad|gce|scpsys|mmsys|disp|pwrap|pmic|mt6357|iommu|m4u|watchdog|wdt|timer|gic|pinctrl|topckgen|infracfg|apmixed' | head -60
