# tc63 MT6765 DRM core backport

Applies on top of `tc62-display-foundation.patch` against ACK6.12 `f9211ef44`. Source: GPL-2.0-only Rabbit R1 `haretic/android-kernel-mt6765-rabbitr1` at `61713405a` (Linux 7.3.8 merge). This is an incremental offline compile/link-tested port: **no device boot, probe, DTS or panel bring-up was performed**.

## What was ported

- Rabbit core display/DRM files, LF-normalized and kept as whole blocks: `mtk_dsi.c`, `mtk_disp_ovl.c`, `mtk_disp_rdma.c`, `mtk_disp_ovl_adaptor.c`, `mtk_crtc.c/.h`, `mtk_drm_drv.c/.h`, `mtk_ddp_comp.c/.h`, `mtk_disp_drv.h`, `mtk_plane.h`. This carries the MT6765 DSI data, D-PHY timing, OVL GMC/error/reset handling, RDMA FIFO model, CRTC reset/recovery and MT6765 MMSYS/OVL/RDMA/DSI OF tables.
- `mtk_plane.c`: ported Rabbit's DRM_GEM_DMA object addressing (`dma_obj->dma_addr + fb->offsets[0]`), visibility/early-disable, `src_x`, and plane-check ordering; retained 6.12 callback signatures (no new `bool flip` async argument) and normal `kzalloc`/`kmalloc`.
- GEM backend: switched from ACK's private `mtk_gem` to `DRM_GEM_DMA_DRIVER_OPS`/fbdev DMA, matching Rabbit; removed obsolete `mtk_gem.c/.h`, dropped `mtk_gem.o` from the DRM Makefile, and made `DRM_MEDIATEK` select `DRM_GEM_DMA_HELPER` unconditionally.
- All other ACK display companions (AAL/CCORR/color/gamma/merge/DPI/ETHDR/MDP-RDMA/padding) are still built; Rabbit's diffs there were only unrelated generic API churn. HDMI, DP, MT8196 and specific panel drivers were not imported; `DRM_MEDIATEK_HDMI`/`DP` are not enabled.

## 6.12 API adaptations

- DSI bridge: restored 6.12 `attach(bridge, flags)` and `drm_bridge_state` atomic callbacks, `.atomic_reset = drm_atomic_helper_bridge_reset`; dropped 7.3.8-only `.atomic_create_state`; replaced `devm_drm_bridge_alloc()` with `devm_kzalloc()` and assign `.bridge.funcs` explicitly.
- CRTC: mapped Rabbit's `struct drm_atomic_commit *` callback/state type to 6.12's `struct drm_atomic_state *`.
- DRM driver: old `drm/drm_client_setup.h` include path; restored 3-argument `fb_create` using `drm_get_format_info()`; non-const `device_find_child` matcher; 6.12 has no `drm_dev_set_dma_dev()`, so the OVL `dma_dev` is stored in `mtk_drm_private` and a `mtk_gem_prime_import()` override calls `drm_gem_prime_import_dev()` while the driver otherwise uses DRM GEM DMA.
- CMDQ tradeoff: did **not** import Rabbit's `pkt_write`/`pkt_write_mask` callback refactor, `cmdq_mbox_priv` or `struct cmdq_pkt` layout changes. ACK's existing T62 consumers already compile against the existing API. Only two missing DRM-facing entry points were added to ACK's mailbox: `cmdq_mbox_send()` takes the channel lock and calls the existing `cmdq_mbox_send_data()` when no mailbox-core message is pending; `cmdq_mbox_stop()` delegates to ACK's existing `cmdq_mbox_shutdown()`. Rabbit's retry-until-disabled stop loop and stronger DMA-buffer-retention guarantee are therefore **not** present in this port.

## Offline verification

Private ACK tree with the T62 foundation applied, Ubuntu 24.04, Clang 18.1.3, `ARCH=arm64 LLVM=1`, `CONFIG_WERROR=y`. `tc63-drm-core.config` lists the config values actually used (all DRM/MMSYS/MUTEX/PHY/CMDQ objects built-in; fbdev emulation on).

- `make ARCH=arm64 LLVM=1 -j16 vmlinux`: exit 0, **0 warnings / 0 errors**; final `vmlinux` relinked.
- Full default `make ARCH=arm64 LLVM=1 -j16` (vmlinux plus modules): exit 0, **0 warnings / 0 errors**.
- `drivers/gpu/drm/mediatek/built-in.a` built with all selected objects; `llvm-nm vmlinux` contains `mt6765_dsi_driver_data`, `mt6765_ovl_driver_data`, `mt6765_ovl_2l_driver_data`, `mt6765_rdma_driver_data`, `mt6765_mmsys_driver_data`, `mt6765_mipitx_data`, `mtk_dsi_ddp_clk_enable`, `mtk_mutex_reset`, `cmdq_mbox_send`, `cmdq_mbox_stop`.
- Incremental patch reverse-checks on the built tree; forward-applies on the exact T62 snapshot with all 18 changed/deleted paths hash-matched; also forward-applies cleanly to unmodified `f9211ef44` after T62.
- `checkpatch.pl`: 0 errors, 5 warnings (4 upstream "quoted string split across lines", 1 advisory to review MAINTAINERS for added/removed files).

## Not verified on hardware / remaining work

No phone access, flashing or execution. Runtime probe ordering, MMSYS/clock/power-domain/regulator/GCE resources, DSI link/PLL/lane timing, OVL/RDMA programming and FIFO underflow handling, CRTC reset recovery, DMA-GEM import/fbdev output and suspend/resume are all untested. CMDQ stop is the legacy shutdown path noted above, not Rabbit's hardened cancellation loop. A board panel driver (Rabbit's `panel-rabbit-r1.c`, not imported), panel Kconfig/Makefile, and MT6765 display DT nodes/endpoints/backlight/regulators are still required before any hardware bring-up.
