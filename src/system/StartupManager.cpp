#include "StartupManager.h"

#include "../util/AppPaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>

namespace
{
const QString RunRegistryPath = QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run");
const QString StartupEntryName = QStringLiteral("StellarPet");
const QString LegacyStartupEntryName = QStringLiteral("QtDesktopPet");

QString quotedCommand(const QString &filePath)
{
    QString nativePath = QDir::toNativeSeparators(filePath.trimmed());
    nativePath.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    return QStringLiteral("\"") + nativePath + QStringLiteral("\"");
}

QString extractExecutableFromCommand(const QString &commandText)
{
    QString trimmed = commandText.trimmed();
    if (trimmed.isEmpty())
    {
        return {};
    }

    if (trimmed.startsWith(QLatin1Char('"')))
    {
        QString parsed;
        parsed.reserve(trimmed.size());
        for (int index = 1; index < trimmed.size(); ++index)
        {
            const QChar ch = trimmed.at(index);
            if (ch == QLatin1Char('\\') && index + 1 < trimmed.size() && trimmed.at(index + 1) == QLatin1Char('"'))
            {
                parsed.append(QLatin1Char('"'));
                ++index;
                continue;
            }
            if (ch == QLatin1Char('"'))
            {
                return parsed;
            }
            parsed.append(ch);
        }
        return parsed;
    }

    return trimmed;
}

QString normalizedExecutableComparisonPath(const QString &path)
{
    const QString cleaned = QDir::cleanPath(QDir::fromNativeSeparators(path.trimmed()));
    if (cleaned.isEmpty())
    {
        return {};
    }

    const QFileInfo info(cleaned);
    const QString absolute = info.isAbsolute() ? QDir::cleanPath(info.absoluteFilePath()) : cleaned;
    return absolute;
}
}

namespace StartupManager
{
QString startupEntryName()
{
    return StartupEntryName;
}

QString startupCommandForCurrentExecutable()
{
    const QString executablePath = QFileInfo(QCoreApplication::applicationFilePath()).absoluteFilePath();
    return executablePath.trimmed().isEmpty() ? QString() : quotedCommand(executablePath);
}

bool shouldAutoMigrateLegacyStartupEntry()
{
    if (AppPaths::isPortableMode()
        || QCoreApplication::organizationName().contains(QStringLiteral("QA"), Qt::CaseInsensitive))
    {
        return false;
    }

    return true;
}

bool commandMatchesExecutablePath(const QString &registryCommand, const QString &executablePath)
{
    const QString parsedCommand = extractExecutableFromCommand(registryCommand);
    if (parsedCommand.isEmpty() || executablePath.trimmed().isEmpty())
    {
        return false;
    }

    const QString normalizedCommand = normalizedExecutableComparisonPath(parsedCommand);
    const QString normalizedExpected = normalizedExecutableComparisonPath(executablePath);
    if (normalizedCommand.isEmpty() || normalizedExpected.isEmpty())
    {
        return false;
    }

#ifdef Q_OS_WIN
    return normalizedCommand.compare(normalizedExpected, Qt::CaseInsensitive) == 0;
#else
    return normalizedCommand == normalizedExpected;
#endif
}

bool isLaunchAtStartupEnabled()
{
    QSettings settings(RunRegistryPath, QSettings::NativeFormat);
    const QString value = settings.value(StartupEntryName).toString().trimmed();
    if (value.isEmpty())
    {
        return false;
    }

    if (AppPaths::isPortableMode())
    {
        const QString executablePath = QFileInfo(QCoreApplication::applicationFilePath()).absoluteFilePath();
        return commandMatchesExecutablePath(value, executablePath);
    }

    return true;
}

bool setLaunchAtStartupEnabled(bool enabled, QString *errorMessage)
{
    QSettings settings(RunRegistryPath, QSettings::NativeFormat);
    const bool portableMode = AppPaths::isPortableMode();
    if (enabled)
    {
        const QString command = startupCommandForCurrentExecutable();
        if (command.isEmpty())
        {
            if (errorMessage != nullptr)
            {
                *errorMessage = QStringLiteral("无法获取当前程序路径，开机自启动设置未保存。");
            }
            return false;
        }

        settings.setValue(StartupEntryName, command);
    }
    else
    {
        if (portableMode)
        {
            const QString existingValue = settings.value(StartupEntryName).toString().trimmed();
            const QString executablePath = QFileInfo(QCoreApplication::applicationFilePath()).absoluteFilePath();
            if (!existingValue.isEmpty() && commandMatchesExecutablePath(existingValue, executablePath))
            {
                settings.remove(StartupEntryName);
            }
        }
        else
        {
            settings.remove(StartupEntryName);
        }
    }

    if (!portableMode)
    {
        settings.remove(LegacyStartupEntryName);
    }

    settings.sync();
    if (settings.status() != QSettings::NoError)
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = enabled
                ? QStringLiteral("写入开机自启动注册表失败。")
                : QStringLiteral("移除开机自启动注册表失败。");
        }
        return false;
    }

    return true;
}

void migrateLegacyStartupEntryIfNeeded()
{
    if (!shouldAutoMigrateLegacyStartupEntry())
    {
        return;
    }

    QSettings settings(RunRegistryPath, QSettings::NativeFormat);
    const QString legacyValue = settings.value(LegacyStartupEntryName).toString().trimmed();
    if (legacyValue.isEmpty())
    {
        return;
    }

    if (settings.value(StartupEntryName).toString().trimmed().isEmpty())
    {
        const QString command = startupCommandForCurrentExecutable();
        if (!command.isEmpty())
        {
            settings.setValue(StartupEntryName, command);
        }
    }
    settings.remove(LegacyStartupEntryName);
    settings.sync();
}
}
