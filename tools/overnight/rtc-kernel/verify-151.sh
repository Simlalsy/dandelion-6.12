#!/usr/bin/env bash
set -uo pipefail
T=/root/src/t170-kernel-rtc
O=/root/src/t166-kernel-rw150
W=/mnt/e/9a/work/t170-bt
export LC_ALL=C
cd "$T"
for pair in "arch/arm64/boot/Image.gz:Image-151-mt6357-rtc.gz" "arch/arm64/boot/Image:Image-151-mt6357-rtc" "vmlinux:vmlinux-151-mt6357-rtc" "System.map:System.map-151-mt6357-rtc"; do
  src=${pair%%:*}; dst=${pair#*:}
  cp -p "$T/$src" "$W/$dst"
done
{
  echo "=== artifact hashes (Windows work dir copies) ==="
  (cd "$W" && sha256sum Image-151-mt6357-rtc.gz Image-151-mt6357-rtc vmlinux-151-mt6357-rtc System.map-151-mt6357-rtc rtc-mt6357-bind.patch config-151 build-151.log)
  echo "=== artifact sizes ==="
  stat -c '%n %s bytes' "$W/Image-151-mt6357-rtc.gz" "$W/Image-151-mt6357-rtc" "$W/vmlinux-151-mt6357-rtc" "$W/System.map-151-mt6357-rtc"
  echo "=== tree object hashes vs copies ==="
  sha256sum "$T/arch/arm64/boot/Image.gz" "$T/arch/arm64/boot/Image" "$T/vmlinux" "$T/System.map" "$T/drivers/rtc/rtc-mt6397.o"
  echo "=== gzip integrity ==="
  gzip -t "$T/arch/arm64/boot/Image.gz"; echo "gzip_test_rc=$?"
  rm -f "$W/.verify-151-image"
  gzip -dc "$T/arch/arm64/boot/Image.gz" > "$W/.verify-151-image"; echo "gunzip_rc=$?"
  cmp -s "$W/.verify-151-image" "$T/arch/arm64/boot/Image"; echo "decompressed_matches_build_Image_rc=$?"
  stat -c '%n %s bytes' "$W/.verify-151-image"
  sha256sum "$W/.verify-151-image"
  echo "=== raw Image header magic at 0x38 ==="
  od -An -tx1 -j56 -N4 "$T/arch/arm64/boot/Image"
  file "$T/arch/arm64/boot/Image" "$T/vmlinux"
  echo "=== version banner #150 original vs #151 candidate ==="
  echo -n "original: "; strings -a "$O/vmlinux" | grep -m1 '^Linux version '
  echo -n "candidate raw Image: "; strings -a "$T/arch/arm64/boot/Image" | grep -m1 '^Linux version '
  echo -n "candidate vmlinux: "; strings -a "$T/vmlinux" | grep -m1 '^Linux version '
  echo "=== candidate driver object symbols ==="
  nm "$T/drivers/rtc/rtc-mt6397.o" | grep -E ' (mtk_rtc|mt6397_rtc|mt6358_rtc|mt6357)' || true
  echo "=== driver object compat strings ==="
  strings -a "$T/drivers/rtc/rtc-mt6397.o" | grep -E '^(mediatek,mt63[0-9]+-rtc|mt6397-rtc|mt6357-rtc)$' || true
  echo "=== relocations naming OF match table and mt6358 data ==="
  readelf -rW "$T/drivers/rtc/rtc-mt6397.o" | grep -E 'mt6397_rtc_of_match|mt6358_rtc_data|mt6397_rtc_data' || true
  echo "=== rtc built-in archive membership ==="
  ar t "$T/drivers/rtc/built-in.a" | grep -E 'rtc-mt6397|^rtc-mt' || true
  echo "=== candidate vmlinux RTC driver symbols ==="
  nm -n "$T/vmlinux" | grep -E ' (mtk_rtc_probe|mtk_rtc_read_alarm|mtk_rtc_set_alarm|mtk_rtc_irq_handler_thread|mtk_rtc_ops|mt6397_rtc_of_match|mt6358_rtc_data|mt6397_rtc_data|mtk_rtc_driver|mt6357_rtc_resources|mt6397_driver_init|mt6357_devs)$' || true
  echo "=== original vmlinux RTC driver symbols (expect none) ==="
  nm -n "$O/vmlinux" | grep -E ' (mtk_rtc_probe|mtk_rtc_read_alarm|mtk_rtc_set_alarm|mt6397_rtc_of_match|mt6358_rtc_data|mt6397_rtc_data|mtk_rtc_driver)$' || echo "(none)"
  echo "=== candidate vmlinux alarmtimer / POSIX timer symbols ==="
  nm -n "$T/vmlinux" | grep -E ' (alarm_timer_create|alarm_trtimer|alarm_clock|alarmtimer_get_rtcdev|alarmtimer_init|alarmtimer_driver|__arm64_sys_timer_create|posix_clocks|mt6397_probe|mt6397_driver_init)$' || true
  echo "=== embedded config (IKCONFIG) selected lines ==="
  "$T/scripts/extract-ikconfig" "$T/vmlinux" > "$W/config-embedded-151.txt" 2> "$W/config-embedded-151.err"; echo "extract_ikconfig_rc=$?"
  cat "$W/config-embedded-151.err"
  grep -nE '^CONFIG_(RTC_DRV_MT6397|MFD_MT6397|RTC_CLASS|POSIX_TIMERS|HIGH_RES_TIMERS|PM_SLEEP|SUSPEND|ARCH_MEDIATEK|IKCONFIG)=' "$W/config-embedded-151.txt" || true
  echo "=== candidate .config hash and parent dirs permissions ==="
  sha256sum "$T/.config" "$W/config-151"
  echo "=== original tree hashes after build (must equal baseline) ==="
  sha256sum "$O/.config" "$O/drivers/rtc/rtc-mt6397.c" "$O/arch/arm64/boot/Image.gz" "$O/vmlinux"
  echo "=== original vs candidate lock check: candidate changed source diff ==="
  git -C "$T" diff --stat -- drivers/rtc/rtc-mt6397.c
} > "$W/verify-151.txt" 2>&1
rm -f "$W/.verify-151-image"
echo "VERIFY_DONE"
