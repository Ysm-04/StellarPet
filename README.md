# StellarPet

基于 **C++17 / Qt 6** 构建的 Windows 原生桌面伙伴与多外部编程 Agent 状态副屏。

它既是低打扰、可自定义动画角色的桌面桌宠，也是连接 **Codex / Google Antigravity / DeepSeek Harness（DSH）** 的可视化状态指示器——在你等待外部 Agent 执行长任务时提供桌面状态胶囊、一键切回、框选识屏、原生 AI 对话与不打断专注节奏的离线微互动关怀。

### 实机效果预览

| 多外部 Agent 状态胶囊（空闲待命与完成聚合） | 后台 Agent 思考中与进度提示气泡 | 外部任务完成提醒与一键 `[切回窗口 ↗]` |
| :---: | :---: | :---: |
| <img src="resources/readme/claude-multi-agents.png" alt="Claude 娘与多外部 Agent 状态胶囊" width="260" /> | <img src="resources/readme/claude-agent-working.png" alt="Claude 娘提示后台 Agent 正在思考" width="260" /> | <img src="resources/readme/claude-agent-done.png" alt="Claude 娘播报任务完成与切回窗口入口" width="260" /> |

> 默认内置角色 **Claude 娘（`claude`）** 来自 [`lokicorvus/crosspet`](https://github.com/lokicorvus/crosspet)（`CC BY-NC-SA 4.0`），更多展示图署名见 [resources/readme/CREDITS.md](resources/readme/CREDITS.md)。

- **适合谁用**：常开 **Codex / Antigravity / DSH** 跑长任务需要桌面状态副屏与一键切回的开发者，或希望用全局快捷键随时截屏提问、自由接入自有 API / 中转站的低打扰原生桌宠用户。
- **实测常驻占用**：C++17 / Qt 6 原生构建（非 Electron / Python 打包），默认 `claude` 角色标准待机 `Working Set` 约 **35.3 MiB**（`Private Memory` 约 **11.3 MiB**），整机平均 CPU **< 0.1%**；`Alt+H` 隐藏并暂停动画后 CPU 增量为 **0.0%**。
- **安全与克制边界**：零遥测、不安装系统根证书、不索要管理员权限、不默认开机自启、不代理执行本地命令或改写工作区文件；默认仅在 `WARN` / `ERROR` 时懒落盘日志，便携版所有数据全留同级 `./data/`，删夹即净。

---

## 核心功能

- **多外部编程 Agent 状态副屏（Codex / Antigravity / DSH）**
  - 按客户端来源聚合成桌面脚底状态胶囊（可设为按需浮现或常驻显示），实时呈现待机、思考、工具调用、待确认、暂停、出错与完成态。
  - **设置页一键接入**：支持带 `.bak` 备份的无损写入 Hook / DSH 插件配置，也支持一键修复路径与一键解除接入。
  - **高效切回客户端**：双击胶囊、双击详情对话、点击气泡 `[切回窗口 ↗]` 或右键菜单，可直接切回对应客户端窗口（含托盘唤起/启动）；支持「框选截图并切回」自动粘贴至目标窗口。
  - **高优先只读提示**：完整记录当次对话的工具/命令摘要（最多保留 50 条）与阶段战报；只读展示不代理执行命令或越权审批。
- **全局桌面识屏、一键隐藏与多模态 AI 对话**
  - 全局快捷键呼出（默认 `Alt+Q` 打开输入框、`Alt+S` 框选识屏、`Alt+H` 一键隐藏/显示桌宠，也支持右键「隐藏桌宠」），同时支持当前屏截图、`Ctrl+V` 贴图与拖拽图片到桌宠身上提问。
  - 支持主模型与独立视觉/识屏服务商分离路由，自动延续近 5 轮对话内最多 4 张图片上下文。
  - 三层长期记忆与全量本地对话检索，支持记忆自动提炼、手动管理与导出。
- **桌面右键快捷切换（零弹窗切角色 / 切服务商与模型）**
  - 右键桌宠即可直接打开 **切换角色** 与 **切换 AI 服务商** 二级菜单：服务商列表自动筛选已配置完整（Base URL、Model 与密钥均非空）的分组实现一键热切换；若某个服务商收藏了多个常用模型，菜单自动展开二级模型列表一键切换；内置状态锁保护，流式回复或识屏期间自动禁用防冲突。
- **内置 Claude 娘角色 & 多媒体角色包系统**
  - 默认内置 **Claude 娘（`claude`）** 角色包，开箱支持 `idle` / `talk` / `think` / `sleep` / `drag` / `happy` / `error` 状态、无损动画 WebP 与静态待机眨眼、呼吸与拖拽摆动轻动效。
  - 兼容 PNG 序列帧、Animated WebP 与 Alpha-Matte 透明 H.264 视频按状态混用（`schemaVersion: 2`）；支持在 **设置 → 角色** 直接导入 **`.zip` 角色压缩包** 或本地文件夹，支持**将角色 `.zip` / 文件夹直接拖到桌宠身上导入并切换**，自动识别并剥离常见单层套壳外目录；另提供独立配套 **角色工坊（`StellarPetCharacterStudio`）** 转换制作。

#### 内置角色与可选扩展角色包（`character-packs`）

Release 发布页（[`character-packs`](https://github.com/Ysm-04/StellarPet/releases/tag/character-packs)）随附 **12 款**可直接下载导入的 `schemaVersion: 2` 扩展角色包（8 款常规 Q 版 + 4 款夏日特辑等身立绘，支持下载 `.zip` 后直接拖到桌宠或设置页导入，版权信息见 [resources/readme/CREDITS.md](resources/readme/CREDITS.md)）：

| 内置 `claude`（Claude 娘） | `gemini` | `deepseek`（溟月 / 大肥鱼） | `gpt` | `grok` |
| :---: | :---: | :---: | :---: | :---: |
| <img src="resources/readme/claude-idle.png" width="110" alt="Claude 娘" /> | <img src="resources/readme/gemini-idle.png" width="110" alt="Gemini 娘" /> | <img src="resources/readme/deepseek-idle.png" width="110" alt="DeepSeek 娘" /> | <img src="resources/readme/gpt-idle.png" width="110" alt="GPT 娘" /> | <img src="resources/readme/grok-idle.png" width="110" alt="Grok 娘" /> |

| `glm`（黑狐狸女仆） | `qwen`（国风千金） | `kimi`（月亮音乐女仆） | `doubao`（豆包娘） | — |
| :---: | :---: | :---: | :---: | :---: |
| <img src="resources/readme/glm-idle.png" width="110" alt="GLM 娘" /> | <img src="resources/readme/qwen-idle.png" width="110" alt="Qwen 娘" /> | <img src="resources/readme/kimi-idle.png" width="110" alt="Kimi 娘" /> | <img src="resources/readme/doubao-idle.png" width="110" alt="豆包娘" /> | 欢迎使用角色工坊自制导入 |

**夏日特辑 · 等身立绘扩展包（4 款）**

| `gpt-bikini`（GPT · 白龙夏装） | `claude-bikini`（Claude · 暖橘夏装） | `deepseek-bikini`（DeepSeek · 深海夏装） | `qwen-bikini`（Qwen · 国风夏装） |
| :---: | :---: | :---: | :---: |
| <img src="resources/readme/gpt-bikini-idle.png" width="115" alt="GPT 白龙夏装" /> | <img src="resources/readme/claude-bikini-idle.png" width="115" alt="Claude 暖橘夏装" /> | <img src="resources/readme/deepseek-bikini-idle.png" width="115" alt="DeepSeek 深海夏装" /> | <img src="resources/readme/qwen-bikini-idle.png" width="115" alt="Qwen 国风夏装" /> |

> 夏日特辑采用 `640×960` 等身画布与 `base.scale: 1.1` 预设（在 `50%` 全局缩放下与常规 Q 版角色体量协调、切换无需调整缩放滑块），兼容 `v0.5.0+` 直接拖拽 `.zip` 导入；同时内置头/胸/腰/腿多部位触摸专属台词（`touchZones`，精细部位台词需 `v0.5.1+` 或最新源码构建支持，在 `v0.5.0` 下自动平滑回退为通用轻触台词）。
- **13 组零 Token 离线微互动与温和关怀**
  - 点击、轻拍、双击、拖拽等微互动均走内置离线台词库（支持角色人设覆盖），零 Token 消耗。
  - 支持久坐关怀与深夜提醒：当检测到外部编程 Agent 正在忙碌时自动延后，待本轮收工再顺带弹出提醒；搭配本地提醒提示音与自定义 `.wav` 音效导入。

---

## 支持的 AI 服务商、联网与中转配置

在 **设置 → AI 配置** 中内置主流官方预设与全开放自定义能力：

- **内置服务商**：`Claude`（Anthropic）、`OpenAI`、`Gemini`（Google）、`DeepSeek`、`GLM`（智谱）、`Grok`（xAI）、`Kimi`（Moonshot）、`Qwen`（阿里云百炼通义千问），以及可自由增删重命名的多路 **`Custom` 自定义服务商**（可用于同时保留多个中转站、OpenRouter、本地 Ollama 等）。
- **官方预设 + 自由中转 + 一键拉取与收藏模型**：
  - 所有官方预设仅默认填入官方 `Base URL`、`Path` 与推荐协议，同时**完全开放修改 Base URL、接口路径和底层协议**（可在 `OpenAI Compatible`、`Anthropic Messages` 与 `Google Gemini` 之间按中转服务实际情况自由切换）。
  - 支持在设置页点击 **「获取 / 选择模型...」** 一键拉取上游服务商模型列表（自动过滤明显非对话模型），支持关键字实时搜索与一键 **收藏常用模型**（每个服务商最多收藏 12 个）；收藏后的模型会直接出现在设置页 `Model` 可编辑下拉框与桌宠右键 **切换 AI 服务商** 二级菜单中供一键切换（未收藏模型不会混入下拉，且仍保留自由手动输入任意模型 ID 的能力）。
  - 对 Kimi 新版推理/混合模型（如 `kimi-k2.5`、`kimi-k3.1-pro`、`kimi-thinking`）自动兼容免传采样温度并将 Moonshot 端点温度安全钳制在 `0–1`。
- **AI 原生联网模式与中转自适应**：
  - `OpenAI`：支持 Responses API Web Search 与 Chat Completions `web_search_options`。
  - `Claude`：基于原生 `/v1/messages` 协议支持 `anthropic-web-search`（`web_search_20250305` 与引用解析）。
  - `Gemini`：支持 Google Search grounding。
  - `DeepSeek`：支持 `deepseek_web_search`。
  - `Qwen（阿里云百炼）`：使用阿里云百炼官方域名（`dashscope*.aliyuncs.com` / `*.maas.aliyuncs.com`）时自动匹配 Responses API `web_search`。
  - **自定义 / 中转「自动」智能适配与单次回退**：`auto` 模式下会自动依据当前协议、路径与模型家族匹配最合适的联网接口，遇上游网关不兼容时首包前自动单次降级兼容；支持识别中转站拓展搜索字段与正文内联链接。可在 **设置 → 联网模式** 按服务商单独指定模式并通过「测试联网模式」实时验证。
  - **Kimi 官方直连联网说明**：Moonshot 官方 `$web_search` 需多轮工具回传，**本版本直连 Moonshot 官方接口暂未内置联网搜索**（切至官方直连 `Kimi` 时，聊天输入框的「联网」开关会自动置灰且不影响其他分组开关记忆，常规对话与多模态识图完全正常；若经由自带单轮搜索能力的中转站调用 Kimi 模型，仍可按中转协议正常联网）。

---

## 下载、安装与便携模式

适用系统：**Windows 10 / Windows 11 64 位**，无需额外安装 Qt、Visual Studio 或 Python 运行库。

1. **安装版（`StellarPet-<版本>-windows-x64-setup.exe`）**
   - 普通用户权限安装到当前用户目录，默认不强制创建桌面图标或开机自启；支持从旧版 `QtDesktopPet` 直接覆盖升级，自动关闭运行中旧进程、清理旧快捷方式/旧 EXE 并将同目录旧 Hook 无损升级至 `StellarPetBridge.exe`。
   - 配置文件与数据默认保存在 `%LOCALAPPDATA%\StellarPet\StellarPet\`（首次启动自动无损迁入旧版 `QtDesktopPet` 本地数据）。
   - **卸载可控清理**：卸载向导提供两个独立勾选项——「同时删除本地用户数据」（默认不勾选）与「清理已挂载的外部 Agent 联动 Hook」（默认勾选），按你的选择执行清理。
2. **便携版（`StellarPet-<版本>-windows-x64.zip`）**
   - 解压到任意可写文件夹即可使用。便携包根目录默认包含 **`portable.flag`** 标记文件。
   - 检测到 `portable.flag` 时，全部配置、历史记忆与导入角色/音效均集中存放在程序同级 `./data/` 下（日志写入 `./data/logs/`），不读写 `%LOCALAPPDATA%`，也不会自动迁移宿主机旧数据（删除 `portable.flag` 即恢复标准安装路径模式）。
   - **跨机安全提示**：API Key 使用 Windows DPAPI 绑定当前电脑与当前 Windows 账户加密保存。将便携目录拷贝到另一台电脑或更换系统账户后，原有密文无法解密，程序会提示并在 AI 设置页清空密钥供你重新填写。
   - **便携迁移与干净清理**：如需移动或直接删除整个便携文件夹，可先进入 **设置 → 应用** 点击 **「一键清理外部挂载与自启」**，一次性带 `.bak` 备份解除 Codex / Antigravity / DSH 挂载并取消开机自启项。

---

## 默认角色与许可证

本项目采用**代码、自制图标/音效与内置角色资产双许可**：

- **程序源码、原创应用图标（`resources/icons/`）与内置合成提示音（`resources/sounds/reminders/`）**：采用 **MIT 许可证**，详见 [LICENSE](LICENSE)。
- **内置默认角色 `claude`（Claude 娘）**：美术与动画素材源自 [`lokicorvus/crosspet`](https://github.com/lokicorvus/crosspet)，采用 **CC BY-NC-SA 4.0（署名-非商业性使用-相同方式共享 4.0）** 许可协议，详见 [resources/characters/claude/LICENSE.md](resources/characters/claude/LICENSE.md) 与 [resources/characters/claude/README.md](resources/characters/claude/README.md)。

随包分发的 `qwebp.dll` 等第三方组件请保留 `third_party/webp/` 下的许可与通知文件；用户自行导入的第三方角色包或音效素材请遵循对应原作者授权。

---

## 资源占用、日志与隐私

- **性能与内存占用（Windows 10/11 64 位实测，默认 `claude` 角色 · 标准模式）**：
  - 隔离稳态待机基准采样：`Working Set` 约 **35.3 MiB**（`Private Memory` 约 **11.3 MiB**），8 逻辑线程整机平均 CPU 占用 **< 0.1%**（实测 `0.05%`）；隐藏到托盘并暂停动画后 CPU 增量为 **0.0%**。
  - 开启动画预热、多轮对话或切换至大型多帧 PNG / Alpha-Matte 视频角色包时，解码缓存会随动作帧尺寸上升（可在 **设置 → 应用** 配置缓存上限、切换低功耗模式或关闭按需懒加载）。
- **懒日志策略**：为避免磁盘写入与垃圾文件累积，默认运行期间仅在触发 `WARN` 或 `ERROR` 时创建并写入日志文件（`logs/StellarPet.log`）。若需排查细节，可在启动前设置环境变量 `STELLARPET_DEBUG_LOG=1` 开启全量调试日志。
- **数据边界**：AI 对话与识屏图片仅发送给你自己配置的服务端地址；错误与运行日志会对密钥和完整消息正文做脱敏处理。

---

## 更多文档

- 新手上手、快捷键与 Agent 接入排查：[使用说明.md](使用说明.md)
- 外部 Agent 联动离线接入详解：[examples/agent_bridge/README.md](examples/agent_bridge/README.md)
- 角色包 v2 规范与工坊指南：[docs/character-package-v2.md](docs/character-package-v2.md) · [docs/character-studio.md](docs/character-studio.md)
- 源码构建、依赖打包与公开仓库导出（开发者向）：[tools/README.md](tools/README.md)（仅源码仓库包含，成品发布包已自带完整运行库无需构建）
- 版本更新记录：[CHANGELOG.md](CHANGELOG.md)
