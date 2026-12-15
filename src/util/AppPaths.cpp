#include "AppPaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

namespace
{
bool g_hasTestOverride = false;
bool g_testOverridePortable = false;
QString g_testOverrideRoot;

QString cleanDir(const QString &path)
{
    return path.trimmed().isEmpty() ? QString() : QDir::cleanPath(path.trimmed());
}

QString applicationDirectoryPath()
{
    if (QCoreApplication::instance() != nullptr)
    {
        const QString appDir = QCoreApplication::applicationDirPath();
        if (!appDir.isEmpty())
        {
            return QDir::cleanPath(appDir);
        }
    }

    return QDir::cleanPath(QDir::currentPath());
}
}

bool AppPaths::isPortableMode()
{
    if (g_hasTestOverride)
    {
        return g_testOverridePortable;
    }

    if (QStandardPaths::isTestModeEnabled())
    {
        return false;
    }

    const QFileInfo flagInfo(portableFlagPath());
    return flagInfo.exists() && flagInfo.isFile();
}

QString AppPaths::portableFlagPath()
{
    const QString root = g_hasTestOverride ? cleanDir(g_testOverrideRoot) : applicationDirectoryPath();
    return QDir(root).filePath(QStringLiteral("portable.flag"));
}

QString AppPaths::configDir()
{
    if (g_hasTestOverride)
    {
        const QString root = cleanDir(g_testOverrideRoot);
        return QDir(root).filePath(g_testOverridePortable ? QStringLiteral("data") : QStringLiteral("config"));
    }

    if (isPortableMode())
    {
        return QDir(applicationDirectoryPath()).filePath(QStringLiteral("data"));
    }

    const QString standardPath = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    return standardPath.isEmpty() ? QDir::currentPath() : QDir::cleanPath(standardPath);
}

QString AppPaths::dataDir()
{
    if (g_hasTestOverride)
    {
        const QString root = cleanDir(g_testOverrideRoot);
        return QDir(root).filePath(QStringLiteral("data"));
    }

    if (isPortableMode())
    {
        return QDir(applicationDirectoryPath()).filePath(QStringLiteral("data"));
    }

    const QString standardPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return standardPath.isEmpty() ? QDir::currentPath() : QDir::cleanPath(standardPath);
}

QString AppPaths::logDir()
{
    return QDir(configDir()).filePath(QStringLiteral("logs"));
}

bool AppPaths::ensureWritableDirectory(const QString &dirPath, QString *errorMessage)
{
    const QString targetPath = cleanDir(dirPath);
    if (targetPath.isEmpty())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("目标路径为空。");
        }
        return false;
    }

    QDir dir(targetPath);
    if (!dir.exists() && !dir.mkpath(QStringLiteral(".")))
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("无法创建数据目录：%1").arg(QDir::toNativeSeparators(targetPath));
        }
        return false;
    }

    const QString probePath = dir.filePath(QStringLiteral(".write_probe.tmp"));
    QSaveFile probe(probePath);
    if (!probe.open(QIODevice::WriteOnly | QIODevice::Truncate)
        || probe.write(QByteArrayLiteral("ok")) != 2
        || !probe.commit())
    {
        probe.cancelWriting();
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("数据目录不可写：%1").arg(QDir::toNativeSeparators(targetPath));
        }
        return false;
    }

    QFile::remove(probePath);
    return true;
}

void AppPaths::setTestOverrideRoot(const QString &rootPath, bool portable)
{
    g_hasTestOverride = true;
    g_testOverridePortable = portable;
    g_testOverrideRoot = cleanDir(rootPath);
}

void AppPaths::clearTestOverride()
{
    g_hasTestOverride = false;
    g_testOverridePortable = false;
    g_testOverrideRoot.clear();
}
