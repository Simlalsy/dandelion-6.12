# Round10 工程报告：WDT/RTC 自然窗仍 NO-GO；真实 ARM64 recovery 用户域中 SwiftShader Vulkan 与 ANGLE→SwiftShader GLES 离屏闭环 PASS

**记录日期：** 2026-12-23（UTC+8）。**本轮由两条不同性质的证据组成：** ① WDT/RTC“自然时间窗一次性 deadman”只有离线源码/产物/历史日志审计，**原样 NO-GO，没有新增刷机或 WDT/RTC/PMIC 真机试验**，原生 panel v5 仍 No-Go、未刷；② 在已有授权的原厂 recovery 上用**临时 `/tmp` 库和纯 C 进程**做了真实 ARM64 Android 软件图形冒烟：直接 SwiftShader CPU Vulkan 清屏/读回、ANGLE Vulkan 后端经 SwiftShader 的 EGL pbuffer/GLES 清屏/读回均实际 exit0、逐字节 mismatch0。这比先前只有静态包审计或纯 NO-GO 前进了一大步，但**仅是独立离屏闭环，不是 SurfaceFlinger/RenderEngine/窗口系统、硬件扫描输出或可操作 Android 桌面**。

## 1. WDT/RTC 自然过期方案：保留原 NO-GO，不上机

### 1.1 WDT 路径确有内核实现，硬件复位性质未证

- 最终 T145 构建确有 `MEDIATEK_WATCHDOG=y`、`WATCHDOG_CORE=y`、`HANDLE_BOOT_ENABLED=y`、`nowayout=0`，DT启用 `reset-controller@10007000`；真实历史启动日志确有 `mtk-wdt ... Watchdog enabled (timeout=31 sec, nowayout=0)`，vmlinux有probe/注册路径。驱动支持2–31 s，故从接口看请求5 s合法，`/dev/watchdog`节点路径明确；本轮未打开/写入任何 watchdog，也没有在真机执行5 s停喂。
- “注册成功/启用日志”不是“硬件计数器当前一定在计数”或“停喂必完成整机复位”。`WDT_MODE_EXRST_EN`未被驱动显式置位；默认pretimeout/dual模式会约在前半程先bark IRQ，满期可能在标称5 s附近或约6 s才硬复位（静态推导，未实测）。复位只作用于AP、外围还是整机，复位原因位、重新枚举/回原厂recovery的时序均无真机测量；即便发生某种复位，也不能据此保证bootloader必自动回recovery。`nowayout=0`也说明这是用户态自律停喂，不是不可关闭的硬件一次性锁。
- T133请求12 s是已证的**内核workqueue软件timer**：仅内核仍正常运行时到点写`KERNEL_RETURN`。它不能代替整核挂死/panic后的硬件兜底；WDT若被误配/未触发，软件timer也不证明硬件恢复链。故WDT可作未来**另行明确授权**的受控硬件实验对象，不能当前当作已证安全网。

### 1.2 RTC 硬件墙钟入口实际缺失，分钟相位也不是 one-shot

- T145及T142两个最终构建均未启用匹配的MTK RTC驱动：实际内嵌配置为`# CONFIG_RTC_DRV_MT6397 is not set`，最终`vmlinux/System.map`没有`mtk_rtc_probe/read_time`等驱动实现入口；残留的旧`rtc-mt6397.o`不在最终`built-in.a`，不能把残留对象当已链接。`CONFIG_RTC_CLASS=y`/`HCTOSYS`只是通用框架，不等于存在`/dev/rtc0`或真实硬件墙钟已读通。
- 板级是`mediatek,mt6357-rtc`，而该版`rtc-mt6397.c`的OF match是MT6323/MT6358/MT6397，**不含MT6357**。只打开一个配置项不够，仍需驱动适配、正确绑定及硬件初始化验证；QEMU的PL031 `rtc0`更不是本机PMIC证据。
- 即使未来补齐驱动，可睡眠的probe/读路径不等于极早期原子级一次性状态；墙钟整秒、可写，可能被root/其他系统组件调整或停走，跨WDT复位保持、更新延迟与单调性未测。“每60秒重现的分钟相位窗”会周期重开，后续普通重启也可能误命中再武装，可能形成bootloop，**不满足严格once-only**。当前不能声称“RTC过期后自然只让第一次启动布防”。真正独立的one-shot应来自复位域外supervisor或经硬件文档和实测确认的跨复位持久计数器/锁存，而本轮不写PMIC/RTC/watchdog寄存器。

**硬件裁定：** 原样自然窗方案NO-GO，不启动真机WDT试验、不刷原生v5。现状仍是原厂recovery基线。

## 2. 真实可取得的 Termux ARM64 bionic 软件图形实包

全网/仓库探测后，实际只下载三个授权的Termux稳定仓库小包到隔离目录并逐包重算SHA-256，大小与索引一致；不是glibc、x86或空壳元数据。它们合计 **11,274,284 B**，只做了下载/解包/静态核验，本轮未把其中任何二进制提交到Git。

| 实包（AArch64） | 实际字节 | 实算SHA-256 |
|---|---:|---|
| `mesa_26.3.3_aarch64.deb` | 3,176,296 | `8430d58f28ed54e26e61ae69aa12031a0f9d9b3d3d61894e0a44fd3959ba0663` |
| `angle-android_2.1.24923-f09a19ce-2_aarch64.deb` | 3,006,888 | `3e421cecefc8cb5ca9c57ffe1eb38f77dc315d88d99f1018ef0fdd2add6ca330` |
| `swiftshader_2025.06.25-2_aarch64.deb` | 5,091,100 | `97ee09ca869b2c8ddb5b32ca2bd08513ebf5d2d72956cbe9fcbd78f36494f24a` |

实包ELF为ARM64 bionic（Android NDK产物，非GLIBC版本依赖）。SwiftShader包含CPU Vulkan实现及LLVM后端，不需另下载大型LLVM；ANGLE包同一`libEGL_angle.so`配三种不同`libGLESv2_angle.so`（`gl`、`vulkan`、`vulkan-null`），不能混为一谈。Mesa实包虽含llvmpipe代码但缺`libLLVM.so`等闭包，本轮未运行，不计正向图形结果。后续为SwiftShader实际运行仅再取两个Termux小依赖：`libandroid-shmem 0.7`包7,216 B、`libc++ 30`包341,604 B，共348,820 B，未下载系统镜像、loader大包或LLVM，也未安装到手机系统。

## 3. 真机 SwiftShader CPU Vulkan 离屏清屏/读回：PASS

- **被测链与输入。** 在授权原厂recovery的现有shell中，仅将下列暂存文件推到临时`/tmp/t155-swift`：NDK r29编译的纯C harness `ss_smoke` **19,184 B** SHA-256 `9b0ccf6b74b822c06168e9032ecae51d79493788934f0c5dc00329a348c36dbe`；Termux `libvk_swiftshader.so` **21,555,728 B** SHA-256 `8b8053b67e5ce662d4006664b99625d75d044b589592c319acaade3636a28da7`；解包依赖`libandroid-shmem.so` **14,432 B** SHA-256 `84475798e07c8174dbbfaec70a827fdb02f19ffa69a589380c13e7507fd0e731`、`libc++_shared.so` **1,423,696 B** SHA-256 `05bef9d3901910c3ff8ab450b03bc8b28383d363a2290f2f7b9aed7331ea6ff7`。harness不链接HIDL/SF/HWC/系统libvulkan，直接`dlopen`实际ARM64库取`vkGetInstanceProcAddr`，调用标准Vulkan实例/设备/队列/图像/命令API。前序启动/库搜索排障不当作Vulkan结果，最终成功日志为`swiftshader-recovery-smoke\smoke.log`（2,558 B，SHA-256 `55faf68f27869345cc4a81f157aad641fbbe643c6c7798b2947acaa1a6cfa4f0`）。
- **设备真实身份。** `vkEnumerateInstanceVersion`返回1.3.0；唯一物理设备实报 **`SwiftShader Device (LLVM 10.0.0)`**，API 1.3.0、vendorID `0x1ae0`、deviceID `0xc0de`、`deviceType=CPU(4)`，有graphics queue（唯一队列族、1队列）。这是目标ARM64设备recovery用户态实际枚举，不是主机渲染或固定打印字符串；identity判定同时要求名称与CPU类型。
- **真实提交和像素。** 创建64×64 `VK_FORMAT_R8G8B8A8_UNORM`图像，usage含TRANSFER_DST/SRC；分配设备本地图像内存及host-visible staging，映射staging先全填`0xAA`。通过真实graphics queue提交图像layout转换、`vkCmdClearColorImage`清为RGBA **[18,52,86,255]**、拷贝到staging并等待idle。读回 **16,384 B / 4,096像素**，首4像素及末像素均为该RGBA，逐字节与期望比`mismatch_bytes=0, mismatch_pixels=0`，`zero_bytes=0, aa_prefill_bytes=0`（不是保留AA或零页），日志记`fnv1a64=0x709c85b53ffd8383`（口径见§5）。harness退出0，日志`RESULT: PASS independent SwiftShader CPU Vulkan offscreen clear/readback; not ANGLE/SF/scanout`。这直接证明本机ARM64 Android bionic SwiftShader Vulkan设备、命令提交、CPU写入与host读回真实工作，LLVM JIT在该recovery环境能执行；不只是库能dlopen。

## 4. ANGLE Vulkan 后端→SwiftShader→独立 EGL/GLES：标准变体 NO-GO，`vulkan-null` PASS

### 4.1 标准 `vulkan` 变体失败，未美化

同包标准`vulkan/libGLESv2_angle.so`（6,130,776 B，SHA-256 `e99093dd5de9e05d40a4d427dcbd3803e5781e579e9d65543db71c0a3fa1ffba`）配共同`libEGL_angle.so`的尝试**未取得渲染PASS**。首次因recovery搜索路径未解析已有系统`libicu.so`依赖；只在子进程只读库路径补充既有i18n目录后，依赖解决但`eglInitialize`明确失败：ANGLE报 `VK_KHR_android_surface` not supported、`Internal Vulkan error (-7)`，最终`EGL_NOT_INITIALIZED (0x3001)`。根因是标准Android-target Vulkan变体初始化要求Android WSI扩展，而本机预编译SwiftShader不提供该扩展；换loader/别名不能让ICD凭空增加未实现扩展。**标准Android Vulkan WSI + 此SwiftShader组合保持NO-GO。**

### 4.2 换同包诊断变体后真实 GLES 闭环 PASS

- **被测件明确区分。** 不覆盖原stage；另取同一`angle-android`实包的`vulkan-null/libGLESv2_angle.so` **6,099,824 B**，SHA-256 **`631a0e7c7fbe52d1e9e3f96cbdff33085ccdb45b8c3f660ae2ce9dc0322b5d67`**。共同`libEGL_angle.so` **327,536 B** SHA-256 `902da0dabfdc87ed572b7c597e9007066f871e9674ba2ff7c1c73c51d6066a99`；其它伴随库`libGLESv1_CM_angle.so` 299,704 B、`libfeature_support_angle.so` 340,528 B。纯C harness `angle_smoke` **15,208 B** SHA-256 `656cb19b35f7059171b550ff3cf9f26bb768bab2f160a93bacf81316903916cc` 只dlopen ANGLE并取入口，不链接系统EGL/vendor GLES。运行把临时目录内已验SwiftShader复制成`libvulkan.so`/`.so.1`供ANGLE动态加载，未下载真实Vulkan loader，未修改系统库；设置该子进程`ANGLE_DEFAULT_PLATFORM=vulkan`。`vulkan-null`是`angle_use_vulkan_null_display`无窗口诊断构建，**不是标准Android窗口后端**。
- **实际输出。** 成功原始日志`angle-recovery-smoke\smoke-null.log` **3,273 B** SHA-256 `370fe5afd4e6dc191af73534bd9d31b1a91836ae78ae470ce8ae0ca189676d0d`：`eglInitialize=1`、EGL 1.5、vendor Google；`eglBindAPI(EGL_OPENGL_ES_API)=1`；`eglChooseConfig`得1个支持pbuffer、RGBA8888、ES2位（4）的配置；`eglCreatePbufferSurface`、`eglCreateContext(ES2)`与`eglMakeCurrent`均成功（日志的`ES2=-1`是位测试的DONT_CARE占位，不是失败）。GL实报 **`GL_RENDERER=ANGLE (Google, Vulkan 1.3.0 (SwiftShader Device (LLVM 10.0.0) (0x0000C0DE)), SwiftShader driver-5.0.0)`**，`GL_VENDOR=Google Inc. (Google)`；实际请求ES2上下文，实现版本串为 **`OpenGL ES 3.2.0 (ANGLE 2.1.24923 git hash: f09a19cebdaf)`**。
- **真实清屏读回。** `glClearColor`到同一RGBA **[18,52,86,255]**，经`glClear`、`glFinish`、`glReadPixels(GL_RGBA, GL_UNSIGNED_BYTE)`实际回读 **16,384 B / 4,096像素**。调用前读回缓冲预填`0xAA`；首4像素、末像素和逐字节比较全部期望值，`mismatch_bytes=0, mismatch_pixels=0, zero_bytes=0, aa_prefill_bytes=0`；清色后与读回后`glGetError`均0，日志记`fnv1a64=0x709c85b53ffd8383`，`HARNESS_EXIT=0` 并PASS。它证明ARM64 bionic ANGLE EGL/GLES前端经Vulkan后端把命令实际送到SwiftShader CPU并回读正确，不是只认GL_RENDERER字符串或加载成功。

## 5. 证据口径：日志所记 `fnv1a64` 是非标准初值的 harness 摘要

两份真实harness源码的摘要初值均写为 `UINT64_C(1469598103934665603)`，而标准FNV-1a-64 offset basis是 `14695981039346656037`（前者少一位十进制数）；乘法素数 `1099511628211` 正常。独立复算并以同长度期望缓冲核对：

| 复算输入 | 结果 |
|---|---|
| 16,384 B，每像素RGBA `[18,52,86,255]`，用日志源码的实际初值`1469598103934665603` | `0x709c85b53ffd8383`，与两日志完全一致 |
| 同一16,384 B，用标准FNV-1a-64初值`14695981039346656037` | `0x7c04ca59847ae325` |

故本报告保留并引用实证日志原值`0x709c85b53ffd8383`，但**不把它称作标准FNV-1a-64校验和**；它是两个同源harness的非标准初值变体摘要，实际可复现只能按源码字面。此发现不推翻离屏PASS：结果独立建立在真实API错误为0、逐字节全量比较`mismatch_bytes=0`、`aa_prefill_bytes=0`、预填与期望不同且工具exit0之上；摘要只是附带指纹。若以后复用harness/写验收，应更正标准初值和标签，不能把标准FNV复算出的不同值误判为像素不同。

## 6. 运行安全、真机状态与证据边界

- **安全操作。** 本轮软件smoke只读查询原厂recovery状态，仅经`adb push`到`/tmp/t155-swift`或`/tmp/t155-angle`、临时进程执行；`LD_LIBRARY_PATH`仅作用于子进程，含临时stage及已有只读系统/i18n/bionic库路径供依赖解析。运行环境是设备原有recovery root/su shell及既有Permissive策略；**没有修改enforcing、SELinux策略、linkerconfig、mount/分区或系统库，没有安装APK/包到系统，没有刷写或主动重启**。失败/成功尝试均走finally清理并核对临时目录残留0；`/tmp/t155-swift`先前目录已不在。最后核实手机仍是原厂recovery、boot baseline **`a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2`**、电量93%、所需临时目录清除，无新身份/marker刷写试验。
- **实际已证。** 目标ARM64 Android bionic环境（授权recovery用户域）中，可从实际下载的Termux预编译件取得可用CPU软件图形：SwiftShader直接Vulkan渲染回读PASS；同包ANGLE `vulkan-null`的EGL/GLES前端接外部SwiftShader也PASS。两条是独立可复现的软件渲染正证据，前一环直接用Vulkan，后一环验证ANGLE GLES前端/后端桥接，不再只是“镜像内没找到成品”。
- **严格未证/不外推。** ① 不是标准Android Vulkan WSI成功；标准`vulkan`变体仍因缺`VK_KHR_android_surface`失败，`vulkan-null`仅pbuffer/无窗口诊断。② 未运行/整合SurfaceFlinger或RenderEngine，未证ANativeWindow/AHardwareBuffer/EGLImage导入导出、gralloc allocator/mapper、CPU buffer生产者、native fence、HWC/HIDL composer或实际窗口合成。③ 仅64×64常量清屏、单次短进程，无复杂shader/多帧/性能/热稳定/32位/普通enforcing应用域验证；recovery root/Permissive的JIT可执行不能外推所有App/SF域。④ 没有任何物理显示scanout、面板出光或目视证据，更不是可操作Android桌面。⑤ 原生v5仍无独立硬件恢复/电气显示验证、不刷；WDT/RTC自然deadman仍NO-GO。

| 路线/命题 | Round10证据 | 裁定 |
|---|---|---|
| RTC自然窗+停喂WDT自动兜底 | T145/T142离线配置/链接/驱动匹配+真实日志；无硬件复位试验 | **原样NO-GO，不上机** |
| 真实ARM64 recovery可得CPU软件Vulkan | Termux实包+SHA+纯C harness真机实例/提交/16,384 B读回mismatch0 | **独立SwiftShader Vulkan离屏PASS** |
| ANGLE GLES→SwiftShader CPU | 标准`vulkan`变体EGL失败；`vulkan-null`+共同EGL真机pbuffer ES2清屏读回PASS | **仅`vulkan-null`离屏PASS；标准WSI NO-GO** |
| Android桌面/物理显示 | 无SF/RenderEngine/allocator/fence/HWC/scanout整合，临时recovery进程已清理 | **未证、未实现、目标仍未完成** |

**下一步性质已改变：** 已有真实可运行的CPU Vulkan和ANGLE GLES离屏积木，可另立带明确里程碑与授权的软件图形栈工程，先研究RenderEngine实际EGL扩展/上下文需求、系统和应用域库装载/ABI、可用allocator与native fence桥接，随后才是HWC/显示适配；这些仍是独立、多阶段、高不确定性工程，不能把本轮离屏PASS直接宣传为Android桌面或真机显示成功。
