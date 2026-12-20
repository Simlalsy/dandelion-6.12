# T61p 真机报告 · 全只读根去 nosuid 后 vendor 自检通过、Android 守护进程启动；15 秒诊断窗口与可写设备节点缺口

**T61p 是受控真实 init 诊断迄今最大的实机执行进展：真实 enforcing init 在受控 inner PID/mount namespaces 中走到更多 init/late-init/early-fs/fs action，vendor boringssl 32/64 自检与系统 boringssl 32/64 自检实际退出 0，vendor modprobe 真正执行到内核模块加载检查，prng_seeder、logd、lmkd 等 Android 守护进程实际启动并创建 socket，vold 进入启动/early-fs 路径。** 这直接验证了 T61m/T61n 的根因判断：把所有五个真实只读根分区统一去掉 `MS_NOSUID` 后，T61n 的 vendor 域转拒绝消失，boringssl `reboot_on_failure` 不再触发 shutdown；T61m `iS01`/T61n 静默的失败链已被绕过。

**但它仍不是完整 Android 启动，也没有证明稳定常驻。** 真实 init 最后可见业务日志约 7.15 s；约 19.692 s 父诊断按 15 s 监控窗口 raw kill SIGKILL，却因 enforcing 只读边界不能杀内核域中的真实 init；父以 `prctl` 编码 `iK0d`（kill 返回 errno 13）并 REAP_SKIP，外层最终自身 exit_group0，约 21.700391 s 触发 `Attempted to kill init exitcode0`、`Comm: iK0d` 的预期诊断 panic 收束并清除易失策略。**这是窗口到期/父无法收回 inner，不是 inner 自行退出 0、cleanup 成功或稳定常驻。** 无 zygote/SurfaceFlinger/bootanim 实际启动成功日志；modprobe 执行的 MTK 厂商 4.19 模块与 6.12 KMI/module 结构不匹配、未加载，ueventd 标签、cgroup、vold/dm 仍有多项真实权限/环境缺口，不能写全绿。

## 一、里程碑与根因修复一页总览

| 项目 | T61p 真机结果 | 严格解释/边界 |
|---|---|---|
| 本轮改了什么 | 基线 T61n + 新独立宏 `T61_READONLY_SUID_ROOTS`：五个真实只读根 system/vendor/product/system_ext/odm 的挂载 flags 统一为 `MS_RDONLY\|MS_NODEV\|MS_NOATIME`，均不带 `MS_NOSUID` | 仅真实只读挂载标志调整以允许域转；不是把真实分区改为可写，不是修改策略或绕过 SELinux enforcing |
| vendor 域转是否改善 | T61n 的 init→vendor_modprobe、init→vendor_boringssl_self_test `nosuid_transition`/bounded 拒绝不再出现；modprobe 真执行，vendor boringssl32/64 status0 | 直接证明全只读根去 nosuid 修复生效；不能外推所有服务/域都无问题，日志仍有其他 AVC/权限缺口 |
| vendor modprobe 是否成功 | 二进制正常执行到内核模块加载，内核报 `.gnu.linkonce.this_module section size must match … struct module size`；service status1、0.076 s、非致命/不触发 shutdown | MTK 厂商 4.19 模块与 6.12 KMI/module 结构不兼容，模块未加载；不是缺执行权限，也不是驱动可用 |
| boringssl 自检 | vendor 32 pid19 status0 0.178 s、vendor 64 pid20 status0 0.104 s；系统 32 pid26 status0 0.126 s、系统 64 pid31 status0 0.074 s | 四个自检实际成功退出0；vendor自检不再因nosuid失败，没有 boringssl-self-check-failed shutdown。成功的是自检程序，不是 zygote/UI 或整个 Android |
| Android 守护启动 | prng_seeder、logd、lmkd 实际启动并创建相应 socket；servicemanager/hwservicemanager/vndservicemanager、volte_md_status、vold 出现 starting | logd 有实际 auditd 启动/配置读取日志；lmkd 启动后 pid22退出0不证明就绪；starting 仅启动请求，未证 servicemanager 等注册成功、vold就绪或服务稳定 |
| 执行到哪些 init 阶段 | 真实 enforcing init 继续 init、late-init、early-fs、fs 等 action；处理 init.usb.rc、vendor init.mt6765.rc 等；wait_for_coldboot_done 见 `ro.cold_boot_done already set` | 比 T61n 最远到 vendor early-init 更进一步；仍有 cgroup/taskprofile/设备节点失败，不写所有 action 成功，更非完整开机 |
| 如何结束 | 约19.692 s 父超时 kill被audit拒；父comm `iK0d`，REAP_SKIP；outer自身exit_group0/预期panic约21.700391 s；最终回recovery保留T61p boot | 不是inner退出0/HOLD成功/cleanup成功；无法断言inner内部具体阻塞点或服务已稳定。父受enforcing拒杀及后续kmsg/capability拒绝是诊断边界，不是新崩溃原因 |
| 是否完整 Android/常驻 | **否。** 无zygote/SurfaceFlinger/bootanim实际启动成功证据；真实init仍在受控inner PIDNS，非全局PID1 handoff | 不写Android已启动、UI已点亮、已稳定常驻或已自动恢复；下一步仅列延长窗口/设备节点/cgroup/vold dm/模块兼容方向，不预写结果 |

## 二、T61p 代码范围、产物与真机取证

| 项目 | 证据/摘要 |
|---|---|
| 实现提交 | `7b14c42e227208e1e70a955feb3c5f91ffec4b20`，仅 `scripts/user-storage-init.c` +9/-2行，新增独立宏 `T61_READONLY_SUID_ROOTS`，基于 T61n；已合入 `main=4813a214100415cd3ca2f366a06d92416aa26561` |
| 五个真实只读根 | `t61_mount_one` 对所有 index 的 system/vendor/product/system_ext/odm 统一 flags `MS_RDONLY\|MS_NODEV\|MS_NOATIME`，去 `MS_NOSUID`；真机直接读数 `T61P: ROOTS ro=1 nodev=1 nosuid=0 noexec=0 mounts=5` |
| ext4 data 只读语义 | ext4 data 以 `noload`、loop 只读、`AUTOCLEAR` 方式打开，不写底层；exploded `apex_payload.img` 路径也使用同 flags（本机实际为 flattened bind布局）；仅真实只读挂载标志变化，不改真实分区内容或策略 |
| 保留的基座 | T61n 私有 child-ns RO printk guard、T61m outer comm编码/vendor rc只读预览、T61l DEVPTY、SELinuxFS真实策略enforcing、外层超时/回收诊断全部保留 |
| 新 ELF | 55,304 B；SHA-256 `166e176225efae67fce2d795f487597a4cfa1bb196f5becfcc0db16304c61743` |
| 新 gzip ramdisk | 20,595 B；SHA-256 `77fb3726656ed077701cb067381593f845b7684c6107fb6a3725c6faec3f7d69` |
| 新 boot 候选 | 11,358,208 B（5546 blocks）；SHA-256 `5fe8982208d748a1c6427f8697c2094fe3cbccb6d450903b6c3d0a5625ec572a` |
| 离线验证 | 通用 boot verifier 11 PASS；QEMU 官方四组+fake 回归 PASS；旧产物哈希保持。离线仅验证构建/编码/fixture，真机结果以下列独立原始console为准 |
| 真机写入 | 完整分区预测=实际回读 `0ea58b475b3e1efdb86e8b5b6ed957034e803f963b51a001dd21e2c3116e3ec6`；仅受控测试boot流程，保留T61p boot；`recovery`/`vbmeta`原基线（recovery `4d39…bd551`、vbmeta `0038…a606`）不变 |
| 重启与回退观察 | 18:45:57.350+08重启，约2.3 s断开；有界轮询直到305.6 s才见recovery，期间无中间观察，**不能确定进入recovery的具体时刻或是否有人工协助**；最终uptime约6.77 s、ro.bootmode recovery、ro.bootreason reboot_longkey、pstore空 |
| 私有原始取证 | 私有 expdb 快照20,971,520 B；SHA-256 `b113b20a1cd8b3932ea5c796f5d289c1d2ae3cfbd26f282f88ec5ec07ee13eb8`。新console 101,450 B、1195行；SHA-256 `0e9e345bc14f74412d29c3cf0af055bbd5c6552b8f848a8f0d3b2c540e0ca4a5`；不发布原始日志/二进制/序列/UUID/厂商rc或fstab全文 |
| validator 与读法 | 通用validator exit1缺 `HOLD pid1`，**非PASS**；结论来自原始日志实际逐项读取、内核audit/panic comm与公开脱敏标记，不把outer自身预期panic或exit_group0写成inner正常退出/cleanup成功 |

## 三、真实 enforcing init 前置成功链再次重现

| 顺序 | 真机读数/日志摘要 | 意义 |
|---|---|---|
| 全根策略 | `T61P: ROOTS ro=1 nodev=1 nosuid=0 noexec=0 mounts=5`；T61K mode/`T61L: DEVPTY mount=0 ptmx=0 open=10`；`T61N: PRINTK_GUARD open=10 write=8 bind=0 ro=0 probe=-30 active=1` | 五根实际只读且nosuid=0、私有PTY已开、printk guard active；基座与本轮单一改动相符 |
| 策略/第二stage | 真实预置策略接受、全局enforcing、`init second stage started!` | T61k/T61l/T61n 的enforcing域转链再次成立；不是关闭enforcing换来的服务启动 |
| bootstrap | 真实bootstrap linkerconfig与apexd-bootstrap status0成功链、flattened APEX绑定重现 | 先前早期服务成功证据保留，非回填旧日志 |
| 普通动态引擎 | 普通linkerconfig `generated`、`update_linker_config succeeded`（149 ms） | T61l私有PTY让真实普通动态服务引擎继续可用，为后续vendor服务/自检执行奠基 |
| guard 后续可见性 | T61n私有RO printk guard active，T61m/T61n建立的完整后续日志通道保留 | 本轮可见vendor服务失败/成功细节与超时audit；不改真实全局printk、不屏蔽信号 |

## 四、T61n 根因的直接修复证据：vendor 自检由被拒变为实际执行

### 4.1 vendor modprobe：不再 Permission denied，二进制真正跑进内核模块检查

- init 日志：`starting service 'exec 2 (/vendor/bin/modprobe -a -d /vendor/lib/modules mt6357-accdet.ko)'...`。
- T61n 的 `init: cannot execv('/vendor/bin/modprobe') … Permission denied`、init→`vendor_modprobe` 的 `nosuid_transition`/bounded 拒绝本轮消失。
- 实际进入加载后，内核报：`module mt6357_accdet: .gnu.linkonce.this_module section size must match the kernel's built struct module size at run time`。
- init 记 service pid16：`exited with status1 oneshot service took0.076000 seconds in background`，随后进程组清理成功。
- 结论：modprobe **正常 exec/真正执行到向内核请求加载模块**，不是被 nosuid/SELinux域转拦在启动前；但 MTK 厂商 4.19 模块与当前 ACK 6.12 KMI/`struct module` 运行时不兼容，模块未加载。
- status1 是**非致命**的 oneshot 失败，不触发 reboot_on_failure；不得写 `mt6357-accdet.ko` 已加载、音频/驱动正常或 vendor 模块全可用。

### 4.2 vendor boringssl32/64：真实成功退出0，shutdown/SIGHUP 链不再触发

| 服务 | T61n 历史 | T61p 实机结果 |
|---|---|---|
| `boringssl_self_test32_vendor` | `cannot execv('/vendor/bin/boringssl_self_test32') Permission denied`，nosuid_transition被拒、status127，带reboot_on_failure导致shutdown→SIGHUP | init实际 `starting service 'boringssl_self_test32_vendor'...`；SVC_EXEC pid19 uid0 gid0 context default；**exited with status0 waiting took0.178000 seconds**，清理成功 |
| `boringssl_self_test64_vendor` | T61n被vendor nosuid边界阻止的同类vendor自检路径 | 本轮实际启动，pid20；**exited with status0 waiting took0.104000 seconds**，清理成功 |
| 结果链 | `Service with 'reboot_on_failure' option failed, shutting down system.`、`reboot,boringssl-self-check-failed`、Reboot ending→nested SIGHUP→T61m iS01 | 两vendor自检status0后**没有** boringssl-self-check-failed/shutdown请求；之后真实init继续到 `wait_for_coldboot_done`，记录 `ro.cold_boot_done already set`。本轮最终由外层超时诊断收束，不是boringssl失败触发 |

- vendor自检成功后，cgroup/Keychord `/dev/input` missing等warning仍出现但非致命，未阻止后续服务与系统自检。
- 不能把vendor自检成功写成zygote/zygote_secondary、SurfaceFlinger、boot animation或UI成功；无这些实际启动成功证据。

### 4.3 系统 boringssl 自检也实际成功

| 系统自检服务 | 真机结果 |
|---|---|
| `boringssl_self_test32` | pid26；status0；took 0.126 s；进程组清理成功 |
| `boringssl_self_test64` | pid31；status0；took 0.074 s；进程组清理成功 |

系统自检与vendor自检合计四个实际退出0；这证明真实init能继续拉起并等待更深的服务，不等于所有守护/服务均已健康或常驻。

## 五、Android 守护进程与更深 init action：实际成功和仅 starting 严格分开

| 服务/动作 | 当轮实机证据 | 可以写到什么程度 |
|---|---|---|
| prng_seeder | init实际 `starting service 'prng_seeder'...`，创建 `/dev/socket/prng_seeder`，mode666、user/group1092成功 | 实际启动/创建socket；非仅尝试 |
| logd | init实际启动；创建 `/dev/socket/logd` mode666 user1036 group1036；另创建 `logdr` mode666、`logdw` mode222；实际日志 `logd.auditd: start`；logd加载来自system_ext/vendor/system的bug_map与denial metadata | 实际启动且有早期初始化行为；不写整个日志系统/审计链全部健康、无更多问题 |
| lmkd | `starting service 'lmkd'...`，创建 `/dev/socket/lmkd` mode660 uid1000 gid1000；随后日志pid22 `exited with status0` | 进程实际起过、socket已创建且退出0；**不证明已常驻或内存管理就绪**，本轮结束仍无法确认其稳定状态 |
| servicemanager | 日志出现 starting/启动请求 | 仅starting证据；未证服务成功注册、可用或binder全链通过，不推断挂掉原因 |
| hwservicemanager / vndservicemanager | 各自出现 starting/启动请求 | 同上，仅启动尝试/请求，不写成功常驻或所有HAL就绪 |
| volte_md_status | 日志列 starting | 未证成功/稳定，不因去nosuid就外推该vendor服务全通 |
| vold | 实际出现 starting；真实init进入early-fs并启动vold、继续fs等动作 | 启动请求/路径已走得更远；后续有LOOP_GET_STATUS64/DM_DEV_STATUS/逻辑分区错误，未证vold就绪、解密/挂载成功或服务稳定 |
| init actions/import | 真实init继续执行 init、late-init、early-fs、fs 等action；处理init.usb.rc、vendor init.mt6765.rc等init动作 | 比T61n更深的实际执行证据；失败action/未执行项也存在，不能写全部action/hardware ready |
| cgroup/taskprofile | 许多libprocessgroup/taskprofile失败，如 `Failed to open /dev/cpuset/system-background/tasks` 等No such file/ENOENT；多写入失败 | 环境/权限缺口真实影响服务配置，不是零问题；不将启动成功等同task profile/cgroup全部设置成功 |
| zygote/UI | 未见zygote、SurfaceFlinger、bootanim实际启动成功日志 | **不得外推**完整Android框架/显示/开机动画已启动；本阶段仍只是受控诊断inner取得迄今最大执行进展 |

## 六、enforcing 未关闭：权限、设备节点和控制组缺口仍然真实

| 类别 | 真实拒绝/失败证据 | 解释与非致命边界 |
|---|---|---|
| ueventd zero_device 标签/所有权 | `/dev/zero` 无法relabel为`zero_device`/chown Permission denied；audit denied `relabelfrom`/`setattr`，scontext ueventd、tcontext tmpfs chr_file、permissive0 | 私有RAM设备节点标签/所有权仍不完整；本轮ueventd仍完成冷启动，实际日志 `Coldboot took 0.386 seconds`。写完成不等于标签全对或零AVC，也不意味所有设备节点可写 |
| vendor volte bind | vendor volte三条bind仍因 `mounton` 被enforcing拒，`mount() failed: Permission denied` | 本轮去vendorroot NOSUID只解决域转，不等于允许任意vendor bind覆盖；不写volte mount或服务成功 |
| cgroup/权限环境 | init action里copy `/dev/cpuset`等失败；vendor_init写 `/dev/cpuset/.../cpus`失败并audit denied create tmpfs父device；`/dev/blkio`权重写入失败；多libprocessgroup/taskprofile No such/ENOENT或Permission denied | 可归为控制组控制器/设备节点可写性与权限环境缺口，影响task profile等后续Android服务；不是单靠去nosuid可全解，也不能因为非直接致命就写一切正常 |
| 属性/设备/KEYCHORD | `/system/etc/prop.default`缺失ENOENT；Keychord `/dev/input` missing等warnings | 日志可见但非本轮直接shutdown致命点；不推断所有属性/输入设备已可用或该文件损坏原因未查清 |
| 外层取证边界 | enforcing保持；超时父SIGKILL被拒，后续audit kernel域写`/dev/kmsg`拒、`sys_admin` capability21拒 | 诊断工具不能越过enforcing清场/取日志；结论取原始console、audit、panic comm。报告不把父权限不足写成新内核崩溃根因，真实init内部具体阻塞点仍未知 |

## 七、15 秒窗口如何结束：iK0d、REAP_SKIP、外层预期 panic 与易失策略清除

| 时间/对象 | 真机证据 | 严格含义 |
|---|---|---|
| 最后可见业务日志约7.15 s | init日志继续到vold新启动后的错误，再到约19.699 s前无更多init业务输出；期间仅安静不能断言内部具体阻塞位置 | 无法把vold某一行直接定为init阻塞根因；也无证据服务已稳定常驻 |
| vold早期错误 | `vold: Failed to LOOP_GET_STATUS64 /dev/block/loop4/0/2/3/1: Permission denied`（原始日志顺序4,0,2,3,1）；`libfs_mgr unknown flag resize`；`vold: DM_DEV_STATUS failed for system: No such device or address`；`could not find logical partition system: No such device or address` | vold实际启动但loop/device-mapper/逻辑分区环境未就绪或权限不足，不能写vold成功初始化、system逻辑分区已验证或DM映射已创建。仅列真实观测，不武断全部由单一原因造成 |
| 约19.692 s 父超时 | 父按15 s监控窗口raw kill SIGKILL pid116（inner真实init）；没有先成功cleanup | 诊断窗口结束，不是inner自行崩溃或退出0 |
| audit拒绝杀init | audit1400 `denied { sigkill } for pid=1 comm=init scontext=u:r:kernel:s0 tcontext=u:r:init:s0 tclass=process permissive=0` | init处于内核域，外层诊断父即使在各自受控环境也不能在enforcing下Sigkill它；这是父回收边界，不证明设备硬件看门狗失效或init稳定 |
| 父comm iK0d | wait/kill编码iK：raw kill返回errno 0x0d=13（EACCES/EPERM），外层comm `iK0d`；随后走REAP_SKIP | 不得把等待回收路径写成成功wait/确认inner正常退出；编码T61m机制在负路径也提供实际证据 |
| 约19.699 s及后续audit | 父/相关诊断被audit记scontext kernel写`/dev/kmsg`拒、`sys_admin` capability21拒 | enforcing持续到本轮末尾；父未绕过权限，也不发布原始日志/设备标识 |
| outer收束约21.700391 s | 外层最终exit_group0，内核 `Attempted to kill init exitcode0`，panic `Comm: iK0d`；outer自身预期panic结束，复位清除本次易失enforcing策略 | **不是inner退出0、不是已证稳定常驻、不是成功HOLD/cleanup全0。** 最终设备回原厂recovery可操作，boot仍T61p、recovery/vbmeta原基线；不声称已再次正常启动Android |

## 八、意义、未解问题与下一步方向

- **意义：** T61p把T61m/T61n的SIGHUP根因判断变成可验证修复。只读根去nosuid后，vendor modprobe从exec被拒变成真正执行到模块KMI检查；vendor boringssl32/64从status127/reboot_on_failure变成实际status0；真实init继续到更多Android核心守护启动与late-init/fs，系统自检也退出0。这是迄今实际执行服务最多、最深、最有说服力的受控enforcing真机诊断阶段。
- **修复范围要精确：** 本轮只改真实只读分区挂载flags（去NOSUID、仍RDONLY/NODEV/NOATIME）并保留先前私有命名空间基座；没有改真实预置SELinux策略为宽松、没有关闭enforcing、没有将真实data分区变为可写、没有解除所有权限/bind限制。
- **进展不等于完成：** vendor模块仍因4.19→6.12 KMI不兼容未加载；ueventd zero_device标签/chown与cgroup/blkio权限/控制器缺口真实存在；volte bind仍被拒；vold loop/DM/逻辑分区错误未解决；servicemanager/hwservicemanager/vndservicemanager/vold等仅starting或有早期错误，未证全就绪；无zygote/SF/bootanim/UI成功，无完整Android启动、全局PID1接管或稳定常驻。
- **下一步仅方向，不预写结果：** 延长观测窗口，避免15 s超时过早结束或改善非侵入式留证；完善私有设备节点与ueventd标签/所有权；补齐cgroup控制器、可写tasks/weights及task profile环境；完善vold的loop/device-mapper/逻辑分区/只读挂载环境；评估兼容模块来源或KMI结构方案（不绕过验证）。尚待后续独立实验/真机授权验证。

## 九、脱敏真机读数索引：便于逐项复核，不替代原始摘要

以下只列公开安全的短标记/字段；没有完整 raw console、二进制、序列号、UUID、厂商rc/fstab全文或私有路径。每项语义、边界与限制见前文对应章节。

**执行基座与早期链（公开短标记）**

- `T61P: ROOTS ro=1 nodev=1 nosuid=0 noexec=0 mounts=5`：五根标志读数。
- `T61L: DEVPTY mount=0 ptmx=0 open=10`：私有PTY先前基座保留。
- `T61N: PRINTK_GUARD open=10 write=8 bind=0 ro=0 probe=-30 active=1`：私有RO guard仍active。
- enforcing真实策略、`init second stage started!`：域转和第二stage实际发生。
- bootstrap linkerconfig/apexd-bootstrap成功status0、APEX bindings：早期服务链再次重现。
- 普通linkerconfig `generated`/`update_linker_config succeeded` 149 ms：真实普通动态引擎继续成功。
- `wait_for_coldboot_done`：`ro.cold_boot_done already set`，在vendor自检成功后继续。

**vendor 与系统执行结果（日志字段，不是完整原文）**

- modprobe启动请求：`exec 2`运行 `/vendor/bin/modprobe -a -d /vendor/lib/modules mt6357-accdet.ko`。
- 本轮无T61n同路径 `cannot execv('/vendor/bin/modprobe') … Permission denied`。
- 内核模块错误：`module mt6357_accdet: .gnu.linkonce.this_module section size must match …`，KMI/模块结构不匹配。
- modprobe service pid16：`exited with status1 oneshot service took0.076000 seconds in background`；清组成功、非fatal。
- `boringssl_self_test32_vendor`：pid19、SVC_EXEC、uid0/gid0/context default；`status0 waiting took0.178000 seconds`。
- `boringssl_self_test64_vendor`：pid20；`status0 waiting took0.104000 seconds`。
- vendor boringssl失败导致的 `boringssl-self-check-failed` shutdown/SIGHUP本轮未再触发。
- `boringssl_self_test32`：系统自检pid26、status0、took0.126 s；清组成功。
- `boringssl_self_test64`：系统自检pid31、status0、took0.074 s；清组成功。
- 四自检均真实status0只证明这些程序成功，不证明zygote/SF/bootanim/UI或整个Android成功。

**Android 守护与服务路径（日志字段，不推定全部就绪）**

- `prng_seeder`：实际启动，`/dev/socket/prng_seeder` mode666 user/group1092创建。
- `logd`：实际启动，`/dev/socket/logd` mode666 uid1036 gid1036；`logdr` mode666、`logdw` mode222。
- `logd.auditd: start`；logd加载system_ext/vendor/system bug_map与denial metadata。
- `lmkd`：实际启动，`/dev/socket/lmkd` mode660 uid1000 gid1000；随后pid22 `exited with status0`，就绪未证。
- `servicemanager`：实际starting记录；成功注册/可用未证。
- `hwservicemanager`：实际starting记录；成功注册/可用未证。
- `vndservicemanager`：实际starting记录；成功注册/可用未证。
- `volte_md_status`：列starting；未证成功或稳定。
- `vold`：实际starting；进入early-fs/启动vold及后续fs动作；就绪未证。
- 真实init执行init、late-init、early-fs、fs等更多actions，涉及init.usb.rc、vendor init.mt6765.rc等。
- 无zygote/SurfaceFlinger/bootanim实际启动成功日志；不得外推完整启动。

**没有全绿：enforcing 与环境缺口（公开审计字段）**

- ueventd `/dev/zero` zero_device标签/chown仍被拒；audit relabelfrom/setattr denied、tmpfs上下文、permissive0。
- 本轮ueventd仍 `Coldboot took 0.386 seconds`：完成冷启动不等于标签/所有权都正确。
- vendor volte三条bind仍 `mount() failed: Permission denied`，mounton拒绝，不能写挂载成功。
- libprocessgroup/taskprofile多失败，例如 `/dev/cpuset/system-background/tasks` No such file/ENOENT。
- init actions/copy `/dev/cpuset` 等遇失败；vendor_init写cpus有audit denied create/tmpfs父device。
- `/dev/blkio`权重等写入失败，cgroup控制器/权限环境仍缺。
- `/system/etc/prop.default`缺失ENOENT；Keychord `/dev/input` missing等warning非直接fatal。
- 这些是真实部分失败/环境缺口，不能写零AVC、所有vendor服务健康或所有系统服务就绪。

**诊断收束与严格证据边界（公开短标记/字段）**

- 最后可见init业务日志约7.15 s；其后到19.699 s前无更多init业务输出，具体内部阻塞点未知。
- vold：`Failed to LOOP_GET_STATUS64 /dev/block/loop4/0/2/3/1: Permission denied`（日志顺序4,0,2,3,1）。
- `libfs_mgr unknown flag resize`；`DM_DEV_STATUS failed for system: No such device or address`；cannot find logical partition system同errno。
- 约19.692 s父按15 s窗口向真实init pid116发raw SIGKILL；未先成功cleanup。
- audit1400拒sigkill：kernel域父→init域目标，tclass process、permissive0。
- 父raw kill返回errno 0x0d=13，prctl comm `iK0d`；随后REAP_SKIP，不是成功回收。
- 后续kernel域写`/dev/kmsg`拒、`sys_admin` capability21拒：父诊断权限边界持续。
- outer最终exit_group0，约21.700391 s `Attempted to kill init exitcode0`、`Comm: iK0d`；是外层自身预期panic。
- validator exit1缺HOLD非PASS；无成功cleanup/HOLD证据，不写inner退出0或稳定常驻；复位清除易失enforcing，保留T61p boot，recovery/vbmeta原基线不变。

**结论：T61p在真实enforcing与受控inner PIDNS下，五只读根统一去nosuid后首次使vendor boringssl32/64与系统boringssl32/64实际退出0，使vendor modprobe真正执行而过不了KMI/struct module检查，并启动prng_seeder、logd、lmkd等Android守护进程；这是重大实机进展。最终由外层15秒诊断超时、父SIGKILL被enforcing拒（iK0d/REAP_SKIP）、outer自身exit0/预期panic收束，并非inner正常退出或已稳定。仍有真实标签/cgroup/vold/模块兼容缺口，未启动zygote/UI，不是完整Android启动。**
