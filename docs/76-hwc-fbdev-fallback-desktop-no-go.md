# Round7 简短报告：HWC fbdev 回退跟进审计后，按 Android 桌面目标 NO-GO，不追加硬件轮

**日期：** 2026-12-23（UTC+8）。**性质：** 仅对本地镜像/私有分析产物继续只读离线核对。没有连接或操作手机、没有运行目标库、没有新 guest/探针实现、没有刷写或新的真机数据。来源：[主审计](E:/9a/work/t153-analysis/hwc-fbdev/report.md)（SHA-256 `8cd53c7b…92156`）、[补充审计](E:/9a/work/t153-analysis/hwc-fbdev/addendum.md)（SHA-256 `ef57f8e1…ce20ca`）及`followup-evidence`派生结论；仅发布脱敏摘要，不贴原始策略/固件正文或设备标识。

## 结论

Round6 发现的 stock composer→gralloc.default→HWC2OnFbAdapter 回退**静态确实存在**，但跟进 P0 后，按“实现可操作 Android 桌面”的目标判定 **NO-GO：不追加这一方向的硬件轮**。它最多有希望让 composer 服务跨过原 vendor HWC 的 `DispDevice` abort 并注册；适配器只提交单张已备好的 buffer，不会合成多 layer，也没有随附可用 GPU/EGL/GLES/Vulkan 或 CPU 光栅化后端来替代 SurfaceFlinger RenderEngine。即使服务层全部走通，仍不能据此得到完整软件合成或 Android 桌面。

## 1. 权限：正常 stock 路径不是硬墙，但只是静态允许

- 实际解包 A13 的明文策略中，`hal_graphics_composer`（含 default 域）对 `graphics_device` 字符设备具有 open/read/write/ioctl/map 等 allow；stock ueventd 把 graphics 子系统节点设在 `/dev/graphics/*`，模式 `0660 root:graphics`，composer 服务自带 `graphics` 组。**沿正常 stock ueventd 创建的 `/dev/graphics/fb0` 无需先降 enforcing 或改全局策略**，因此上一轮把 SELinux/DAC 当首要硬墙的判断应收紧。
- **未动态证实。** 此前真机只证实 pre-init guest 的 `/dev/fb0`，没有在完整 stock init/ueventd 下实测节点别名已及时创建、服务收到该节点或运行时 AVC 放行；不能把静态 allow 写成实测成功。
- **raw `/dev/fb0` 未被现有路径规则覆盖。** 若真实运行时只有原始devtmpfs `/dev/fb0`，其模式和标签不能假定满足 composer；私有 namespace 里对同一 inode 做 bind mount 不改变标签，另建私有节点也不自动获得正确类型/DAC。那需要另立最小策略实验，不属于“纯 RAM 无害 alias”，更不建议 chmod/chown 全局节点或关闭 enforcing。正常路径已有静态配套，没有必要先为假想 raw 情形放宽策略。

## 2. allocator4/rogue 与 legacy `fb_post`：无正向兼容证据，默认高风险

- 实际 `allocator@4.0-service-mediatek` 使用 `libPVRMtkutils` 的 `mtk_gralloc_get_module` 取 HMI；镜像中相应独立模块为 `gralloc.rogue.so`（PVR/ION 依赖、自报 id `gralloc`/name `IMG Rogue Graphics HAL`），**不是 `gralloc.default`**。二者都叫 legacy HMI 不代表 buffer 私有布局相同。
- `gralloc.default` 的 `fb_post` 只接受自家 `native_handle` ABI：首检要求 `version=12, numFds=1, numInts=8, data[0]=0x03141592`；不匹配即在触碰像素前失败。后续还依赖 flags、fd/vaddr、stride、格式及同步约定。审计没有完整恢复 rogue stripped allocator/mapper 发出的这些字段，故**不能声称已逐项反证必不相等**；但也没有任何正向证据表明 SurfaceFlinger 实际 buffer 能通过。按**不兼容预期、首个硬失败可能是 `-EINVAL`** 评估，不能把未知当可用，更不能据此承诺 P2。
- 即使 rogue 头字段碰巧通过，格式/行跨度/private flags/fence 语义仍未知；若退回 default 普通 ashmem 路线，其紧凑行跨度与 simplefb 的2944字节 stride 也不匹配，存在滑移/越读风险。这里均为静态代码/算术风险，没有本轮动态 errno 或花屏观察。

## 3. simplefb 的 yoffset 路径“返回成功”不等于翻页

`fb_post` 的 HW_FB 分支或 gralloc open/设置尝试通过 `FBIOPUT_VSCREENINFO` 请求虚拟高度/yoffset 或 `FB_ACTIVATE_VBL`。对照既有 simplefb 实现：当前 `fb_ops` 无 `fb_check_var/fb_set_par/fb_pan_display`，通用 `fb_set_var` 在没有 check 回调时会恢复既有参数并返回0。因此在这块simplefb上相关请求可能**表面成功，但模式/yoffset未变且没有实际 pan/双缓冲切换**；不能当作有效页翻转。此结论仍是静态兼容推理，不是本轮新真机测试。

## 4. `HWC2OnFbAdapter` 确定不是多 layer 软件合成器

- 实际适配器只保存**一个** pending handle，`setBuffer` 下一次即覆盖；`postBuffer` 只把这一个 handle 交给底层 `framebuffer_device_t->post`（即 legacy `fb_post`），后者是单张最终 buffer 的整块拷贝或无效 pan。没有按 layer 保存独立像素、blend/alpha/裁剪、软件栅格循环或 GPU 提交路径。
- 它不链接/使用 EGL、GLES、Vulkan、OpenCL 或 CPU rasterizer；其 VsyncThread 仅是计时，不证明显示管线完成。要由 SurfaceFlinger 走 client composition，仍须 RenderEngine 自己把所有 layer 合成一张最终图；本地镜像仍无可用 SwiftShader/ANGLE/Mesa/llvmpipe 等 CPU 后端，vendor EGL/GLES/Vulkan 仍依赖硬件 GPU/DDK。适配器最多是这张已合成帧的最后出口，不能让 SF 凭空获得合成能力。**故最多救 composer 服务，不能救 Android 桌面。**

## 5. 决策与边界

| 项目 | 裁定 |
|---|---|
| 为 Android 桌面追加 HWC fbdev 硬件轮 | **NO-GO，不追加。** 服务层生存不等于帧正确，更不等于多 layer SF/Launcher 可操作。 |
| 仅验证隔离 RAM/私有 namespace 下 stock composer 是否不再 abort 并注册 | 仅可作为非关键、严格限域的可选 P1 诊断；须主线另立新身份/授权/自动回程，不是推荐桌面路线，成功后也不自动进入 P2 或追加硬件预算。 |
| 原生 panel v5 | 软件锁约定改进不等于硬件或独立恢复兜底；**真机仍 No-Go、未刷**。 |
| WDT/BCB 自动回 recovery | 仍无证据支持，**不布防试验**。 |
| 手机状态与总目标 | 保持已核验 recovery/基线；Android 13 可操作桌面目标**仍未完成**，本轮无新真机结果。 |

后续若坚持 Android 应用桌面，应把可用软件 RenderEngine/GLES 与匹配 allocator/软件栅格作为独立离线工程；若继续利用已有硬件正向证据，保留 CPU fb0 路线并解决可见/交互目标，而不是继续把上机预算押在只能救服务的 legacy HWC fallback 上。
