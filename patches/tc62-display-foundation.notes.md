# tc62 MT6765 display foundation port

Source slice: Rabbit R1 `haretic/android-kernel-mt6765-rabbitr1` at `61713405a` (Linux 7.3.8 merge), GPL-2.0-only driver files. Target: ACK6.12 `f9211ef44`; the patch applies to the unmodified target files at that commit. This is an offline compile-tested port only.

## Patch contents and 6.12 adaptations

- `drivers/soc/mediatek/mt6765-mmsys.h` and `mtk-mmsys.c`: MT6765 routing table, driver data and OF match. The newer `cmdq_base.pkt_write_mask` hunk was intentionally not taken because ACK 6.12 `struct cmdq_client_reg` has no callback and a different layout; the existing ACK `cmdq_pkt_write_mask()` call is retained.
- `drivers/soc/mediatek/mtk-mutex.c` and `include/linux/soc/mediatek/mtk-mutex.h`: MT6765 MOD/SOF tables, `has_dsi0_mod` handling in add/remove component, optional hardware reset and exported `mtk_mutex_reset()`. The helper reuses ACK's existing MOD macros; it does not pull in the 7.3.8 MOD1 refactor or change other SoCs' data. `mtk_mutex_enable_by_cmdq()` retains ACK's `cmdq_pkt_write()` signature.
- `drivers/clk/mediatek/clk-mt6765-mm.c`: bind the MMSYS-created `clk-mt6765-mm` child platform device through `mtk_clk_pdev_probe()`/`mtk_clk_pdev_remove()` and a platform `id_table`. ACK already provides these helpers.
- `drivers/phy/mediatek/phy-mtk-mipi-dsi-mt6765.c`: new MT6765 D-PHY/PLL driver, preserving LK-programmed RTOP calibration, gating the reference clock around pre-PLL setup/teardown, and retaining the stock PLL/lane sequence. The generic driver gains optional prepare/unprepare callbacks, `preserve_fw_calibration`, `ref_clk` and `rt_code_saved`; MT6765 is registered and its object is added to `phy-mtk-mipi-dsi-drv-y`. Rabbit's unrelated `mt8196` PHY/Kconfig changes were omitted.

## Offline verification

Private tree: `/root/src/ack-6.12-display` (copy of ACK; original `/root/src/ack-6.12-t48` not modified). Ubuntu 24.04, Clang 18.1.3, `ARCH=arm64 LLVM=1`, `CONFIG_WERROR=y`. Existing private `.config` already had the values in `tc62-display-foundation.config`; no config was committed to the kernel tree.

Compiled successfully with `make ARCH=arm64 LLVM=1 -j16` and explicit targets:

- `drivers/soc/mediatek/mtk-mmsys.o`
- `drivers/soc/mediatek/mtk-mutex.o`
- `drivers/clk/mediatek/clk-mt6765-mm.o`
- `drivers/phy/mediatek/phy-mtk-mipi-dsi.o`
- `drivers/phy/mediatek/phy-mtk-mipi-dsi-mt6765.o`

Also linked `drivers/phy/mediatek/phy-mtk-mipi-dsi-drv.o` / `.ko`, `drivers/soc/mediatek/mtk-mmsys.ko`, `drivers/soc/mediatek/mtk-mutex.ko`, and incrementally relinked `vmlinux`; modpost and all links exited 0 with no warnings or errors. `llvm-nm` confirms `mt6765_mmsys_driver_data`, `mtk_mutex_reset`, `clk_mt6765_mm_id_table` references to `mtk_clk_pdev_probe`, and `mt6765_mipitx_data`. Patch was forward-applied and hash-compared in a clean worktree at the target HEAD. `checkpatch.pl` reports 0 errors and one advisory warning (new files may need a MAINTAINERS update).

## Not verified on hardware

No device, flashing, boot or register access was performed. Unverified: MMSYS routing/reset behavior, MUTEX MOD bits including DSI0 bit 16 and reset control, runtime probe/remove ordering between MMSYS and clk-mm, D-PHY ref-clock/PLL/lane sequencing, inherited LK calibration snapshot, DSI link training/video timing, panel/backlight output, and suspend/resume.

## Remaining integration work

- DRM attach: Rabbit's `drivers/gpu/drm/mediatek/` is substantially ahead of ACK (`mtk_dsi.c` 1312→1973 lines, `mtk_drm_drv.c` 1069→1336, `mtk_crtc.c` 1185→1367, `mtk_disp_ovl.c` 770→1120, `mtk_disp_rdma.c` 425→733, plus smaller plane/component changes). Port the MT6765-relevant DSI/OVL/RDMA/CRTC/plane/comppower changes selectively; much of the raw diff is 6.12→7.3.8 drift or unrelated HDMI/DP work.
- CMDQ: ACK mailbox/header (`drivers/mailbox/mtk-cmdq-mailbox.c` 829 lines, `include/linux/soc/mediatek/mtk-cmdq.h` 529 lines) lack Rabbit's additions (1001/633 lines), including the `pkt_write`/`pkt_write_mask` callback API and `cmdq_mbox_stop` path. Port those or keep adapting consumers to ACK's current API before enabling the full Rabbit DRM path.
- Panel and board glue: Rabbit uses new `drivers/gpu/drm/panel/panel-rabbit-r1.c` with compatible `rabbit,r1-panel`, wired to `dsi`/`dsi_phy` endpoints in `mtk6765-rabbit-r1.dts`. Panel Kconfig/Makefile, display DT nodes (mmsys, mutex, mipi-tx, dsi, panel), clocks/resets/GCE client registers, power domains, supplies, backlight/PWM and final built-in `CONFIG_DRM_MEDIATEK` enablement are outside this foundation patch.
