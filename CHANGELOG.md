# 更新记录

## v0.4.0 — 2026-12-03

### 品牌升级与全栈底层更名（StellarPet 层级 1 + 层级 2）

- 项目正式更名为 **StellarPet**（原 *QtDesktopPet*），同步将私有开发仓与公开主仓迁移至 `Ysm-04/StellarPet-Dev` 与 `Ysm-04/StellarPet`，更新仓库简介、Topics 与全部文档索引。
- **全栈底层标识切换**：CMake 工程与四端可执行文件全面更名为 `StellarPet.exe`、`StellarPetBridge.exe`、`StellarPetCharacterStudio.exe`、`StellarPetCharacterTool.exe`；本地 Named Pipe 更新为 `StellarPet.AgentStatus.v1`、单实例锁更新为 `Make.StellarPet.SingleInstance`、日志更新为 `StellarPet.log`、安装器脚本与安装包名更新为 `installer/StellarPet.iss` / `StellarPet-0.4.0-windows-x64-setup.exe`，4 款扩展角色包同步重命名为 `StellarPet-Character-*-1.0.0.zip` 并更新内部签名与校验。
- **自动无损迁旧与旧残留清理**：
  - 新增 `LegacyDataMigrator`，首次启动时若新 `%LOCALAPPDATA%\StellarPet\StellarPet` 为空且存在旧 `QtDesktopPet` 目录，自动只读无损复制所有 JSON 配置（含 Windows DPAPI 加密 API Key）、长期记忆、聊天记录、用户导入角色与自定义音效，并保留旧目录作底本；
  - `StartupManager` 与安装器自动接管旧自启键 `Run\QtDesktopPet` 并清理旧键；
  - `AgentHookManager` 自动识别本机 Codex / Antigravity `hooks.json` 与 DSH `cordis.patch.yml` 中遗留的 `QtDesktopPetBridge.exe` 与 `qt-desktop-pet-status` 旧项，并在「修复路径 / 解除接入」时在同一 `.bak` 备份事务中彻底替换清除。
- **DSH（DeepSeek Harness）一键接入、路径修复与解除接入**：设置页正式补齐 DSH 一键接入流程（与 Codex、Antigravity 对齐），自动探测 Profile（支持 `DSH_HOME` 及多 Profile 选择）、按标准百分号编码生成含中文/空格路径的 `file:///` URL，支持 YAML 1.2 跨行引号折行读取并通过无损块级补丁器保留原有注释与第三方补丁（解除接入清理为空时自动写回 `[]`），并在 CMake 构建目录自动同步 `dsh-cordis-plugin.js` 方便本地手测；同时修复 `Invoke-StaticChecks.ps1` 在多文件改动下的双管道读取死锁问题。
- **外部 Agent 暂停态独立、点击切回窗口与深化陪伴联动**：
  - 新增独立 `AgentState::Paused`（「已暂停」）规范态：解决 Codex `Interrupt`、DSH 取消/`blocked`/拒绝授权及 `--packet-stdin` 下 `turn_pause` 误报为「待确认」的问题，安静释放思考态与惊叹号角标；并同步增加 CMake 插件源文件依赖目标，确保修改 `.js` 即可增量同步到构建目录；
  - 修复 Antigravity `Stop` 取消事件伴随 `context canceled` 非空错误或 `fullyIdle=false` 时的漏判与卡顿问题，将 Antigravity 思考阶段软超时收紧至 `60s`，支持右键手动「标记为已暂停」，并完善客户端彻底退出时的 `hostPids` 自动收敛（排除 `codex-windows-sandbox-service` 等后台守护进程、精准识别 MSIX 版 Codex 主窗口 `ChatGPT.exe`，确认退出后立即收起胶囊）；
  - 新增 `AgentWindowActivator` 与两级窗口/托盘唤醒：修复胶囊双击冲突（`190ms` 消抖），支持任意状态下切回可见窗口，并在客户端隐藏于托盘或尚未启动时通过单实例 EXE / Windows `shell:AppsFolder` 主动唤起或打开客户端（并新增设置页与胶囊右键「常驻显示已接入胶囊」可选开关，默认按需浮现）；新增右键 **「框选截图并切回此 Agent」**（复制剪贴板、唤醒窗口并校验前台 `HWND` 与修饰键安全后自动模拟 `Ctrl+V` 粘贴，同时保留剪贴板备份）；
  - 详情展示单轮工具步数与耗时、多 Agent 并行全部收工弹出汇总战报，并在外部 Agent 忙碌期间暂缓久坐关怀、待任务结束后顺带温柔提醒；新增 `ChatBubble` 多屏 `availableGeometry` 边界防出界钳制及四级气泡优先级（确保 AI 回复与 Agent 气泡可见时不会被拖拽/轻拍微互动覆盖）；
  - 移除立绘右键菜单无确认弹窗的「清空对话」误触入口，清空聊天记录统一保留在「设置 → 聊天」（含二次确认保护）；一并修复截屏瞬时隐藏误卸载动画缓存并阻塞后台预热、系统托盘双击闪出又闪回以及核心配置保存未使用 `QSaveFile` 原子写入的隐患。

### 多模态桌面识屏与视觉上下文延续

- 新增全局呼出对话（默认 `Alt+Q`）、全局区域框选识屏（默认 `Alt+S`）、右键框选/当前屏截屏、`Ctrl+V` 剪贴板贴图与拖图提问，支持与原生联网组合使用，并支持在主模型非多模态时单独配置识屏视觉服务商与模型。
- 修复历史归档合并覆盖内存附件的问题，升级为在内存近 `5` 轮对话中保留最近至多 `4` 张图片上下文（落盘仍自动剥离 Base64），并在中途切回纯文本模型报 `400` 时自动自愈清理历史视觉附件。

- **外部编程 Agent 全生命周期覆盖与交互精度打磨**：
  - **Codex**：一键模板扩展为 12 个事件（补齐 `SessionEnd`、`PermissionRequest`、`PreToolUse`、`PreCompact` / `PostCompact`、`SubagentStart` / `SubagentStop` 并匹配 `SessionEnd` 3 秒超时上限）；识别并过滤 `transcript_path` 为 `null` 的后台静默记忆线程；修复 `PermissionRequest` 授权后恢复执行态及无 `Stop` 限流场景状态残留。
  - **Antigravity**：接入 `PostInvocation`，支持 `ask_question` 跨 `Stop` 保持待确认及 `MAX_INVOCATIONS` / `MAX_TOKEN_BUDGET_EXCEEDED` / `USER_CANCELED` 规范识别；桥接器 `stdin` 容量提升至 `256 KB` 并支持超长截断载荷元数据兜底提取、`--stdout-json` 引号规范化与 Windows 无尾引号兼容，同时在纯思考阶段于底部胶囊与详情列表直观展示「思考中」。
  - **DSH**：插件覆盖压缩、限流自动重试及 `max-tokens` / `interrupted` 等全部终止原因；静默忽略无回合包裹的本地客户端内置 UI/斜杠命令（`command/*`，如切换工作区权限预设）消除卡顿噪声，并对回合外手动 `/compact` 压缩结束（`compaction/end`）自动收尾为完成/异常。
  - **分级 TTL、细分活动与多 Agent 独立气泡**：按回合等待（`75s`）、长工具执行（`180s`）与待确认（`600s`）分级管理 TTL；新增 `web` / `subagent` / `compact` / `plan` / `mcp` 中文活动标签；在「全部状态跃迁」模式下实现多 Agent 并行独立开始/完成轻气泡。

## v0.3.1 — 2026-11-27

本版本聚焦多角色包切换隔离、历史与长期记忆稳定性，以及角色待机与异常兜底体验优化，并同步推出可选扩展角色包合集。

### 对话、记忆与多角色切换

- 对话历史新增 `characterId` 角色标识（旧记录自动回退默认角色 `shiroko`），多轮请求按当前角色隔离上下文，刚切换角色时仅附带只读近期话题摘要，防止跨角色人设与口癖串台。
- 统一历史归档去重比对至秒级时间戳（`toSecsSinceEpoch()`），修复连续保存导致历史消息重复膨胀的问题；分离联网回复的气泡展示文本与入库历史文本，避免未联网状态提示重复叠加。
- 中性化历史按需检索召回标签，收紧长期记忆自动提炼规则并增加解析层过滤，拦截绑定特定角色扮演身份的记忆。

### 角色媒体、动效与待机表现

- 分离状态角标的逻辑状态，修复单图或极简角色包在状态回退 `idle` 时丢失 `statusBadge`（`···` / `Zzz` / `!`）的问题。
- 修复 `drag` 动画解码失败时递归回退导致的栈溢出闪退，以及 `idle` 解码失败时残留旧角色尺寸的问题；完善开发构建目录 `qwebp.dll` 自动回退部署。
- 下调待机自动微动作触发频率（标准模式 `90–180` 秒、低功耗 `180–300` 秒），移除随机切入 `think` / `sleep` 造成的频繁状态跳切与误导角标。

### 可选角色扩展包

- 在独立角色扩展包发布页（`character-packs`）提供 **Gemini、DeepSeek、GPT、Grok** 四款 `schemaVersion: 2` 角色包（安静待机单帧、自然随机眨眼、无损 Animated WebP 多状态、专属人设与 13 组离线台词；美术资源遵循 `CC BY-NC-SA 4.0`，与主程序安装包分离分发）。

## v0.3.0 — 2026-11-25

QtDesktopPet 是可连接用户自选大模型的 Windows 桌宠。本版增加外部编程 Agent 的本地状态展示，并扩展角色动画格式与制作工具。

### Agent 与对话

- 接入 Codex、Antigravity、DSH：每种 Agent 一个胶囊，详情按 Agent → 对话 → 工具/命令活动组织。
- 状态通过本地 Named Pipe 和桥接程序传递；只展示状态，不代为控制外部 Agent 或批准操作。
- 修复长请求等待气泡提前消失、think 状态残留及 think→talk 间插入 idle；支持 Codex Interrupt 事件。
- 完善接入模板、信任提示、离线配置说明和桥接运行库部署。

### 角色与性能

- 优化切帧绘制，保留 v1 PNG 角色包，新增 v2 PNG、Animated WebP 和 Alpha-Matte H.264 视频。
- 支持复杂动作视频、静音循环、隐藏暂停、切态回调隔离及异常回退。当前默认软件解码，视频资源消耗可能高于 PNG/WebP。
- 增加标准/低功耗模式；WebP/视频保留媒体时序，不以降速换低功耗。
- 可选呼吸、有限拖拽摆动、专用静态闭眼帧及状态角标；稳定气泡/胶囊锚点和触摸坐标。

### 独立角色工坊

- GUI 与 CLI 支持 PNG 序列、透明 ProRes/VP9、绿幕 H.264 和已有角色包的局部转换。
- 提供原始/处理首帧对照、背景切换、顺序队列、取消及完整离线校验；输出到新目录，保留原始素材。
- 作者包自带 Qt/CRT、固定 FFmpeg/ffprobe、许可证和对应源码/构建材料；桌宠安装包不包含作者编码器。

### 安装与兼容

- Windows 10/11 x64；安装包和便携版包含 Qt 插件与 C++ 运行库，普通用户无需开发环境。
- 外部 Agent 客户端自行安装；DSH 插件使用宿主 Node。升级后桥接路径如变化，需在设置页修复，Codex 可能要求重新信任。
- 角色格式、作者使用方法及 Agent 接入步骤见 README、使用说明与随包 examples。

### 验证与已知限制

- 核心/界面/媒体/动效自动化回归、多 DPI 专项及三端离线适配器已有通过记录；发布包检查依赖闭包、空开发 PATH 的实际 WebP/视频解码和缺依赖负例。
- 按用户要求，剩余性能验收缩短至 10 分钟以内；长期稳定性未验收。隐藏 WebP CPU 初次超出门槛，独立复测通过，根因未确定。
- 干净 Windows、安装/升级/卸载、物理多屏、完整人工视觉及所有真实模型服务未逐项验收。
- 无法可靠量化桌宠自身瓦数/GPU 开销，不承诺省电比例。视频和抠像结果可能存在有损边缘，请保留素材母版。
- 安装器未签名，Windows SmartScreen 可能提示未知发布者。媒体素材的授权独立于 MIT 源码许可证。

## v0.2.0

历史版本保留在 GitHub Releases，本次不改写历史标签或安装包。
