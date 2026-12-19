# Contributing to dandelion-6.12 / 参与贡献

Thank you for helping make Linux 6.12 on MediaTek MT6762G more useful, reproducible, and safe to continue. This guide is bilingual; you do not need to translate every historical note, but new or changed public-facing documentation should keep both languages accurate.

感谢你帮助把 MT6762G 上的 Linux 6.12 移植做得更可复现、更安全、更容易接手。本指南中英双语；不要求翻译全部历史实验日志，但新增或修改的对外文档应保持两种语言的技术事实一致。

---

## 中文

### 1. 先了解项目边界

当前已验证的是：**6.12 内核在特定 Redmi 9A / MT6762G 真机上完成内核初始化并进入 EL0，执行内存态最小诊断 init**。尚未验证 Android first-stage init、Android 框架、存储挂载、显示、音频、基带等完整功能。请不要在 issue、PR 或发布说明中把当前结果写成“Android 已启动”。

技术总览见 [`README.md`](README.md) 与 [`docs/17-bringup-report.md`](docs/17-bringup-report.md)；最细的中文原始实验记录见 [`docs/16-t32-ladder-fdt-fix.md`](docs/16-t32-ladder-fdt-fix.md)。

### 2. 硬件安全是第一位

任何真机写入前必须完整阅读 [`docs/15-flash-safety.md`](docs/15-flash-safety.md)。

- **不要向 `recovery` 刷未经验证的自制内核。** 历史事故中 boot 与 recovery 同时不可启动，最终只能走 MTK BROM 全盘格式化恢复。
- 只针对**你自己的测试设备**和明确获批的分区操作。维护者的 boot/recovery 哈希只用于其机器取证，不是给其他人的刷机授权。
- 一次只改一个变量；写前备份目标分区、计算 SHA-256、记录写前/写后哈希；写后读回匹配，并核对未改分区哈希不变。
- 只把实验镜像写到 `boot`，完成后恢复原备份；不要修改 `recovery`、`vbmeta`、`seccfg`、`lk`、分区表等，除非变更得到明确审查并有 BROM 救砖准备。
- **不要运行来源不明或未经审计的厂商 `init` 来“试一试”。** 已有 ramdisk 的 fstab 包含 `userdata`、`metadata`、`cache` 等可写挂载项，可能改变甚至清空测试机数据。用户态实验优先从只驻留内存、可自行校验的最小 initramfs 开始。
- CI 与普通 PR 不应自动刷写任何硬件。

### 3. 可以贡献的方向

无需真机也能贡献：

- 修复/收敛公开脚本的路径假设、依赖检查、错误提示、自动化测试与打包校验。
- 静态分析 ARM PMU、cpufreq/cpuidle、common clock、genpd、regulator 在本平台的探测与清理路径，提出可验证的最小补丁。
- 审阅 MT6765/MT6762G 的 DRM/DSI/panel、MMC、pinctrl、PMIC 等上游化方案；补充与具体源码行、配置、DT 节点对应的证据。
- 改进日志解码器、QEMU 回归、可复现构建与双语文档。

需要真机的贡献，请在自己的分支或 issue 中记录设备型号、SoC、原厂/当前内核与 recovery、测试前分区哈希、仅写 boot 的授权与恢复结果。**不要把他人的设备状态写成你的实测结果。**

### 4. 一个可验证的改动长什么样

优先提交**单一原因、可证伪、可回退**的改动。一个合格的内核/仪器结果至少应包含：

1. 源码基线、配置差异、编译器与版本、实际构建时间/版本串。
2. 镜像或 ELF 大小与 SHA-256，所用 `System.map` 或构建关联标识。
3. 真机或 QEMU 的原始可读日志与原始转储哈希；区分模拟器结果与硬件结果。
4. 观察事实、机制解释、尚未证实的假设分开写。负结果同样有价值，例如 T43 证明该 LK 忽略 `extra_cmdline`。
5. 如果改动了诊断仪器，要同时报告它对被观测对象的影响：是否写保留内存、是否改启动寄存器、是否关闭可选子系统。
6. 若结果推翻了文档中的旧结论，更新旧文档顶部时效提示，不要静默覆盖历史。

请不要把“应该能启动”“屏幕没变所以挂死”当作证据。本项目已多次证明启动早期屏幕、旧 pstore 记录、单纯镜像字符串都可能误导。

### 5. 开发与提交工作流

1. 从最新 `main` 创建主题分支，例如 `fix/pmu-probe-mt6762g` 或 `docs/bilingual-t45`。
2. 小步提交，提交信息建议采用 `area: concise reason`，例如 `xpart: preserve boot args in entry probe`、`docs: record T45 EL0 evidence`。
3. 不要把 `out/`、完整内核源码树、厂商固件、个人备份、大镜像或未公开参考材料提交进仓库；参考 `.gitignore`。
4. PR 描述请用中英双语给出：问题、改了什么、如何验证、真机影响与风险、未完成项。提交日志/测试输出可以是原始语言，但关键结论请双语列出。
5. **禁止提交令牌、Cookie、Authorization header、私钥、个人账号配置、设备序列号或未打码的私人日志。** 日志中的 Android 版本、随机哈希和公共内核消息可以保留，但要先审查。
6. 不要未经确认 force-push 共享分支或重写已发布历史。

### 6. 双语与格式约定

- 新的 README、报告、贡献指南、关键状态说明应同时包含中文和 English；技术数值、符号名、命令、哈希保持完全相同。
- 历史实验日志 `docs/16-…` 以中文原始记录为权威档案；发现错误时保留原始观察并加注明更正，同时更新双语报告中的当前结论。
- 原始日志引用放在代码块中，保留时间戳、大小写、空格与符号；翻译放在代码块外，不要翻译日志本身。
- 用相对链接指向仓库文件；不要依赖仅维护者本机存在的绝对路径作为公开可复现步骤。确需说明本机产物时明确标注“本地、未入库”。
- 代码保持最小改动；补丁遵循内核编码风格和现有 SPDX/许可；脚本应尽量给出用途、输入、前置条件，历史实验脚本要标明已知限制。

### 7. 运行检查

仓库没有统一的真机 CI。提交前至少做当前环境能做的静态检查：

```bash
# Python 脚本语法检查（示例）
python3 -m py_compile scripts/decode-bringup-ladder.py scripts/analyze-initcalls.py \
  scripts/install-bringup-ladder.py scripts/install-t40-trace.py \
  scripts/pack-boot-v2.py scripts/pack-miniuser-boot.py scripts/qemu-t39.py \
  scripts/rewrite-boot-main-cmdline.py scripts/append-boot-cmdline.py
# Shell 语法（本机有 bash 时）
bash -n scripts/build-t39.sh scripts/build-t40.sh scripts/build-t41.sh scripts/build-t42.sh
# 查看将要提交的内容
git diff --check
git status --short
```

真机验证必须遵守第 2 节并保留原始证据；QEMU PASS 必须注明是模拟器，不得替代真机声明。若没有条件运行某项检查，在 PR 中如实说明。

---

## English

### 1. Know the current boundary

What is verified today: **the 6.12 kernel completes kernel initialization on a specific Redmi 9A / MT6762G device, enters EL0, and runs a memory-only diagnostic init**. Android first-stage init, Android framework, storage mounting, display, audio, modem, and other full-system features are not yet validated. Never describe the current state as “Android boots”.

Start with [`README.md`](README.md) and the detailed [`docs/17-bringup-report.md`](docs/17-bringup-report.md). The most granular chronological laboratory record is the Chinese [`docs/16-t32-ladder-fdt-fix.md`](docs/16-t32-ladder-fdt-fix.md).

### 2. Hardware safety comes first

Read [`docs/15-flash-safety.md`](docs/15-flash-safety.md) in full before any hardware write (it is currently Chinese; the report and README summarize the rules in English).

- **Never flash an experimental kernel into `recovery`.** In a prior incident, both boot paths became unbootable and only a MediaTek BROM full-format recovery worked.
- Only operate on **your own test hardware**, only on explicitly approved partitions. The maintainer's partition hashes document one machine; they do not authorize anyone else to flash anything.
- Change one variable at a time. Back up the target partition before writing, record before/after SHA-256 values, read back the candidate prefix, and verify unrelated partitions stayed unchanged.
- For this bring-up, test only `boot` with explicit approval and restore the original backup afterwards. Do not modify `recovery`, `vbmeta`, `seccfg`, `lk`, or partition tables without explicit review and a BROM recovery plan.
- **Do not run unaudited vendor `init` merely to see what happens.** The stock dandelion ramdisk fstab includes writable `userdata`, `metadata`, and `cache`. Use a self-contained memory-only initramfs for early userspace experiments.
- CI and ordinary pull requests must never flash hardware automatically.

### 3. Useful contribution areas

Contributions that do not require hardware are welcome:

- Make published scripts more portable: path assumptions, dependency checks, error messages, tests, and packaging validation.
- Analyze ARM PMU, cpufreq/cpuidle, common clock, genpd, and regulator probe/cleanup paths on this platform and propose minimal testable fixes.
- Review mainline/upstream directions for MT6765/MT6762G DRM/DSI/panel, MMC, pinctrl, and PMIC support, with evidence tied to source lines, config symbols, and DT nodes.
- Improve trace decoding, QEMU regression, reproducible builds, and bilingual documentation.

For hardware work, record the exact device model, SoC, original/current kernel and recovery, pre-test partition hashes, explicit write scope, and restoration result on your own branch or issue. **Never present another maintainer's hardware result as your own measurement.**

### 4. What a verifiable change looks like

Prefer focused changes with one cause, a falsifiable claim, and a rollback path. A useful kernel/instrument result should include:

1. Source baseline, configuration delta, compiler and version, actual build timestamp or version string.
2. Image/ELF sizes and SHA-256 values, `System.map` identity or another build correlation.
3. Raw readable hardware or QEMU logs plus raw artifact hashes. Label emulator evidence separately from hardware evidence.
4. Keep observations, mechanism explanations, and unproven hypotheses distinct. Negative results matter: T43 proved that this LK ignores `extra_cmdline`.
5. If the instrumentation changed, report its observer effect: reserved-memory writes, boot registers touched, optional subsystems disabled, and any memory or power side effects.
6. If a result supersedes an older statement, add a dated correction near the old note instead of silently erasing history.

“It should boot” or “the screen did not change, therefore it hung” is not evidence. This project has already invalidated screen-only conclusions, stale pstore interpretations, and claims based only on kernel strings left in RAM.

### 5. Development and submission workflow

1. Branch from current `main`, for example `fix/pmu-probe-mt6762g` or `docs/bilingual-t45`.
2. Use small focused commits with an `area: concise reason` subject, such as `xpart: preserve boot args in entry probe` or `docs: record T45 EL0 evidence`.
3. Do not commit `out/`, full kernel source trees, vendor firmware, personal backups, large images, or undistributed reference material. Follow `.gitignore`.
4. In pull requests, describe in both Chinese and English: the problem, the change, validation performed, hardware impact/risk, and what remains unverified. Raw logs may stay in their original language, but summarize conclusions bilingually.
5. **Never commit tokens, cookies, authorization headers, private keys, account configuration, device serial numbers, or unredacted private logs.** Review generated logs before publishing.
6. Do not force-push shared branches or rewrite published history without explicit coordination.

### 6. Bilingual and formatting conventions

- New or revised public-facing documentation should provide both Chinese and English with identical numbers, symbol names, commands, and hashes.
- The historical Chinese notebook remains the archival laboratory record. Correct errors with dated annotations while keeping original observations; update current conclusions in the bilingual report too.
- Put raw log quotations in code blocks without translating timestamps, case, spacing, or symbols. Translate explanations outside the block.
- Use repository-relative links. Do not rely on maintainer-only absolute paths as public reproduction steps. Label local, uncommitted artifacts explicitly.
- Keep code changes minimal. Patches follow kernel style and SPDX/license requirements. Scripts should state purpose, inputs, and prerequisites; historical experiment scripts should carry known limitations.

### 7. Checks before submitting

There is no uniform hardware CI. At minimum run what your environment supports:

```bash
python3 -m py_compile scripts/decode-bringup-ladder.py scripts/analyze-initcalls.py \
  scripts/install-bringup-ladder.py scripts/install-t40-trace.py \
  scripts/pack-boot-v2.py scripts/pack-miniuser-boot.py scripts/qemu-t39.py \
  scripts/rewrite-boot-main-cmdline.py scripts/append-boot-cmdline.py
bash -n scripts/build-t39.sh scripts/build-t40.sh scripts/build-t41.sh scripts/build-t42.sh
git diff --check
git status --short
```

Hardware validation must follow section 2 and preserve raw evidence. A QEMU PASS is emulator evidence, not a hardware claim. If a check could not be run, state that plainly in the pull request.
