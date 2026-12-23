# T140 真机工程报告：T140L 首次捕获 HWC 的 libc fatal 原始行；诊断池耗尽，上行再次部分损坏

**记录日期：** 2026-12-22（UTC+8）。**性质：** 经 `flash-record.json` 记为 `authorized_by_user=true` 的独立一轮 T140 真机诊断运行，以及本报告对私有记录的只读离线核对。**结论：** T140 在 `#140` expanded-COW 内核上复用了 T139 的隔离 fresh-data 路线，并加入 **T140L：仅观测 native `writev`、按可执行文件名分类、内核生成 hex 上行的诊断探针**。真机再次以真实 `make_f2fs` 成功格式化 dm-12 的瞬态 RAM COW，随后挂载、加密初始化并推进到框架/显示服务。最大增量是 T140L **id 55**：在 20.971588–20.973840 s 取得 118/118 B 的用户态文本，包含 `libc` 的 `Fatal signal 6 (SIGABRT), code -1 (SI_QUEUE) in tid 117 (android.hardwar), pid 117 (android.hardwar).`。这是本项目首次在真机捕获指向 HWC 的原始 fatal 日志，比 init 在 22.749020 s 报告 `vendor.hwcomposer-2-1 (pid 117) received signal 6` 早约 **1.78 s**；它不是 panic 文本、Abort message 或调用栈，也没有给出内核发送者。T140L 的诊断预算随后被早期 vold 日志和 OMX 的 `copy_fault=data` 占满：实捕 34 行、22 个事件 ID，输出计费 4061/4096 B，仅余 35 B，后续 HWC Abort/backtrace 与 vold fatal 均未取得，不能据此推断其不存在或内容。上行再次损坏，声明 196573 B、CRC `92db277b`，但只有启发式 partial；旧 host 退出 0 仍只代表握手与 `LOG_END`。内核定时器在 **68.581915 s** 返回，主代理独立核验 recovery 后另行回滚，回读与写前 `#118` 基线逐字节相同。未修复 FBE、未解锁、未证到达桌面；所有原始镜像、ELF、捕获全文、十六进制/二进制负载及 marker 内容均不提交。

## English abstract

T140 is a new authorized one-shot hardware run combining the T139 transient-fresh-data route with `#140` (`Image.gz` SHA-256 `6d548b…f2074`), whose new T140L probe passively notes successful native `writev` calls from `hwc`, `omx`, `vold`, and crash-handler roles. It reproduced the real-device milestones: `FRESH_MKFS_BEGIN` at 6.863422 s, normal formatter exit at 9.628673 s, `init_user0` exit 0 at 14.776506 s, and keystore2 alive until shutdown SIGTERM at 23.167466 s. The probe yielded 34 lines and 22 event IDs: eight early vold events (ids 56–63), one HWC event (id 55), and thirteen OMX copy-failure notifications (ids 42–54). After decoding every hex fragment independently, all nine payload-bearing events matched `t140l-decoded.json`. Id 55 declared and delivered 118 bytes, with offsets 0 and 64, from the probe context `tgid=302 tid=302 exe=hwc`; the decoded libc line reports `Fatal signal 6 (SIGABRT), code -1 (SI_QUEUE)` for HWC tid/pid 117. It precedes init's receiver-side report for the same pid by about 1.78 s. This proves an original HWC-role user-space fatal message reached the observer; it does not identify the kernel sender, prove the abort reason, or provide an Abort message, backtrace, or vold causality. The separate 4096-byte diagnostic pool is exhausted: the observed generated messages total 4061 bytes including newlines, leaving 35 bytes. The thirteen `exe=omx ... copy_fault=data` records contain no user payload and are not fatal-text evidence. No `exe=crash` record survives in the partial. Independently, the ASCII uplink fails integrity: only 391613 of 393146 required hex characters are present, with an odd 515-character data line; the deficit is equivalent to three full 256-byte chunks minus three extra characters. The salvaged 195806 bytes are a reproducible heuristic, not an authenticated frame. The kernel timer returned at 68.581915 s and rollback matched the backup SHA-256 `a5b482…07cc2`.

## 1. 与 T139 的衔接、本轮增量与边界

- **T139 已发布的基准。** [T139 报告](68-t139-hardware-fresh-data-and-sigabrt-blockers.md)记录了在隔离 1 GiB RAM COW 内完成真机 `make_f2fs`、F2FS 挂载和 `init_user0`，keystore2 不再早崩；TEEI 仍 22/21，但 Keymaster 通道实际可用。系统随后出现 OMX、HWC、vold 的 signal 6，init 最终进入 `reboot,vold-failed`；T139 上行部分损坏，只有 init 对 HWC 的接收/终止报告，没有 HWC 自身原始 fatal 文本。本轮不改动、不追写该报告，只发布独立 T140 后续。
- **T140 保留与新增。** 保留 T139 的真实 formatter hook、expanded sparse `ram8` 仅由 dm-12 使用的 1 GiB COW、devnull 修复、只读 origin、自动回程与新身份/新 marker 纪律。新增的是 `#140` 内核中的 T140L 观测挂点；它不是 FBE、密钥、显示 HAL 或 vold 的功能修复。新身份是 **DAND140SIGKEY / T140**，不是把 T139 数据改名。T140 证据独立取得，原始文件与已消耗 marker 不复用。
- **本轮回答。** ① T139 的 fresh-data 成功是否为真机可重复现象？② 在 native `writev` 成功返回后旁路捕获，能否在 init 收割报告之前拿到 HWC 原始用户态 fatal 行？③ 捕获到了哪些其他角色的文本或故障，为什么没有后续 Abort/backtrace/vold fatal？④ 自动回程与恢复是否再次成立？⑤ 新一轮上行是否完整、哪些阴性不能使用？
- **严格不声称。** `Fatal signal 6` 是 libc 发出的 fatal 通知行，不等于内核 panic、完整 tombstone、Abort message 或 backtrace；其中 `SI_QUEUE` 是消息文本的一部分，不是 T136 那样的内核 sender 字段。探针的 `tgid/tid/exe` 是实际调用 `writev` 的分类上下文，不能与负载中报告的 HWC 目标 pid/tid 117 混为同一数字。`copy_fault` 是探针复制失败，不是已取得 OMX 错误文本，也不是 OMX 写入失败的证明。池耗尽后的“没有抓到”不能推成“设备没有产生”；同样，本轮未取得 vold 的晚期 fatal 文本主要受探针预算与取证限制，不能沿用早期 -67/-68 日志解释 22.975299 s 的 signal 6。

## 2. 新身份、内核、产物与记录

- **T140 内核哈希（本报告独立重算）。** 私有 `E:\9a\work\t137-analysis\t140-logdtee\artifacts\Image.gz` 为 11,580,199 B，SHA-256 `6d548b33e196d944b14b1855aab81ae05653fbcd65ffb63a08a490ddca8f2074`，等于 `flash-record.json` 的 `kernel_gz_sha256` 与构建清单。记录将其标为 `6.12.97 #140 SMP PREEMPT T140L probe`：expanded-COW 基线上增加 `fs/read_write.c` 的被动 logd `writev` tee；与 T139 `1a7015…d5221`、T138 panic-probe `eaef…d0fd2` 是不同产物。本报告未运行该内核、未发布 `.img`/ELF/ramdisk。

| 私有产物/记录 | 字节数 | SHA-256 或核对 |
|---|---:|---|
| `#140` T140L 内核 `Image.gz` | 11,580,199 | `6d548b33e196d944b14b1855aab81ae05653fbcd65ffb63a08a490ddca8f2074` |
| 真机短候选 `out/t140-logd-probe/t140-logd-probe-boot.img` | 11,747,328 | `a55ea115110d4df628fcd369bbac31598ca8683ab7297f408d266112f67258df` |
| 写前 64 MiB boot 备份 `pre-t140-boot.img` | 67,108,864 | `a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2` |
| 写后整分区回读 `post-write-t140-readback.img` | 67,108,864 | `73f91945651056fd67121320a82e912766f52499d0ab30ea30988e670326d176` |
| 回滚回读 `rollback-readback.img` | 67,108,864 | `a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2`；与写前逐字节相等 |
| 私有原始 ASCII 捕获 `uplink-ascii.txt` | 392,438 | `a9af5d81135e33c41b1a28c0a5befa993aae006d754a1e34bc74ee57360f5424`；不提交 |
| 启发式部分解码 `decoded-t140-partial.bin` | 195,806 | `3096e2876ae33c2af3c95a19639bdf72eb2f74f05c673aebc063b8bf0998c50c`；不提交全文 |
| T140L 已解码事件记录 `t140l-decoded.json` | 2,918 | `d4785764dbfac5e4a6dfce219241045c752a95965bcab24b436a5004efefc443`；受私有保管，本报告只摘脱敏行 |
| 主机跟踪 `host-trace.log` | 72,446 | `225865bec29d33efa26190be48567de1bff56b690e0e28f2e43c77ef595aa4e9`；只摘事件 |

`out/t140-logd-probe/pack-verified.json` 是上机前清单：`role=T140_LOGDTEE_FRESH_DATA_REAL_INIT_TIMER_candidate`、`protocol=T140`、`serial=DAND140SIGKEY`、`hardware_tested:false`、`fresh_mkfs_hook:true`、`panic_probe:false`、`timer_ms:60000`，预测写后整分区哈希 `73f919…d176`。其中 `tail_matches_before:false` 是短候选自身空尾段与完整备份尾段的单侧比较，不能解释成实际写入后尾段丢失；本报告对实际真实备份/回读的逐字节核对见第 5 节。清单与探针具体接线在硬件结果之前形成；真正是否上机、实际输出什么以第 6–8 节为准。

## 3. 授权、新一次性 marker 与单次握手

- **授权与持久消费。** `flash-record.json` 记 `round=T140`、`authorized_by_user=true`、`marker_existed_before=false`。本轮使用新的 `t140-host` 专用一次性 marker，而非 T139 的已消耗文件。主机脚本 `Invoke-T140Pair.ps1` 的实际字节只出现 `DAND140SIGKEY`/T140 身份，没有旧 DAND139 字面量；它以独占 `CreateNew` 建立输出/ marker，并以 `WriteThrough` 持久提交。实跟踪为 `marker_committed` 后仅一次 GO；运行后 `DAND140-SIGKEY.go.consumed` 仍存在、1 B，属已消耗保留状态。**marker 的字节内容、哈希、nonce 与私有跟踪全文不写入报告或 Git；永不复用。**
- **主机实际枚举与握手。** 本次解析到新 DAND140 接口实例，使用 **COM18**。同一会话收到有效 T140 READY、复核身份、提交 marker、唯一一次发送 GO、收到匹配 ACCEPT。stdout 为 `T140: accepted; consumed.`，配对退出码 0。

| 主机本地时间（UTC+8，由自跟踪 UTC 换算） | 事件 | 记录 |
|---|---|---|
| 23:49:40.762 | `session_start` | 等待新设备 |
| 23:49:59.449 | `reboot_sent_local` | `single_reboot=true`、`marker_existed_before=false` |
| 23:50:12.782 / .808 | 解析到 COM18；打开端口 | 各一次 |
| 23:50:12.841 / .900 | `ready_valid`；`identity_rechecked` | 各一次 |
| 23:50:12.930 / .937 | `marker_committed`；`go_sent_once` | 顺序固定，各一次 |
| 23:50:12.951 | `accept_valid` | 一次匹配接受 |
| 23:51:14.795 / .797 | 旧 host 记 `uplink_capture bytes=392438 complete=True elapsed_ms=61837`；`uplink_end_seen=True` | 只证明旧解析器收尾；**不证明长度/CRC完整** |

单次重启、单次 GO、单次 ACCEPT；未见第二次发送或 `RECOVER` 输入。主机与内核计时器不是同一时基，不把墙钟秒差当信号传播时间。与 T139 相同，旧 host 的 `complete=True` 只表示结束标志；第 4 节独立复算否定了完整性。

## 4. 上行完整性再次失败：三块等效缺口、畸形奇数行与启发式 partial

### 4.1 从原始 ASCII 字节独立复算

| 检查项 | 观测（本报告只读重算） |
|---|---|
| 私有原始捕获 | **392,438 B**，纯可打印 ASCII＋LF，无 CR/NUL/非 ASCII；767 个非空记录（末尾 LF 后为空段） |
| 继承帧界 | 首条 `T134 LOG_BEGIN 196573 92db277b`；末条 `T134 LOG_END 196573 92db277b`；头尾声明一致不等于负载完整 |
| 实际数据行 | **765 条**：763 条×512 字符、**1 条×515 字符**、1 条×442 字符；全部只含合法小写 hex，无不合法字符混入，但 515 行长度奇数，不能作为正常整块解码 |
| 声明应有布局 | 196,573 B ＝ 767×256 B ＋221 B；应为 **768 条**：767 条×512 hex ＋1 条×442 hex，共 767×512＋442＝**393,146 hex 字符** |
| 实捕总量 | 763×512＋515＋442＝**391,613 hex 字符**，比声明少 **1,533**，且全 hex 串为奇数长，不能全量 `bytes.fromhex` |
| 缺陷一 | 零基数据行索引 **268**（第 269 条数据行，含帧头为第 270 个非空记录）长度 515、奇数；取证 JSON 记录异常尾部位置邻近 `T105 fw-open-reply`，不能把该行当完整 256 B 试图拼回原值 |
| 缺陷二 | 相对应有布局，正常数据行数少 3 条：763 个正常整行＋1 个畸形槽＝764 个完整槽，而声明需 767 个完整槽＋尾行；还可把长度账写成“少 3 个 512 字符整块（−1536），畸形行反多 3 个 hex 字符（＋3）”，净 −1533 |

**准确量纲：** −1533 hex 字符即净少 766.5 B；完整性记录把它表述为 **三个整 256 B 块的等效缺口**（若单看 3 个缺失整块为 768 B，再计异常行比正常多出的 3 个 hex 字符）。实际被遗漏的逻辑块位置、内容及是否能在原始日志中一一对应为三条完整行均未被证明；不把它写成“只丢了 3.5 个已定位块”或声称知道丢失块里的任何文字。原声明 CRC `92db277b` 需要完整 196573 B 才能验证，本轮既无完整长度也无合法全量解码，所以 **CRC 未通过验证，原帧取证失败**；不能反推是内核算错 CRC。旧 host `host_old_parser_exit=0` 只是在坏块/缺块下识别了 `LOG_END`。

### 4.2 195806 B partial 的精确重建及用途限制

- `capture-integrity.json` 的 salvage 规则是：对异常数据行仅保留前 **514 个 hex 字符**（偶数，→257 B），其余行各自独立偶长解码后顺序拼接。本报告从原始 ASCII 独立重建，**与主代理保存的 `decoded-t140-partial.bin` 195806 B 逐字节相同**，SHA-256 `3096e2…8c50c`：异常行前 268 条正常行解码 68,608 B，＋启发式前缀257 B，＋其后 496 条解码 126,941 B（495 条正常整行126,720 B＋尾行221 B）＝195,806 B。
- partial 有 2,086 条非空解码行（按换行切分；含保留原日志的 TAB/空白），其中异常行截断附近存在坏数据。本报告定位：原始缺块位置未知；启发式257 B位于 partial 字节区间 `[68608,68865)`，覆盖或紧邻约 13.494–13.535 s 的 `checkpoint prepareCheckpoint`、`vdc Waited` 以及一条被拼接/截断影响的 `T105 fw-open-reply` 邻接文本。该区段不引用为事实，不据此解读 `fw-open-reply` 的返回或正常性。
- **本报告所有下面摘录的关键记录均由 intact 完整行解码**：T140 formatter/T119 位于启发式前缀之前；最早 T140L 事件 `id=63` 位于 partial 字节 72,643，晚于启发式区间；id55、init 的三个 signal 6、reboot 与 timer 也均在完整解码段。尽管如此，三块等效缺口仍可能删掉其他任意位置的正行或阴性，partial 不是完整原始日志，所有“未见某记录”都只能是幸存文本中未观察到。
- `t140l-decoded.json` 保存的是探针上行 hex 的离线解码结果（可打印字节以可见字符、定位控制字节以点表示），不是串口明文原文。本报告独立逐片解码幸存 T140L hex，9 个负载事件的 declared/captured、偏移、角色与 printable 均与 JSON 精确一致；id55 两片合起来为完整118 B。JSON 中为可读性显示的点不表示原始消息缺字；报告只引用其中的可打印英文消息，不复现原始私有负载/二进制头/整份 hex。

## 5. 仅写 boot 前缀、回读、自动返回与另行回滚

- **写入范围。** `remote_prefix_blocks=5736`、`block_bytes=2048` →只写 **11,747,328 B**；64 MiB boot 剩余 **55,361,536 B** 保持写前备份。保护分区摘要 `recovery=4d39e59f…4bd551`、`vbmeta=0038b749…76a606` 写前/恢复后记录一致；本报告只核对私有副本与记录，未接触手机分区。
- **独立哈希与字节比较。** 写后回读 `73f919…d176` 等于预测；其前11,747,328 B 的 SHA-256 为 `a55ea115110d4df628fcd369bbac31598ca8683ab7297f408d266112f67258df`，与实际候选一致；尾55,361,536 B 与写前备份逐字节相同，整文件哈希与设备记录相符。`reboot-trigger.json` 记 `image_sha256=a55e…fdf`、`prefixed_boot_sha256=73f9…176`，与实测一致。
- **回滚真实且精确。** `rollback-readback.img` 整文件67,108,864 B 与本报告读到的写前备份**逐字节相同**，不是仅同哈希声明；`rollback-record.json` 记 `restored_boot_sha256=pre_write_backup_sha256=a5b48238063d570676eeaa254198e017f6e2966a625920b45e4f7b66d2907cc2`、`exact_backup_match=true`、`staging_removed_on_phone=true`、`ro.bootmode=recovery`、电量93。新 DAND140 marker 保留在私有主机目录，已消耗不可重用。
- **自动部分与人工/主机恢复分开。** 本轮仍是 T133 内核定时器独立到点使设备回 recovery，主代理再用 ADB 核验并另行回滚 boot。不是 T139 候选在手机持久安装，也非 init 的 `reboot,vold-failed` 成功完成；RAM COW 新数据重启即失，回到 recovery 的是基线 boot。自动回程不等于自动恢复 boot，更不等于问题根因消失。

## 6. T140L：纯观测探针做什么、不能做什么

以下是该 `#140` 候选的交付/构建说明要点，用于正确解读真机记录；离线 QEMU 合成测试只证明探针逻辑，不当作真机事件。真机结果在第 7 节。

- **挂点与不改控。** 原生 `writev(2)` 内核 wrapper 先执行真实 `do_writev(...)` 保存返回值，再用 `t140l_note(vec,vlen,ret)` 旁路查看本次成功写出的前缀，最后返回原 `ret`。它不替代 logd、不重新执行写入、不修改返回码，也不把负载送回用户日志。它只覆盖 native `writev`；plain `write`、compat、其他发送路径可能漏观察，不能把探针未记录等同于进程没输出。
- **角色与身份。** 依据 `current->mm` 对应可执行文件的 basename 精确分类：HWC 为 `hwc`、OMX 为 `omx`、vold 为 `vold`、高优先 crash-handler 角色为 `crash`；`T140L` 行里的 `tgid/tid/exe` 是提交该次 `writev` 的探针上下文，不是内核信号发送者记录，也不直接等于 init 的服务 pid。读取至多1024 B、64 个 iovec 的成功前缀；`hwc/omx/vold` 按新行及关键词（如 fatal/abort/error/failed/denied 等）过滤，`crash` 全量优先保留。关键词/过滤可漏掉不匹配日志；日志负载本身可被程序改写或 iovec 失效，所以探针可能得到部分副本或 `copy_fault`。
- **有界且不泄露到串口的格式。** 成功消息以固定前缀的 `T140L id=… tgid=… tid=… exe=… len=… off=… hex=…` 输出，负载只以 hex 出现在私有内核上行；每个事件最多64 B/行，多条组成完整事件。复制失败只输出固定 `copy_fault=data|iov|short`，**不输出任何用户字节**。`copy_fault=data` 仅表示探针二次复制用户 iov 失败，不是原 `writev` 失败或目标崩溃的直接文本证据。
- **双池上限。** 高优先 `crash` 有独立12,288 B，普通 `hwc/omx/vold` 共用一个 **4,096 B 的 diag ASCII 预算**（按实际产生消息含 `T140L ` 前缀和换行计费，不含内核对时间戳），事件 ID 由63向下分配。诊断池用尽后探针停止发**诊断**消息，不因无空间而改写原 `writev`；高优先池是独立的。因而“后续没有 HWC/vold fatal”在这里首先意味着**观测预算已耗尽的审查盲区**，不是阴性诊断结果。

## 7. T140L 真机实捕：数量、id55 原始消息、早期 vold 与 OMX 复制失败

### 7.1 库存独立复算

幸存 partial 中 `T140L` 行恰为 **34 条**，覆盖连续 **22 个事件 ID：42…63**，没有其他格式的 T140L 行。34 条中：19 条属于8个 vold事件（ids56–63，有的172 B事件分3行），2条属于1个 HWC事件（id55），13条属于13个 OMX `copy_fault`事件（ids42–54，各一行）。9 个有 hex 负载的事件经逐片解码，声明的 `len`、实际拼接长度、偏移起止及 JSON `printable` 全部吻合。幸存 partial 中 `exe=crash` 记录为 **0**；不能由此断言 crash_dump/debuggerd 未运行、未用 native writev 或没有 Abort/backtrace——上行不完整，且后续诊断盲区也在。报告未把原始 hex、原始 liblog 二进制头或未清洗负载发布。

### 7.2 id55：完整118 B，HWC 角色 libc fatal 原始行首次在硬件取得

两个 T140L 原始事件行（hex 负载不在这里复贴）给出全部观测元数据：

| 字段 | 第一片 | 第二片 |
|---|---|---|
| 内核时间（s） | 20.971588 | 20.973840 |
| id / 探针上下文 | `id=55 tgid=302 tid=302 exe=hwc` | 同左 |
| 声明长度 `len` | 118 | 118 |
| 分片 `off` 与实际负载 | 0；64 B | 64；54 B（总118/118 B） |

对两片 hex 独立解码、按偏移拼接，去掉 liblog 二进制头后，可读的原始消息为：

```text
Fatal signal 6 (SIGABRT), code -1 (SI_QUEUE) in tid 117 (android.hardwar), pid 117 (android.hardwar).
```

- **它证明了什么。** 这是一条真正从真机 T140L `exe=hwc` 上下文取得、118 B 全量复制成功并可打印还原的**用户态 libc fatal 通知行**，而非 init 的二手状态摘要。消息点名 HWC 目标线程/进程117（线程名在日志中截为 `android.hardwar`），明示 SIGABRT、`code -1 (SI_QUEUE)`。同一轮的 init 随后在22.749020 s 才报告 `vendor.hwcomposer-2-1 (pid 117) received signal 6`；T140L 两片在20.971588/20.973840 s 已捕获该 fatal 行，首个时间比 init 报告早约 **1.777 s**。结合随后 init 以 signal 9 清理 SurfaceFlinger/zygote，这直接支持“HWC 自身发生致命异常并退出/被收割”的方向，而不再只有 vold 或 TEEI 的间接线索。
- **它没有证明什么。** `tgid=302 tid=302 exe=hwc` 是探针记录到写该消息的上下文；消息正文里的崩溃目标是 `tid=117/pid=117`，两者不应拼成“302 线程崩溃”或任意认定302就是信号发送者。`code -1 (SI_QUEUE)` 是 libc 文本报告的代码；它没有提供内核 `T136 sig` 的 sender/tgid/tid/code 原始元数据，不能仅凭该行确定谁调用 `tgkill`/`tgkill` 之前的 abort 调用路径，也不能把之前 T138 的 sender51 搬来。该行**不是 Abort message**，没有 `Abort message: …`、backtrace、调用栈偏移、fault address 或 tombstone；不能据此判定是断言失败、内存错误、图形/DRM/GPU/ION 或任何具体根因。它不证明 vold 或 OMX 崩溃与 HWC 存在已证因果，也不把 TEEI 22/21 从“计数存在但当前非首阻断”改回“已证根因”。

### 7.3 早期 vold：ids56–63 全是加密初始化早段日志，不是晚期崩溃文本

这8个事件均为 `tgid=181 tid=181 exe=vold`，每个声明的 raw 字节全部捕获、JSON 可打印解码与原始 hex 独立复算吻合。按时间/ID列出脱敏内容：

| ID | 内核捕获时间（s） | 完整负载长度 | 可打印语义（非再贴二进制头） |
|---:|---|---:|---|
| 63 | 13.592566–13.595010 | 85/85 B | `vold: keystore2 Keystore generateKey returned service specific error: -67` |
| 62 | 13.599321–13.605209 | 172/172 B | `vold: Failed to generate rollback-resistant key. This is expected if keystore doesn't support rollback resistance. Falling back to non-rollback-resistant key.` |
| 61 | 13.759319–13.761586 | 108/108 B | `incfs: IncFs_Features: failed to open features dir, assuming v1/none.: No such file or directory` |
| 60 | 13.828888–13.831174 | 88/88 B | `vold: keystore2 Keystore earlyBootEnded returned service specific error: -68` |
| 59 | 14.540584–14.542851 | 85/85 B | `generateKey returned service specific error: -67` |
| 58 | 14.545343–14.549862 | 172/172 B | 同62的 rollback-resistant fallback 警告 |
| 57 | 14.595490–14.597731 | 85/85 B | `generateKey returned service specific error: -67` |
| 56 | 14.600254–14.604739 | 172/172 B | 同62的 rollback-resistant fallback 警告 |

- 这8个事件合计负载1085 B，分19行输出；内容只是早期 Keymaster generateKey 的 `-67`（三次）、vold 明说按预期的 rollback-resistant fallback（三次）、`earlyBootEnded -68`（一次）和 incfs 特性目录缺失（一次）。它们与 T139 正常加密初始化的早段日志类型一致；`-67` 后仍有 fallback 与最终 `init_user0` 成功，不能把早期提示写成晚期致命原因。
- **最重要的是时间与内容边界。** 这些记录全部在13.59–14.605 s，不包含 vold 的 `Fatal signal`、`Abort message`、signal6或任何调用栈；init 报告的 vold 异常是另一时刻 **22.975299 s**、服务 pid37 的 `received signal 6`。探针可能后续 vold 致命日志被预算/过滤/传输遗漏，所以既不能用这些早期 `-67/-68` 解释晚期 vold 死因，也不能反过来声称 vold 晚期没有写任何 fatal。它仍是未证、需下一轮有预算地获取原始文本的问题。

### 7.4 OMX ids42–54：13条 `copy_fault=data`，没有可读负载

- 从 id54 到 id42 共13个单行事件，全部是 `T140L id=… tgid=394 tid=394 exe=omx copy_fault=data`，内核时间约 **21.516904–21.550387 s**。每行是探针固定的53 B ASCII通知（含换行，计入 diag）。`copy_fault=data` 表示探针在真实写调用返回后二次从用户数据复制失败，探针按设计不输出任何字节；因此这些不是“13条 OMX fatal”，没有证据证明每条原日志属于何种级别，也不能说13次 OMX 写入失败或据此解释后来 pid207 的 signal 6。它们唯一直接证明的是：此阶段 `exe=omx` 上下文有13次可计费探针事件，其负载均未被取得，并消耗了诊断预算。
- 这13条均早于 init 报告 `vendor.media.omx (pid 207) received signal 6` 的 **21.770023 s**，但“探针复制失败→OMX 后来终止”的因果没有证据，不能写已证因果。负载缺失可能源于并发改写/短生命周期 iovec 或其他兼容性，本报告不猜具体哪一原因；也不能把探针上下文的 tgid394、tid394当作 init 服务 pid207。

### 7.5 诊断池耗尽：由实捕输出独立复算，不是猜测

按探针编码说明，普通 `hwc/omx/vold` 共用硬上限4096 B，计费对象是实际生成的 `T140L …\n` 消息长度（不含内核另加的优先级和 uptime）。本报告仅把实捕34条脱敏 T140L 行去掉 printk 前缀后计数：

| 阶段（实际输出顺序） | 事件/行 | 本阶段计费（含换行） | 累计/4096 B |
|---|---:|---:|---:|
| 早段 vold ids63→56 | 8事件 / 19行 | 3,023 B | 3,023 B |
| HWC id55 | 1事件 / 2行（184＋165 B） | 349 B | 3,372 B |
| OMX ids54→42 | 13事件 / 13行（各53 B） | 689 B | **4,061 B** |
| 余量 |  |  | **35 B** |

4061≤4096，且余35 B连一条已实际出现的最小固定 `copy_fault` 行53 B也容不下；预算是消耗殆尽而非还剩大量空间。故 **id55 的原始 libc fatal 行发生在预算尚可时，被完整捕获；其后 HWC 可能继续产生的 `Abort message`/`backtrace`/其他 tombstone 文本，以及 vold 晚期的 fatal 文本，均没有输出到 T140L 上行**。不能把这些后续缺失解读成“这些进程没有产生相应日志”“已经取全栈”“Abort 原因是空”“只有 OMX 日志所以 OMX 是根因”或“vold 没有 fatal”。同时，上行 partial 还缺三块等效字节，可能影响与预算无关的记录；两重限制独立存在。幸存 T140L 中无 `exe=crash` 行，既不能推断高优先池已用、更不能宣称 crash_dump 已输出完整 Abort/backtrace；本报告没有这些文本。

## 8. 真机其余运行时间线：复现 fresh-data、新阻断与回程

以下为 partial 中完整解码的脱敏正证据。T140L 的私有 hex 已在第7节独立解码，不再复制原始行。

### 8.1 fresh-data 与加密初始化在 T140 再次真实成功

```text
<13>[    5.403055] T119: OK name=t119-userdata dm=12 sectors=230778847 ro_origin=1 table=259:9 1:8 N 8 usage=0/2097152 0
<13>[    5.404398] T119: READY snapshots=8 ram_mib=64 transient=1 userdata_ram=8 userdata_mib=1024
<6>[    6.834344] T133: KERNEL_RETURN armed timeout_ms=60000
<13>[    6.863422] T140: FRESH_MKFS_BEGIN target=userdata blocks=28847355 flags=-f -g android -O project_quota,extra_attr
<13>[    9.628673] T140: FRESH_MKFS_DONE pid=2 wait_ret=2 status=0 exited=1 code=0 signal=0
<13>[    9.629899] T140: FRESH_MKFS_OK starting_real_android_init_after_success
```

- dm-12 仍是只写 RAM COW 的1 GiB名义分区，T140的 `#140`内核含 T140L 但不改变这一映射或物理 userdata。真实 formatter 子进程 pid2 正常退出0，`BEGIN→DONE` **2.765251 s**，接着监督器才启动真实 init；T139 的 6.631571→9.480292 与本轮同阶段均成功，说明不是单次偶然或仅 QEMU。仍然不证明 1 GiB 容量足以到桌面，真实启动后的 dm-12 usage/耗尽情况未测。
- 早段 fsck 再次见 `Failed to get the device stat`/exit8（约13.389–13.390 s），随即 `F2FS-fs (dm-12): Mounted ... checkpoint version = 3e52dff5`、`__mount(...)=0: Success`；与前轮一样是非致命异常，根因未深查，不写成 fsck 全正常。
- 加密路径继续工作：`TEEI load requests=22 failed=21` 仍出现于13.713439 s，不能称 TEEI 已修；同时 `vdc ... init_user0` 的 pid87 于 **14.776506 s** exit status0。`T97 de-read ... encrypted=1 ... pre=ready io=none` 在14.643064 s，`T135K key_new tag=5 ... hwwrapped=0 size=64`、随后 `key_reuse tag=5`仍在幸存文本。keystore2 于12.800032 s 启动，幸存部分未观察到它早段收到 signal6；它在关机过程中才收到 init 的 SIGTERM：`init: Sending signal 15 to service 'keystore2' (pid 52)` 于23.134256 s，`Service 'keystore2' (pid 52) received signal 15` 于 **23.167466 s**，随后才是SIGKILL/cgroup清理。健康存活至有序关机是面对旧数据/旧密钥阻断的重复硬件正证据；幸存文本无 `Version mismatch`，但此阴性不作全帧统计。未解锁、未证明到达桌面。
- 启动后段继续到达显示/框架服务：`vendor.hwcomposer-2-1` 在19.998437 s 启动（pid117）；`surfaceflinger` 在20.148736 s 启动（pid141）；`vendor.media.omx` 在21.018720 s 启动（pid207）。接着发生下面的新异常。没有 boot completed、Launcher 可见或用户已解锁的证据；只可写“推进到框架/显示 HAL 阶段并出现运行期 fatal”。

### 8.2 init 报告的三个 signal 6、清理与 `reboot,vold-failed`

```text
<14>[   21.770023] init: Service 'vendor.media.omx' (pid 207) received signal 6
<14>[   22.749020] init: Service 'vendor.hwcomposer-2-1' (pid 117) received signal 6
<14>[   22.763614] init: Service 'surfaceflinger' (pid 141) received signal 9
<14>[   22.774414] init: Service 'zygote' (pid 101) received signal 9
<14>[   22.975299] init: Service 'vold' (pid 37) received signal 6
<11>[   22.980988] init: Service with 'reboot_on_failure' option failed, shutting down system.
<14>[   22.990852] init: Got shutdown_command 'reboot,vold-failed' Calling HandlePowerctlMessage()
<14>[   22.994726] init: Reboot start, reason: reboot,vold-failed, reboot_target: vold-failed
```

- **OMX**：21.770023 s init 报 pid207 SIG6（收回/终止状态），随后发送SIGKILL清cgroup；此前探针只有13条无内容 `copy_fault`，不能提供 OMX fatal原文或根因。与T139 pid218/21.604792为同类但独立运行的不同 pid/时刻。
- **HWC**：本轮 T140L id55直接取到HWC角色 libc `Fatal signal 6...tid/pid117` 原始行，init在22.749020 s才报服务pid117 signal6；约22.750432 s起init对其发signal9，随后22.753640向SurfaceFlinger pid141发signal9、22.763614确认SF收9；22.764681向zygote pid101发9、22.774414确认收9；zygote_secondary pid102亦收到9（约22.884640）。这使HWC自身致命异常的证据强于T139仅有init侧报告；但 fatal通知≠原因/调用栈/内核 sender，且不能因此断言硬件、GPU、DRM或TEEI具体哪一层出错。init发出的signal9是清理，不是这些进程自身SIGABRT。
- **vold**：`vdc volume abort_fuse`在22.783011 s 启动，vold在22.975299 s被init报告signal6，随后同秒 `volume abort_fuse Failed ... DEAD_OBJECT`，22.980988 init 的 reboot_on_failure 判定失败，22.990852 `reboot,vold-failed`。T140L早期-67/-68日志远早于该事件，不能解释；晚期vold fatal原文受预算耗尽未取，所以 vold是独立并发异常还是被框架/abort_fuse链次生触发仍未证。不能把 `received signal6` 的报告时刻当作精确信号送达，也没有sender/tid内核原字段。
- **TEEI/因果关系。** TEEI仍22/21，但本轮再次正常挂载、加密初始化至`init_user0` exit0，Keymaster通道大量`rc=0 ret=0x0`且keystore2活到关机；没有直接证据把新HWC原始fatal归因TEEI。OMX无文本、vold晚期文本缺席，二者因果更不能从缺失推断。本轮取得的硬增量是“HWC角色 libc原始fatal行已是真机观测事实”，不是“根因已经闭合”。未取得任何进程的完整 panic/FATAL调用栈、Abort message或backtrace；证据池与传输边界见第7节。

### 8.3 用户态关机、内核定时器自动回程与恢复

- `reboot,vold-failed`后init进入shutdown mode，向大量服务发SIGTERM/SIGKILL。幸存尾段仍见较晚的 `vdc volume abort_fuse` 清理超时/失败：约23.556888 s `DEAD_OBJECT`，23.560415 `vdc terminated by exit(25)`，23.561474调用`vdc volume shutdown`。这些属于已进入关机的次生清理失败，不另立为启动首因。
- T133在6.834344 s armed，最后一条幸存内核行是 `<0>[   68.581915] T133: KERNEL_RETURN timeout_ms=60000`；差值约61.747571 s，名义60 s加调度/关机期间延迟。之前仍有 `<4>[   31.717979] regulator: Not disabling unused regulators`，显示用户态关机尾声后内核尚在运行。`flash-record.json`记 `automatic_recovery.adb_seen_in_recovery_after_run=true`、`bootmode=recovery`、电池93；主机约本地23:51:14.795收尾、`elapsed_ms=61837`，记录注明约ACCEPT后61.837 s见LOG_END。旧host的结束标志不是CRC证书；这里的自动是**内核计时器安全回程**，不是 init `reboot,vold-failed` 已成功完成软重启。
- 主代理独立ADB看到recovery后，再实际回滚并回读；整文件与写前 `#118` 备份逐字节相同，`a5b482…07cc2`，recovery/vbmeta记录一致，暂存移除、DAND140 marker保留消耗。RAM COW中的临时fresh文件系统不持久保存，物理userdata未被本轮格式化，原基线恢复可验证。

## 9. 下一步最小可证伪诊断与重新授权门

1. **先把上行做成可认证帧，再解读任何缺行。** T139、T140连续两轮长上行均损坏，证明旧串口复制/帧方案不适合再承载扩展开机日志。下一轮应先使用真正独立验证长度、每个块边界、CRC、解码摘要的传输方案；本轮partial的三块等效缺口使即使探针没问题也不能保证完整捕获全部日志。原始调试hex负载会进一步膨胀，必须预算总线上带宽/日志预算，避免观测自身破坏取证。
2. **保留已经有效的T140L思路，但优先保后段关键文本。** 当前公共diag池被早期可预期vold日志与OMX copy_fault消耗4061B，HWC原始fatal虽幸运抓到，却无法保留随后Abort/backtrace/vold晚期文本。下一候选离线可改为按角色/阶段预留预算、覆盖旧早段的有界环形缓冲，或对真正fatal/abort消息给予更高保留优先级；必须继续有界、只读旁路、不修改原syscall、不把用户负载作格式串。需要新内核/新身份/新授权验证，不能改已消耗轮次的结果。
3. **针对HWC的最小证伪问题：从 libc通知走到真实 Abort原因。** 已有一条原始fatal证明pid/tid117确报告SIGABRT/SI_QUEUE且早于init收割；下一观测目标是在保留该通知的同时取得紧随其后的 `Abort message: …`、backtrace/调用栈或原生tombstone。拿到精确错误文本后，才能提出可单变量检验的显示/DRM/内存假设。仅凭“Fatal signal6”不足以宣判GPU/DRM/TEEI或特定库有错，也不能保证下个探针一定抓到：本轮无`exe=crash`正记录，路径是否走native writev/身份/预算都需完整验证。
4. **分别证伪OMX复制失败与vold晚期致死。** OMX `copy_fault=data` 无负载，不可拿来当错误内容；若保留该被动复制方案，应检查并降低用户iov失效竞态、确保有文本时才下结论。对vold需确保晚期诊断不被早期-67/-68占满预算，捕获其自身signal6前的原始崩溃文本，并与`abort_fuse`、zygote清理同一时基对齐以判断独立或次生。当前不能从缺席得出任何方向性结论。
5. **容量、超时、修复与授权各自另证。** 本轮再次只证明加密初始化与框架推进，不证明1 GiB够到桌面，也未测后段dm-12 usage耗尽/OOM/watchdog；不要盲延长timer，不在无证据下改FBE/HAL。任何T141+真机轮需重新获得用户授权、新协议/身份、新的一次性marker，不能复用DAND140、已消耗marker、nonce或旧轮日志；保留只读origin、备份、写后回读、独立内核timer和精确回滚。本报告与T140旧授权不构成下一轮授权。

## 10. 验收摘要

| 断言 | 证据等级 | 结论 |
|---|---|---|
| T140为新的授权运行、新身份/新一次性marker、单次握手 | `flash-record`、新主机脚本/产物静态核对、host trace、已消耗marker存在 | **成立**；marker内容/哈希不公开、不可复用；host exit0不证明上行CRC |
| formatter/mount/init_user0在T140真机再次成功 | partial中完整行正证据 | **成立**；6.863422→9.628673退出0，init_user0于14.776506 status0；keystore2活到关机SIGTERM；fsck早期exit8非致命 |
| T140L真机捕获到HWC原始fatal用户态消息 | id55两片完整118/118B独立解码与JSON相符 | **成立**：libc `Fatal signal6(SIGABRT),code-1(SI_QUEUE)`，文本目标tid/pid117；早于init22.749020约1.78s；探针上下文tgid/tid302不等同目标 |
| 已取得HWC Abort message/backtrace或根因/内核sender | T140L仅id55文本，无完整栈 | **未成立**；仅原始通知行，不提原因/调用栈，不把SI_QUEUE文本当sender元数据 |
| 后续HWC/vold fatal没有发生 | diag输出计费4061/4096余35；另有partial缺块 | **不能推断**；池耗尽使探测静默，可能产生但未输出；传输缺失也可能遮日志 |
| vold ids56–63是晚期崩溃原因 | 8事件仅13.59–14.605s早期-67/-68/fallback/incfs | **不成立/无证据**；不是vold fatal，不能解释22.975299 signal6；该信号独立或次生仍待原文 |
| OMX ids42–54是fatal文本或已证因果 | 13条固定copy_fault=data、无用户字节 | **无文本**；仅探针复制失败计数并耗池，不推断负载级别、根因或与pid207死亡的因果 |
| TEEI已修或已证本轮新首因 | TEEI仍22/21；加密初始化/通道实际成功；无TEEI→新fatal因果 | 计数仍在但非当前首阻断；新硬证据是HWC libc fatal，不能扩大成TEEI因果或全功能正常 |
| 到达桌面或完成FBE修复/持久重建 | 无boot completed/Launcher/解锁正证据，COW瞬态且基线回读一致 | **未证/未做**；仅推进到框架/HAL后遇运行期fatal |
| 上行完整CRC通过 | 392438B ASCII；391613/393146 hex，奇数515，净缺1533；partial仅启发式 | **不成立**；三整块等效缺口，原件CRC不可验，partial不是完整原帧 |
| 自动timer返回与真实回滚 | 6.834344 armed→68.581915 RETURN，ADB recovery/battery93，回读逐字节等于写前 | **成立**；自动为内核回recovery，随后另行精确回滚基线`a5b482…07cc2` |

**最终结论：** T140 是实质取证增量：fresh-data/加密初始化得到重复硬件支持，且 T140L 首次在真机从 HWC 角色取得完整的原始 libc fatal 通知行，时点早于 init 收割约1.78 s。该行仍不是调用栈或根因；诊断池耗尽的硬账、OMX无负载的复制失败、vold只有早期日志、以及再次部分损坏的上行，限定了全部可推断范围。下一步需要新授权、新身份与marker，并用完整可验证上行和有保留策略的纯观测探针，先取到 Abort message/backtrace、区分 vold 真正死因，再谈针对性修复。
