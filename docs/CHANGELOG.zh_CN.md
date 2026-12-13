<p align="right">
  <strong>简体中文</strong> · <a href="CHANGELOG.md">English</a>
</p>

# Changelog

> **由发布负责人维护：** 普通功能、应用和文档 PR 不修改本文件。创建发布 tag 前，
> 发布负责人检查已合并的用户可见变化，并与 `CHANGELOG.md` 同步更新。当前
> `Unreleased` 下的条目是下次发布的待核对内容，不是已经定稿的发布历史。

## Unreleased

## v0.9.0-passport-wn - 2026-12-13

- 今日趋势可用上、下键直接切换喂养方式。每小时用一根金色柱表示次数，灰色短线标出昨日同期次数，奶量差值紧跟在已确认奶量旁。
- 设置页每屏最多显示 9 项。标题旁的黄点表示有改动，长按 OK 键退出时再选择是否保存。调整日期和时间时，长按上、下键可连续快调。
- 喂奶明细可以删除单条记录。「撤销最近」会显示记录时间、方式和奶量，超过 10 分钟需要再次确认。
- 息屏满 1 分钟后自动回首页，未保存的修改会保留。白噪音继续播放，重新打开可查看剩余时间或停止播放。
- 优化亮屏时白噪音播放的流畅度。播放期间，记奶和防误记录提示音暂时静音，喂奶提醒仍按原设置响铃。

## v0.8.0-passport-wn - 2026-12-12

- 首页按提醒开关分别突出下次倒计时或距上次喂奶的时间，显示日期、当前时间、宝宝年龄和今日次数。预填奶量与已确认奶量分开标注。
- 防误记录期间，再按刚才记奶的键可核对这笔记录，补填奶量后按OK键确认，不会重复记一笔。
- 「今日」和「七日」可对比昨日或前七日同期。累计曲线下方显示各时段的次数，图表和列表共用喂养方式筛选。记录充足时显示预计范围，仅供了解习惯，不改变提醒。
- 喂养方式、首页按键和奶量预填可分别设置。瓶喂可按近期记录预填，适用的配方奶可按龄预填。可查看按龄参考和近期习惯，确认后使用近期喂奶间隔安排提醒。
- 可调节记录提示音音量、屏幕亮度和息屏时间。省电模式会降低亮度上限并缩短亮屏时间，关闭后恢复手动设置。

## v0.7.0-passport-wn - 2026-12-12

- 首页三个按键都能短按记奶，默认上键记母乳亲喂，中键和下键记配方奶粉。在「设置 → 宝宝与记录」可分别指定喂养方式。母乳亲喂不带入奶量。
- 一级菜单新增「白噪音」。可定时播放 15、30、45 或 60 分钟，熄屏后继续播放，播放中可调音量。退出、到时或喂奶提醒触发时停止。
- 自动校时收到手机当地时间后直接保存，无需再次确认。设置未修改或调回原值时直接返回，有未保存的改动才询问。
- 修正快捷记录的默认值标记，避免白噪音到时松开中键又重新播放。

## v0.6.0-passport-wn - 2026-12-11

- 一级菜单新增「数据管理」。用手机连接临时热点，可在网页新增、筛选、编辑和删除喂奶记录，查看 JSON 接口，或检查 `.wnbak` 后合并导入。
- 首页长按上键进入「七日」。在图表里长按上下键切周，短按上下键选日，按中键看当天的小时趋势，再按中键看记录。首页长按下键直达今日趋势。设备记录列表每页显示 6 笔。
- 设置页提供「保存设置」，退出时可保存或放弃修改。「设备校时」支持用手机获取当地时间。关闭喂奶提醒后，首页突出距上次喂奶的时间和奶量。
- 设备和网页统一同秒记录排序，记满后保留原有记录。单改时间会保留确认状态，编辑时保护未保存的改动。回拨时钟后，较晚的记录重新生效时会更新提醒排程。
- 在兼容分区上仅更新应用可保留 v0.1.0 的记录和设置。网页支持检查并导入旧 `.wnbak`，合并时保留本机记录和确认状态，默认跳过同秒待核对项。

## v0.5.0-passport-wn - 2026-12-08

- 新设备默认使用配方奶粉并开启喂奶提醒。首次校时后引导填写出生时间，保存前核对完整年月日及时分。
- 菜单和设置改为单行显示，在当前设置页长按中键即可进入保存选项。奶粉冲调设置简化为用水温度与适用指南。
- 喂奶明细可整笔确认已填内容。列表用空心圆点提示需要核对的记录，实心圆点表示已确认，颜色标记是否手动修改。

## v0.4.0-passport-wn - 2026-12-07

- 首页在开启提醒时突出倒计时，关闭提醒时突出上次喂奶。设置分为「宝宝与记录」「提醒」「设备与数据」。保存出生时间后，首页年龄立即更新。
- 明细中可以分别确认喂养方式和实际喝入量。今日记录和七日趋势分别汇总已确认与待确认的奶量。
- 息屏后到点会循环播放四音铃声。第一次按中键停铃，松开后再按才记一笔。按龄提醒跨过年龄阶段时仍按原定时间响铃，新记录可用备用间隔排定。
- 从 v0.2.0 或 v0.3.0 按兼容的分区布局仅更新应用时，保留原有记录和基础设置。旧记录的奶量显示为待确认。新 `.wnbak` 备份保存确认状态，仍支持导入旧格式。

## v0.3.0-passport-wn - 2026-12-07

- 出生时间、喂养方式、常用奶量、提醒和奶粉冲调统一在「设置」中管理。
- 喂养参考随出生时间和当前喂养方式更新。适用的通用单次奶量可自动带入记录，实际喝入量可在明细补填。
- 从 v0.2.0 按相同分区布局只更新应用可保留喂奶记录。原先按自定义方案安排提醒时，升级后在「间隔计算」重选一次。

## v0.2.0-passport-wn - 2026-12-07

- 出生时间可以填到分钟。首页显示宝宝已出生的时间，满 24 小时显示日龄，满月后显示月龄。首周配方奶参考按出生后经过的时间切换阶段。
- 一键保存喂奶时间、默认方式和奶量。手动更正并保存后，明细显示最后修改时间。列表用黄点表示尚未手动修改，用绿点表示已更正并保存。
- 防误记录拦下重复按键时播放一高一低两声短音。
- 从旧版升级后，首次启动清空旧版喂奶记录和设置。新版备份可保存每笔的最后修改时间。

## v0.1.0-passport-wn - 2026-12-07

- 发布喂奶助手首版。短按中键记下喂奶时间，奶量和喂养方式可稍后补填。设备本地最多保存 1,024 笔，支持每日明细、七日趋势和时段分布。
- 首页显示今日次数、下次提醒倒计时和上次喂奶。默认开启一分钟防误记录，显示再次记录前的剩余秒数，拦截时播放短低音。防误记录和记录提示音可在设置中调整。
- 设备通电且已校时时，提醒可在息屏后响铃，按中键确认。设置支持浅黄和暗黑主题。
- 可按出生日期自动计算月龄。喂养参考区分通用内容和已核对方案，适用的奶粉方案经核对后才显示冲调用水温度。
- 支持手机对时，通过临时密码热点导出和导入喂奶记录。可撤销最近一笔，或在设置确认后清空记录。
- 首次安装可从 `0x0` 刷写已校验的合并固件。已有喂奶助手且分区布局一致时，可只更新 `0x10000` 应用分区以保留记录和设置。

## v0.2.0-passport-td - 2026-12-07

- 在设置中新增「清空记录」。确认页显示待删除笔数，默认选中「取消」。
- 将「撤销最近一笔」移到「记录选项」首项。短按中键可先查看该笔时间，再确认撤销。
- 修复设置页按键。上下键选择条目，短按中键切换当前数值、保存设置或进入清空确认。

## v0.1.0-passport-td - 2026-12-07

- 发布适用于 FoloToy AI Passport 的胎动助手首个 GitHub 固件版本，作者为 lydanne。时间戳精确到秒，设备在本机保留最近 4,096 笔记录，断电后仍可查阅。
- 提供今日分析、七日趋势、小时分布与逐笔明细。下小时参考按过去同一时段有录入的日期计算均值。
- 支持粉亮与暗黑主题、提示音音量与静音以及背光亮度调整。设置在关机重启后保留，按住中键 1.5 秒可直接回首页。
- 支持通过临时免密码 Wi-Fi 热点同步手机时间，以及导出和导入记录。空闲时屏幕自动调暗并息屏，日常使用时蓝牙保持关闭。
- 提供可从 `0x0` 刷写的合并固件。分区布局兼容的升级可只写 `0x10000` 应用分区，保留已有数据。

## 上游开发记录

- 加入厂家为优特利 520mAh 电芯生成的 80 字节 CW2017 profile，并实现内容与更新标志检查、写入后校验、规定的重启时序以及有上限的 SOC 就绪等待。

- 扩充环境引导文档：新增乐鑫 Git 服务镜像（`git.espressif.com.cn`）作为中国大陆首选线路，覆盖 ESP-IDF v5.5.3 及其子模块；补充子模块长等待/超时处理、原地修复，以及 `esp32-wifi-lib` 等大仓的按钉死 commit 浅取；提示按仓库残留的 Jihulab `insteadOf` 旧配置；并把官方离线 release 压缩包加入兜底方案（经验来自 `esp-mosaico/esp-mosaico-vibe`）。

- 按功能域整理文档并采用双入口：根目录 `AGENTS.md` 变为薄路由（只保留硬约束与任务路由），详细的 AI 开发工作流下沉到 `docs/development/ai-guide.md`，`agent-guide.md` 并入其中。为 `docs/development/` 增加二级分区（`engineering/`、`ci/`、`release/`），把 `plays/` 应用档案与 `experiences/` 移入带专属 README 的 `docs/reference/` 参考区；删除 `docs/software-design/`（空脚手架）；把 `assets/{fonts,images,music}/README` 三个叶子 README 并入 `assets/` README；把 `project-completion` 的六个子文档压平为单文件；并把每个目录统一为单一 README，消除所有 `INDEX` 文件与一处重复经验索引。所有交叉引用与文献链接已更新；未丢弃任何内容。

- 删除位于 `0x700000` 的旧 app/test 分区，以及相关的 bootloader、校验和
  文档要求；固定的 `cardid` 保护分区及其 CI 校验保持不变。
- 规定多应用发布的 Release 标题约定：tag 按 `v<版本>-<应用名>`（如 `v0.1.0-voice-keychain`）命名，让 Release 标题同时带版本与应用名；发布成功后核对标题，保证一眼扫 Release 列表就能区分是哪个应用。
- 新增发布后收尾流程：`issue-suggestions` skill 用于把用户反馈作为 issue 提交到上游项目；`experience-pr` skill 用于把可复用的开发经验作为文档 PR 提交；新增 `docs/experiences/` 目录保存单条经验文件；并配套 `project-completion`、`file-issues` 与经验索引文档。
- 精简仓库根目录：将 GitHub 可识别的社区治理文档迁入 `.github/`，将变更记录迁入 `docs/`，同步全部引用，并在仓库检查中加入根目录文档白名单。
- 全仓库文档语言规范：所有维护中的 Markdown 默认 `.md` 文件使用英文，简体中文使用配对的 `.zh_CN.md`，双方提供语言切换；静态检查会阻止缺失配对、缺失切换链接或英文默认页混入中文正文。
- AI 开发流程一期：精简按任务加载的上下文入口，统一本地/CI 验证脚本，新增 PR 自动构建与模板，并提交依赖锁文件以提高构建可复现性。
- PR 审查修复：GitHub Actions 固定到完整 commit SHA，构建与发布 job 按最小权限拆分，同步 checkout 关闭凭证持久化；补充 Feature Request / Usage Question issue 表单；启用并修正私密安全报告兜底说明；清理 README 路径、CI 触发条件与历史分支描述漂移。
- 语言规范变更：commit 标题、PR 标题与 body 由"默认中文"改为**使用英文**（`docs/contribution/commit-and-pr.md` 更新）；中文写作规范（全角标点）适用范围剔除 PR/MR 描述（`doc-conventions.md` 更新）。
- CI 构建改造：`build-firmware.yml` 显式传入 `SDKCONFIG_DEFAULTS=sdkconfig.defaults` 再 `idf.py build`，由 defaults 启用自定义分区表（`CONFIG_PARTITION_TABLE_CUSTOM=y`，文件名为 `partitions.csv`）；`CONFIG_ESPTOOLPY_HEADER_FLASHSIZE_UPDATE` 改为 `n`，再用 `idf.py merge-bin -o build/FoloToy-AI-Passport-full.bin` 合并可直刷完整固件；产物精简为仅 full.bin；`actions/cache` 升级到 v5 以消除 GitHub Actions Node.js 20 弃用警告；CI 文档同步更新。
- 合并上游 PR #6（wireless-low-power-demos）以解决 PR #4 冲突：引入无线/低功耗 demo（`main/demo_wifi.c`、`demo_ble.c`、`demo_radio.c`、`demo_low_power.c`）、`partitions.csv`（NVS/PHY/3 MB factory-app 分区）、`main/CMakeLists.txt`/`main.c`/`demo.h`/`sdkconfig.defaults` 更新；同步硬件指南的 Wi-Fi/BLE/低功耗章节；README 能力契约表补充 Wi-Fi/Bluetooth LE/Low power 三项（中英双语）。
- 提交规范补充：`docs/contribution/commit-and-pr.md` 明确 PR 标题与 commit 标题使用相同的 Conventional Commit 格式和英文祈使句，不用名词短语当标题。
- CI 与文档清理：`sync-main.yml` 移除 `test_mode` 残留模板注释；`docs/development/coding-conventions.md` 将「Redis TTL」条目泛化为「缓存组件」条目（当前固件无 TTL 约束需求，消除从模板带入的无关约定）。
- 补充通用规范（借鉴 Shinku）：`docs/contribution/doc-conventions.md` 新增中文全角标点规范（正文 `，`；`（`）`，代码/命令/路径保留英文原样）、凭证不入仓规范（token/密钥/私钥绝不入仓，提交前 git diff 扫描敏感前缀）、文件删除安全规范（删除走系统回收站，不用 rm -rf/git clean -fd）。
- 代码注释规范强化：`docs/development/coding-conventions.md` 补充完善注释要求——函数说明（用途/参数/返回值/副作用/线程上下文/内存所有权/初始化顺序）、变量说明（语义/取值范围/生命周期/同步要求）、逻辑注释（状态机/时序/寄存器/魔数依据），覆盖范围宁多勿少，中文注释保留英文技术术语。
- 文档去 AI 化：`docs/README.md` / `docs/README.zh_CN.md` 移除 AI 专属章节（Entry point、Source-of-truth、提需求格式、BSP 边界、Runtime invariants、验收交付格式、构建命令），README 只保留给人看的项目介绍、硬件能力契约、demo 案例与项目结构；构建命令章节删除（与 `docs/development/build-and-test.md` 重复）。
- 新增 `docs/development/agent-guide.md`：集中承载"AI 如何在本仓库工作"（上下文建立顺序、事实来源优先级、提需求格式、BSP 边界、运行时规则、交付格式），并链接 build-and-test 与硬件指南，不重复构建命令与验收矩阵。
- 同步更新索引：`AGENTS.md` 规则索引新增 agent-guide 条目；`docs/INDEX.md` 与 `docs/development/README.md` 新增 agent-guide 索引行。
- 文档补充：`docs/fork-guide.md` 说明「为什么根目录不放置 README」——根目录 README 预留给 fork 开发者自行放置（上游留空），fork 后可将自己的内容写入根目录 `README.md` 介绍 fork 后的项目；GitHub 显示优先级（根 README > docs/README.md）契合该预留意图。
- 分支合并：创建 `main-update` 分支（基于与上游一致的 main），将 `feature/repo-structure`、`ci/build-firmware`、`ci/sync-main` 三个分支合并进来，统一 docs 结构（CI 文档归入 `docs/development/`，workflow 文件随 ci 分支引入 `.github/workflows/`）；解决 development/software-design README 的 add/add 冲突。
- 合并后审查修复：`docs/INDEX.md` 补充 CI 文档索引；`docs/fork-guide.md` 修正 workflow 引用为 `.github/workflows/sync-main.yml`；`docs/README` 双语项目结构块补充 `.github/workflows/` 与 CI 文档说明。
- ci 分支 CI 文档路径调整：`ci/build-firmware` 的 `docs/software-design/CI-build-and-release.md` 与 `ci/sync-main` 的 `docs/software-design/CI-sync-main.md` 均移入各分支的 `docs/development/`（CI 属工程规范）；`docs/software-design/README.md` 保留为软件设计索引；feature 分支的 software-design 索引同步更新引用。
- fork 补充文档目录迁移：`assets/docs/` 移至 `docs/assets/`（文档素材归入 docs/ 更合理），新增 `docs/assets/.gitkeep` 空目录占位；同步更新 AGENTS.md / INDEX / doc-conventions / fork-guide 的路径引用。
- 文档结构调整：根目录不再放 README——上游英文 README 移入 `docs/README.md`、中文移入 `docs/README.zh_CN.md`（GitHub 从 docs/ 识别主 README）；原 `docs/README.md` 根总索引更名为 `docs/INDEX.md`；同步更新 AGENTS.md / CONTRIBUTING / SUPPORT / fork-guide / doc-conventions 的路径引用。
- 初始化项目文档：新增 `AGENTS.md`、`CLAUDE.md` 和 `CHANGELOG.md`。
- 仓库结构规整：上游英文 `README.md` 更名为 `README.en_US.md`，保留 `README.zh_CN.md`。
- 新增目录骨架：`docs/`（software-design / hardware-design）、`assets/`（fonts / images / music，各含 `README.md`）、`skills/`。
- 将上游硬件开发指南归位到 `docs/hardware-design/AI_HARDWARE_DEVELOPMENT_GUIDE.md`。
- 文档规范：子目录 readme 统一为大写 `README.md`；补充 fork 用户约定（main 只动根 README）。
- 扩展 fork 用户约定：`main` 分支允许修改根目录 `README.md` 和 `assets/docs/`（README 不足以说明项目时存放补充文档与素材）。
- 新增 `assets/docs/` 目录约定：上游 main 只保留空目录 `.gitkeep`，内容文件仅存在于 fork；使用方法规范写入 AGENTS.md「给 fork 用户」约定。
- CI 文档迁移：`docs/software-design/CI.md` 从本分支移除，迁至 `ci/build-firmware` 分支并改名为 `docs/software-design/CI-build-and-release.md`。
- 补充 `main` 分支策略说明：解释 `main` 保持干净的两大原因（与上游同步无冲突 + 多小项目按分支整理）；例外——执意 main 开发需停用 CI 自动同步；提醒 fork 用户默认 action 关闭需手动启用（此条为整个 CI 的通用要求，统一写入 AGENTS.md）。
- 文档拆分：将 `AGENTS.md` 按主题拆为公共文档——新增 `docs/contribution/`（doc-conventions.md、commit-and-pr.md）与 `docs/development/`（build-and-test.md、coding-conventions.md），新增 `docs/fork-guide.md`；`AGENTS.md` 精简为简介 + 项目概述 + 必读文档索引。
- 同步更新索引：`docs/software-design/README.md`、`README.en_US.md` / `README.zh_CN.md` 的 `docs/` 目录说明。
- 参考 cindy 仓库文档组织完善索引：新增 `docs/README.md` 根总索引；AGENTS.md 规则索引按触发场景改写（附触发条件）；`docs/contribution/` 与 `docs/development/` 的 README 补充收录标准。
- 引入社区治理文档（参照 cindy 改写，放仓库根目录）：新增 `CONTRIBUTING.md` / `.zh_CN.md`（贡献指南，针对 ESP-IDF/AI agent/fork 场景改写）、`CODE_OF_CONDUCT.md` / `.zh_CN.md`（贡献者公约）、`SECURITY.md` / `.zh_CN.md`（安全报告流程）、`SUPPORT.md` / `.zh_CN.md`（支持渠道）；AGENTS.md 与 docs/README.md 同步引用。
