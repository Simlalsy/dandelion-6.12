# Round11 工程报告：CPU GLES 离屏成功到 SurfaceFlinger 桌面仍有接口断层；主线阻断完整 SF 软件桥作为近期交付

**记录日期：** 2026-12-23（UTC+8）。**证据性质：** 本报告只读本地已解包镜像/库的符号、字符串与架构分析，**没有新手机实验、ADB运行、下载、刷机、目标ELF执行或源码/证据树修改**。软件离屏PASS只引用已发布的[Round10实跑报告](78-round10-wdt-deadman-no-go-and-termux-software-vulkan-gles-recovery-poc.md)；本轮分析来源`E:\9a\work\t155-analysis\softgraphics-bridge\report.md`（25,610 B，SHA-256 `0370334f4856445a8f13e0f9fe18e77c253948cff64acf8f721855c27ccc4435`）。不发布原始日志、二进制、策略正文或设备标识。

## 0. 主线决策

1. **独立CPU渲染已有真实PASS，不等于可替换系统EGL/RenderEngine。** `vulkan-null`的EGL1.5/GLES pbuffer能画出正确像素，但本地库含明确的 native buffer不支持、native fence不可用错误路径；pbuffer是离屏私有表面，不是Android窗口或GraphicBuffer。
2. **主线阻断：不把“现在投入完整SurfaceFlinger软件图形桥”当作数天/一周可交付的近期目标。** 当前缺的是原生缓冲/fence、跨进程CPU allocator/mapper、系统EGL/RenderEngine接口、HIDL composer及真实显示sink；不是再找一个CPU rasterizer或把某个`.so`改名部署。允许保留的仅是**有界路线C可选原型**及最多1天能力门槛E1，均需另行明确授权；本轮没有执行。
3. **三条路线。** A自写CPU HWC并强制DEVICE不能替应用HWUI绘制，周期多周、优先级低；B架构合理但在已有可接收已合成缓冲的显示后端这一前提缺失，headless RE里程碑也约6–12+工程师周；C把已验pbuffer经CPU blit到现有LKFB接口估1–3工程师日、保守≤5日，**只可能先证软件GLES到内存/帧缓冲的像素闭环，非SF/Android应用/桌面，当前也非物理可见**。目标可操作Android桌面仍未完成。

## 1. 已证基线与本轮读取到的真实边界

### 1.1 Round10实际成立的内容（不作为本轮新实跑）

授权ARM64原厂recovery的root/su、既有Permissive、临时`/tmp`进程中：SwiftShader预编译库直接Vulkan枚举到CPU设备并完成64×64 RGBA8 clear/readback；同包ANGLE `vulkan-null/libGLESv2_angle.so`（SHA-256 `631a0e7c…b5d67`）配共同`libEGL_angle.so`及外部SwiftShader，EGL1.5 pbuffer、ES2请求/实现回报GLES3.2、`glClear`/`glFinish`/`glReadPixels`逐字节mismatch0、GL错误0、exit0。标准`vulkan` GLES变体则因`VK_KHR_android_surface`不支持在`eglInitialize`失败（`EGL_NOT_INITIALIZED 0x3001`）。日志所记`0x709c…`摘要的初值口径已在Round10单列；此处只引用实跑边界，不复跑不改旧证据。

### 1.2 ANGLE/SwiftShader 对原生图形契约的缺口

- **导出符号不等于支持原生缓冲。** `libEGL_angle.so`实际导出`eglCreateImageKHR`、`eglCreateNativeClientBufferANDROID`等公共入口，只能证明前端有名字；真正后端`libGLESv2_angle.so`里检出精确错误字符串 **`EGL_ANDROID_image_native_buffer not supported.`** 与 **`EGL_ANDROID_native_fence_sync extension is not available.`**。所以不能把Android `ANativeWindowBuffer`/AHB当普通纹理直接导入为EGLImage，也没有已证native EGLSync fence生产/消费。CPU端`glFinish`不是跨进程fence协议。
- **AHB/dma-buf/WSI没有底层支持证据。** ANGLE通用前端有`VK_ANDROID_external_memory_android_hardware_buffer`/`supportsAndroidHardwareBuffer`、`EGL_EXT_image_dma_buf_import`等候选或能力探测文本，但实际SwiftShader预编译ICD没有已枚举/已实现的Android AHB external memory、dma-buf导入或`VK_KHR_android_surface`。它提供的`VK_KHR_external_memory`/`VK_EXT_external_memory_host`中，host普通指针不是带格式/usage/stride/tiling的gralloc缓冲。全局strings列有很多非Linux/未可用扩展名，**不能替代`eglQueryString`实测与本机功能调用**；静态证据预示对应调用大概率返回不支持，正是E1要验证而非已通过。
- **标准Vulkan WSI不能靠loader补。** `vulkan-loader-generic`只发现、协商和转发ICD，不能让不实现`VK_KHR_android_surface`/Android WSI的SwiftShader ICD凭空产生该能力；换JSON/改别名也不会。要标准WSI需另取/构建带Android surface支持的软件Vulkan ICD或改用诊断null-display；本轮不以下载loader为优先实验。

### 1.3 实际 Android 13 SurfaceFlinger/RenderEngine 不是可切纯CPU开关

本地实际A13镜像的SF二进制确有`RenderEngine with GLES Backend`、`RenderEngine with SkiaGL Backend`、`Threaded RenderEngine with GLES/SkiaGL Backend`等路径，以及`GLESRenderEngine::createFramebufferImageIfNeeded(ANativeWindowBuffer *, bool, bool)`、`EGLImageKHR`、AHB/backend texture cache、external texture buffer与fence相关符号。**SkiaGL仍经EGL/GLES上下文与缓冲绑定，Threaded只是线程模型**；未找到可部署的“无EGL纯CPU RenderEngine”后端开关。debug后端属性亦非生产支持保证。SF还要求HIDL composer接口；本机vendor manifest实际注册的是HIDL `@2.1::IComposer/default`，最小composer也须实现真实2.1服务/HWC2语义与回调，不是空壳同名Binder。

## 2. 从离屏 pbuffer 到系统合成：仍缺的跨进程契约

| 缺口层 | 当前已有/本地静态情况 | SF/应用实际需要及风险 |
|---|---|---|
| 系统 EGL 装载与 RE 控制路径 | 独立进程dlopen Termux ANGLE，pbuffer-only/null-display | SF经系统/vendor EGL获得可用实现，RE创建display/context、绑定真实表面、处理CLIENT输出/截图/效果；替换同名库或伪造成功无法可靠满足ABI/namespace/初始化 |
| 原生图像与共享缓冲 | `glReadPixels`到CPU可读，native-buffer导入明确不支持迹象 | `GraphicBuffer`/ANativeWindowBuffer/AHB/EGLImage导入导出、CPU staging copy与同步；SwiftShader私有图像不自动等于gralloc可扫描内存 |
| CPU gralloc allocator@4/mapper@4 | 旧`gralloc.default`仅旧API；MTK rogue/ mapper4专有、非软件兼容 | 跨app/SystemUI/SF/RE/HWC共享同一线性格式/stride/usage的缓冲、版本化描述符/双ABI、正确map/unmap/release；单进程malloc不够 |
| native fence | CPU finish/读回；ANGLE null native fence不可用 | acquire/release/retire/present fence fd、CPU写后可见性、跨进程等待与关闭；假fd/忽略fence会造成撕裂、竞态、UAF或挂死 |
| 应用内容 HWUI/软件GLES | 已验证的是独立64位harness，不是系统GLES分发 | 应用RenderThread仍须可用的软件GLES/Vulkan或CPU绘制；只给SF内部RE供应库不等于Launcher/SystemUI能画 |
| HIDL composer/HWC与显示输出 | vendor HWC静态构造缺设备abort；项目有CPU fbui/LKFB路线但其可扫描/可见能力未在本报告验证 | 真实HIDL2.1/HWC2层状态、合成、release fence、vsync；最终还需真实KMS/DSI/LKFB可观察sink。内存有帧不等于物理显示 |
| 权限、打包、性能与32位 | recovery root/Permissive、64位单次64×64清屏；无新验证 | enforcing应用/SF域JIT、服务标签/init/sepolicy、32位库、多帧/纹理/混合/带宽热稳定；不能绕过强制或据一次PASS外推生产可用 |

**断层本质：** 已获软件光栅/命令执行能力，但Android图形是带所有权、格式/stride、跨进程共享、fence和显示后端的系统契约。桥接需要把这些契约真实实现并验证，不能由“pbuffer读回正确”直接推出系统RenderEngine可运行。

## 3. 路线 A/B/C 的收益、风险与估算

### A. 自写CPU HWC2/Composer，把所有layer标`DEVICE`——不能替代HWUI

- **它最多省什么。** 若自研HWC在validate把所有可见层标`DEVICE`，理想上SF无需RE绘制CLIENT target，由该HWC读各层像素自行混合。这要求每层已有真实可读像素缓冲和合法元数据。
- **为什么不是近期捷径。** ① 应用窗口内容由HWUI/RenderThread经GLES/Vulkan等绘制成GraphicBuffer，HWC只合成已画好的层；不供应应用进程软件GLES，强制DEVICE只能搬空图，不能生成Launcher文本/图标/控件。CPU Skia只覆盖部分框架/绘制场景，不是自动完整应用GLES后端。② SF自身启动/截图/效果/回退等仍有RE依赖，无证据表明全标DEVICE就可彻底不初始化RE；绕开只能patch/劫持SF，变更和风险更大。③ 自写CPU HWC本身就是完整合成器：多格式、source/dest crop、旋转/翻转/缩放采样、alpha/混合、圆角/遮罩/模糊、dataspace、damage、z-order、多缓冲/背压/fence都要正确。④ 又回到CPU线性allocator/mapper与真实显示输出，否则只有headless测试帧。
- **估算/优先级。** 即使只做现代CPU gralloc＋opaque-only极简composer＋模拟RE/无RE验证，顺利下界约**4–8工程师周**；透明/旋转/格式/稳定/真实输出更久，给应用完整软件GLES另加多周。五天最多工具预检、设计、mock纯色层，不能交可交互Android桌面。**不建议先做A。**

### B. RenderEngine软件EGL pbuffer/copy桥＋CPU allocator/mapper/fence——架构合理，前提当前缺失

- **为什么架构较合理。** 若有可靠显示后端/HWC能接收最终已合成缓冲，让SF把所有非覆盖层交RE，由软件GLES负责透明/混合/效果，再把一张合成输出送显示，这最符合现有SF/RE分工，比A重写所有合成语义更自然。
- **关键前提不存在。** 当前stock vendor HWC仍依赖缺失显示节点并abort，无自动fallback；不能假设vendor硬件合成或vendor EGL可改，mainline KMS/DSI物理输出亦未证。pbuffer也不是Android窗口/输出界面，单有它不会自动流到HWC。所谓shim必须成为可用系统EGL实现或受支持集成，能导入各层GraphicBuffer、把数据送到软件GLES、将结果写回可显示缓冲并处理格式/布局/同步，不是薄包装。
- **硬工程内容。** allocator@4/mapper@4需全系统跨进程一致生命周期、共享内存支持、格式/stride/usage、32/64位ABI；fence需真实acquire/release/retire并连接app→SF/RE→HWC→生产者。只做SF自身RE库不解决普通应用软件GLES供应；还涉及init/sepolicy/VINTF/权限和性能。
- **估算。** 软件EGL/GLES vendor桥＋EGLImage/staging copy/同步顺利下界约**3–6工程师周**；CPU allocator/mapper＋跨进程生命周期/fence约**2–5工程师周**。即便显示后端由其他项目提供，可运行RE的headless集成里程碑合理量级仍约**6–12+工程师周**且依赖经验，不等于可交互桌面；若还要补HWC/内核显示bring-up另计。**五天内只够能力证伪/接口预检，不够交付桥。**

### C. 已验证ANGLE pbuffer→CPU格式转换/读回→blit到现有LKFB或显示缓冲

- **最小可证伪原型。** 复用Round10已PASS的ANGLE `vulkan-null`→SwiftShader EGL/GLES pbuffer；由`glReadPixels`取CPU RGBA，再按选定sink的真实格式/stride/通道顺序/翻转要求转成目标像素，输出颜色条/checker/有限帧计数。所有算法可主机离线测试，真机执行须另获授权且不能改未知节点。估算**1–3工程师日**，含格式确认/较大画面/数帧保守**≤5工程师日**，失败成本低。
- **当前严格证据上限。** 若当前LKFB/CPU fb路线尚无可独立观测的物理扫描/可见sink，写入只证“独立软件GLES绘图→CPU内存/帧缓冲像素”，不是Android SF窗口、Binder图形、HWUI应用、触摸桌面，也**不证屏亮或物理可见**。即使存在真实可观测sink，也只证明独立软件渲染到显示，不证明系统Android桌面。不得把内存像素/自报帧数升级成屏上结果。
- **为何可保留可选。** 相比A/B多周，它把已验证的软件GLES闭环向前接到独立CPU显示路线，是小而可证伪的增量；但不改变“完整SF桥不该作为近期交付”的主线阻断，亦不自动进入大规模软件图形栈开发。

| 路线 | 主要结果 | 估时/当前裁定 |
|---|---|---|
| A 自写CPU HWC | 多周自定义合成，仍不能替HWUI画应用 | 极简顺利下界4–8工程师周，不建议先做 |
| B RE桥+CPU allocator/mapper/fence | 架构合理，但缺可用显示/HWC后端且跨进程契约重 | 桥部分多周，headless合理量级6–12+周；阻断为近期交付 |
| C pbuffer→CPU pixels→LKFB | 有界原型，只先证独立软件GLES内存像素；当前非屏幕 | 1–3工程师日、保守≤5日；可选、需另授权与真实可观测sink门槛 |

## 4. 最小可证伪门槛与未来短期建议

1. **E1能力门槛（≤1天，仅若另行授权运行）。** 对已成功null harness做少量只读查询/调用：枚举实际EGL display扩展；尝试合法原生/测试缓冲创建EGLImage并实际绑定纹理；检查可用AHB能力及native EGLSync fence创建/等待。只有实际返回有效EGLImage、能采样到正确像素并有真实fence才可认为ANGLE null能承担RE原生缓冲桥；若not supported/native fence unavailable/无扩展则停止对B投入。静态证据预示高概率不通过，**E1不是本轮已做或已通过**；不改系统、不绕权限。
2. **E2先确认真实可观测sink。** 在考虑C的blit验收前，先检查拟写LKFB/显示缓冲是否真实可写、被扫描且可从设备外独立观察更新。若只是RAM/无硬件扫描或无观测链，最多记录软件像素，不称物理显示；停止把C升级成“屏亮/桌面”。通过后才值得做≤5日checker/颜色条/少量帧/格式/性能的原型。
3. **E1/E2未过不开启A/B正式开发。** 若未来要重开B/A讨论，至少同时证明：①有真实可用扫描显示/HWC后端能接收最终缓冲；②软件EGL可原生GraphicBuffer导入导出并正确处理跨进程fence；③现代CPU gralloc及普通/32位应用软件GLES供应路线明确。任何“只差HIDL壳/改名so”的时间表在缺少这些证据时不可信。
4. **主线决策不变。** 阻断将完整SF软件图形桥当近期交付或据此承诺Android桌面；保留C的≤5天有界可选原型及E1≤1天能力证伪，任何真机执行需新明确授权。若要可交互Launcher/多窗口，继续原生KMS/DSI/显示bring-up或另立独立软件图形专项；轻量CPU fbUI/UI不是恢复Android SF。

## 5. 设备状态与结论边界

Round10软件smoke最终已清理临时目录并回到原厂recovery，基线未改；Round11只有只读报告、没有新设备动作。原生panel v5仍未刷、No-Go；WDT/RTC自然窗未证、不会因软件离屏PASS改变。**本轮正面意义是明确区分“已真实可用的独立CPU Vulkan/GLES绘图能力”与“尚未实现的Android图形系统契约”，避免误投数周在缺前提的桥上。** 手机可操作Android桌面目标仍未完成；Git仅发布脱敏分析文档，不提交库、包、原始日志或设备私有数据。
