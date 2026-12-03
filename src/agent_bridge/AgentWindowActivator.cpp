#include "AgentWindowActivator.h"

#include "AgentStatusCodec.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QStringList>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#endif

namespace
{
bool isBrowserOrShellExclusion(const QString &processNameLower)
{
    static const QStringList excluded = {
        QStringLiteral("chrome"),
        QStringLiteral("msedge"),
        QStringLiteral("firefox"),
        QStringLiteral("brave"),
        QStringLiteral("opera"),
        QStringLiteral("vivaldi"),
        QStringLiteral("iexplore"),
        QStringLiteral("explorer"),
        QStringLiteral("applicationframehost"),
    };
    return excluded.contains(processNameLower);
}

bool isTerminalOrIdeHost(const QString &processNameLower)
{
    static const QStringList hosts = {
        QStringLiteral("windowsterminal"),
        QStringLiteral("powershell"),
        QStringLiteral("pwsh"),
        QStringLiteral("cmd"),
        QStringLiteral("conhost"),
        QStringLiteral("wezterm-gui"),
        QStringLiteral("alacritty"),
        QStringLiteral("mintty"),
        QStringLiteral("code"),
        QStringLiteral("cursor"),
        QStringLiteral("windsurf"),
        QStringLiteral("devenv"),
        QStringLiteral("clion64"),
        QStringLiteral("idea64"),
    };
    return hosts.contains(processNameLower);
}

bool isDedicatedClientProcess(const QString &sourceLower, const QString &processNameLower)
{
    if (processNameLower.isEmpty() || sourceLower.isEmpty()
        || AgentWindowActivator::isHelperOrServiceExclusion(processNameLower))
    {
        return false;
    }

    if (sourceLower == QStringLiteral("antigravity"))
    {
        return processNameLower == QStringLiteral("antigravity");
    }
    if (sourceLower == QStringLiteral("codex"))
    {
        return processNameLower == QStringLiteral("codex")
            || processNameLower == QStringLiteral("codex-app");
    }
    if (sourceLower == QStringLiteral("dsh"))
    {
        return processNameLower == QStringLiteral("deepseek harness")
            || processNameLower == QStringLiteral("dsh")
            || processNameLower.contains(QStringLiteral("deepseek"));
    }
    if (sourceLower == QStringLiteral("claude"))
    {
        return processNameLower.contains(QStringLiteral("claude"));
    }
    return processNameLower == sourceLower;
}

#ifdef Q_OS_WIN
struct ProcessNodeInfo
{
    quint32 parentPid = 0;
    QString exeBaseNameLower;
    QString fullImagePath;
};

bool isDedicatedGuiClientProcess(const QString &sourceLower, const ProcessNodeInfo &node)
{
    if (node.exeBaseNameLower.isEmpty() || sourceLower.isEmpty()
        || AgentWindowActivator::isHelperOrServiceExclusion(node.exeBaseNameLower))
    {
        return false;
    }

    const QString pathLower = QDir::fromNativeSeparators(node.fullImagePath).toLower();
    if (sourceLower == QStringLiteral("antigravity"))
    {
        return node.exeBaseNameLower == QStringLiteral("antigravity");
    }
    if (sourceLower == QStringLiteral("dsh"))
    {
        return node.exeBaseNameLower == QStringLiteral("deepseek harness")
            || node.exeBaseNameLower == QStringLiteral("dsh")
            || node.exeBaseNameLower.contains(QStringLiteral("deepseek"));
    }
    if (sourceLower == QStringLiteral("codex"))
    {
        // MSIX 版 Codex 桌面主窗口进程实际名为 WindowsApps\OpenAI.Codex_*\app\ChatGPT.exe
        if (node.exeBaseNameLower == QStringLiteral("chatgpt"))
        {
            return pathLower.contains(QStringLiteral("openai.codex"));
        }
        if (node.exeBaseNameLower == QStringLiteral("codex"))
        {
            return !pathLower.contains(QStringLiteral("/openai/codex/bin/"));
        }
        return false;
    }
    if (sourceLower == QStringLiteral("claude"))
    {
        return node.exeBaseNameLower.contains(QStringLiteral("claude"));
    }
    return node.exeBaseNameLower == sourceLower;
}

bool isAncestorBoundaryStopProcess(const QString &exeLower)
{
    static const QStringList boundaryNames = {
        QStringLiteral("explorer"),
        QStringLiteral("services"),
        QStringLiteral("svchost"),
        QStringLiteral("wininit"),
        QStringLiteral("smss"),
        QStringLiteral("csrss"),
        QStringLiteral("lsass"),
        QStringLiteral("sihost"),
        QStringLiteral("taskhostw"),
    };
    return boundaryNames.contains(exeLower);
}

QString queryProcessImagePathByPid(DWORD pid)
{
    const HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (handle == nullptr)
    {
        return {};
    }

    wchar_t buffer[MAX_PATH * 4]{};
    DWORD size = static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0]));
    QString path;
    if (QueryFullProcessImageNameW(handle, 0, buffer, &size) != FALSE && size > 0)
    {
        path = QString::fromWCharArray(buffer, static_cast<int>(size));
    }
    CloseHandle(handle);
    return path;
}

QHash<quint32, ProcessNodeInfo> captureProcessTreeSnapshot()
{
    QHash<quint32, ProcessNodeInfo> map;
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
    {
        return map;
    }

    PROCESSENTRY32W entry;
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry))
    {
        do
        {
            QString baseName = QString::fromWCharArray(entry.szExeFile).trimmed().toLower();
            if (baseName.endsWith(QStringLiteral(".exe")))
            {
                baseName.chop(4);
            }
            QString fullPath;
            if (baseName == QStringLiteral("antigravity")
                || baseName == QStringLiteral("deepseek harness")
                || baseName == QStringLiteral("dsh")
                || baseName == QStringLiteral("chatgpt")
                || baseName == QStringLiteral("codex"))
            {
                fullPath = queryProcessImagePathByPid(entry.th32ProcessID);
            }
            map.insert(
                static_cast<quint32>(entry.th32ProcessID),
                ProcessNodeInfo{static_cast<quint32>(entry.th32ParentProcessID), baseName, fullPath});
        }
        while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return map;
}

struct EnumWindowsContext
{
    quint32 selfPid = 0;
    const QHash<quint32, ProcessNodeInfo> *processMap = nullptr;
    QVector<CandidateWindowInfo> candidates;
};

BOOL CALLBACK collectTopLevelWindowProc(HWND hwnd, LPARAM lParam)
{
    auto *ctx = reinterpret_cast<EnumWindowsContext *>(lParam);
    if (ctx == nullptr || !IsWindowVisible(hwnd) || IsHungAppWindow(hwnd))
    {
        return TRUE;
    }
    if (GetWindow(hwnd, GW_OWNER) != nullptr)
    {
        return TRUE;
    }
    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((exStyle & WS_EX_TOOLWINDOW) != 0)
    {
        return TRUE;
    }

    RECT rect{};
    if (!GetWindowRect(hwnd, &rect) || rect.right <= rect.left || rect.bottom <= rect.top)
    {
        return TRUE;
    }

    const int titleLen = GetWindowTextLengthW(hwnd);
    if (titleLen <= 0)
    {
        return TRUE;
    }

    DWORD windowPid = 0;
    GetWindowThreadProcessId(hwnd, &windowPid);
    if (windowPid == 0 || windowPid == ctx->selfPid)
    {
        return TRUE;
    }

    QVector<wchar_t> titleBuffer(titleLen + 1, L'\0');
    GetWindowTextW(hwnd, titleBuffer.data(), titleLen + 1);
    const QString title = QString::fromWCharArray(titleBuffer.constData()).trimmed();
    if (title.isEmpty())
    {
        return TRUE;
    }

    CandidateWindowInfo info;
    info.windowHandle = reinterpret_cast<quintptr>(hwnd);
    info.processId = static_cast<quint32>(windowPid);
    const ProcessNodeInfo procNode = ctx->processMap->value(info.processId);
    if (procNode.exeBaseNameLower == QStringLiteral("chatgpt")
        && procNode.fullImagePath.contains(QStringLiteral("OpenAI.Codex"), Qt::CaseInsensitive))
    {
        info.processName = QStringLiteral("codex-app");
    }
    else
    {
        info.processName = procNode.exeBaseNameLower;
    }
    info.windowTitle = title;
    info.isMinimized = IsIconic(hwnd) != FALSE;
    ctx->candidates.append(info);
    return TRUE;
}

QString cleanRegistryExecutablePath(QString raw)
{
    raw = raw.trimmed();
    if (raw.startsWith(QLatin1Char('"')))
    {
        const int secondQuote = raw.indexOf(QLatin1Char('"'), 1);
        if (secondQuote > 1)
        {
            raw = raw.mid(1, secondQuote - 1);
        }
    }
    else
    {
        const int commaIdx = raw.lastIndexOf(QLatin1Char(','));
        if (commaIdx > 0 && raw.mid(commaIdx + 1).trimmed().toInt() >= 0)
        {
            const QString beforeComma = raw.left(commaIdx).trimmed();
            if (beforeComma.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive))
            {
                raw = beforeComma;
            }
        }
    }
    return QDir::fromNativeSeparators(raw.trimmed());
}

void collectUninstallExeCandidates(
    const QString &keyword,
    const QString &exeName,
    QStringList *outCandidates)
{
    static const char *roots[] = {
        "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
        "HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
    };

    for (const char *rootPath : roots)
    {
        QSettings reg(QLatin1String(rootPath), QSettings::NativeFormat);
        const QStringList groups = reg.childGroups();
        for (const QString &group : groups)
        {
            reg.beginGroup(group);
            const QString displayName = reg.value(QStringLiteral("DisplayName")).toString();
            if (displayName.contains(keyword, Qt::CaseInsensitive))
            {
                const QString iconPath = cleanRegistryExecutablePath(reg.value(QStringLiteral("DisplayIcon")).toString());
                if (iconPath.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive) && !outCandidates->contains(iconPath))
                {
                    outCandidates->append(iconPath);
                }
                const QString installDir = QDir::fromNativeSeparators(reg.value(QStringLiteral("InstallLocation")).toString().trimmed());
                if (!installDir.isEmpty())
                {
                    const QString joined = QDir(installDir).filePath(exeName);
                    if (!outCandidates->contains(joined))
                    {
                        outCandidates->append(joined);
                    }
                }
            }
            reg.endGroup();
        }
    }
}

bool launchFirstExistingExecutable(const QStringList &candidates)
{
    for (const QString &candidate : candidates)
    {
        const QString clean = QDir::fromNativeSeparators(candidate.trimmed());
        if (clean.isEmpty() || !clean.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive))
        {
            continue;
        }
        const QFileInfo info(clean);
        if (info.exists() && info.isFile())
        {
            return QProcess::startDetached(info.absoluteFilePath(), {}, info.absolutePath());
        }
    }
    return false;
}

bool tryWakeTrayOrLaunchClient(
    const QString &normalizedSource,
    const QHash<quint32, ProcessNodeInfo> &processMap,
    bool *wasRunningInBackgroundOut)
{
    bool wasRunning = false;
    QString runningExePath;
    for (auto it = processMap.constBegin(); it != processMap.constEnd(); ++it)
    {
        if (isDedicatedGuiClientProcess(normalizedSource, it.value()))
        {
            wasRunning = true;
            if (runningExePath.isEmpty() && !it.value().fullImagePath.isEmpty())
            {
                runningExePath = it.value().fullImagePath;
            }
        }
    }
    if (wasRunningInBackgroundOut != nullptr)
    {
        *wasRunningInBackgroundOut = wasRunning;
    }

    if (normalizedSource == QStringLiteral("codex"))
    {
        QSettings pkgReg(
            QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\AppModel\\Repository\\Packages"),
            QSettings::NativeFormat);
        const QStringList packageNames = pkgReg.childGroups();
        for (const QString &pkgName : packageNames)
        {
            if (!pkgName.startsWith(QStringLiteral("OpenAI.Codex_"), Qt::CaseInsensitive))
            {
                continue;
            }
            const int sepIdx = pkgName.lastIndexOf(QStringLiteral("__"));
            if (sepIdx <= 0)
            {
                continue;
            }
            const QString publisherId = pkgName.mid(sepIdx + 2).trimmed();
            if (publisherId.isEmpty())
            {
                continue;
            }
            const QString appsFolderUri = QStringLiteral("shell:AppsFolder\\OpenAI.Codex_%1!App").arg(publisherId);
            const HINSTANCE hInst = ShellExecuteW(
                nullptr,
                L"open",
                reinterpret_cast<LPCWSTR>(appsFolderUri.utf16()),
                nullptr,
                nullptr,
                SW_SHOWNORMAL);
            if (reinterpret_cast<qintptr>(hInst) > 32)
            {
                return true;
            }
        }
        return !runningExePath.isEmpty() && launchFirstExistingExecutable({runningExePath});
    }

    if (normalizedSource == QStringLiteral("dsh"))
    {
        QStringList candidates;
        if (!runningExePath.isEmpty())
        {
            candidates.append(runningExePath);
        }
        collectUninstallExeCandidates(QStringLiteral("DeepSeek Harness"), QStringLiteral("DeepSeek Harness.exe"), &candidates);
        const QString localAppData = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
        if (!localAppData.isEmpty())
        {
            candidates.append(QDir(localAppData).filePath(QStringLiteral("Programs/DeepSeek Harness/DeepSeek Harness.exe")));
        }
        candidates.append(QStringLiteral("D:/Harness/DeepSeek Harness.exe"));
        candidates.append(QStringLiteral("C:/Harness/DeepSeek Harness.exe"));
        return launchFirstExistingExecutable(candidates);
    }

    if (normalizedSource == QStringLiteral("antigravity"))
    {
        QStringList candidates;
        if (!runningExePath.isEmpty())
        {
            candidates.append(runningExePath);
        }
        const QString localAppData = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
        if (!localAppData.isEmpty())
        {
            candidates.append(QDir(localAppData).filePath(QStringLiteral("Programs/antigravity/Antigravity.exe")));
        }
        collectUninstallExeCandidates(QStringLiteral("Antigravity"), QStringLiteral("Antigravity.exe"), &candidates);
        return launchFirstExistingExecutable(candidates);
    }

    return !runningExePath.isEmpty() && launchFirstExistingExecutable({runningExePath});
}
#endif
}

bool AgentWindowActivator::isHelperOrServiceExclusion(const QString &processNameLower)
{
    static const QStringList helpers = {
        QStringLiteral("codex-windows-sandbox-service"),
        QStringLiteral("codex-computer-use-swift"),
        QStringLiteral("codex-command-runner"),
        QStringLiteral("extension-host"),
        QStringLiteral("crashpad_handler"),
    };
    return helpers.contains(processNameLower.trimmed().toLower());
}

int AgentWindowActivator::scoreCandidateWindow(
    const AgentSessionSnapshot &session,
    const CandidateWindowInfo &candidate,
    const QSet<quint32> &expandedSessionPidFamily)
{
    const QString title = candidate.windowTitle.trimmed();
    if (title.isEmpty())
    {
        return -1;
    }

    const QString procLower = candidate.processName.trimmed().toLower();
    const bool pidMatched = candidate.processId > 0 && expandedSessionPidFamily.contains(candidate.processId);

    // 防止误切看网页或文档的浏览器/文件管理器（除非精确命中调用链 PID）
    if (!pidMatched && isBrowserOrShellExclusion(procLower))
    {
        return -1;
    }

    const QString normalizedSource = AgentStatusCodec::normalizeSource(session.source);
    const QString sourceLabel = AgentStatusCodec::sourceDisplayLabel(normalizedSource);
    const bool titleMatchesSource = !sourceLabel.isEmpty()
        && title.contains(sourceLabel, Qt::CaseInsensitive);
    const bool titleMatchesWorkspace = session.workspace.trimmed().size() >= 2
        && title.contains(session.workspace.trimmed(), Qt::CaseInsensitive);
    const bool titleMatchesSessionTitle = session.title.trimmed().size() >= 2
        && title.contains(session.title.trimmed(), Qt::CaseInsensitive);

    int score = -1;
    if (pidMatched)
    {
        score = 1000;
    }
    else if (isDedicatedClientProcess(normalizedSource, procLower))
    {
        score = 400;
    }
    else if (isTerminalOrIdeHost(procLower)
             && (titleMatchesSource || titleMatchesWorkspace || titleMatchesSessionTitle))
    {
        score = 150;
    }
    else
    {
        return -1;
    }

    if (titleMatchesWorkspace)
    {
        score += 200;
    }
    if (titleMatchesSessionTitle)
    {
        score += 150;
    }
    if (titleMatchesSource)
    {
        score += 50;
    }
    if (!candidate.isMinimized)
    {
        score += 10;
    }
    return score;
}

int AgentWindowActivator::selectBestCandidateIndex(
    const AgentSessionSnapshot &session,
    const QVector<CandidateWindowInfo> &candidates,
    const QSet<quint32> &expandedSessionPidFamily)
{
    int bestIdx = -1;
    int bestScore = -1;
    for (int i = 0; i < candidates.size(); ++i)
    {
        const int candidateScore = scoreCandidateWindow(session, candidates.at(i), expandedSessionPidFamily);
        if (candidateScore > bestScore)
        {
            bestScore = candidateScore;
            bestIdx = i;
        }
    }
    return bestIdx;
}

AgentWindowSwitchResult AgentWindowActivator::activateSessionWindow(
    const AgentSessionSnapshot &session,
    bool allowLaunchOrWake)
{
    AgentWindowSwitchResult result;
    const QString sourceLabel = AgentStatusCodec::sourceDisplayLabel(session.source);

#ifdef Q_OS_WIN
    const QHash<quint32, ProcessNodeInfo> processMap = captureProcessTreeSnapshot();
    const quint32 selfPid = static_cast<quint32>(GetCurrentProcessId());

    QSet<quint32> expandedFamily;
    for (const quint32 rootPid : session.hostPids)
    {
        quint32 current = rootPid;
        for (int depth = 0; depth < 6 && current > 0 && current != 4 && current != selfPid; ++depth)
        {
            if (expandedFamily.contains(current))
            {
                break;
            }
            const auto nodeIt = processMap.constFind(current);
            if (nodeIt != processMap.constEnd() && isAncestorBoundaryStopProcess(nodeIt->exeBaseNameLower))
            {
                break;
            }
            expandedFamily.insert(current);
            if (nodeIt == processMap.constEnd())
            {
                break;
            }
            current = nodeIt->parentPid;
        }
    }

    EnumWindowsContext ctx;
    ctx.selfPid = selfPid;
    ctx.processMap = &processMap;
    EnumWindows(collectTopLevelWindowProc, reinterpret_cast<LPARAM>(&ctx));

    const int bestIdx = selectBestCandidateIndex(session, ctx.candidates, expandedFamily);
    if (bestIdx < 0)
    {
        if (allowLaunchOrWake)
        {
            bool wasRunningInBg = false;
            const QString normalizedSource = AgentStatusCodec::normalizeSource(session.source);
            if (tryWakeTrayOrLaunchClient(normalizedSource, processMap, &wasRunningInBg))
            {
                result.switched = true;
                result.launchedOrTrayWoken = true;
                result.message = wasRunningInBg
                    ? QStringLiteral("正在从后台唤起 %1 窗口…").arg(sourceLabel)
                    : QStringLiteral("正在启动 %1 客户端…").arg(sourceLabel);
                return result;
            }
        }
        result.message = QStringLiteral("未检测到正在运行或可启动的 %1 客户端。").arg(sourceLabel);
        return result;
    }

    const CandidateWindowInfo &target = ctx.candidates.at(bestIdx);
    HWND targetHwnd = reinterpret_cast<HWND>(target.windowHandle);
    result.matchedWindowTitle = target.windowTitle;

    // 仅在窗口最小化时恢复大小，保留用户原有最大化或分屏状态
    const bool wasMinimized = IsIconic(targetHwnd) != FALSE;
    if (wasMinimized)
    {
        ShowWindow(targetHwnd, SW_RESTORE);
    }

    BringWindowToTop(targetHwnd);
    SetForegroundWindow(targetHwnd);

    if (GetForegroundWindow() != targetHwnd)
    {
        const HWND fgHwnd = GetForegroundWindow();
        const DWORD fgThread = fgHwnd != nullptr ? GetWindowThreadProcessId(fgHwnd, nullptr) : 0;
        const DWORD targetThread = GetWindowThreadProcessId(targetHwnd, nullptr);
        const DWORD currentThread = GetCurrentThreadId();

        bool attachedFg = false;
        bool attachedTarget = false;
        if (fgThread != 0 && fgThread != currentThread)
        {
            attachedFg = AttachThreadInput(currentThread, fgThread, TRUE) != FALSE;
        }
        if (targetThread != 0 && targetThread != currentThread && targetThread != fgThread)
        {
            attachedTarget = AttachThreadInput(currentThread, targetThread, TRUE) != FALSE;
        }

        BringWindowToTop(targetHwnd);
        SetForegroundWindow(targetHwnd);

        if (attachedTarget)
        {
            AttachThreadInput(currentThread, targetThread, FALSE);
        }
        if (attachedFg)
        {
            AttachThreadInput(currentThread, fgThread, FALSE);
        }
    }

    if (GetForegroundWindow() == targetHwnd)
    {
        result.switched = true;
        result.restoredFromMinimized = wasMinimized;
        result.targetWindowHandle = target.windowHandle;
        result.message = QStringLiteral("已切回 %1。").arg(sourceLabel);
    }
    else
    {
        result.switched = false;
        result.message = QStringLiteral("已找到 %1 窗口，但系统限制未能自动置顶（若对方以管理员运行请手动切换）。").arg(sourceLabel);
    }
    return result;
#else
    Q_UNUSED(session);
    result.message = QStringLiteral("当前平台暂不支持自动切回 %1 窗口。").arg(sourceLabel);
    return result;
#endif
}

bool AgentWindowActivator::sendCtrlVPasteToWindow(quintptr expectedWindowHandle)
{
#ifdef Q_OS_WIN
    if (expectedWindowHandle == 0)
    {
        return false;
    }

    HWND expectedHwnd = reinterpret_cast<HWND>(expectedWindowHandle);
    if (!IsWindow(expectedHwnd) || IsIconic(expectedHwnd) || GetForegroundWindow() != expectedHwnd)
    {
        return false;
    }

    // 若用户此时物理按着修饰键或 Esc，放弃注入避免误触发组合热键
    if ((GetAsyncKeyState(VK_MENU) & 0x8000) != 0
        || (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0
        || (GetAsyncKeyState(VK_LWIN) & 0x8000) != 0
        || (GetAsyncKeyState(VK_RWIN) & 0x8000) != 0
        || (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0)
    {
        return false;
    }

    INPUT inputs[4]{};
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = VK_CONTROL;

    inputs[1].type = INPUT_KEYBOARD;
    inputs[1].ki.wVk = 'V';

    inputs[2].type = INPUT_KEYBOARD;
    inputs[2].ki.wVk = 'V';
    inputs[2].ki.dwFlags = KEYEVENTF_KEYUP;

    inputs[3].type = INPUT_KEYBOARD;
    inputs[3].ki.wVk = VK_CONTROL;
    inputs[3].ki.dwFlags = KEYEVENTF_KEYUP;

    return SendInput(4, inputs, sizeof(INPUT)) == 4;
#else
    Q_UNUSED(expectedWindowHandle);
    return false;
#endif
}

bool AgentWindowActivator::isSessionHostDefinitelyExited(const AgentSessionSnapshot &session)
{
#ifdef Q_OS_WIN
    if (session.hostPids.isEmpty())
    {
        return false;
    }

    const QHash<quint32, ProcessNodeInfo> processMap = captureProcessTreeSnapshot();
    if (processMap.isEmpty())
    {
        return false;
    }

    for (const quint32 pid : session.hostPids)
    {
        const auto it = processMap.constFind(pid);
        if (it != processMap.constEnd()
            && !isAncestorBoundaryStopProcess(it->exeBaseNameLower)
            && !isHelperOrServiceExclusion(it->exeBaseNameLower))
        {
            return false;
        }
    }

    const QString normalizedSource = AgentStatusCodec::normalizeSource(session.source);
    for (auto it = processMap.constBegin(); it != processMap.constEnd(); ++it)
    {
        if (isDedicatedGuiClientProcess(normalizedSource, it.value()))
        {
            return false;
        }
    }

    EnumWindowsContext ctx;
    ctx.selfPid = static_cast<quint32>(GetCurrentProcessId());
    ctx.processMap = &processMap;
    EnumWindows(collectTopLevelWindowProc, reinterpret_cast<LPARAM>(&ctx));
    const QSet<quint32> emptyFamily;
    return selectBestCandidateIndex(session, ctx.candidates, emptyFamily) < 0;
#else
    Q_UNUSED(session);
    return false;
#endif
}
