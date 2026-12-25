**Root cause.** #150 registers `alarm_clock` for `CLOCK_BOOTTIME_ALARM`, but `alarmtimer_get_rtcdev()` is NULL. `alarm_timer_create()` (`kernel/time/alarmtimer.c:733-741`) therefore returns `-EOPNOTSUPP` at line 738. `rtcdev` is claimed only from a registered RTC having `RTC_FEATURE_ALARM` and a wakeup-capable parent (`alarmtimer_rtc_add_device()`, lines 84-111). `POSIX_TIMERS`, `HIGH_RES_TIMERS`, and `RTC_CLASS` were already enabled and are not the fault. #150 disables `CONFIG_RTC_DRV_MT6397`; config alone is insufficient because the MFD creates `mt6357-rtc` for `mediatek,mt6357-rtc`, which `rtc-mt6397.c` did not match. Upstream adds that compatible using MT6358 RTC data.

**Candidate #151** is isolated at `/root/src/t170-kernel-rtc`; the original tree and artifacts remain unchanged. Changes: one line in `drivers/rtc/rtc-mt6397.c:344` (`{ .compatible = "mediatek,mt6357-rtc", .data = &mt6358_rtc_data }`) and `CONFIG_RTC_DRV_MT6397=y` in `.config`; `MFD_MT6397=y`, `RTC_CLASS=y`, `HCTOSYS/SYSTOHC`, `PM_SLEEP=y` were already set. Build with `make ARCH=arm64 LLVM=1 KBUILD_BUILD_VERSION=151 -j12 Image.gz` returned `BUILD_RC=0`.

Artifacts in `E:\9a\work\t170-bt`:
- `Image-151-mt6357-rtc.gz`: SHA256 `a59b4d69363a54ffc703cb1edd0fd6e77970d55959f9b5405f05183595e2b88c`
- `Image-151-mt6357-rtc`: SHA256 `554ae1b1511b509ff706b73cff277528391b982ca2db4f21fe97d219b6e16577`
- `vmlinux-151-mt6357-rtc`: SHA256 `e7ef1f62dc02d3e8cbed1ea92f3e815bd61deb062b66705217ca979729335b6f`
- `System.map-151-mt6357-rtc`: SHA256 `3b617724e3d6253e301bab0c5212df42370c40e0ae2087067bd9813045bde104`

Also saved: `rtc-mt6357-bind.patch`, `config-151`, `build-151.log`, `verify-151.txt`. `gzip -t` and gunzip passed; decompressed SHA256 equals the raw Image hash; ARM64 magic is `ARMd`; raw Image and vmlinux banners changed from `#150` to `#151`. The embedded IKCONFIG has `CONFIG_RTC_DRV_MT6397=y`; candidate vmlinux contains `mtk_rtc_probe`, `mtk_rtc_read_alarm`, `mtk_rtc_set_alarm`, `mt6397_rtc_of_match`, `mt6358_rtc_data`, and `mtk_rtc_driver`, all absent from original. The object contains `mediatek,mt6357-rtc` and is linked in `drivers/rtc/built-in.a`.

**Still required:** static evidence does not prove hardware probe or RTC alarm capability. Boot #151 and check dmesg for `mtk_rtc_probe`/RTC registration as `rtc0`, wakeup capability, successful `timer_create(CLOCK_BOOTTIME_ALARM)`, alarm delivery, then suspend wake. Caveat: `alarm_timer_create()` next requires `CAP_WAKE_ALARM`; the vendor Bluetooth rc declares no `capabilities`, so it may then fail `EPERM` unless given `capabilities WAKE_ALARM`. Rootfs-only disabling `vendor.bluetooth-1-1` would merely stop the crash/popup loop, not fix Bluetooth.

Sources: [upstream MT6357 RTC patch](https://lkml.iu.edu/2504.0/01994.html), [Android 13 init service](https://android.googlesource.com/platform/system/core/+/refs/heads/android13-release/init/service.cpp)
