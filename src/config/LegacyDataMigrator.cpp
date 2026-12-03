#include "LegacyDataMigrator.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringList>

namespace
{
const QString MigrationMarkerFileName = QStringLiteral(".migrated_from_qtdesktoppet");
constexpr int MaxAssetCopyDepth = 16;

QString deriveLegacyAppPath(const QString &newPath)
{
    QString clean = QDir::cleanPath(QDir::fromNativeSeparators(newPath.trimmed()));
    if (clean.isEmpty())
    {
        return {};
    }

    const QString doubleNewSuffix = QStringLiteral("/StellarPet/StellarPet");
    if (clean.endsWith(doubleNewSuffix, Qt::CaseInsensitive))
    {
        return clean.left(clean.size() - doubleNewSuffix.size()) + QStringLiteral("/QtDesktopPet/QtDesktopPet");
    }

    const QString singleNewSuffix = QStringLiteral("/StellarPet");
    if (clean.endsWith(singleNewSuffix, Qt::CaseInsensitive))
    {
        return clean.left(clean.size() - singleNewSuffix.size()) + QStringLiteral("/QtDesktopPet");
    }

    return {};
}

bool pathsEquivalent(const QString &left, const QString &right)
{
    const QString cleanLeft = QDir::cleanPath(QDir::fromNativeSeparators(left));
    const QString cleanRight = QDir::cleanPath(QDir::fromNativeSeparators(right));
#ifdef Q_OS_WIN
    return cleanLeft.compare(cleanRight, Qt::CaseInsensitive) == 0;
#else
    return cleanLeft == cleanRight;
#endif
}

bool copyDirectoryTreeNonDestructive(
    const QString &sourceDirPath,
    const QString &targetDirPath,
    int depth,
    int *copiedCount,
    QString *firstError)
{
    if (depth > MaxAssetCopyDepth)
    {
        return true;
    }

    const QFileInfo sourceInfo(sourceDirPath);
    if (!sourceInfo.exists() || !sourceInfo.isDir() || sourceInfo.isSymLink())
    {
        return true;
    }

    if (!QDir().mkpath(targetDirPath))
    {
        if (firstError != nullptr && firstError->isEmpty())
        {
            *firstError = QStringLiteral("无法创建目标资产目录：%1").arg(QDir::toNativeSeparators(targetDirPath));
        }
        return false;
    }

    QDir sourceDir(sourceDirPath);
    const QFileInfoList entries = sourceDir.entryInfoList(
        QDir::NoDotAndDotDot | QDir::Files | QDir::Dirs | QDir::Hidden);
    for (const QFileInfo &entry : entries)
    {
        if (entry.isSymLink())
        {
            continue;
        }

        const QString dstPath = QDir(targetDirPath).filePath(entry.fileName());
        if (entry.isDir())
        {
            copyDirectoryTreeNonDestructive(entry.absoluteFilePath(), dstPath, depth + 1, copiedCount, firstError);
            continue;
        }

        if (QFileInfo::exists(dstPath))
        {
            continue;
        }

        if (QFile::copy(entry.absoluteFilePath(), dstPath))
        {
            if (copiedCount != nullptr)
            {
                ++(*copiedCount);
            }
        }
        else if (firstError != nullptr && firstError->isEmpty())
        {
            *firstError = QStringLiteral("复制旧资产文件失败：%1").arg(entry.fileName());
        }
    }
    return true;
}
}

namespace LegacyDataMigrator
{
LegacyMigrationResult migrateDirectoryPair(
    const QString &legacyConfigDir,
    const QString &newConfigDir,
    const QString &legacyDataDir,
    const QString &newDataDir)
{
    LegacyMigrationResult result;
    const QString cleanLegacyConfig = QDir::cleanPath(QDir::fromNativeSeparators(legacyConfigDir.trimmed()));
    const QString cleanNewConfig = QDir::cleanPath(QDir::fromNativeSeparators(newConfigDir.trimmed()));
    const QString cleanLegacyData = QDir::cleanPath(QDir::fromNativeSeparators(legacyDataDir.trimmed()));
    const QString cleanNewData = QDir::cleanPath(QDir::fromNativeSeparators(newDataDir.trimmed()));

    if (cleanLegacyConfig.isEmpty() || cleanNewConfig.isEmpty()
        || pathsEquivalent(cleanLegacyConfig, cleanNewConfig))
    {
        return result;
    }

    // 幂等保护：已存在新配置或已完成迁移标记时绝不重复覆盖。
    const QDir newConfigDirObj(cleanNewConfig);
    if (QFileInfo::exists(newConfigDirObj.filePath(MigrationMarkerFileName))
        || QFileInfo::exists(newConfigDirObj.filePath(QStringLiteral("app_config.json")))
        || QFileInfo::exists(newConfigDirObj.filePath(QStringLiteral("ai_config.json"))))
    {
        return result;
    }

    const bool hasLegacyConfigDir = QFileInfo(cleanLegacyConfig).isDir();
    const bool hasLegacyDataDir = !cleanLegacyData.isEmpty() && QFileInfo(cleanLegacyData).isDir();
    if (!hasLegacyConfigDir && !hasLegacyDataDir)
    {
        return result;
    }

    result.attempted = true;
    if (!QDir().mkpath(cleanNewConfig))
    {
        result.errorMessage = QStringLiteral("无法创建配置目录：%1").arg(QDir::toNativeSeparators(cleanNewConfig));
        return result;
    }
    if (!cleanNewData.isEmpty() && !QDir().mkpath(cleanNewData))
    {
        result.errorMessage = QStringLiteral("无法创建数据目录：%1").arg(QDir::toNativeSeparators(cleanNewData));
        return result;
    }

    static const QStringList configFiles = {
        QStringLiteral("app_config.json"),
        QStringLiteral("ai_config.json"),
        QStringLiteral("web_config.json"),
        QStringLiteral("weather_config.json"),
        QStringLiteral("reminders.json"),
        QStringLiteral("conversation_history.json"),
        QStringLiteral("long_term_memory.json"),
        QStringLiteral("character_personas.json"),
    };

    if (hasLegacyConfigDir)
    {
        const QDir legacyConfigDirObj(cleanLegacyConfig);
        for (const QString &fileName : configFiles)
        {
            const QString srcPath = legacyConfigDirObj.filePath(fileName);
            const QString dstPath = newConfigDirObj.filePath(fileName);
            if (!QFileInfo::exists(srcPath) || QFileInfo::exists(dstPath))
            {
                continue;
            }
            if (QFile::copy(srcPath, dstPath))
            {
                ++result.copiedConfigFiles;
            }
            else if (result.errorMessage.isEmpty())
            {
                result.errorMessage = QStringLiteral("复制旧配置文件失败：%1").arg(fileName);
            }
        }
    }

    if (hasLegacyDataDir && !cleanNewData.isEmpty() && !pathsEquivalent(cleanLegacyData, cleanNewData))
    {
        const QDir legacyDataDirObj(cleanLegacyData);
        const QDir newDataDirObj(cleanNewData);
        copyDirectoryTreeNonDestructive(
            legacyDataDirObj.filePath(QStringLiteral("characters")),
            newDataDirObj.filePath(QStringLiteral("characters")),
            0,
            &result.copiedAssetFiles,
            &result.errorMessage);
        copyDirectoryTreeNonDestructive(
            legacyDataDirObj.filePath(QStringLiteral("sounds")),
            newDataDirObj.filePath(QStringLiteral("sounds")),
            0,
            &result.copiedAssetFiles,
            &result.errorMessage);
    }

    QSaveFile markerFile(newConfigDirObj.filePath(MigrationMarkerFileName));
    if (markerFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        const QByteArray markerPayload = QStringLiteral("migratedAt=%1\nconfigs=%2\nassets=%3\n")
            .arg(QDateTime::currentDateTimeUtc().toString(Qt::ISODate))
            .arg(result.copiedConfigFiles)
            .arg(result.copiedAssetFiles)
            .toUtf8();
        markerFile.write(markerPayload);
        markerFile.commit();
    }

    result.migrated = (result.copiedConfigFiles > 0 || result.copiedAssetFiles > 0);
    return result;
}

LegacyMigrationResult migrateFromQtDesktopPetIfNeeded()
{
    if (QCoreApplication::organizationName().contains(QStringLiteral("QA"), Qt::CaseInsensitive))
    {
        return {};
    }

    const QString newConfigDir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    const QString newDataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString legacyConfigDir = deriveLegacyAppPath(newConfigDir);
    const QString legacyDataDir = deriveLegacyAppPath(newDataDir);
    if (legacyConfigDir.isEmpty())
    {
        return {};
    }

    return migrateDirectoryPair(legacyConfigDir, newConfigDir, legacyDataDir, newDataDir);
}
}
