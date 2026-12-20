# T61z 后续只读根因审计：Beanpod 依赖 Microtrust TEE，ACK 6.12 尚未接入厂商 TEEI

**状态：**静态依赖与两侧系统证据审计；未新增刷机、未修改设备、未生成新的候选 boot。动态 stderr/logcat 尚未捕获，因此以下区分已证实的依赖事实与对退出路径的推断。

## 1. T61z 的已证实现象

- `#70` 上五张只读 dm-linear 映射全部激活，`/data` 再次真实 F2FS 挂载并识别文件加密。
- init 真实请求启动 `keystore2` 与 `vendor.keymaster-4-0-beanpod`。
- Beanpod 首次以状态 `1` 退出，后续多次重试仍退出；`hwservicemanager` 找不到 `android.hardware.keymaster@4.0::IKeymasterDevice/default`，`servicemanager` 等待 `android.system.keystore2.IKeystoreService/default`。
- `vdc --wait cryptfs enablefilecrypto` 不再立即报缺挂载点，但也未出现解锁成功；最终仍由 `lmkd` critical 触发预期收尾，无 Zygote/SurfaceFlinger/UI 成功证据。

## 2. Beanpod 的静态依赖链

原厂恢复环境中的 Beanpod 可执行文件与库只读提取至私有忽略目录，作离线 ELF/反汇编分析，不提交原厂二进制。

| 对象 | 静态证据 | 含义 |
|---|---|---|
| `android.hardware.keymaster@4.0-service.beanpod` | 动态依赖含 `libTEECommon.so`；含 `TEEC_InitializeContext`、`open km context failed`、`Could not initialize TrustyKeymaster`、`Could not register service for Keymaster 4.0` 等字符串 | Keymaster HAL 通过 Microtrust 的 GlobalPlatform TEEC 客户端进入 TEE，不是纯软件实现 |
| `libTEECommon.so` | 唯一设备模板 `/dev/isee_tee%zu`；含 `TEE_IOC_VERSION`、`TEE_IOC_OPEN_SESSION`、`TEE_IOC_INVOKE`、`TEE_IOC_SET_HOSTNAME` | 用户态 TEEC 封装需要厂商 `isee_tee` 字符设备及 ioctl |
| Beanpod 入口反汇编 | 初始化先调用 `TEEC_InitializeContext`；该调用依次尝试 `/dev/isee_tee0`…`/dev/isee_tee9`，全部失败返回 `0xffff0008`；仅成功后才注册 HIDL 并进入线程池 | 无这些节点时无法完成 Keymaster 注册；未发现 Kinibi/其他后端或纯软件回退 |

**证据边界：**静态失败路径可能 `return -1`，其原始退出码与 init 日志中的状态 `1` 是否经过包装尚未动态核对；未捕获 Beanpod 的 stderr/logcat 原文。确认的是依赖缺口，而非已经取得运行时错误行。

## 3. TEEI 守护进程同样依赖厂商节点

- `teei_daemon` 字符串与反汇编显示它使用 `/dev/tz_vfs`、`/dev/teei_config` 等；缺少 `tz_vfs` 时在打开失败处反复等待，并不保证退出。
- 因而 T61z 只看到 `starting service 'teei_daemon'`、没有退出记录，**不等于守护进程已就绪或 TEE 可用**。
- 原厂服务配置还引用 `/dev/isee_tee0`、`/dev/teei_client`、`/dev/ut_keymaster`、`/dev/rpmb0` 等，应由厂商内核驱动创建。

## 4. 原厂与当前内核对照

| 检查面 | 原厂恢复内核 | 当前 ACK 6.12 `#70` |
|---|---|---|
| 实际节点 | 只读观察到 `/dev/isee_tee0`、`/dev/teei_client`、`/dev/teei_config`、`/dev/tz_vfs`、`/dev/ut_keymaster`、`/dev/rpmb0` | 尚未由对应厂商驱动创建这些节点 |
| 内核配置 | 厂商 TEEI 内置 | 仅见通用 `CONFIG_TEE=y`、`CONFIG_OPTEE=y`、`CONFIG_HW_RANDOM_OPTEE=y`；未启用或接入厂商 TEEI，`CONFIG_RPMB` 也未开 |
| 符号 | 原厂 `vmlinux` 内置相关实现 | `t61w` 的 `System.map`/vmlinux 未发现 `isee_tee`、`teei`、`tz_vfs`、`ut_keymaster` 等厂商实现 |
| 可加载模块 | `/vendor/lib/modules` 未含 TEE 模块，属内核内置 | 厂商 4.19 `.ko` 本身也不兼容 6.12 KMI |

原厂与主线设备树审计早已记录 TrustZone/TEE 节点（`trustonic,mobicore`、`microtrust,utos` 等）在主线化时属于待替换或移除项。当前缺口与当时的驱动缺口记录一致。

## 5. 能否用别的库替代？

- 原厂 `/vendor/lib64` 有 `libpuresoftkeymasterdevice.so`、`libkeymaster_portable.so` 等，但静态反汇编未发现当前 Beanpod 服务会自动回退到它们。
- 单独写包装或强制软件密钥只能得到**非硬件保护的软件密钥替身**，不能让原厂 Beanpod/Microtrust TEE 真正工作，也不能当作安全 Android 的等价完成。

## 6. 厂商源码可得性与后续

只读侦察确认本地有原厂 TEEI 源码，可评估回移到 ACK 6.12：

- 原厂树：`drivers/misc/mediatek/teei/300/`；
- 较新的 4.19.325 树：`drivers/tee/teei/300/`，约 105 个文件、约 17,980 行，GPLv2；含 `tz_vfs`、`ut_keymaster` 与 `tee/tee_core.c` 的 `isee_tee` 设备类。

因此这不是“完全没有源码”的死路，但也不是 drop-in：需要适配 6.12 的 `class_create`、`get_fs/set_fs` 等旧 API，并理清 MTK/厂商私有依赖；目标是把 TEEI 300、TZ/VFS、keymaster 相关实现内置编译，先补齐设备接口，再验证 secure world 调用链、TA 加载、密钥服务与 FBE。该阶段尚未完成编译或硬件验证，不预写任何 TEE/keymaster 成功结论。

**继续审计方向：**在独立离线构建树尝试源码编译并逐项记录 API/依赖阻断，不扰动当前可启动的 `#70` 树；任何后续候选均需独立构建、验证与真机授权，不把缺少驱动的节点用 `mknod` 伪装为可用 TEE。
