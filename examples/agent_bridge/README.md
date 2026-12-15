# 外部 Agent 联动配置指南

更新时间：2026-12-15。在 2026-11-23 三端基础联动验收基础上，补齐了 Codex 全生命周期 Hook（权限审批、子代理、压缩、会话结束、静默记忆线程过滤）、Antigravity/DSH 超限与提问识别、分级状态 TTL 及多 Agent 并行独立气泡通知。

本目录随便携包和安装包提供；使用它不需要下载源码、安装 Qt 或配置开发环境。Windows 10/11 64 位用户先安装/完整解压 StellarPet，再自行安装并配置需要联动的 Agent 客户端。

## 第一步：确认桌宠本地通道

1. 启动 `StellarPet.exe`，右键桌宠打开 **设置 → 应用**。
2. 启用「外部编程 Agent 状态联动」和「显示桌宠底部状态胶囊条」。
3. 在「快速接入外部编程 Agent」点击「测试联动」。成功后再配置客户端。

发布包已经提供 `StellarPetBridge.exe`、匹配的 Qt DLL/插件和编译器运行库。请保留完整目录，不要只移动 EXE，也不需要把 Qt 添加到 PATH。安装或首次启动桌宠不会静默改写个人 Agent 配置。

| 随附文件 | 用途 |
| --- | --- |
| `codex.hooks.json` | Codex 手动合并参考；推荐用设置页一键接入 |
| `antigravity.hooks.json` | Antigravity 手动合并参考；推荐用设置页一键接入 |
| `dsh-cordis-plugin.js` | DSH 的 Cordis 只读观察插件 |
| `test_bridge.ps1` | 三阶段本地收件自检，不修改 Agent 配置 |

## Codex：一键接入与信任

1. 在桌宠设置页 Codex 行点「一键接入」；检查确认框中的配置路径，再确认写入。已有文件会先备份，其他 Hook 会保留。
2. 默认配置在 `%USERPROFILE%\.codex\hooks.json`。如果桌宠进程继承了 `CODEX_HOME`，使用该目录下的 `hooks.json`；请确认它与 Codex 实际使用的 home 一致。修改环境变量后要重启桌宠和 Codex。
3. 在 Codex 中按提示信任这些 Hook。命令、匹配范围或路径改变后，可能需要重新确认。桌宠的「已接入」只表示配置和路径匹配。
4. 必要时重启 Codex，在新/现有对话执行一次查看目录等只读工具操作，检查胶囊详情中是否有对应活动。

配置使用 `SessionStart`（就绪建档，不误占运行态）、`SessionEnd`、`UserPromptSubmit`、`PreToolUse`、`PostToolUse`、`PermissionRequest`、`PreCompact`、`PostCompact`、`SubagentStart`、`SubagentStop`、`Stop`，以及支持时的 `Interrupt`；桥接会自动忽略 Codex 无落盘（`transcript_path=null`）的后台静默记忆线程。`PostToolUse.matcher` 与 `PreToolUse.matcher` 应为 `*`，否则读取、搜索及其他工具可能被过滤。使用支持这些 Hook 的 Codex 版本；如安装了 CLI，可用 `codex features list` 检查当前版本的 `hooks` 特性状态。

**手动停止、权限确认与达上限保护**：新版模板支持 `PermissionRequest`（弹窗请求你审批工具权限时立即切换为“待你确认”，点允许后继续执行自动恢复“运行中”）以及 `Interrupt`（独立标为“已暂停”，安静释放思考动画，不再误归入“待你确认”或触发打扰气泡）。已接入旧模板的用户需在升级桌宠与桥接器后，再从设置页确认「一键接入 / 修复路径」，并信任新增 Hook。仅替换 EXE 不会自动更新个人配置。

2026-11-24 隔离加载检查中，桌面版捆绑的 Codex `0.171.0-alpha.13` 能加载新事件，独立 CLI `0.134.0` 会忽略不识别的事件并继续加载其余基础 Hook；两者版本可能不同。此外，Codex 在额度耗尽报错且无 `Stop` 回调时，桌宠采用阶段分级 TTL（回合等待 `75` 秒 / 长工具 `180` 秒 / 已暂停 `300` 秒 / 待确认 `600` 秒）超时降级为「待同步」，关闭会话触发 `SessionEnd` 后立即释放。

仍有任一未隐藏且未过期的对话处于 working 时，桌宠保持 think，State Test 菜单锁定；全部工作结束后释放锁定，正常完成播放 happy 后回 idle，出错播放 error 后回 idle。全部状态跃迁模式下多 Agent 并行可各自独立弹出开始/完成轻气泡。仅待确认/暂停时不锁菜单；本地聊天、拖拽与提醒优先。

不要用桌宠配置覆盖 `config.toml` 的 `notify`，也不要手工写入信任哈希来绕过客户端授权。不能只凭 `hook/completed` 或桥接默认退出码 `0` 判断投递成功。

## Antigravity：一键接入

1. 在桌宠设置页 Antigravity 行点「一键接入」，检查目标文件后确认。全局配置为 `%USERPROFILE%\.gemini\config\hooks.json`。
2. 必要时重启 Antigravity，然后执行一次只读工具操作并展开桌宠详情。
3. 若项目有 `.agents/hooks.json`，检查是否重复配置本项目的 Hook；避免全局和项目级重复触发。

模板使用 `SessionStart`（`idle`）、`PreInvocation`、`PostInvocation`、`PostToolUse`、`Stop`。保留 `--stdin-sniff` 和 `--stdout-json {}`（桥接器支持 `256 KB` 大输入截断元数据兜底与 `--stdout-json` 引号自动兼容）。在纯思考尚未调用工具前，底部胶囊与详情列表会直观显示「思考中」；自动识别 `ask_question` 待回答及 `MAX_INVOCATIONS` / `MAX_TOKEN_BUDGET_EXCEEDED` / `USER_CANCELED` 终止原因（含取消伴随 `error` 或 `fullyIdle=false` 时独立标为「已暂停」；思考阶段软超时收紧为 `60` 秒，若客户端在首步未回调 Hook 时手动秒停，可右键胶囊或对话点选「标记为已暂停」）。本项目刻意不挂载 `PreToolUse`，不输出 `decision: allow`，以免干涉原客户端的权限审批。

优先让设置页生成命令，尤其是安装路径含空格或中文时。Codex 与 Antigravity 的命令执行环境可能不同，不要将一端的手工引号规则直接套到另一端。

## DSH：一键接入或配置个人 profile

本插件按 DSH `0.2.1-rc.2` 的 Cordis 会话接口核对并完成实测。其他版本如改变事件接口，需要重新验证。插件由 **DSH 自带的 Node 环境**加载，只使用 Node 内置模块，不需要额外安装 Node.js、npm 依赖或 Qt。

### 方式一：设置页一键接入（推荐）

1. 在桌宠 **设置 → 应用 → 快速接入外部编程 Agent** 找到 **DSH** 行，点击「一键接入」（如存在旧版 `qt-desktop-pet-status` / `QtDesktopPetBridge.exe` 残留或路径变化，按钮会自动显示「修复路径」）。
2. 若本机存在多个 DSH Profile，弹窗可选择同步写入全部 Profile 或仅指定其中一个；随后在二次确认框中核对目标 `cordis.patch.yml`、编码后的 `file:///` 插件 URL 与 `StellarPetBridge.exe` 路径后确认。写入前会自动创建 `.bak` 备份并原样保留你原有的其他补丁与注释。
3. **完全退出并重新打开 DSH**，触发一次只读工具操作，在桌宠查看 **DSH → 对话 → 活动**。只打开 DSH 而未开始任务时，没有胶囊是正常的。

### 方式二：手动编辑 `cordis.patch.yml` 参考

1. 在桌宠设置页点「打开模板目录」，找到 `dsh-cordis-plugin.js`。该文件应保留在桌宠的固定安装目录内。
2. 找到 DSH 正在使用的个人 profile。桌面版常见路径为 `%USERPROFILE%\.dsh\profiles\desktop\`，其他 profile 使用各自目录。先备份其中的 `cordis.patch.yml`；不存在时新建该文件。
3. 向 `cordis.patch.yml` 的顶层补丁数组**追加一次**下面的插入项。不要覆盖原有内容，不要重复添加同一 `id`，也不要直接改生成的 `cordis.yml`。

```yaml
- insert:
    - id: stellar-pet-status
      name: "file:///D:/Apps/StellarPet/examples/agent_bridge/dsh-cordis-plugin.js"
      config:
        bridgeExePath: "D:/Apps/StellarPet/StellarPetBridge.exe"
```

`name` 是插件的文件 URL，`bridgeExePath` 是 EXE 的绝对文件路径，两处都要替换。YAML 使用空格缩进。推荐路径中使用 `/`；如果在双引号内用 Windows `\`，需按 YAML 规则写成 `\\`。

**路径含空格或中文时**，可在 Windows PowerShell 中生成正确的文件 URL（只输出 URL，不改配置）：

```powershell
$pluginPath = 'C:\Users\你的用户名\AppData\Local\Programs\StellarPet\examples\agent_bridge\dsh-cordis-plugin.js'
([System.Uri](Get-Item -LiteralPath $pluginPath).FullName).AbsoluteUri
```

将输出原样填入 `name`。`bridgeExePath` 仍填普通绝对路径，不填 URL。如果已有旧 `qt-desktop-pet-status` 或 `stellar-pet-status` 插入项，请升级为 `stellar-pet-status` 并更新路径，最后完全重启 DSH。

插件观察 `session/event(session, event)` 和 `session/disposed`，识别回合开始、工具调用/结果、上下文压缩（`compaction/*`）、限流自动重试（`llm/retry*`）、权限等待/决定、标题更新与回合结束全部 6 种原因（含 `max-tokens` 与 `interrupted`），自动过滤无回合包裹的本地内置 UI 命令（`command/*`，如切换工作区权限预设）并对回合外手动压缩自动收尾；不订阅或修改 `approval/request`。不转发工具输出、模型消息或私有 meta。插件不替用户作权限决定。

## 详情如何阅读

- 每种 Agent 一个胶囊；同一种来源的多个对话归到同一胶囊。胶囊最多展示 4 种来源，更多来源从 `+N` 进入详情。
- 详情按 **Agent → 对话 → 活动** 展开，活动按命令、读取、搜索、修改等分类。同一次工具调用的开始/结果更新同一条，不叠加对话计数。
- 有标题时显示标题，否则用工作区名和短 ID；不会读取提示词来编造标题。缺少稳定会话 ID 时可能显示未识别对话。
- 每对话最多保存 50 条，默认最近 5 条，可以「查看全部」；对话标题旁展示本轮步数与耗时。结束/过期对话约保留 10 分钟，每来源最多保留 20 个最近对话；仅存内存，重启桌宠会清空。
- 「已结束」表示没有明确成功/失败结果；「已暂停」表示被手动中断；「待同步」表示上游后续事件未到达。单条工具失败不等于整个对话失败。只能展示客户端实际上报的工具，不能保证覆盖所有托管工具或后台任务。
- **点击切回、托盘唤起与截图联调（全状态支持）**：无论对话处于运行中、已暂停、待确认、已结束还是空闲待命，**双击胶囊**（单击带防冲突消抖展开详情）、**在详情双击对话**、**右键菜单「切回 / 唤起窗口」** 或点击通知气泡末尾 `[切回窗口 ↗]` 均可切回对应 Agent 窗口——若客户端被关进系统托盘或尚未启动，会自动从后台单实例唤起或拉起客户端；右键还支持 **「框选截图并切回此 Agent」**（自动复制选区截图到剪贴板、唤醒/前置目标窗口，并在二次校验前台窗口句柄后自动粘贴 `Ctrl+V`，剪贴板同步保留备份以防编辑器光标不在输入框）。右键也可「标记为已暂停」「隐藏此对话」及快速切换「常驻显示已接入胶囊」（默认按需浮现，可在设置页或右键菜单随时开启），底部可「清除已结束」「清空」；若已彻底退出外部客户端进程（不含隐藏到托盘运行），桌面约 1～2 秒内会自动识别并收起遗留运行态（非常驻模式下直接收起胶囊）；这些仅影响显示或切窗，不取消外部任务。
- 气泡推荐用「仅待确认与异常」，提示音可选；AI 对话与 Agent 气泡优先展示并自动内收于屏幕边界内（可见期间拖动或轻拍桌宠不会弹出微互动台词覆盖）；运行期间自动暂缓久坐关怀提醒并在收工时顺带提醒；多 Agent 并行全部收工时会在完成气泡附带本波汇总战报。

## 通道自检与排障

从安装/解压目录打开 PowerShell，先启动桌宠，再运行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File ".\examples\agent_bridge\test_bridge.ps1" `
  -BridgeExePath ".\StellarPetBridge.exe"
```

自检发送 `working → needs_input → done` 三个事件，使用 `--strict` 检查是否写入桌宠管道。输出 PASS 后还应观察胶囊的状态变化。自检通过证明本地通道可用，客户端的配置、信任、事件触发要另查。

| 现象 | 检查 |
| --- | --- |
| 自检失败、Pipe 不可达 | 桌宠是否启动、联动是否开启，是否使用同一 Windows 用户和默认管道 `StellarPet.AgentStatus.v1`；尽量两端均以普通用户运行 |
| 缺 Qt DLL、VC DLL 或 `0xC0000135` | 完整重新解压/安装；检查安全软件隔离记录。不要依赖开发机 PATH，不要从不明网站补 DLL |
| 自检成功、实际客户端无胶囊 | Hook 是否加载/受信任、实际配置 home 是否一致、是否需重启、是否真正触发工具；DSH 检查 profile、YAML 和文件 URL |
| 有状态但没有工具子条目 | Codex 的 matcher 是否为 `*`，两端参数是否保留 `--stdin-sniff`，DSH 是否更新为本目录插件；核对上游版本是否支持该事件 |
| 出现未识别或重复对话 | 检查旧 Hook/项目级 Hook 是否重复，以及上游事件是否含稳定 session/conversation ID |
| 移动或升级后失效 | 完整更新发布目录；Codex/Antigravity 点「修复路径」并按需重新信任，DSH 更新 URL 与 EXE 路径后重启 |

日常 Hook 不使用 `--strict`：桌宠没启动时应安静退出，不阻断 Agent。后台调用隐藏窗口；桥接是控制台程序，手动双击可能一闪而过，这是正常的。

## 升级与解除接入

同目录升级：先退出桌宠，完整更新文件，再检查联动。移动目录后必须修复绝对路径（三端均可在设置页点击「修复路径」：Codex 需按需重新信任，DSH 修复后需完全重启）。卸载或删除便携目录前，可在设置页对 Codex、Antigravity、DSH 分别点击「解除接入」，或使用 **设置 → 应用 → 「一键清理外部挂载与自启」** 一次性带 `.bak` 备份卸载三端 Hook 并取消开机自启。安装版覆盖升级时会自动平滑更新指向同目录旧 `QtDesktopPetBridge.exe` 的 Hook；安装版卸载确认页默认勾选「清理已挂载的外部 Agent 联动 Hook」（支持按需取消勾选）。

上报内容仅在本机流向桌宠，不传给桌宠配置的 AI 服务；活动摘要可能含命令/文件名，内置脱敏不能保证覆盖所有秘密格式，请勿主动传入凭据、完整输出、环境变量或聊天正文。

## 自定义 CLI

在安装目录使用稳定的会话标识调用桥接：

```powershell
.\StellarPetBridge.exe --source custom --session my-task --workspace MyRepo --state working --summary "正在构建"
.\StellarPetBridge.exe --source custom --session my-task --workspace MyRepo --state done --summary "构建完成"
```

支持 `working`、`needs_input`、`done`、`error`、`idle`。分层活动可用 `--packet-stdin` 传递规范化 JSON；完整开发协议见开发仓库的 `docs/StellarPet_外部Agent接入指引.md`（该内部文档不随用户包提供）。
