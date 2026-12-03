# StellarPet

当前版本：**v0.4.0**。安装器、便携版和独立角色工坊分别提供完整运行依赖。

**StellarPet**（原 *QtDesktopPet*）是一款基于 **C++17 / Qt 6** 原生构建的轻量 Windows AI 桌面伙伴，也是专为 **Codex、Google Antigravity、DeepSeek Harness（DSH）** 等编程 Agent 打造的**桌面实时状态副屏**。多 Agent 并行工作时，桌宠通过底部胶囊、分层活动面板与角色神态气泡，实时同步命令进展、权限待确认、暂停与异常提醒；日常陪伴中则提供全局框选识屏、多模态对话与长期记忆、AI 原生联网、本地提醒、多源天气，以及支持 PNG / Animated WebP / 透明视频角色包与独立角色工坊的完整创作链路。

> 当前项目仍在持续完善。角色素材、图标和音效的授权独立于源码许可证，再分发前请确认对应权限。

| 多 Agent 并行胶囊与角色气泡 | Agent 待确认提醒与状态联动 |
| :---: | :---: |
| <img src="resources/readme/shiroko-multi-agents.png" alt="多 Agent 并行胶囊与角色气泡" height="260" /> | <img src="resources/readme/shiroko-agent-confirm.jpg" alt="Agent 待确认提醒与状态联动" height="260" /> |

| Gemini | DeepSeek | GPT | Grok |
| :---: | :---: | :---: | :---: |
| ![Gemini 待机预览](resources/readme/gemini-idle.png) | ![DeepSeek 待机预览](resources/readme/deepseek-idle.png) | ![GPT 待机预览](resources/readme/gpt-idle.png) | ![Grok 待机预览](resources/readme/grok-idle.png) |

## 主要功能

- 透明无边框桌宠窗口，支持拖动、置顶、托盘隐藏和单实例唤醒。
- 兼容 v1 PNG 与 v2 PNG、动态 WebP、透明视频角色包，支持待机、说话、思考、睡眠、开心、拖拽、异常等状态。
- 角色包导入、切换、导出和用户角色目录管理；支持角色包内置专属人设（`persona`）与 13 组零 Token 互动/关怀/Agent 状态台词，切换角色时自动隔离多轮上下文避免串台。
- AI 对话：兼容 OpenAI 的接口、Google Gemini、DeepSeek 和自定义服务商；支持流式输出、取消请求、对话历史按需检索召回与本地长期记忆（自动提炼及手动管理），在 Windows 上使用 DPAPI 加密保存 API 密钥。
- 桌面识屏与全局呼出：支持全局快捷键（默认 `Alt+Q` 呼出/收起对话、`Alt+S` 区域框选识屏，可在设置页自定义及检测冲突）、右键「框选识屏 / 截取当前屏」、剪贴板 `Ctrl+V` 贴图与拖拽图片到桌宠或输入框（单次最多 3 张，自动压缩，近 5 轮对话内最多自动保留 4 张视觉上下文图片，落盘历史自动剥离 Base64，支持与联网模式组合及单独指定识屏视觉服务商/模型）。
- AI 原生联网：支持 OpenAI 搜索工具、Google 搜索增强及 DeepSeek 官方联网工具；中转站可手动选择协议，并测试是否真正触发服务端搜索。
- 本地提醒：一次性或每天、每周、每月重复提醒，支持音效导入与试听；桌宠隐藏或 AI 忙碌时使用系统通知。
- 天气查询：天气预报、城市名解析、默认城市及公网 IP 定位回退，支持数据源故障切换和定位缓存。
- 多 Agent 状态联动：
  - 通过本地命名管道 `StellarPet.AgentStatus.v1` 和桥接程序 `StellarPetBridge.exe` 接入 Codex（12 事件全生命周期覆盖 + 静默记忆线程过滤）、Antigravity（5 事件 + `ask_question` 提问保持与超限错误识别）、DSH（工具/压缩/重试与全终止原因覆盖，自动过滤本地 UI 命令噪声）或自定义命令行工具。
  - 每种 Agent 一个胶囊，详情按「Agent → 对话 → 工具活动」分层展示单轮步数与耗时（纯思考阶段直观显示「思考中」），区分细分活动类别（命令/网页/子代理/压缩/规划/MCP等）；将手动暂停独立归为「已暂停」（不误报「待确认」），并在检测到宿主客户端彻底关闭后立即自动收起结束；支持双击胶囊/对话、右键菜单或点击通知气泡 `[切回窗口 ↗]` 一键切回原客户端窗口——**若对方最小化藏在系统托盘或尚未启动，会自动从后台唤起或打开客户端**（含「框选截图并切回此 Agent」，自动复制并安全粘贴截图到对方输入框）；提供**「常驻显示已接入的 Agent 胶囊」**可选开关（默认按需浮现，可在设置页或胶囊右键随时切换常驻待命 Dock）；多 Agent 并行全部收工时播报汇总战报，运行期间自动暂缓久坐打扰并在结束后顺带提醒；气泡支持多屏边界钳制与优先级防覆盖保护。
  - 可选择气泡等级（支持「全部状态跃迁」下多 Agent 并行独立弹出开始/完成气泡）和提示音；只展示上报状态与辅助切回窗口，不向 Agent 下发任务或代替用户审批权限。
- 可选角色轻动效：呼吸、有限拖拽摆动、专用静态闭眼帧和状态角标，提供标准与低功耗两种运行模式。
- 独立角色工坊：将 PNG 序列、透明原片或绿幕素材转换为动态 WebP、透明视频或单 PNG 角色，支持首帧对照、生成队列和取消。
- Windows 发布打包脚本及简体中文安装器。

## 下载与开始使用

普通用户可在本仓库的 [版本发布页面](https://github.com/Ysm-04/StellarPet/releases) 下载对应文件：

| 文件 | 用途 |
| --- | --- |
| `StellarPet-0.4.0-windows-x64-setup.exe` | 安装版，按向导安装桌宠 |
| `StellarPet-0.4.0-windows-x64.zip` | 便携版，完整解压后运行 `StellarPet.exe` |
| `StellarPet-CharacterStudio-0.4.0-windows-x64.zip` | 独立角色工坊，供制作或转换角色素材使用 |
| `SHA256SUMS.txt` | 下载文件的 SHA256 校验值 |

发布包自带运行库和插件，**无需安装 Qt、Visual Studio、CMake、Python、FFmpeg 或单独的 Node.js**。外部 Agent 客户端需自行安装和配置。不要在压缩包内直接运行程序，也不要只复制单个 EXE。

首次运行后，右键桌宠打开设置；托盘图标可显示、隐藏或退出桌宠。完整步骤见 [安装与使用说明](使用说明.md)。

## 可选扩展角色包

为主安装包保持轻量，程序默认仅内置 `shiroko` 角色。如希望体验更多风格角色，可在 **[可选角色扩展包发布页（`character-packs`）](https://github.com/Ysm-04/StellarPet/releases/tag/character-packs)** 按需下载（推荐配合 **StellarPet v0.4.0+** 使用）：

| 角色包 | 压缩包 | 风格与媒体配置 |
| --- | --- | --- |
| **Gemini** | `StellarPet-Character-gemini-1.0.0.zip` | 四芒星猫耳异色瞳少女；单帧安静待机 + 微呼吸 + 6 组无损 Animated WebP 状态、专属人设与 13 组离线台词 |
| **DeepSeek** | `StellarPet-Character-deepseek-1.0.0.zip` | 深蓝女仆鲸鱼娘（大肥鱼）；单帧安静待机 + `4.5–9s` 随机眨眼 + 微呼吸 + 6 组无损 WebP 状态、专属人设与台词 |
| **GPT** | `StellarPet-Character-gpt-1.0.0.zip` | 银发白龙御姐；统一画布等比渲染、单帧安静待机 + `4.5–9s` 随机眨眼 + 微呼吸 + 6 组无损 WebP 状态、专属人设与台词 |
| **Grok** | `StellarPet-Character-grok-1.0.0.zip` | 小王冠金发哥特小恶魔女王；统一画布等比渲染、单帧安静待机 + `4.5–9s` 随机眨眼 + 微呼吸 + 6 组无损 WebP 状态、专属人设与台词 |

### 导入方式

1. 下载并完整解压角色压缩包，确认得到直接包含 `character.json` 的角色文件夹（如 `deepseek\`）。
2. 打开桌宠 **设置 → 角色 → 导入角色文件夹**，选中该角色文件夹。
3. 导入通过后，在「当前角色」下拉框中切换并保存设置即可使用。

> **角色包授权与署名声明（CC BY-NC-SA 4.0）**：上述 4 款扩展角色包的美术立绘改编自开源项目 **[lokicorvus/crosspet](https://github.com/lokicorvus/crosspet)**（其中 DeepSeek 原型「溟月」由 **上善无形** 创作、深蓝女仆鲸鱼娘由 B 站 **ZipZipPipe** 二创；GPT「御姐白龙」与 Grok「哥特小恶魔女王」形象出自 B 站 **ZipZipPipe**；Gemini 参考社区同人设定），遵循 **[知识共享 署名-非商业性使用-相同方式共享 4.0（CC BY-NC-SA 4.0）](https://creativecommons.org/licenses/by-nc-sa/4.0/deed.zh-hans)** 协议发布，独立于本仓库源码 MIT 许可证，**不得用于任何商业用途**；所涉产品名称及标识均为各自公司注册商标，非官方联名作品。各包内均附完整 `LICENSE.md` 与 `README.md`。

## Agent 联动配置

桌宠通过本地桥接程序接收外部 Agent 的状态，显示胶囊、对话详情和角色气泡。它只展示状态，任务执行与权限审批仍在原客户端完成。

1. 启动桌宠，在 **设置 → 应用** 启用联动和底部胶囊，先点「测试联动」。
2. **Codex / Antigravity / DSH**：均可在对应行直接点击「一键接入」，确认后自动备份并安全合并/写入配置（支持多 DSH Profile 选择及中文/空格路径 URL 编码）。Codex 如提示信任 Hook 需用户批准；DSH 写入后需**完全退出并重启 DSH** 生效（插件使用 DSH 自带 Node，无需 `npm install`）。自定义 `CODEX_HOME` 或 `DSH_HOME` 时，应确保客户端与桌宠一致。
3. 在各端执行一次查看目录等只读工具操作，点击胶囊查看对话及活动（双击胶囊或对话可直接切回原窗口，右键还支持「框选截图并切回」并自动粘贴截图）。每种 Agent 只有一个胶囊，工具调用次数不会叠加为对话数。

Codex 模板已升级覆盖 `SessionStart`、`SessionEnd`（`3s` 超时上限）、`PermissionRequest`、`Subagent*`、`*Compact` 及 `Interrupt` 等全生命周期 Hook，并自动忽略 `transcript_path=null` 的后台静默记忆线程；Antigravity 与 DSH 同步识别提问待确认、额度/步数/token 超限、拒绝确认或终止暂停及自动重试。升级桌宠与桥接器后，已接入用户应在设置页确认「一键接入 / 修复路径」（Codex 需重新信任 Hook，DSH 需完全退出并重启 DSH）。桌面版与独立命令行版可能不同；客户端没有中断事件或首步未发 Hook 即秒停时，若关闭客户端会自动归位结束，窗口保持开启则可在分级 TTL（Antigravity 思考 `60s` / 回合 `75s` / 长工具 `180s` / 已暂停 `300s` / 待确认 `600s`）超时后降为「待同步」，或右键手动「标记为已暂停」。

请保留完整发布目录。移动目录后需修复 Hook 路径及 DSH 配置，Codex 可能要求重新信任。详情仅保存本次运行中的活动摘要，每个对话最多 50 条、默认展示最近 5 条，最近对话约保留 10 分钟。隐藏或清空记录不会停止外部任务；卸载前请解除接入，安装器不会自动改写第三方配置。

模板、自检脚本 `test_bridge.ps1`、版本边界和故障排查见 [Agent 离线接入指南](examples/agent_bridge/README.md)。

## 角色工坊：从素材到桌宠

角色工坊是独立程序，普通桌宠安装包不包含它。请另外下载并完整解压 `StellarPet-CharacterStudio-0.4.0-windows-x64.zip`，运行 `StellarPetCharacterStudio.exe`；不要只拷贝 EXE，也不要删除同目录的 `encoder/`、DLL 和插件。

以一组透明 PNG 待机动画为例：

1. **准备素材**：将同一动作的图片放在一个文件夹中，使用 `000001.png`、`000002.png` 等补零文件名；建议画布尺寸一致。
2. **选择素材**：在「1 · 素材」点击「选择序列 / 角色目录」，选中图片文件夹。若使用单张 PNG、透明原片或绿幕视频，点击「选择文件」。
3. **设置输出**：为新角色填写便于区分的「新角色 ID」，例如 `my-first-pet`；点击「选择父目录」，确认「新输出目录」尚不存在，并且与素材目录互不包含。先填写 ID 再选父目录；之后修改 ID 时也要检查输出路径。
4. **设置格式**：在「2 · 输出与轻动效」选择「Animated WebP · 无损编码」，最大逻辑边可先保留 512，输出帧率保留自动；「PNG 序列源帧率」填写素材实际帧率，例如 12。透明素材无需开启绿幕抠像。
5. **检查预览**：在「3 · 预览与生成」点击「更新对照预览」，切换透明棋盘、浅色和深色背景，检查原始与处理后的首帧。
6. **生成角色**：点击「加入生成队列」，等待显示完成。队列按顺序执行；「取消当前 / 清空等待队列」会取消未完成任务，已成功生成的目录保留。
7. **导入桌宠**：打开桌宠 **设置 → 角色 → 导入角色文件夹**，选择生成目录，也就是含有 `character.json` 的文件夹。导入通过后，在「当前角色」中选择它并保存设置，再检查完整播放效果。

新图片或视频首先生成一个 `idle`（待机）状态，不会自动补出 `talk`（说话）、`think`（思考）等动作。需要多状态角色时，先按角色包规范准备好各状态，再选择已有角色目录，只转换需要处理的状态。

不同用途可选择不同输出：

| 用途 | 工坊选项与注意事项 |
| --- | --- |
| 透明短动画 | 选择「Animated WebP · 无损编码」，适合从 PNG 序列转换 |
| 跳舞等复杂动作 | 选择「Alpha-Matte MP4 · H.264 CRF12」；视频默认静音，保留原始母版并检查透明边缘 |
| 静态立绘 | 选择「单 PNG + 轻动效」，按需开启呼吸、拖拽摆动和状态角标 |
| 静态角色眨眼 | 另提供与睁眼图同画布的完整闭眼 PNG，仅支持静态 `idle` |
| 绿幕视频 | 启用绿幕抠像，调整背景取色、相似度、过渡及去绿边，再检查对照预览 |
| 已有角色包 | 在「已有包：选择要转换的状态」中勾选目标状态；未选素材、人设、台词和锚点保留 |

预览只展示首帧；WebP 的无损针对缩放、抠像后的结果，视频编码可能造成有损边缘。导入后仍应检查完整动作、透明边缘和气泡位置。转换失败时可点「显示诊断记录」查看错误摘要；详细参数、命令行用法及常见问题见 [角色工坊使用说明](docs/character-studio.md)。

## 角色包与动画

内置角色位于 `resources/characters/<角色ID>/`，典型 PNG 角色目录如下：

```text
角色目录/
├── character.json             # 角色清单
├── preview.png                # 预览图
├── idle/                      # 待机
├── talk/                      # 说话
├── think/                     # 思考
├── sleep/                     # 睡眠
├── happy/                     # 开心
├── drag/                      # 拖拽
└── error/                     # 异常
```

用户导入的角色复制到用户数据目录，不写入安装目录。现有 v1 包无需迁移；v2 可以让不同状态分别使用 PNG、动态 WebP 或带透明遮罩的 H.264 视频。视频需明确左右或上下拼接方向，目前统一静音。

手工配置见 [使用说明中的角色包配置](使用说明.md)，完整字段和限制见 [v2 角色包规范](docs/character-package-v2.md)。源码仓库提供 `examples/character_v2/` 模板、`examples/character_webp/`、`examples/character_alpha_video/` 及 `examples/character_effects/` 示例。

## 联网模式

联网模式使用 AI 服务商提供的原生搜索能力。

自动模式可识别以下配置：

- OpenAI 官方接口 `api.openai.com`：使用 Responses 接口的 `web_search` 搜索工具。
- DeepSeek 官方接口 `api.deepseek.com`：使用 `deepseek_web_search`。
- 阿里百炼兼容接口 `dashscope.aliyuncs.com`：自动使用 OpenAI Responses 接口与搜索工具。
- Google Gemini 协议 `google-generative-language`：使用 Google 搜索增强，也支持采用该协议的自定义服务商配置。

中转站和自定义兼容接口可在 **设置 → 联网** 中手动指定协议。程序按每个 AI 服务商分组独立保存其“Provider 模式”，切换主服务商或跨服务商识屏时会自动切换对应的联网配置，无需反复手改。下列名称与程序中的选项对应：

| 协议选项 | 接口与能力 |
| --- | --- |
| `OpenAI Responses` | `/v1/responses` 与 `web_search` |
| `OpenAI Chat` | `/chat/completions` 与 `web_search_options`，用于兼容旧式中转站或搜索预览模型 |
| `DeepSeek Web Tools` | `/chat/completions` 与 `deepseek_web_search` |
| `Gemini Grounding` | `google_search`，需使用 `google-generative-language` 协议 |

不支持或不匹配的配置会给出明确提示。「测试联网模式」还会检查服务端搜索证据，避免将仅返回成功状态码、却忽略搜索参数的中转站误判为联网可用。

## AI 对话与隐私

AI 对话和联网请求发送到用户配置的服务商接口。API 密钥与身份验证请求头不写入日志；日志应避免记录完整用户消息和完整错误正文。在 Windows 上，API 密钥通过可用的 DPAPI 加密保存。

第三方兼容接口与中转站由用户选择，其隐私行为需自行评估。反馈问题时，请提供脱敏错误摘要，避免公开密钥、个人配置和完整对话。

## 使用边界

- 聊天功能不提供本地文件读取、搜索、增删改或移动操作，也不将聊天内容转换为系统命令。
- 本地应用启动与系统命令执行未作为聊天能力开放。
- Windows 开机启动功能只管理本程序在当前用户 `Run` 项中的记录。
- Agent 联动仅接收状态；外部 Agent 的执行和权限管理仍由原客户端负责。
- 角色导入、素材转换等操作由用户在对应界面中明确选择本地目录后执行。

## 运行数据

运行配置和用户数据存放在 Qt 标准用户目录 `QStandardPaths::AppConfigLocation` 与 `QStandardPaths::AppDataLocation` 中（Windows 下默认位于 `%LOCALAPPDATA%\StellarPet\StellarPet\`；首次从原 `QtDesktopPet` 升级时会自动将配置、DPAPI 加密密钥、长期记忆、聊天记录、扩展角色包与音效无损复制到新目录，并保留原目录作备份），主要文件包括：

| 文件 | 内容 |
| --- | --- |
| `ai_config.json` | AI 服务配置 |
| `app_config.json` | 应用设置 |
| `character_personas.json` | 用户自定义角色人设覆盖 |
| `conversation_history.json` | 对话历史 |
| `long_term_memory.json` | 本地长期记忆条目 |
| `reminders.json` | 提醒记录 |
| `weather_config.json` | 天气配置 |
| `web_config.json` | 联网模式配置 |

日志按大小轮转，位置为 `QStandardPaths::AppConfigLocation/logs/StellarPet.log`。安装、升级和卸载注意事项见 [使用说明](使用说明.md)。

## 支持平台与技术选型

主要目标平台为 Windows 10 / Windows 11 64 位。项目中保留部分跨平台基础代码；托盘通知、开机启动与安装器目前优先面向 Windows。

主要使用 C++17、Qt 6 Widgets 界面组件、Qt 6 Network 网络模块、Qt 6 Multimedia 多媒体模块、CMake、JSON 配置和 Inno Setup 安装器。

## 源码目录

```text
.
├── CMakeLists.txt
├── main.cpp
├── docs/                      # 公开的角色规范和工坊用户指南
├── examples/                  # Agent 接入及角色素材示例
├── installer/                 # 简体中文安装器脚本
├── resources/
│   ├── characters/            # 内置角色包
│   ├── icons/                 # 图标
│   ├── readme/                # README 展示截图与角色预览图
│   └── sounds/                # 音效
├── src/
│   ├── agent_bridge/          # Agent 状态通道、消息编解码、会话管理和桥接程序
│   ├── ai/                    # AI 服务适配及对话状态
│   ├── assistant/             # 意图识别与命令分派
│   ├── character/             # 角色包加载和媒体播放
│   ├── config/                # 配置保存
│   ├── notification/          # 通知分派
│   ├── reminder/              # 提醒解析、保存、调度及音效
│   ├── state/                 # 角色状态机
│   ├── system/                # Windows 开机启动集成
│   ├── tray/                  # 系统托盘
│   ├── ui/                    # 界面与桌宠主窗口
│   ├── util/                  # 通用工具
│   ├── weather/               # 天气服务
│   └── web/                   # AI 原生联网
└── tools/                     # 作者工具源码、依赖构建、打包和公开导出脚本
```

## 源码构建

以下环境仅供源码开发使用，普通用户下载完整发布包即可。

建议使用 Qt 6.5 及以上版本、CMake 3.20 及以上版本、Ninja，以及匹配 Qt 构建套件的编译器。本轮 Windows 发布包实际采用 Qt 6.5.3 / MSVC x64；下面保留 MinGW 构建命令示例，路径需按本机安装位置调整，不代表已完成该套件的发布验收。

```powershell
cmake -S . -B build/mingw-release -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_PREFIX_PATH=D:/Qt/6.5.3/mingw_64 `
  -DCMAKE_C_COMPILER=D:/Qt/Tools/mingw1120_64/bin/gcc.exe `
  -DCMAKE_CXX_COMPILER=D:/Qt/Tools/mingw1120_64/bin/g++.exe

cmake --build build/mingw-release
```

也可以用 Qt Creator 打开 `CMakeLists.txt`，选择匹配的构建套件。主工程默认同时构建桌宠、桥接程序及角色工坊；设置 `PET_BUILD_CHARACTER_STUDIO=OFF` 可仅构建桌宠和桥接程序。

## 发布打包

先构建发布模式程序，并用 `tools/build_webp_plugin.ps1` 准备与 Qt 版本和编译器匹配的 WebP 依赖包。脚本参数见该文件，默认依赖输出位于 `build/webp-runtime/bundle`。完成后执行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/package_release.ps1 `
  -ExePath build/release/StellarPet.exe
```

生成安装器时增加 `-BuildInstaller`：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/package_release.ps1 `
  -ExePath build/release/StellarPet.exe `
  -BuildInstaller
```

MSVC 构建需在 Visual Studio 开发者命令环境中运行，或通过 `-MsvcRuntimeDir` 指定运行库。使用 `-WindeployQtPath` 选择同一 Qt 构建套件中的部署工具；非默认位置的 WebP 依赖通过 `-WebpRuntimeDir` 指定。

脚本复制桌宠、桥接程序、Qt 插件、编译器运行库、Agent 模板及离线指南，在空开发环境路径下检查依赖和实际媒体解码，结果写入 `deployment-report.json`。缺少依赖时中止打包。安装器的桌面快捷方式和开机启动选项默认不勾选。

作者工坊通过 `tools/package_character_studio.ps1` 单独打包；固定编码器的构建入口为 `tools/build_character_encoder.ps1`，来源清单与配方位于 `tools/author/`。作者包必须保留编码器许可证、对应源码和构建材料，不能将普通桌宠包当作作者包。

## 公开仓库导出

开发目录包含内部计划、测试记录与构建产物，使用以下脚本生成公开副本：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/prepare_github_export.ps1 `
  -OutputDir D:\StellarPet-github-export
```

导出排除内部文档、报告、构建产物、安装包、本地配置、日志和 Git 元数据。`docs/` 中仅放行已审核的 `character-studio.md` 与 `character-package-v2.md` 两份用户文档。

## 版本状态与许可证

v0.4.0 的更新和验收边界见 [更新记录](CHANGELOG.md)。短时回归不能代替长期稳定性；干净 Windows、安装升级卸载及完整人工视觉验收尚未完成。安装器未签名，Windows SmartScreen 可能提示未知发布者。

源码采用 MIT 许可证，详见 [许可证](LICENSE)。角色素材、图标、音效及随包第三方组件分别遵循各自授权与许可。
