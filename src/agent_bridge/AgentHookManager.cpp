#include "AgentHookManager.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QSaveFile>
#include <QUrl>

#include <algorithm>

namespace
{
constexpr auto AntigravityHookKey = "stellar-pet-status";
constexpr auto LegacyAntigravityHookKey = "qt-desktop-pet-status";
constexpr auto DshPluginId = "stellar-pet-status";
constexpr auto LegacyDshPluginId = "qt-desktop-pet-status";
constexpr auto DshPluginFileName = "dsh-cordis-plugin.js";
constexpr auto BridgeExeFileName = "StellarPetBridge.exe";
constexpr auto LegacyBridgeExeFileName = "QtDesktopPetBridge.exe";

bool containsAnyBridgeExeToken(const QString &command)
{
    return command.contains(QLatin1String(BridgeExeFileName), Qt::CaseInsensitive)
        || command.contains(QLatin1String(LegacyBridgeExeFileName), Qt::CaseInsensitive);
}

QString effectiveHomePath(const QString &homeDirOverride)
{
    const QString trimmed = homeDirOverride.trimmed();
    if (!trimmed.isEmpty())
    {
        return QDir::cleanPath(QDir::fromNativeSeparators(trimmed));
    }
    return QDir::cleanPath(QDir::homePath());
}

QString normalizeComparablePath(const QString &rawPath)
{
    const QString trimmed = rawPath.trimmed();
    if (trimmed.isEmpty())
    {
        return {};
    }

    QString forward = QDir::fromNativeSeparators(trimmed);
    const QFileInfo info(forward);
    if (info.isAbsolute())
    {
        return QDir::cleanPath(info.absoluteFilePath());
    }
    return QDir::cleanPath(forward);
}

bool pathsEqual(const QString &left, const QString &right)
{
    const QString cleanLeft = normalizeComparablePath(left);
    const QString cleanRight = normalizeComparablePath(right);
    if (cleanLeft.isEmpty() || cleanRight.isEmpty())
    {
        return false;
    }

#ifdef Q_OS_WIN
    return cleanLeft.compare(cleanRight, Qt::CaseInsensitive) == 0;
#else
    return cleanLeft.compare(cleanRight, Qt::CaseSensitive) == 0;
#endif
}

bool needsCmdShellQuoting(const QString &value)
{
    for (const QChar ch : value)
    {
        if (ch.isSpace()
            || ch == QLatin1Char('"')
            || ch == QLatin1Char('&')
            || ch == QLatin1Char('|')
            || ch == QLatin1Char('^')
            || ch == QLatin1Char('<')
            || ch == QLatin1Char('>')
            || ch == QLatin1Char('(')
            || ch == QLatin1Char(')')
            || ch == QLatin1Char('%')
            || ch == QLatin1Char('!'))
        {
            return true;
        }
    }
    return false;
}

QString quoteCliArgument(const QString &arg)
{
    if (!arg.isEmpty() && !needsCmdShellQuoting(arg))
    {
        return arg;
    }

    QString escaped = arg;
    escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

bool isOurBridgeCommandForTarget(AgentHookTarget target, const QString &command)
{
    if (!containsAnyBridgeExeToken(command))
    {
        return false;
    }

    if (target == AgentHookTarget::Codex)
    {
        return command.contains(QStringLiteral("--source codex"), Qt::CaseInsensitive)
            || command.contains(QStringLiteral("--source \"codex\""), Qt::CaseInsensitive);
    }

    return command.contains(QStringLiteral("--source antigravity"), Qt::CaseInsensitive)
        || command.contains(QStringLiteral("--source \"antigravity\""), Qt::CaseInsensitive)
        || command.contains(QStringLiteral("--source agy"), Qt::CaseInsensitive);
}

QJsonObject buildCommandHandlerObject(const QString &command, int timeoutSec = 5)
{
    QJsonObject handler;
    handler.insert(QStringLiteral("type"), QStringLiteral("command"));
    handler.insert(QStringLiteral("command"), command);
    handler.insert(QStringLiteral("timeout"), timeoutSec);
    return handler;
}

QString buildTargetCommand(
    const QString &bridgeExePath,
    const QString &source,
    const QString &state,
    const QString &summary = {},
    bool withStdoutJson = false)
{
    QStringList args{
        QStringLiteral("--source"), source,
        QStringLiteral("--state"), state,
    };
    if (!summary.isEmpty())
    {
        args << QStringLiteral("--summary") << summary;
    }
    args << QStringLiteral("--stdin-sniff");
    if (withStdoutJson)
    {
        args << QStringLiteral("--stdout-json") << QStringLiteral("{}");
    }
    return AgentHookManager::buildSafeCommand(bridgeExePath, args);
}

QJsonObject buildAntigravityHookEntry(const QString &bridgeExePath)
{
    const QString source = QStringLiteral("antigravity");
    const QString startCmd = buildTargetCommand(bridgeExePath, source, QStringLiteral("idle"), QStringLiteral("对话已就绪"), true);
    const QString preInvokeCmd = buildTargetCommand(bridgeExePath, source, QStringLiteral("working"), QStringLiteral("正在思考"), true);
    const QString postInvokeCmd = buildTargetCommand(bridgeExePath, source, QStringLiteral("working"), {}, true);
    const QString postToolCmd = buildTargetCommand(bridgeExePath, source, QStringLiteral("working"), {}, true);
    const QString stopCmd = buildTargetCommand(bridgeExePath, source, QStringLiteral("done"), {}, true);

    QJsonObject postToolGroup;
    postToolGroup.insert(QStringLiteral("matcher"), QStringLiteral("*"));
    postToolGroup.insert(QStringLiteral("hooks"), QJsonArray{buildCommandHandlerObject(postToolCmd)});

    // 刻意不挂载 PreToolUse，避免 Hook 响应绕过 Antigravity 工具权限审批门禁
    QJsonObject entry;
    entry.insert(QStringLiteral("enabled"), true);
    entry.insert(QStringLiteral("SessionStart"), QJsonArray{buildCommandHandlerObject(startCmd)});
    entry.insert(QStringLiteral("PreInvocation"), QJsonArray{buildCommandHandlerObject(preInvokeCmd)});
    entry.insert(QStringLiteral("PostInvocation"), QJsonArray{buildCommandHandlerObject(postInvokeCmd)});
    entry.insert(QStringLiteral("PostToolUse"), QJsonArray{postToolGroup});
    entry.insert(QStringLiteral("Stop"), QJsonArray{buildCommandHandlerObject(stopCmd)});
    return entry;
}

QJsonArray stripCodexBridgeFromHandlersArray(const QJsonArray &handlers, bool *removedAny = nullptr)
{
    QJsonArray kept;
    for (const QJsonValue &item : handlers)
    {
        if (item.isObject())
        {
            const QString cmd = item.toObject().value(QStringLiteral("command")).toString();
            if (isOurBridgeCommandForTarget(AgentHookTarget::Codex, cmd))
            {
                if (removedAny != nullptr)
                {
                    *removedAny = true;
                }
                continue;
            }
        }
        kept.append(item);
    }
    return kept;
}

QJsonArray stripCodexBridgeFromEventGroups(const QJsonArray &groups, bool *removedAny = nullptr)
{
    QJsonArray keptGroups;
    for (const QJsonValue &groupValue : groups)
    {
        if (!groupValue.isObject())
        {
            keptGroups.append(groupValue);
            continue;
        }

        QJsonObject groupObj = groupValue.toObject();
        const QJsonValue innerHooksVal = groupObj.value(QStringLiteral("hooks"));
        if (!innerHooksVal.isArray())
        {
            const QString directCmd = groupObj.value(QStringLiteral("command")).toString();
            if (isOurBridgeCommandForTarget(AgentHookTarget::Codex, directCmd))
            {
                if (removedAny != nullptr)
                {
                    *removedAny = true;
                }
                continue;
            }
            keptGroups.append(groupObj);
            continue;
        }

        const QJsonArray filteredHandlers = stripCodexBridgeFromHandlersArray(innerHooksVal.toArray(), removedAny);
        if (filteredHandlers.isEmpty())
        {
            continue;
        }
        groupObj.insert(QStringLiteral("hooks"), filteredHandlers);
        keptGroups.append(groupObj);
    }
    return keptGroups;
}

void collectCodexBridgeCommands(const QJsonObject &hooksObj, QStringList *commandsOut)
{
    for (auto it = hooksObj.constBegin(); it != hooksObj.constEnd(); ++it)
    {
        if (!it.value().isArray())
        {
            continue;
        }

        const QJsonArray groups = it.value().toArray();
        for (const QJsonValue &groupVal : groups)
        {
            if (!groupVal.isObject())
            {
                continue;
            }
            const QJsonObject groupObj = groupVal.toObject();
            const QString directCmd = groupObj.value(QStringLiteral("command")).toString();
            if (isOurBridgeCommandForTarget(AgentHookTarget::Codex, directCmd))
            {
                commandsOut->append(directCmd);
            }
            const QJsonValue innerVal = groupObj.value(QStringLiteral("hooks"));
            if (innerVal.isArray())
            {
                for (const QJsonValue &handlerVal : innerVal.toArray())
                {
                    if (!handlerVal.isObject())
                    {
                        continue;
                    }
                    const QString cmd = handlerVal.toObject().value(QStringLiteral("command")).toString();
                    if (isOurBridgeCommandForTarget(AgentHookTarget::Codex, cmd))
                    {
                        commandsOut->append(cmd);
                    }
                }
            }
        }
    }
}

void collectAntigravityBridgeCommands(const QJsonObject &entryObj, QStringList *commandsOut)
{
    for (auto it = entryObj.constBegin(); it != entryObj.constEnd(); ++it)
    {
        if (!it.value().isArray())
        {
            continue;
        }
        for (const QJsonValue &item : it.value().toArray())
        {
            if (!item.isObject())
            {
                continue;
            }
            const QJsonObject obj = item.toObject();
            const QString directCmd = obj.value(QStringLiteral("command")).toString();
            if (!directCmd.isEmpty() && containsAnyBridgeExeToken(directCmd))
            {
                commandsOut->append(directCmd);
            }
            const QJsonValue nested = obj.value(QStringLiteral("hooks"));
            if (nested.isArray())
            {
                for (const QJsonValue &nestedItem : nested.toArray())
                {
                    if (!nestedItem.isObject())
                    {
                        continue;
                    }
                    const QString nestedCmd = nestedItem.toObject().value(QStringLiteral("command")).toString();
                    if (!nestedCmd.isEmpty() && containsAnyBridgeExeToken(nestedCmd))
                    {
                        commandsOut->append(nestedCmd);
                    }
                }
            }
        }
    }
}

void appendCodexEventGroup(
    QJsonObject *hooksObj,
    const QString &eventName,
    const QString &matcher,
    const QString &command,
    int timeoutSec = 5)
{
    QJsonArray groups = hooksObj->value(eventName).toArray();
    QJsonObject newGroup;
    if (!matcher.isEmpty())
    {
        newGroup.insert(QStringLiteral("matcher"), matcher);
    }
    newGroup.insert(QStringLiteral("hooks"), QJsonArray{buildCommandHandlerObject(command, timeoutSec)});
    groups.append(newGroup);
    hooksObj->insert(eventName, groups);
}

bool readJsonObjectFile(const QString &filePath, QJsonObject *rootOut, bool *existsOut, QString *errorMessage)
{
    *existsOut = QFileInfo::exists(filePath);
    if (!*existsOut)
    {
        *rootOut = QJsonObject();
        return true;
    }

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("无法读取配置文件：%1").arg(file.errorString());
        }
        return false;
    }

    const QByteArray raw = file.readAll();
    file.close();
    if (raw.trimmed().isEmpty())
    {
        *rootOut = QJsonObject();
        return true;
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("配置文件不是合法的 JSON 对象（%1），为避免损坏原配置已中止修改。")
                .arg(parseError.errorString());
        }
        return false;
    }

    *rootOut = doc.object();
    return true;
}

bool createBackupIfFileExists(const QString &filePath, QString *backupPathOut, QString *errorMessage)
{
    backupPathOut->clear();
    if (!QFileInfo::exists(filePath))
    {
        return true;
    }

    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QString candidate = filePath + QStringLiteral(".bak.") + stamp;
    int suffix = 1;
    while (QFileInfo::exists(candidate))
    {
        candidate = QStringLiteral("%1.bak.%2-%3").arg(filePath, stamp).arg(suffix);
        ++suffix;
    }

    if (!QFile::copy(filePath, candidate))
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("创建备份文件失败：%1").arg(QDir::toNativeSeparators(candidate));
        }
        return false;
    }

    *backupPathOut = candidate;
    return true;
}

bool writeBytesAtomically(const QString &filePath, const QByteArray &encoded, QString *errorMessage)
{
    const QFileInfo info(filePath);
    if (!QDir().mkpath(info.absolutePath()))
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("无法创建配置目录：%1")
                .arg(QDir::toNativeSeparators(info.absolutePath()));
        }
        return false;
    }

    QSaveFile saveFile(filePath);
    if (!saveFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("无法写入配置文件：%1").arg(saveFile.errorString());
        }
        return false;
    }

    if (saveFile.write(encoded) != encoded.size() || !saveFile.commit())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("提交配置文件写入失败：%1").arg(saveFile.errorString());
        }
        saveFile.cancelWriting();
        return false;
    }

    return true;
}

bool writeJsonAtomically(const QString &filePath, const QJsonObject &rootObj, QString *errorMessage)
{
    return writeBytesAtomically(filePath, QJsonDocument(rootObj).toJson(QJsonDocument::Indented), errorMessage);
}

QString escapeYamlDoubleQuotedString(const QString &value)
{
    QString out;
    out.reserve(value.size() + 8);
    for (const QChar ch : value)
    {
        if (ch == QLatin1Char('\\'))
        {
            out += QStringLiteral("\\\\");
        }
        else if (ch == QLatin1Char('"'))
        {
            out += QStringLiteral("\\\"");
        }
        else if (ch == QLatin1Char('\n'))
        {
            out += QStringLiteral("\\n");
        }
        else if (ch == QLatin1Char('\r'))
        {
            out += QStringLiteral("\\r");
        }
        else if (ch == QLatin1Char('\t'))
        {
            out += QStringLiteral("\\t");
        }
        else
        {
            out += ch;
        }
    }
    return out;
}

QString stripYamlInlineComment(const QString &rawLine, bool *unclosedQuoteOut = nullptr)
{
    bool inSingle = false;
    bool inDouble = false;
    int commentPos = -1;
    for (int i = 0; i < rawLine.size(); ++i)
    {
        const QChar ch = rawLine.at(i);
        if (inSingle)
        {
            if (ch == QLatin1Char('\''))
            {
                if (i + 1 < rawLine.size() && rawLine.at(i + 1) == QLatin1Char('\''))
                {
                    ++i;
                }
                else
                {
                    inSingle = false;
                }
            }
        }
        else if (inDouble)
        {
            if (ch == QLatin1Char('\\'))
            {
                ++i;
            }
            else if (ch == QLatin1Char('"'))
            {
                inDouble = false;
            }
        }
        else
        {
            if (ch == QLatin1Char('\''))
            {
                inSingle = true;
            }
            else if (ch == QLatin1Char('"'))
            {
                inDouble = true;
            }
            else if (ch == QLatin1Char('#') && (i == 0 || rawLine.at(i - 1).isSpace()))
            {
                commentPos = i;
                break;
            }
        }
    }

    if (unclosedQuoteOut != nullptr)
    {
        *unclosedQuoteOut = inSingle || inDouble;
    }

    QString stripped = (commentPos >= 0) ? rawLine.left(commentPos) : rawLine;
    while (!stripped.isEmpty() && stripped.back().isSpace())
    {
        stripped.chop(1);
    }
    return stripped;
}

bool isYamlBlankOrCommentLine(const QString &line)
{
    return stripYamlInlineComment(line).trimmed().isEmpty();
}

bool isYamlDocumentBoundaryLine(const QString &line, const QString &marker)
{
    return stripYamlInlineComment(line).trimmed() == marker;
}

QString unquoteYamlScalar(const QString &rawValue, bool *unclosedQuoteOut = nullptr)
{
    const QString trimmed = rawValue.trimmed();
    if (trimmed.isEmpty())
    {
        return {};
    }

    if (trimmed.front() == QLatin1Char('"'))
    {
        if (trimmed.size() < 2 || trimmed.back() != QLatin1Char('"'))
        {
            if (unclosedQuoteOut != nullptr)
            {
                *unclosedQuoteOut = true;
            }
            return trimmed;
        }
        const QString inner = trimmed.mid(1, trimmed.size() - 2);
        QString out;
        out.reserve(inner.size());
        for (int i = 0; i < inner.size(); ++i)
        {
            const QChar ch = inner.at(i);
            if (ch == QLatin1Char('\\') && i + 1 < inner.size())
            {
                const QChar next = inner.at(++i);
                switch (next.unicode())
                {
                case '\\': out += QLatin1Char('\\'); break;
                case '"': out += QLatin1Char('"'); break;
                case '/': out += QLatin1Char('/'); break;
                case 'n': out += QLatin1Char('\n'); break;
                case 'r': out += QLatin1Char('\r'); break;
                case 't': out += QLatin1Char('\t'); break;
                default: out += next; break;
                }
            }
            else
            {
                out += ch;
            }
        }
        return out;
    }

    if (trimmed.front() == QLatin1Char('\''))
    {
        if (trimmed.size() < 2 || trimmed.back() != QLatin1Char('\''))
        {
            if (unclosedQuoteOut != nullptr)
            {
                *unclosedQuoteOut = true;
            }
            return trimmed;
        }
        QString inner = trimmed.mid(1, trimmed.size() - 2);
        inner.replace(QStringLiteral("''"), QStringLiteral("'"));
        return inner;
    }

    return trimmed;
}

struct ParsedYamlLine
{
    int indent = 0;
    bool blankOrComment = true;
    bool isSeqItem = false;
    bool hasKey = false;
    bool hasInlineFlow = false;
    bool hasInvalidSyntax = false;
    QString key;
    QString value;
};

ParsedYamlLine parseYamlLine(const QString &rawLine)
{
    ParsedYamlLine parsed;
    while (parsed.indent < rawLine.size() && rawLine.at(parsed.indent) == QLatin1Char(' '))
    {
        ++parsed.indent;
    }

    bool unclosedQuote = false;
    QString content = stripYamlInlineComment(rawLine.mid(parsed.indent), &unclosedQuote);
    if (unclosedQuote)
    {
        parsed.hasInvalidSyntax = true;
    }

    if (content.isEmpty())
    {
        parsed.blankOrComment = true;
        return parsed;
    }

    parsed.blankOrComment = false;
    if (content == QStringLiteral("-"))
    {
        parsed.isSeqItem = true;
        return parsed;
    }
    if (content.size() >= 2 && content.at(0) == QLatin1Char('-') && content.at(1).isSpace())
    {
        parsed.isSeqItem = true;
        content = content.mid(1).trimmed();
    }

    if (content.isEmpty())
    {
        return parsed;
    }

    if (content.startsWith(QLatin1Char('{')) || content.startsWith(QLatin1Char('[')))
    {
        parsed.hasInlineFlow = true;
        return parsed;
    }

    bool inSingle = false;
    bool inDouble = false;
    int colonIdx = -1;
    for (int i = 0; i < content.size(); ++i)
    {
        const QChar ch = content.at(i);
        if (inSingle)
        {
            if (ch == QLatin1Char('\''))
            {
                if (i + 1 < content.size() && content.at(i + 1) == QLatin1Char('\''))
                {
                    ++i;
                }
                else
                {
                    inSingle = false;
                }
            }
        }
        else if (inDouble)
        {
            if (ch == QLatin1Char('\\'))
            {
                ++i;
            }
            else if (ch == QLatin1Char('"'))
            {
                inDouble = false;
            }
        }
        else
        {
            if (ch == QLatin1Char('\''))
            {
                inSingle = true;
            }
            else if (ch == QLatin1Char('"'))
            {
                inDouble = true;
            }
            else if (ch == QLatin1Char(':') && (i + 1 == content.size() || content.at(i + 1).isSpace()))
            {
                colonIdx = i;
                break;
            }
        }
    }

    if (colonIdx > 0)
    {
        parsed.hasKey = true;
        bool badQuote = false;
        parsed.key = unquoteYamlScalar(content.left(colonIdx), &badQuote);
        const QString rawVal = content.mid(colonIdx + 1).trimmed();
        if (rawVal.startsWith(QLatin1Char('{')) || rawVal.startsWith(QLatin1Char('[')))
        {
            parsed.hasInlineFlow = true;
        }
        parsed.value = unquoteYamlScalar(rawVal, &badQuote);
        if (badQuote)
        {
            parsed.hasInvalidSyntax = true;
        }
    }

    return parsed;
}

bool textMentionsDshPlugin(const QString &blockText)
{
    return blockText.contains(QLatin1String(DshPluginId), Qt::CaseInsensitive)
        || blockText.contains(QLatin1String(LegacyDshPluginId), Qt::CaseInsensitive)
        || blockText.contains(QLatin1String(DshPluginFileName), Qt::CaseInsensitive)
        || containsAnyBridgeExeToken(blockText);
}

struct ParsedDshPluginEntry
{
    QString id;
    QString nameUrl;
    QString bridgeExePath;
};

struct DshPatchDocument
{
    bool fileExists = false;
    bool hasUtf8Bom = false;
    bool usesCrlf = true;
    bool valid = true;
    QString errorMessage;
    QStringList headerLines;
    QStringList footerLines;
    QList<QStringList> remainingBlocks;
    QList<ParsedDshPluginEntry> matchedEntries;
};

struct LogicalYamlLine
{
    QString text;
    int rawStartIdx = 0;
    int rawEndIdx = 0;
};

void scanYamlQuoteSegment(
    const QString &segment,
    int startIdx,
    bool *inSingleOut,
    bool *inDoubleOut,
    bool *escapedContOut)
{
    bool inSingle = *inSingleOut;
    bool inDouble = *inDoubleOut;
    bool escapedCont = false;

    for (int i = startIdx; i < segment.size(); ++i)
    {
        const QChar ch = segment.at(i);
        if (inSingle)
        {
            if (ch == QLatin1Char('\''))
            {
                if (i + 1 < segment.size() && segment.at(i + 1) == QLatin1Char('\''))
                {
                    ++i;
                }
                else
                {
                    inSingle = false;
                }
            }
        }
        else if (inDouble)
        {
            if (ch == QLatin1Char('\\'))
            {
                if (i + 1 < segment.size())
                {
                    ++i;
                }
                else
                {
                    escapedCont = true;
                }
            }
            else if (ch == QLatin1Char('"'))
            {
                inDouble = false;
            }
        }
        else
        {
            if (ch == QLatin1Char('\''))
            {
                inSingle = true;
            }
            else if (ch == QLatin1Char('"'))
            {
                inDouble = true;
            }
            else if (ch == QLatin1Char('#') && (i == 0 || segment.at(i - 1).isSpace()))
            {
                break;
            }
        }
    }

    *inSingleOut = inSingle;
    *inDoubleOut = inDouble;
    *escapedContOut = escapedCont;
}

void trimTrailingHorizontalWhitespace(QString *text)
{
    while (!text->isEmpty()
           && (text->back() == QLatin1Char(' ') || text->back() == QLatin1Char('\t')))
    {
        text->chop(1);
    }
}

QString stripLeadingHorizontalWhitespace(const QString &text)
{
    int idx = 0;
    while (idx < text.size()
           && (text.at(idx) == QLatin1Char(' ') || text.at(idx) == QLatin1Char('\t')))
    {
        ++idx;
    }
    return text.mid(idx);
}

bool coalesceYamlQuotedLines(
    const QStringList &rawLines,
    QList<LogicalYamlLine> *outLogicalLines,
    QString *errorMessage)
{
    outLogicalLines->clear();
    for (int i = 0; i < rawLines.size(); ++i)
    {
        const QString &firstRaw = rawLines.at(i);
        bool inSingle = false;
        bool inDouble = false;
        bool escapedCont = false;
        scanYamlQuoteSegment(firstRaw, 0, &inSingle, &inDouble, &escapedCont);

        if (!inSingle && !inDouble)
        {
            outLogicalLines->append(LogicalYamlLine{firstRaw, i, i});
            continue;
        }

        const int startIdx = i;
        QString accum = firstRaw;
        if (escapedCont && !accum.isEmpty() && accum.back() == QLatin1Char('\\'))
        {
            accum.chop(1);
        }
        else
        {
            trimTrailingHorizontalWhitespace(&accum);
        }

        int pendingBlankLines = 0;
        while ((inSingle || inDouble) && (i + 1) < rawLines.size())
        {
            ++i;
            const QString trimmedLead = stripLeadingHorizontalWhitespace(rawLines.at(i));

            if (escapedCont)
            {
                escapedCont = false;
                const int appendOffset = accum.size();
                accum += trimmedLead;
                scanYamlQuoteSegment(accum, appendOffset, &inSingle, &inDouble, &escapedCont);
            }
            else if (trimmedLead.isEmpty())
            {
                ++pendingBlankLines;
                continue;
            }
            else
            {
                if (pendingBlankLines > 0)
                {
                    const QString breaks = inDouble
                        ? QStringLiteral("\\n").repeated(pendingBlankLines)
                        : QStringLiteral("\n").repeated(pendingBlankLines);
                    accum += breaks;
                    pendingBlankLines = 0;
                }
                else
                {
                    accum += QLatin1Char(' ');
                }
                const int appendOffset = accum.size();
                accum += trimmedLead;
                scanYamlQuoteSegment(accum, appendOffset, &inSingle, &inDouble, &escapedCont);
            }

            if (inSingle || inDouble)
            {
                if (escapedCont && !accum.isEmpty() && accum.back() == QLatin1Char('\\'))
                {
                    accum.chop(1);
                }
                else
                {
                    trimTrailingHorizontalWhitespace(&accum);
                }
            }
        }

        if (inSingle || inDouble)
        {
            if (errorMessage != nullptr)
            {
                *errorMessage = QStringLiteral("cordis.patch.yml 存在未闭合引号，为保护原配置已中止修改。");
            }
            return false;
        }

        outLogicalLines->append(LogicalYamlLine{accum, startIdx, i});
    }

    return true;
}

bool isOurDedicatedDshCommentLine(const QString &line)
{
    const QString trimmed = line.trimmed();
    if (!trimmed.startsWith(QLatin1Char('#')))
    {
        return false;
    }

    return trimmed.contains(QStringLiteral("QtDesktopPet"), Qt::CaseInsensitive)
        || trimmed.contains(QStringLiteral("StellarPet"), Qt::CaseInsensitive)
        || trimmed.contains(QLatin1String(DshPluginId), Qt::CaseInsensitive)
        || trimmed.contains(QLatin1String(LegacyDshPluginId), Qt::CaseInsensitive)
        || trimmed.contains(QLatin1String(DshPluginFileName), Qt::CaseInsensitive);
}

void stripTrailingDedicatedDshComments(QStringList *lines)
{
    while (!lines->isEmpty() && isOurDedicatedDshCommentLine(lines->back()))
    {
        lines->removeLast();
    }
}

bool analyzeInsertSubItems(
    const QList<LogicalYamlLine> &logicalBlock,
    const QStringList &bodyLines,
    QList<ParsedDshPluginEntry> *entriesOut,
    QStringList *cleanedBlockLinesOut,
    bool *removedAllOut,
    QString *errorMessage)
{
    if (logicalBlock.isEmpty())
    {
        cleanedBlockLinesOut->clear();
        *removedAllOut = false;
        return true;
    }

    const int blockRawStart = logicalBlock.first().rawStartIdx;
    const int blockRawEnd = logicalBlock.last().rawEndIdx;
    const QStringList fullRawBlock = bodyLines.mid(blockRawStart, blockRawEnd - blockRawStart + 1);

    int firstChildIdx = -1;
    int subIndent = -1;
    for (int i = 1; i < logicalBlock.size(); ++i)
    {
        const ParsedYamlLine parsed = parseYamlLine(logicalBlock.at(i).text);
        if (parsed.blankOrComment)
        {
            continue;
        }
        if (parsed.hasInvalidSyntax)
        {
            if (errorMessage != nullptr)
            {
                *errorMessage = QStringLiteral("cordis.patch.yml 存在未闭合引号，为保护原配置已中止修改。");
            }
            return false;
        }
        firstChildIdx = i;
        subIndent = parsed.indent;
        if (subIndent <= 0 || !parsed.isSeqItem)
        {
            if (textMentionsDshPlugin(fullRawBlock.join(QLatin1Char('\n'))))
            {
                if (errorMessage != nullptr)
                {
                    *errorMessage = QStringLiteral("cordis.patch.yml 中 insert 区块不是合法的列表结构，请手动核对后再操作。");
                }
                return false;
            }
            *cleanedBlockLinesOut = fullRawBlock;
            *removedAllOut = false;
            return true;
        }
        break;
    }

    if (firstChildIdx < 0)
    {
        *cleanedBlockLinesOut = fullRawBlock;
        *removedAllOut = false;
        return true;
    }

    struct SubItemChunk
    {
        QList<LogicalYamlLine> logicalLines;
        bool isOurs = false;
    };
    QList<SubItemChunk> subItems;
    const QStringList insertHeaderAndLeadComments = bodyLines.mid(
        blockRawStart,
        logicalBlock.at(firstChildIdx).rawStartIdx - blockRawStart);

    SubItemChunk current;
    for (int i = firstChildIdx; i < logicalBlock.size(); ++i)
    {
        const LogicalYamlLine &logical = logicalBlock.at(i);
        const ParsedYamlLine parsed = parseYamlLine(logical.text);
        if (!parsed.blankOrComment && parsed.indent == subIndent && parsed.isSeqItem && !current.logicalLines.isEmpty())
        {
            subItems.append(current);
            current = SubItemChunk();
        }
        current.logicalLines.append(logical);
    }
    if (!current.logicalLines.isEmpty())
    {
        subItems.append(current);
    }

    int oursCount = 0;
    for (SubItemChunk &item : subItems)
    {
        const int itemRawStart = item.logicalLines.first().rawStartIdx;
        const int itemRawEnd = item.logicalLines.last().rawEndIdx;
        const QString joinedRaw = bodyLines.mid(itemRawStart, itemRawEnd - itemRawStart + 1).join(QLatin1Char('\n'));

        ParsedDshPluginEntry entry;
        bool hasFlow = false;
        bool hasSyntaxError = false;
        bool inConfigSection = false;
        int configIndent = -1;

        for (const LogicalYamlLine &logical : item.logicalLines)
        {
            const ParsedYamlLine parsed = parseYamlLine(logical.text);
            if (parsed.blankOrComment)
            {
                continue;
            }
            if (parsed.hasInvalidSyntax)
            {
                hasSyntaxError = true;
            }
            if (parsed.hasInlineFlow)
            {
                hasFlow = true;
            }
            if (!parsed.hasKey)
            {
                continue;
            }

            if (inConfigSection && parsed.indent <= configIndent && !parsed.isSeqItem)
            {
                inConfigSection = false;
            }

            if (parsed.key == QStringLiteral("id"))
            {
                entry.id = parsed.value.trimmed();
                inConfigSection = false;
            }
            else if (parsed.key == QStringLiteral("name"))
            {
                entry.nameUrl = parsed.value.trimmed();
                inConfigSection = false;
            }
            else if (parsed.key == QStringLiteral("config") && parsed.value.isEmpty())
            {
                inConfigSection = true;
                configIndent = parsed.indent;
            }
            else if (inConfigSection && parsed.key == QStringLiteral("bridgeExePath"))
            {
                entry.bridgeExePath = parsed.value.trimmed();
            }
        }

        const bool idMatches = entry.id.compare(QLatin1String(DshPluginId), Qt::CaseInsensitive) == 0
            || entry.id.compare(QLatin1String(LegacyDshPluginId), Qt::CaseInsensitive) == 0;
        const bool nameMatches = entry.nameUrl.contains(QLatin1String(DshPluginFileName), Qt::CaseInsensitive);
        const bool bridgeMatches = containsAnyBridgeExeToken(entry.bridgeExePath);

        item.isOurs = idMatches || nameMatches || bridgeMatches || textMentionsDshPlugin(joinedRaw);
        if (item.isOurs)
        {
            if (hasSyntaxError || hasFlow)
            {
                if (errorMessage != nullptr)
                {
                    *errorMessage = QStringLiteral("检测到 cordis.patch.yml 中本项目条目的语法包含流式内联结构或未闭合引号，请手动整理后再操作。");
                }
                return false;
            }
            ++oursCount;
            entriesOut->append(entry);
        }
    }

    if (oursCount == subItems.size())
    {
        cleanedBlockLinesOut->clear();
        *removedAllOut = true;
        return true;
    }

    if (oursCount == 0)
    {
        *cleanedBlockLinesOut = fullRawBlock;
        *removedAllOut = false;
        return true;
    }

    // 同一 - insert: 下同时混有其他插件时，保留头部与其他插件原始物理行，并留住不专属本项目的纯粹注释行
    QStringList rebuilt = insertHeaderAndLeadComments;
    for (const SubItemChunk &item : subItems)
    {
        const int itemRawStart = item.logicalLines.first().rawStartIdx;
        const int itemRawEnd = item.logicalLines.last().rawEndIdx;
        const QStringList rawItemLines = bodyLines.mid(itemRawStart, itemRawEnd - itemRawStart + 1);
        if (!item.isOurs)
        {
            rebuilt.append(rawItemLines);
        }
        else
        {
            for (const QString &line : rawItemLines)
            {
                if (!line.trimmed().isEmpty()
                    && isYamlBlankOrCommentLine(line)
                    && !isOurDedicatedDshCommentLine(line))
                {
                    rebuilt.append(line);
                }
            }
        }
    }
    *cleanedBlockLinesOut = rebuilt;
    *removedAllOut = false;
    return true;
}

DshPatchDocument readAndAnalyzeDshPatchFile(const QString &filePath)
{
    DshPatchDocument doc;
    doc.fileExists = QFileInfo::exists(filePath);
    if (!doc.fileExists)
    {
        return doc;
    }

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
    {
        doc.valid = false;
        doc.errorMessage = QStringLiteral("无法读取 DSH 配置文件：%1").arg(file.errorString());
        return doc;
    }

    QByteArray rawBytes = file.readAll();
    file.close();
    if (rawBytes.contains('\0'))
    {
        doc.valid = false;
        doc.errorMessage = QStringLiteral("cordis.patch.yml 包含空字节，不是合法的文本 YAML 文件。");
        return doc;
    }

    if (rawBytes.startsWith("\xEF\xBB\xBF"))
    {
        doc.hasUtf8Bom = true;
        rawBytes.remove(0, 3);
    }

    doc.usesCrlf = rawBytes.contains("\r\n");
    if (rawBytes.trimmed().isEmpty())
    {
        return doc;
    }

    QString normalizedText = QString::fromUtf8(rawBytes);
    normalizedText.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalizedText.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    QStringList allLines = normalizedText.split(QLatin1Char('\n'));
    if (!allLines.isEmpty() && allLines.back().isEmpty() && normalizedText.endsWith(QLatin1Char('\n')))
    {
        allLines.removeLast();
    }

    for (const QString &line : allLines)
    {
        const QString trimmedLine = line.trimmed();
        if (trimmedLine.isEmpty() || trimmedLine.startsWith(QLatin1Char('#')))
        {
            continue;
        }
        int ws = 0;
        while (ws < line.size() && (line.at(ws) == QLatin1Char(' ') || line.at(ws) == QLatin1Char('\t')))
        {
            if (line.at(ws) == QLatin1Char('\t'))
            {
                doc.valid = false;
                doc.errorMessage = QStringLiteral("cordis.patch.yml 存在 Tab 缩进，不符合 YAML 规范，已中止自动修改。");
                return doc;
            }
            ++ws;
        }
    }

    int startIdx = 0;
    while (startIdx < allLines.size())
    {
        const QString &line = allLines.at(startIdx);
        if (isYamlBlankOrCommentLine(line))
        {
            doc.headerLines.append(line);
            ++startIdx;
            continue;
        }
        if (isYamlDocumentBoundaryLine(line, QStringLiteral("---")))
        {
            doc.headerLines.append(line);
            ++startIdx;
        }
        break;
    }

    int endIdx = allLines.size();
    int scanTail = allLines.size() - 1;
    while (scanTail >= startIdx && isYamlBlankOrCommentLine(allLines.at(scanTail)))
    {
        --scanTail;
    }
    if (scanTail >= startIdx && isYamlDocumentBoundaryLine(allLines.at(scanTail), QStringLiteral("...")))
    {
        doc.footerLines = allLines.mid(scanTail);
        endIdx = scanTail;
    }

    const QStringList bodyLines = allLines.mid(startIdx, endIdx - startIdx);
    QList<LogicalYamlLine> logicalBody;
    QString quoteError;
    if (!coalesceYamlQuotedLines(bodyLines, &logicalBody, &quoteError))
    {
        doc.valid = false;
        doc.errorMessage = quoteError;
        return doc;
    }

    for (const LogicalYamlLine &logical : logicalBody)
    {
        if (isYamlDocumentBoundaryLine(logical.text, QStringLiteral("---"))
            || isYamlDocumentBoundaryLine(logical.text, QStringLiteral("...")))
        {
            doc.valid = false;
            doc.errorMessage = QStringLiteral("cordis.patch.yml 包含多文档分隔符（--- / ...），为避免误改已中止。");
            return doc;
        }
    }

    QList<int> nonEmptyIndices;
    for (int i = 0; i < logicalBody.size(); ++i)
    {
        if (!isYamlBlankOrCommentLine(logicalBody.at(i).text))
        {
            nonEmptyIndices.append(i);
        }
    }

    if (nonEmptyIndices.isEmpty())
    {
        doc.headerLines.append(bodyLines);
        return doc;
    }

    if (nonEmptyIndices.size() == 1
        && stripYamlInlineComment(logicalBody.at(nonEmptyIndices.first()).text).trimmed() == QStringLiteral("[]"))
    {
        const LogicalYamlLine &emptyArrayLogical = logicalBody.at(nonEmptyIndices.first());
        for (int i = 0; i < bodyLines.size(); ++i)
        {
            if (i < emptyArrayLogical.rawStartIdx || i > emptyArrayLogical.rawEndIdx)
            {
                doc.headerLines.append(bodyLines.at(i));
            }
        }
        return doc;
    }

    const int firstBlockIdx = nonEmptyIndices.first();
    for (int i = 0; i < logicalBody.at(firstBlockIdx).rawStartIdx; ++i)
    {
        doc.headerLines.append(bodyLines.at(i));
    }

    const ParsedYamlLine firstParsed = parseYamlLine(logicalBody.at(firstBlockIdx).text);
    if (firstParsed.indent != 0 || !firstParsed.isSeqItem || firstParsed.hasInlineFlow || firstParsed.hasInvalidSyntax)
    {
        doc.valid = false;
        doc.errorMessage = QStringLiteral("cordis.patch.yml 顶层不是标准的 YAML 块序列（- insert: ...），为避免损坏原配置已中止修改。");
        return doc;
    }

    QList<QList<LogicalYamlLine>> rawLogicalBlocks;
    QList<LogicalYamlLine> currentBlock;
    for (int i = firstBlockIdx; i < logicalBody.size(); ++i)
    {
        const LogicalYamlLine &logical = logicalBody.at(i);
        const ParsedYamlLine parsed = parseYamlLine(logical.text);
        if (!parsed.blankOrComment && parsed.indent == 0)
        {
            if (!parsed.isSeqItem)
            {
                doc.valid = false;
                doc.errorMessage = QStringLiteral("cordis.patch.yml 顶层存在非列表项内容，为避免损坏原配置已中止修改。");
                return doc;
            }
            if (!currentBlock.isEmpty())
            {
                rawLogicalBlocks.append(currentBlock);
                currentBlock.clear();
            }
        }
        currentBlock.append(logical);
    }
    if (!currentBlock.isEmpty())
    {
        rawLogicalBlocks.append(currentBlock);
    }

    for (const QList<LogicalYamlLine> &logicalBlock : rawLogicalBlocks)
    {
        const int blockRawStart = logicalBlock.first().rawStartIdx;
        const int blockRawEnd = logicalBlock.last().rawEndIdx;
        const QStringList rawBlock = bodyLines.mid(blockRawStart, blockRawEnd - blockRawStart + 1);

        const ParsedYamlLine topLine = parseYamlLine(logicalBlock.first().text);
        if (topLine.hasInvalidSyntax)
        {
            doc.valid = false;
            doc.errorMessage = QStringLiteral("cordis.patch.yml 存在未闭合引号，为避免损坏原配置已中止修改。");
            return doc;
        }

        const bool isPlainInsertBlock = topLine.hasKey
            && topLine.key == QStringLiteral("insert")
            && topLine.value.isEmpty()
            && !topLine.hasInlineFlow;

        if (!isPlainInsertBlock)
        {
            if (textMentionsDshPlugin(rawBlock.join(QLatin1Char('\n'))))
            {
                doc.valid = false;
                doc.errorMessage = QStringLiteral("检测到 cordis.patch.yml 的非标准或内联区块引用了本项目插件，请手动整理后再操作。");
                return doc;
            }
            doc.remainingBlocks.append(rawBlock);
            continue;
        }

        QStringList cleanedBlock;
        bool removedAll = false;
        QString subError;
        if (!analyzeInsertSubItems(logicalBlock, bodyLines, &doc.matchedEntries, &cleanedBlock, &removedAll, &subError))
        {
            doc.valid = false;
            doc.errorMessage = subError;
            return doc;
        }

        if (removedAll)
        {
            // 仅清理紧贴在该 - insert: 区块正上方、未隔空行的本项目专属旧注释
            if (!doc.remainingBlocks.isEmpty())
            {
                stripTrailingDedicatedDshComments(&doc.remainingBlocks.back());
            }
            else
            {
                stripTrailingDedicatedDshComments(&doc.headerLines);
            }
        }
        else if (!cleanedBlock.isEmpty())
        {
            doc.remainingBlocks.append(cleanedBlock);
        }
    }

    return doc;
}

QStringList buildDshInsertBlockLines(const QString &pluginFileUrl, const QString &bridgeExePath)
{
    const QString forwardBridge = QDir::fromNativeSeparators(normalizeComparablePath(bridgeExePath));
    return QStringList{
        QStringLiteral("- insert:"),
        QStringLiteral("    - id: %1").arg(QLatin1String(DshPluginId)),
        QStringLiteral("      name: \"%1\"").arg(escapeYamlDoubleQuotedString(pluginFileUrl)),
        QStringLiteral("      config:"),
        QStringLiteral("        bridgeExePath: \"%1\"").arg(escapeYamlDoubleQuotedString(forwardBridge)),
    };
}

QByteArray renderDshPatchDocument(
    const DshPatchDocument &doc,
    const QList<QStringList> &blocksToWrite,
    bool emptyArrayWhenZeroBlocks)
{
    QStringList outLines = doc.headerLines;
    while (!outLines.isEmpty() && outLines.back().trimmed().isEmpty())
    {
        outLines.removeLast();
    }

    if (blocksToWrite.isEmpty())
    {
        if (emptyArrayWhenZeroBlocks)
        {
            if (!outLines.isEmpty())
            {
                outLines.append(QString());
            }
            outLines.append(QStringLiteral("[]"));
        }
    }
    else
    {
        for (int i = 0; i < blocksToWrite.size(); ++i)
        {
            QStringList trimmedBlock = blocksToWrite.at(i);
            while (!trimmedBlock.isEmpty() && trimmedBlock.back().trimmed().isEmpty())
            {
                trimmedBlock.removeLast();
            }
            if (trimmedBlock.isEmpty())
            {
                continue;
            }
            if (!outLines.isEmpty() && !outLines.back().trimmed().isEmpty())
            {
                outLines.append(QString());
            }
            outLines.append(trimmedBlock);
        }
    }

    if (!doc.footerLines.isEmpty())
    {
        if (!outLines.isEmpty() && !outLines.back().trimmed().isEmpty())
        {
            outLines.append(QString());
        }
        outLines.append(doc.footerLines);
    }

    const QString newline = doc.usesCrlf ? QStringLiteral("\r\n") : QStringLiteral("\n");
    QString content = outLines.join(newline);
    if (!content.isEmpty())
    {
        content += newline;
    }

    QByteArray encoded;
    if (doc.hasUtf8Bom)
    {
        encoded.append("\xEF\xBB\xBF");
    }
    encoded.append(content.toUtf8());
    return encoded;
}

bool isValidDshFileUrlForPath(const QString &rawNameUrl, const QString &expectedPluginPath, QString *extractedLocalPathOut)
{
    if (extractedLocalPathOut != nullptr)
    {
        extractedLocalPathOut->clear();
    }

    const QString trimmed = rawNameUrl.trimmed();
    if (trimmed.isEmpty() || !trimmed.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive))
    {
        return false;
    }

    // 裸空格或反斜杠会导致部分 Node URL 解析器异常，必须保持标准百分号编码
    for (const QChar ch : trimmed)
    {
        if (ch.isSpace())
        {
            return false;
        }
    }

    const QUrl parsed(trimmed, QUrl::StrictMode);
    if (!parsed.isValid() || !parsed.isLocalFile())
    {
        return false;
    }

    const QString localPath = parsed.toLocalFile();
    if (extractedLocalPathOut != nullptr)
    {
        *extractedLocalPathOut = QDir::toNativeSeparators(localPath);
    }

    return pathsEqual(localPath, expectedPluginPath);
}

QString effectiveDshHomeEnv(const QString &homeDirOverride)
{
    return homeDirOverride.trimmed().isEmpty()
        ? qEnvironmentVariable("DSH_HOME")
        : QString();
}
}

QString AgentHookManager::targetDisplayName(AgentHookTarget target)
{
    switch (target)
    {
    case AgentHookTarget::Codex:
        return QStringLiteral("Codex");
    case AgentHookTarget::Antigravity:
        return QStringLiteral("Antigravity");
    case AgentHookTarget::Dsh:
        return QStringLiteral("DSH");
    }
    return QStringLiteral("Agent");
}

QString AgentHookManager::defaultBridgeExecutablePath(const QString &appDirOverride)
{
    const QString baseDir = appDirOverride.trimmed().isEmpty()
        ? QCoreApplication::applicationDirPath()
        : QDir::cleanPath(QDir::fromNativeSeparators(appDirOverride.trimmed()));
    if (baseDir.isEmpty())
    {
        return {};
    }

    return QDir::toNativeSeparators(QDir(baseDir).filePath(QLatin1String(BridgeExeFileName)));
}

QString AgentHookManager::defaultDshPluginScriptPath(const QString &bridgeExeOrAppDir)
{
    QString baseDir;
    const QString trimmed = bridgeExeOrAppDir.trimmed();
    if (trimmed.isEmpty())
    {
        baseDir = QCoreApplication::applicationDirPath();
    }
    else
    {
        const QString clean = normalizeComparablePath(trimmed);
        if (clean.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive))
        {
            baseDir = QFileInfo(clean).path();
        }
        else
        {
            baseDir = clean;
        }
    }

    if (baseDir.isEmpty())
    {
        return {};
    }

    return QDir::toNativeSeparators(
        QDir(baseDir).filePath(QStringLiteral("examples/agent_bridge/%1").arg(QLatin1String(DshPluginFileName))));
}

QString AgentHookManager::buildDshPluginFileUrl(const QString &pluginScriptPath)
{
    const QString clean = normalizeComparablePath(pluginScriptPath);
    if (clean.isEmpty())
    {
        return {};
    }
    return QUrl::fromLocalFile(clean).toString(QUrl::FullyEncoded);
}

QString AgentHookManager::resolveCodexDirectory(
    const QString &codexHomeEnvValue,
    const QString &homeDirOverride)
{
    const QString trimmedEnv = codexHomeEnvValue.trimmed();
    if (!trimmedEnv.isEmpty())
    {
        return QDir::cleanPath(QDir::fromNativeSeparators(trimmedEnv));
    }

    return QDir::cleanPath(effectiveHomePath(homeDirOverride) + QStringLiteral("/.codex"));
}

QString AgentHookManager::resolveDshRootDirectory(
    const QString &dshHomeEnvValue,
    const QString &homeDirOverride)
{
    const QString trimmedEnv = dshHomeEnvValue.trimmed();
    if (!trimmedEnv.isEmpty())
    {
        return QDir::cleanPath(QDir::fromNativeSeparators(trimmedEnv));
    }

    return QDir::cleanPath(effectiveHomePath(homeDirOverride) + QStringLiteral("/.dsh"));
}

QStringList AgentHookManager::discoverDshProfiles(const QString &homeDirOverride)
{
    const QString dshRoot = resolveDshRootDirectory(effectiveDshHomeEnv(homeDirOverride), homeDirOverride);
    const QDir profilesDir(dshRoot + QStringLiteral("/profiles"));
    if (!profilesDir.exists())
    {
        return {};
    }

    QStringList profiles = profilesDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (int i = 0; i < profiles.size(); ++i)
    {
        if (profiles.at(i).compare(QStringLiteral("desktop"), Qt::CaseInsensitive) == 0)
        {
            if (i > 0)
            {
                profiles.move(i, 0);
            }
            break;
        }
    }
    return profiles;
}

QString AgentHookManager::resolveDshConfigPathForProfile(
    const QString &profileName,
    const QString &homeDirOverride)
{
    const QString cleanProfile = profileName.trimmed().isEmpty()
        ? QStringLiteral("desktop")
        : profileName.trimmed();
    const QString dshRoot = resolveDshRootDirectory(effectiveDshHomeEnv(homeDirOverride), homeDirOverride);
    return QDir::cleanPath(QStringLiteral("%1/profiles/%2/cordis.patch.yml").arg(dshRoot, cleanProfile));
}

QString AgentHookManager::resolveTargetDirectory(AgentHookTarget target, const QString &homeDirOverride)
{
    const QString home = effectiveHomePath(homeDirOverride);
    switch (target)
    {
    case AgentHookTarget::Codex:
    {
        // 传入 homeDirOverride 时说明处于测试隔离模式，忽略宿主机 CODEX_HOME 防污染真实环境
        const QString codexHomeEnv = homeDirOverride.trimmed().isEmpty()
            ? qEnvironmentVariable("CODEX_HOME")
            : QString();
        return resolveCodexDirectory(codexHomeEnv, homeDirOverride);
    }
    case AgentHookTarget::Antigravity:
        return QDir::cleanPath(home + QStringLiteral("/.gemini/config"));
    case AgentHookTarget::Dsh:
    {
        const QStringList profiles = discoverDshProfiles(homeDirOverride);
        const QString primaryProfile = profiles.isEmpty() ? QStringLiteral("desktop") : profiles.first();
        const QString dshRoot = resolveDshRootDirectory(effectiveDshHomeEnv(homeDirOverride), homeDirOverride);
        return QDir::cleanPath(QStringLiteral("%1/profiles/%2").arg(dshRoot, primaryProfile));
    }
    }
    return QDir::cleanPath(home);
}

QString AgentHookManager::resolveConfigPath(AgentHookTarget target, const QString &homeDirOverride)
{
    if (target == AgentHookTarget::Dsh)
    {
        return QDir::cleanPath(resolveTargetDirectory(target, homeDirOverride) + QStringLiteral("/cordis.patch.yml"));
    }
    return QDir::cleanPath(resolveTargetDirectory(target, homeDirOverride) + QStringLiteral("/hooks.json"));
}

QString AgentHookManager::buildSafeCommand(const QString &bridgeExePath, const QStringList &arguments)
{
    const QString nativeExe = QDir::toNativeSeparators(normalizeComparablePath(bridgeExePath));
    QStringList formattedArgs;
    formattedArgs.reserve(arguments.size());
    for (const QString &arg : arguments)
    {
        formattedArgs.append(quoteCliArgument(arg));
    }

    const QString argTail = formattedArgs.join(QLatin1Char(' '));
    const bool exeHasSpecialChars = needsCmdShellQuoting(nativeExe);
    if (!exeHasSpecialChars)
    {
        return argTail.isEmpty() ? nativeExe : (nativeExe + QLatin1Char(' ') + argTail);
    }

    // Windows cmd.exe /c 当整条命令以 '"' 开头且后续还包含其它 '"' 时会剥除最外层一对引号；
    // 在带空格路径外再包一层双引号，可同时兼容含空格路径与多个带引号参数。
    const QString inner = QLatin1Char('"') + nativeExe + QLatin1Char('"')
        + (argTail.isEmpty() ? QString() : (QLatin1Char(' ') + argTail));
    return QLatin1Char('"') + inner + QLatin1Char('"');
}

QString AgentHookManager::extractBridgeExecutablePath(const QString &command)
{
    const QString trimmed = command.trimmed();
    if (trimmed.isEmpty())
    {
        return {};
    }

    QLatin1String matchedToken(BridgeExeFileName);
    int exeIndex = trimmed.indexOf(matchedToken, 0, Qt::CaseInsensitive);
    if (exeIndex < 0)
    {
        matchedToken = QLatin1String(LegacyBridgeExeFileName);
        exeIndex = trimmed.indexOf(matchedToken, 0, Qt::CaseInsensitive);
        if (exeIndex < 0)
        {
            return {};
        }
    }

    const int exeEnd = exeIndex + matchedToken.size();
    int quoteStart = -1;
    for (int i = exeIndex - 1; i >= 0; --i)
    {
        if (trimmed.at(i) == QLatin1Char('"'))
        {
            quoteStart = i;
            break;
        }
    }

    if (quoteStart >= 0)
    {
        const QString prefixBeforeQuote = trimmed.left(quoteStart).trimmed();
        const bool validQuotePrefix = prefixBeforeQuote.isEmpty()
            || prefixBeforeQuote == QStringLiteral("\"")
            || prefixBeforeQuote.compare(QStringLiteral("call"), Qt::CaseInsensitive) == 0;
        if (validQuotePrefix)
        {
            return trimmed.mid(quoteStart + 1, exeEnd - (quoteStart + 1)).trimmed();
        }
    }

    int tokenStart = exeIndex;
    while (tokenStart > 0 && !trimmed.at(tokenStart - 1).isSpace() && trimmed.at(tokenStart - 1) != QLatin1Char('"'))
    {
        --tokenStart;
    }

    return trimmed.mid(tokenStart, exeEnd - tokenStart).trimmed();
}

AgentHookStatus AgentHookManager::inspect(
    AgentHookTarget target,
    const QString &expectedBridgeExePath,
    const QString &homeDirOverride)
{
    if (target == AgentHookTarget::Dsh)
    {
        AgentHookStatus status;
        status.target = AgentHookTarget::Dsh;
        const QString dshRoot = resolveDshRootDirectory(effectiveDshHomeEnv(homeDirOverride), homeDirOverride);
        const QStringList discoveredProfiles = discoverDshProfiles(homeDirOverride);
        status.detectedProfiles = discoveredProfiles;

        const QString expectedBridgeNormalized = normalizeComparablePath(expectedBridgeExePath);
        const QString expectedPluginNormalized = normalizeComparablePath(
            defaultDshPluginScriptPath(expectedBridgeNormalized));

        const QStringList profilesToInspect = discoveredProfiles.isEmpty()
            ? QStringList{QStringLiteral("desktop")}
            : discoveredProfiles;

        struct ProfileInspectResult
        {
            QString profile;
            QString configPath;
            DshPatchDocument doc;
            bool hasEntry = false;
            bool isInstalledValid = false;
            bool isLegacyId = false;
            bool hasDuplicate = false;
            QString extractedBridge;
            QString extractedPlugin;
        };

        QList<ProfileInspectResult> inspected;
        inspected.reserve(profilesToInspect.size());

        for (const QString &profile : profilesToInspect)
        {
            ProfileInspectResult item;
            item.profile = profile;
            item.configPath = resolveDshConfigPathForProfile(profile, homeDirOverride);
            status.targetConfigPaths.append(QDir::toNativeSeparators(item.configPath));
            item.doc = readAndAnalyzeDshPatchFile(item.configPath);
            if (!item.doc.valid)
            {
                status.state = AgentHookInstallState::ConfigInvalid;
                status.targetDir = QDir::toNativeSeparators(QFileInfo(item.configPath).path());
                status.configPath = QDir::toNativeSeparators(item.configPath);
                status.detail = item.doc.errorMessage;
                return status;
            }

            if (!item.doc.matchedEntries.isEmpty())
            {
                item.hasEntry = true;
                item.hasDuplicate = item.doc.matchedEntries.size() > 1;
                const ParsedDshPluginEntry &firstEntry = item.doc.matchedEntries.first();
                if (!firstEntry.bridgeExePath.isEmpty())
                {
                    item.extractedBridge = QDir::toNativeSeparators(firstEntry.bridgeExePath);
                }
                isValidDshFileUrlForPath(firstEntry.nameUrl, expectedPluginNormalized, &item.extractedPlugin);
                if (item.extractedPlugin.isEmpty() && !firstEntry.nameUrl.isEmpty())
                {
                    item.extractedPlugin = firstEntry.nameUrl;
                }

                bool allEntriesValid = !item.hasDuplicate;
                for (const ParsedDshPluginEntry &entry : item.doc.matchedEntries)
                {
                    if (entry.id.compare(QLatin1String(LegacyDshPluginId), Qt::CaseInsensitive) == 0
                        || entry.id.compare(QLatin1String(DshPluginId), Qt::CaseInsensitive) != 0)
                    {
                        if (entry.id.compare(QLatin1String(LegacyDshPluginId), Qt::CaseInsensitive) == 0)
                        {
                            item.isLegacyId = true;
                        }
                        allEntriesValid = false;
                    }

                    QString localPlugin;
                    if (expectedPluginNormalized.isEmpty()
                        || !isValidDshFileUrlForPath(entry.nameUrl, expectedPluginNormalized, &localPlugin))
                    {
                        allEntriesValid = false;
                    }
                    if (expectedBridgeNormalized.isEmpty()
                        || entry.bridgeExePath.isEmpty()
                        || !pathsEqual(entry.bridgeExePath, expectedBridgeNormalized))
                    {
                        allEntriesValid = false;
                    }
                }
                item.isInstalledValid = allEntriesValid;
            }

            inspected.append(item);
        }

        const ProfileInspectResult &primary = inspected.first();
        status.targetDir = QDir::toNativeSeparators(QFileInfo(primary.configPath).path());
        status.configPath = QDir::toNativeSeparators(primary.configPath);

        QStringList mismatchProfiles;
        QStringList installedProfiles;
        QStringList matchedConfigPaths;
        bool sawLegacyId = false;
        bool sawDuplicate = false;

        for (const ProfileInspectResult &item : inspected)
        {
            if (!item.hasEntry)
            {
                continue;
            }
            matchedConfigPaths.append(QDir::toNativeSeparators(item.configPath));
            if (status.configuredBridgePath.isEmpty() && !item.extractedBridge.isEmpty())
            {
                status.configuredBridgePath = item.extractedBridge;
            }
            if (status.configuredPluginPath.isEmpty() && !item.extractedPlugin.isEmpty())
            {
                status.configuredPluginPath = item.extractedPlugin;
            }
            if (item.isInstalledValid)
            {
                installedProfiles.append(item.profile);
            }
            else
            {
                mismatchProfiles.append(item.profile);
                if (item.isLegacyId)
                {
                    sawLegacyId = true;
                }
                if (item.hasDuplicate)
                {
                    sawDuplicate = true;
                }
            }
        }

        if (matchedConfigPaths.isEmpty())
        {
            const bool dshDetected = QDir(dshRoot).exists() || !discoveredProfiles.isEmpty();
            const bool anyPatchFileExists = std::any_of(inspected.cbegin(), inspected.cend(),
                [](const ProfileInspectResult &item) { return item.doc.fileExists; });
            status.state = dshDetected ? AgentHookInstallState::NotInstalled : AgentHookInstallState::NotDetected;
            if (!dshDetected)
            {
                status.detail = QStringLiteral("未检测到本机 DSH 配置目录，仍可点击一键接入主动创建 profiles/desktop/cordis.patch.yml。");
            }
            else if (anyPatchFileExists)
            {
                status.detail = QStringLiteral("检测到 cordis.patch.yml 已存在，但尚未接入 stellar-pet-status 插件。");
            }
            else
            {
                status.detail = QStringLiteral("检测到 DSH Profile（%1），尚未写入 cordis.patch.yml。")
                    .arg(profilesToInspect.join(QStringLiteral(", ")));
            }
            return status;
        }

        status.targetConfigPaths = matchedConfigPaths;
        for (const ProfileInspectResult &item : inspected)
        {
            if (item.hasEntry && !item.isInstalledValid)
            {
                status.targetDir = QDir::toNativeSeparators(QFileInfo(item.configPath).path());
                status.configPath = QDir::toNativeSeparators(item.configPath);
                break;
            }
        }

        if (!mismatchProfiles.isEmpty())
        {
            status.state = AgentHookInstallState::PathMismatch;
            if (sawLegacyId)
            {
                status.detail = QStringLiteral("检测到旧版 qt-desktop-pet-status / QtDesktopPetBridge 配置，建议点击修复平滑升级为 stellar-pet-status。")
                    + QStringLiteral("（Profile：%1）").arg(mismatchProfiles.join(QStringLiteral(", ")));
            }
            else if (sawDuplicate)
            {
                status.detail = QStringLiteral("检测到重复的 DSH 插件插入项，建议点击修复路径合并清理。");
            }
            else
            {
                status.detail = QStringLiteral("DSH 插件 URL 或桥接路径与当前程序不一致（%1），建议点击修复路径。")
                    .arg(status.configuredBridgePath.isEmpty() ? status.configuredPluginPath : status.configuredBridgePath);
            }
            return status;
        }

        if (expectedBridgeNormalized.isEmpty() || !QFileInfo::exists(expectedBridgeNormalized)
            || expectedPluginNormalized.isEmpty() || !QFileInfo::exists(expectedPluginNormalized))
        {
            status.state = AgentHookInstallState::PathMismatch;
            status.detail = QStringLiteral("当前目录缺少 StellarPetBridge.exe 或 examples/agent_bridge/dsh-cordis-plugin.js，请先同时构建或使用完整发布包。");
            return status;
        }

        for (const ProfileInspectResult &item : inspected)
        {
            if (item.hasEntry && item.isInstalledValid)
            {
                status.targetDir = QDir::toNativeSeparators(QFileInfo(item.configPath).path());
                status.configPath = QDir::toNativeSeparators(item.configPath);
                break;
            }
        }

        status.state = AgentHookInstallState::Installed;
        if (discoveredProfiles.size() > 1)
        {
            status.detail = QStringLiteral("已接入 DSH（Profile：%1；本机共检测到 %2 个 Profile）。重启 DSH 后生效。")
                .arg(installedProfiles.join(QStringLiteral(", ")))
                .arg(discoveredProfiles.size());
        }
        else
        {
            status.detail = QStringLiteral("已接入当前目录的 dsh-cordis-plugin.js 与 StellarPetBridge.exe。重启 DSH 后生效。");
        }
        return status;
    }

    AgentHookStatus status;
    status.target = target;
    const QString targetDir = resolveTargetDirectory(target, homeDirOverride);
    const QString configPath = resolveConfigPath(target, homeDirOverride);
    status.targetDir = QDir::toNativeSeparators(targetDir);
    status.configPath = QDir::toNativeSeparators(configPath);

    const QString home = effectiveHomePath(homeDirOverride);
    const bool toolDetected = (target == AgentHookTarget::Codex)
        ? QDir(targetDir).exists()
        : (QDir(targetDir).exists()
           || QDir(home + QStringLiteral("/.gemini/antigravity")).exists()
           || QDir(home + QStringLiteral("/.gemini")).exists());

    QJsonObject rootObj;
    bool fileExists = false;
    QString readError;
    if (!readJsonObjectFile(configPath, &rootObj, &fileExists, &readError))
    {
        status.state = AgentHookInstallState::ConfigInvalid;
        status.detail = readError;
        return status;
    }

    if (!fileExists)
    {
        status.state = toolDetected ? AgentHookInstallState::NotInstalled : AgentHookInstallState::NotDetected;
        status.detail = toolDetected
            ? QStringLiteral("检测到 %1 配置目录，尚未写入 hooks.json。").arg(targetDisplayName(target))
            : QStringLiteral("未检测到本机 %1 配置目录，仍可点击一键接入主动创建。").arg(targetDisplayName(target));
        return status;
    }

    QStringList matchedCommands;
    bool entryDisabled = false;
    bool hasLegacyAntigravityEntry = false;
    if (target == AgentHookTarget::Antigravity)
    {
        const auto inspectEntry = [&](const QJsonValue &entryVal, bool isLegacyKey) {
            if (!entryVal.isObject())
            {
                return;
            }
            if (isLegacyKey)
            {
                hasLegacyAntigravityEntry = true;
            }
            const QJsonObject entryObj = entryVal.toObject();
            if (entryObj.contains(QStringLiteral("enabled")) && !entryObj.value(QStringLiteral("enabled")).toBool(true))
            {
                entryDisabled = true;
            }
            collectAntigravityBridgeCommands(entryObj, &matchedCommands);
        };
        inspectEntry(rootObj.value(QLatin1String(AntigravityHookKey)), false);
        inspectEntry(rootObj.value(QLatin1String(LegacyAntigravityHookKey)), true);
    }
    else
    {
        const QJsonValue hooksVal = rootObj.value(QStringLiteral("hooks"));
        if (hooksVal.isObject())
        {
            collectCodexBridgeCommands(hooksVal.toObject(), &matchedCommands);
        }
    }

    if (matchedCommands.isEmpty())
    {
        status.state = AgentHookInstallState::NotInstalled;
        status.detail = QStringLiteral("hooks.json 已存在，但尚未接入 StellarPetBridge。");
        return status;
    }

    const QString expectedNormalized = normalizeComparablePath(expectedBridgeExePath);
    QString firstExtractedPath;
    bool allMatchExpected = !expectedNormalized.isEmpty();
    for (const QString &cmd : matchedCommands)
    {
        const QString extracted = extractBridgeExecutablePath(cmd);
        if (firstExtractedPath.isEmpty() && !extracted.isEmpty())
        {
            firstExtractedPath = QDir::toNativeSeparators(extracted);
        }
        if (extracted.isEmpty() || !pathsEqual(extracted, expectedNormalized))
        {
            allMatchExpected = false;
        }
    }

    status.configuredBridgePath = firstExtractedPath;
    if (entryDisabled)
    {
        status.state = AgentHookInstallState::PathMismatch;
        status.detail = QStringLiteral("检测到 %1 Hook 已配置但当前处于 disabled 状态，可点击修复启用。")
            .arg(targetDisplayName(target));
        return status;
    }

    if (hasLegacyAntigravityEntry || !allMatchExpected)
    {
        status.state = AgentHookInstallState::PathMismatch;
        status.detail = hasLegacyAntigravityEntry
            ? QStringLiteral("检测到旧版 qt-desktop-pet-status / QtDesktopPetBridge 配置（%1），建议点击修复平滑升级为 StellarPetBridge.exe。")
                .arg(firstExtractedPath.isEmpty() ? QStringLiteral("未知路径") : firstExtractedPath)
            : QStringLiteral("Hook 指向的桥接路径与当前程序不一致（%1），建议点击修复路径。")
                .arg(firstExtractedPath.isEmpty() ? QStringLiteral("未知路径") : firstExtractedPath);
        return status;
    }

    if (!QFileInfo::exists(expectedNormalized))
    {
        status.state = AgentHookInstallState::PathMismatch;
        status.detail = QStringLiteral("当前目录缺少 StellarPetBridge.exe，请先同时构建或放置该文件。");
        return status;
    }

    status.state = AgentHookInstallState::Installed;
    status.detail = QStringLiteral("已接入当前目录的 StellarPetBridge.exe。");
    if (target == AgentHookTarget::Codex)
    {
        const QJsonObject hooks = rootObj.value(QStringLiteral("hooks")).toObject();
        const auto hasBridgeForEvent = [&hooks](const QString &eventName, QStringList *outCmds = nullptr) {
            QStringList cmds;
            collectCodexBridgeCommands(QJsonObject{{eventName, hooks.value(eventName)}}, &cmds);
            if (outCmds != nullptr)
            {
                *outCmds = cmds;
            }
            return !cmds.isEmpty();
        };

        QStringList startCommands;
        const bool hasStart = hasBridgeForEvent(QStringLiteral("SessionStart"), &startCommands);
        const bool legacyStartWorking = hasStart && std::any_of(startCommands.cbegin(), startCommands.cend(),
            [](const QString &cmd) { return cmd.contains(QStringLiteral("--state working"), Qt::CaseInsensitive); });
        const bool hasAllLatestEvents =
            hasBridgeForEvent(QStringLiteral("Interrupt"))
            && hasBridgeForEvent(QStringLiteral("SessionEnd"))
            && hasBridgeForEvent(QStringLiteral("PermissionRequest"))
            && hasBridgeForEvent(QStringLiteral("PreToolUse"))
            && hasBridgeForEvent(QStringLiteral("SubagentStart"))
            && hasBridgeForEvent(QStringLiteral("PreCompact"));

        if (!hasAllLatestEvents || legacyStartWorking)
        {
            status.detail += QStringLiteral(" 检测到旧版事件集合，建议点击修复/重新接入补齐权限确认、会话结束、子代理与压缩监控，并在 Codex 中重新信任。");
        }
    }
    else
    {
        const QJsonObject entryObj = rootObj.value(QLatin1String(AntigravityHookKey)).toObject();
        QStringList startCommands;
        collectAntigravityBridgeCommands(QJsonObject{{QStringLiteral("SessionStart"), entryObj.value(QStringLiteral("SessionStart"))}}, &startCommands);
        const bool legacyStartWorking = std::any_of(startCommands.cbegin(), startCommands.cend(),
            [](const QString &cmd) { return cmd.contains(QStringLiteral("--state working"), Qt::CaseInsensitive); });
        QStringList postInvokeCommands;
        collectAntigravityBridgeCommands(QJsonObject{{QStringLiteral("PostInvocation"), entryObj.value(QStringLiteral("PostInvocation"))}}, &postInvokeCommands);
        if (postInvokeCommands.isEmpty() || legacyStartWorking)
        {
            status.detail += QStringLiteral(" 检测到旧版事件集合，建议点击修复/重新接入升级最新监控模板。");
        }
    }
    return status;
}

AgentHookOperationResult AgentHookManager::installOrUpdateDsh(
    const QString &bridgeExePath,
    const QStringList &targetProfiles,
    const QString &pluginScriptPathOverride,
    const QString &homeDirOverride)
{
    AgentHookOperationResult result;
    const QString normalizedBridge = normalizeComparablePath(bridgeExePath);
    if (normalizedBridge.isEmpty() || !QFileInfo::exists(normalizedBridge))
    {
        result.message = QStringLiteral("未找到可用的 StellarPetBridge.exe：%1")
            .arg(QDir::toNativeSeparators(bridgeExePath));
        return result;
    }

    const QString pluginPath = normalizeComparablePath(
        pluginScriptPathOverride.trimmed().isEmpty()
            ? defaultDshPluginScriptPath(normalizedBridge)
            : pluginScriptPathOverride.trimmed());
    if (pluginPath.isEmpty() || !QFileInfo::exists(pluginPath))
    {
        result.message = QStringLiteral("未找到 DSH Cordis 插件脚本：%1。请先完整构建项目或使用完整发布包。")
            .arg(QDir::toNativeSeparators(pluginPath));
        return result;
    }

    const QString pluginFileUrl = buildDshPluginFileUrl(pluginPath);
    if (pluginFileUrl.isEmpty())
    {
        result.message = QStringLiteral("无法生成有效的插件 file:/// URL：%1")
            .arg(QDir::toNativeSeparators(pluginPath));
        return result;
    }

    QStringList discovered = discoverDshProfiles(homeDirOverride);
    QStringList effectiveProfiles;
    for (const QString &rawProfile : targetProfiles)
    {
        const QString trimmed = rawProfile.trimmed();
        if (!trimmed.isEmpty() && !effectiveProfiles.contains(trimmed))
        {
            effectiveProfiles.append(trimmed);
        }
    }

    if (effectiveProfiles.isEmpty())
    {
        if (discovered.isEmpty())
        {
            effectiveProfiles.append(QStringLiteral("desktop"));
        }
        else if (discovered.size() == 1)
        {
            effectiveProfiles = discovered;
        }
        else
        {
            QStringList alreadyMatched;
            for (const QString &profile : discovered)
            {
                const QString path = resolveDshConfigPathForProfile(profile, homeDirOverride);
                const DshPatchDocument preDoc = readAndAnalyzeDshPatchFile(path);
                if (!preDoc.valid)
                {
                    result.configPath = QDir::toNativeSeparators(path);
                    result.message = preDoc.errorMessage;
                    return result;
                }
                if (!preDoc.matchedEntries.isEmpty())
                {
                    alreadyMatched.append(profile);
                }
            }
            effectiveProfiles = alreadyMatched.isEmpty() ? discovered : alreadyMatched;
        }
    }

    struct PendingWrite
    {
        QString profile;
        QString configPath;
        DshPatchDocument doc;
    };
    QList<PendingWrite> pendingWrites;
    pendingWrites.reserve(effectiveProfiles.size());

    // 两阶段检查：任一目标文件 YAML 结构异常时，不改动任何文件
    for (const QString &profile : effectiveProfiles)
    {
        PendingWrite item;
        item.profile = profile;
        item.configPath = resolveDshConfigPathForProfile(profile, homeDirOverride);
        item.doc = readAndAnalyzeDshPatchFile(item.configPath);
        if (!item.doc.valid)
        {
            result.configPath = QDir::toNativeSeparators(item.configPath);
            result.message = item.doc.errorMessage;
            return result;
        }
        pendingWrites.append(item);
    }

    const QStringList newInsertBlock = buildDshInsertBlockLines(pluginFileUrl, normalizedBridge);
    QStringList writtenPaths;
    QStringList backupPaths;
    for (const PendingWrite &item : pendingWrites)
    {
        QString backupPath;
        QString backupError;
        if (item.doc.fileExists && !createBackupIfFileExists(item.configPath, &backupPath, &backupError))
        {
            result.configPath = QDir::toNativeSeparators(item.configPath);
            result.message = backupError;
            return result;
        }
        if (!backupPath.isEmpty())
        {
            backupPaths.append(QDir::toNativeSeparators(backupPath));
        }

        QList<QStringList> nextBlocks = item.doc.remainingBlocks;
        nextBlocks.append(newInsertBlock);
        const QByteArray encoded = renderDshPatchDocument(item.doc, nextBlocks, false);

        QString writeError;
        if (!writeBytesAtomically(item.configPath, encoded, &writeError))
        {
            result.configPath = QDir::toNativeSeparators(item.configPath);
            result.message = writeError;
            return result;
        }

        writtenPaths.append(QDir::toNativeSeparators(item.configPath));
    }

    result.configPath = writtenPaths.join(QStringLiteral("; "));
    if (!backupPaths.isEmpty())
    {
        result.backupPath = backupPaths.first();
    }
    result.success = true;
    result.message = (writtenPaths.size() == 1)
        ? QStringLiteral("已写入 DSH 插件配置（%1）。完全退出并重启 DSH 后即可生效。").arg(writtenPaths.first())
        : QStringLiteral("已同步写入 %1 个 DSH Profile 的插件配置（%2）。完全退出并重启 DSH 后即可生效。")
            .arg(writtenPaths.size())
            .arg(effectiveProfiles.join(QStringLiteral(", ")));
    return result;
}

AgentHookOperationResult AgentHookManager::installOrUpdate(
    AgentHookTarget target,
    const QString &bridgeExePath,
    const QString &homeDirOverride)
{
    if (target == AgentHookTarget::Dsh)
    {
        return installOrUpdateDsh(bridgeExePath, QStringList(), QString(), homeDirOverride);
    }

    AgentHookOperationResult result;
    const QString configPath = resolveConfigPath(target, homeDirOverride);
    result.configPath = QDir::toNativeSeparators(configPath);

    const QString normalizedBridge = normalizeComparablePath(bridgeExePath);
    if (normalizedBridge.isEmpty() || !QFileInfo::exists(normalizedBridge))
    {
        result.message = QStringLiteral("未找到可用的 StellarPetBridge.exe：%1")
            .arg(QDir::toNativeSeparators(bridgeExePath));
        return result;
    }

    QJsonObject rootObj;
    bool fileExists = false;
    QString readError;
    if (!readJsonObjectFile(configPath, &rootObj, &fileExists, &readError))
    {
        result.message = readError;
        return result;
    }

    QString backupError;
    if (fileExists && !createBackupIfFileExists(configPath, &result.backupPath, &backupError))
    {
        result.message = backupError;
        return result;
    }

    if (target == AgentHookTarget::Antigravity)
    {
        rootObj.remove(QLatin1String(LegacyAntigravityHookKey));
        rootObj.insert(QLatin1String(AntigravityHookKey), buildAntigravityHookEntry(normalizedBridge));
    }
    else
    {
        QJsonObject hooksObj = rootObj.value(QStringLiteral("hooks")).toObject();
        struct CodexHookSpec
        {
            const char *eventName;
            const char *matcher;
            const char *state;
            const char *summary;
            int timeoutSec;
        };
        static constexpr CodexHookSpec specs[] = {
            {"SessionStart",      "",  "idle",        "对话已就绪",     5},
            {"SessionEnd",        "",  "idle",        "对话已结束",     3},
            {"UserPromptSubmit",  "",  "working",     "正在思考",       5},
            {"PreToolUse",        "*", "working",     "",               5},
            {"PostToolUse",       "*", "working",     "",               5},
            {"PermissionRequest", "",  "needs_input", "等待你确认权限", 5},
            {"PreCompact",        "",  "working",     "",               5},
            {"PostCompact",       "",  "working",     "",               5},
            {"SubagentStart",     "",  "working",     "",               5},
            {"SubagentStop",      "",  "working",     "",               5},
            {"Stop",              "",  "done",        "",               5},
            {"Interrupt",         "",  "paused",      "已手动暂停",     1},
        };

        const QStringList existingEvents = hooksObj.keys();
        for (const QString &eventName : existingEvents)
        {
            if (hooksObj.value(eventName).isArray())
            {
                const QJsonArray cleaned = stripCodexBridgeFromEventGroups(hooksObj.value(eventName).toArray());
                if (cleaned.isEmpty())
                {
                    hooksObj.remove(eventName);
                }
                else
                {
                    hooksObj.insert(eventName, cleaned);
                }
            }
        }

        for (const CodexHookSpec &spec : specs)
        {
            const QString eventName = QLatin1String(spec.eventName);
            const QString cmd = buildTargetCommand(
                normalizedBridge,
                QStringLiteral("codex"),
                QLatin1String(spec.state),
                QLatin1String(spec.summary),
                false);
            appendCodexEventGroup(&hooksObj, eventName, QLatin1String(spec.matcher), cmd, spec.timeoutSec);
        }
        rootObj.insert(QStringLiteral("hooks"), hooksObj);
    }

    QString writeError;
    if (!writeJsonAtomically(configPath, rootObj, &writeError))
    {
        result.message = writeError;
        return result;
    }

    result.backupPath = QDir::toNativeSeparators(result.backupPath);
    result.success = true;
    result.message = QStringLiteral("已写入 %1 Hook 配置（%2）。新开对话或重启 %1 客户端后即可生效。")
        .arg(targetDisplayName(target), result.configPath);
    return result;
}

AgentHookOperationResult AgentHookManager::uninstall(
    AgentHookTarget target,
    const QString &homeDirOverride)
{
    if (target == AgentHookTarget::Dsh)
    {
        AgentHookOperationResult result;
        const QStringList discovered = discoverDshProfiles(homeDirOverride);
        const QStringList profiles = discovered.isEmpty()
            ? QStringList{QStringLiteral("desktop")}
            : discovered;

        struct PendingRemoval
        {
            QString configPath;
            DshPatchDocument doc;
        };
        QList<PendingRemoval> removals;
        QStringList checkedPaths;

        for (const QString &profile : profiles)
        {
            const QString configPath = resolveDshConfigPathForProfile(profile, homeDirOverride);
            checkedPaths.append(QDir::toNativeSeparators(configPath));
            const DshPatchDocument doc = readAndAnalyzeDshPatchFile(configPath);
            if (!doc.valid)
            {
                result.configPath = QDir::toNativeSeparators(configPath);
                result.message = doc.errorMessage;
                return result;
            }
            if (doc.fileExists && !doc.matchedEntries.isEmpty())
            {
                removals.append(PendingRemoval{configPath, doc});
            }
        }

        if (removals.isEmpty())
        {
            result.configPath = checkedPaths.join(QStringLiteral("; "));
            result.success = true;
            result.message = QStringLiteral("DSH 配置中已不包含 stellar-pet-status / qt-desktop-pet-status 条目。");
            return result;
        }

        QStringList modifiedPaths;
        QStringList backupPaths;
        for (const PendingRemoval &item : removals)
        {
            QString backupPath;
            QString backupError;
            if (!createBackupIfFileExists(item.configPath, &backupPath, &backupError))
            {
                result.configPath = QDir::toNativeSeparators(item.configPath);
                result.message = backupError;
                return result;
            }
            if (!backupPath.isEmpty())
            {
                backupPaths.append(QDir::toNativeSeparators(backupPath));
            }

            const QByteArray encoded = renderDshPatchDocument(item.doc, item.doc.remainingBlocks, true);
            QString writeError;
            if (!writeBytesAtomically(item.configPath, encoded, &writeError))
            {
                result.configPath = QDir::toNativeSeparators(item.configPath);
                result.message = writeError;
                return result;
            }
            modifiedPaths.append(QDir::toNativeSeparators(item.configPath));
        }

        result.configPath = modifiedPaths.join(QStringLiteral("; "));
        if (!backupPaths.isEmpty())
        {
            result.backupPath = backupPaths.first();
        }
        result.success = true;
        result.message = QStringLiteral("已从 DSH 配置中安全移除本项目插件（%1），并原样保留其余配置与注释；重启 DSH 后生效。")
            .arg(modifiedPaths.join(QStringLiteral(", ")));
        return result;
    }

    AgentHookOperationResult result;
    const QString configPath = resolveConfigPath(target, homeDirOverride);
    result.configPath = QDir::toNativeSeparators(configPath);

    QJsonObject rootObj;
    bool fileExists = false;
    QString readError;
    if (!readJsonObjectFile(configPath, &rootObj, &fileExists, &readError))
    {
        result.message = readError;
        return result;
    }

    if (!fileExists)
    {
        result.success = true;
        result.message = QStringLiteral("未找到 %1 配置文件，无需解除接入。").arg(targetDisplayName(target));
        return result;
    }

    bool changed = false;
    if (target == AgentHookTarget::Antigravity)
    {
        if (rootObj.contains(QLatin1String(AntigravityHookKey)))
        {
            rootObj.remove(QLatin1String(AntigravityHookKey));
            changed = true;
        }
        if (rootObj.contains(QLatin1String(LegacyAntigravityHookKey)))
        {
            rootObj.remove(QLatin1String(LegacyAntigravityHookKey));
            changed = true;
        }
    }
    else
    {
        if (rootObj.value(QStringLiteral("hooks")).isObject())
        {
            QJsonObject hooksObj = rootObj.value(QStringLiteral("hooks")).toObject();
            const QStringList eventKeys = hooksObj.keys();
            for (const QString &eventKey : eventKeys)
            {
                if (!hooksObj.value(eventKey).isArray())
                {
                    continue;
                }
                bool eventRemoved = false;
                const QJsonArray cleaned = stripCodexBridgeFromEventGroups(hooksObj.value(eventKey).toArray(), &eventRemoved);
                if (eventRemoved)
                {
                    changed = true;
                    if (cleaned.isEmpty())
                    {
                        hooksObj.remove(eventKey);
                    }
                    else
                    {
                        hooksObj.insert(eventKey, cleaned);
                    }
                }
            }
            if (changed)
            {
                if (hooksObj.isEmpty())
                {
                    rootObj.remove(QStringLiteral("hooks"));
                }
                else
                {
                    rootObj.insert(QStringLiteral("hooks"), hooksObj);
                }
            }
        }
    }

    if (!changed)
    {
        result.success = true;
        result.message = QStringLiteral("%1 配置中已不包含 StellarPetBridge 条目。").arg(targetDisplayName(target));
        return result;
    }

    QString backupError;
    if (!createBackupIfFileExists(configPath, &result.backupPath, &backupError))
    {
        result.message = backupError;
        return result;
    }

    QString writeError;
    if (!writeJsonAtomically(configPath, rootObj, &writeError))
    {
        result.message = writeError;
        return result;
    }

    result.backupPath = QDir::toNativeSeparators(result.backupPath);
    result.success = true;
    result.message = QStringLiteral("已从 %1 Hook 配置中安全移除 StellarPetBridge 条目（已保留其余 Hook）。")
        .arg(targetDisplayName(target));
    return result;
}
