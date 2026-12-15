#include "WebStore.h"

#include "../util/AppPaths.h"
#include "../util/Logger.h"
#include "WebCapabilityDetector.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QtGlobal>

namespace
{
constexpr int MinimumWebTimeoutMs = 3000;
constexpr int MaximumWebTimeoutMs = 120000;
const QString AppConfigFileName = QStringLiteral("app_config.json");
const QString LegacyWebConfigFileName = QStringLiteral("web_config.json");

QString normalizedProviderMode(const QString &mode)
{
    return WebCapabilityDetector::normalizedProviderMode(mode);
}

WebConfig normalizedConfig(WebConfig config)
{
    config.providerMode = normalizedProviderMode(config.providerMode);
    QMap<QString, QString> normalizedModes;
    for (auto it = config.providerModes.constBegin(); it != config.providerModes.constEnd(); ++it)
    {
        const QString key = it.key().trimmed().toLower();
        if (key.isEmpty())
        {
            continue;
        }
        normalizedModes.insert(key, normalizedProviderMode(it.value()));
    }
    config.providerModes = normalizedModes;
    config.timeoutMs = qBound(MinimumWebTimeoutMs, config.timeoutMs, MaximumWebTimeoutMs);
    return config;
}

QJsonObject objectFromConfig(const WebConfig &config)
{
    const WebConfig normalized = normalizedConfig(config);
    QJsonObject root;
    root.insert(QStringLiteral("enabled"), normalized.enabled);
    root.insert(QStringLiteral("rememberLastToggle"), normalized.rememberLastToggle);
    root.insert(QStringLiteral("defaultToggleOn"), normalized.defaultToggleOn);
    root.insert(QStringLiteral("lastToggleOn"), normalized.lastToggleOn);
    root.insert(QStringLiteral("providerMode"), normalized.providerMode);
    if (!normalized.providerModes.isEmpty())
    {
        QJsonObject modesObj;
        for (auto it = normalized.providerModes.constBegin(); it != normalized.providerModes.constEnd(); ++it)
        {
            modesObj.insert(it.key(), it.value());
        }
        root.insert(QStringLiteral("providerModes"), modesObj);
    }
    root.insert(QStringLiteral("timeoutMs"), normalized.timeoutMs);
    root.insert(QStringLiteral("showCitations"), normalized.showCitations);
    return root;
}

WebConfig configFromObject(const QJsonObject &root)
{
    WebConfig config;
    config.enabled = root.value(QStringLiteral("enabled")).toBool(config.enabled);
    config.rememberLastToggle = root.value(QStringLiteral("rememberLastToggle")).toBool(config.rememberLastToggle);
    config.defaultToggleOn = root.value(QStringLiteral("defaultToggleOn")).toBool(config.defaultToggleOn);
    config.lastToggleOn = root.value(QStringLiteral("lastToggleOn")).toBool(config.lastToggleOn);
    config.providerMode = root.value(QStringLiteral("providerMode")).toString(config.providerMode);
    const QJsonObject modesObj = root.value(QStringLiteral("providerModes")).toObject();
    for (auto it = modesObj.constBegin(); it != modesObj.constEnd(); ++it)
    {
        config.providerModes.insert(it.key(), it.value().toString());
    }
    config.timeoutMs = root.value(QStringLiteral("timeoutMs")).toInt(config.timeoutMs);
    config.showCitations = root.value(QStringLiteral("showCitations")).toBool(config.showCitations);
    return normalizedConfig(config);
}
}

WebConfig WebStore::load(QString *errorMessage) const
{
    WebConfig config;
    const QString mainPath = storePath();
    QFile mainFile(mainPath);
    if (mainFile.exists())
    {
        if (!mainFile.open(QIODevice::ReadOnly))
        {
            if (errorMessage != nullptr)
            {
                *errorMessage = QStringLiteral("无法读取应用配置文件中的联网配置。");
            }
            Logger::warning(QStringLiteral("Unable to read app config for web settings."));
            return config;
        }

        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(mainFile.readAll(), &parseError);
        mainFile.close();
        if (parseError.error != QJsonParseError::NoError || !document.isObject())
        {
            backupBrokenConfig(mainPath);
            if (errorMessage != nullptr)
            {
                *errorMessage = QStringLiteral("配置文件损坏，已备份并使用默认联网配置。");
            }
            Logger::warning(QStringLiteral("App config is broken while reading web settings; default config will be used."));
            return config;
        }

        const QJsonObject root = document.object();
        const QJsonValue webValue = root.value(QStringLiteral("web"));
        if (webValue.isObject())
        {
            return configFromObject(webValue.toObject());
        }
    }

    const QString legacyPath = QDir(configDirectoryPath()).filePath(LegacyWebConfigFileName);
    QFile legacyFile(legacyPath);
    if (!legacyFile.exists())
    {
        return config;
    }

    if (!legacyFile.open(QIODevice::ReadOnly))
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("无法读取旧版联网模式配置文件。");
        }
        Logger::warning(QStringLiteral("Unable to read legacy web config."));
        return config;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(legacyFile.readAll(), &parseError);
    legacyFile.close();
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
    {
        backupBrokenConfig(legacyPath);
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("联网模式配置文件损坏，已备份并使用默认配置。");
        }
        Logger::warning(QStringLiteral("Legacy web config is broken; default config will be used."));
        return config;
    }

    return configFromObject(document.object());
}

bool WebStore::save(const WebConfig &config, QString *errorMessage) const
{
    QDir directory(configDirectoryPath());
    if (!directory.exists() && !directory.mkpath(QStringLiteral(".")))
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("无法创建联网模式配置目录。");
        }
        Logger::warning(QStringLiteral("Unable to create web config directory."));
        return false;
    }

    QJsonObject root;
    QFile existingFile(storePath());
    if (existingFile.exists() && existingFile.open(QIODevice::ReadOnly))
    {
        QJsonParseError parseError;
        const QJsonDocument existingDoc = QJsonDocument::fromJson(existingFile.readAll(), &parseError);
        existingFile.close();
        if (parseError.error == QJsonParseError::NoError && existingDoc.isObject())
        {
            root = existingDoc.object();
        }
    }

    root.insert(QStringLiteral("web"), objectFromConfig(config));
    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Indented);
    QSaveFile file(storePath());
    if (!file.open(QIODevice::WriteOnly))
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("无法写入联网模式配置文件。");
        }
        Logger::warning(QStringLiteral("Unable to open web config for writing."));
        return false;
    }

    const qint64 written = file.write(payload);
    if (written != payload.size())
    {
        file.cancelWriting();
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("写入联网模式配置文件不完整。");
        }
        Logger::warning(QStringLiteral("Web config write was incomplete."));
        return false;
    }

    if (!file.commit())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("提交联网模式配置文件失败。");
        }
        Logger::warning(QStringLiteral("Unable to commit web config."));
        return false;
    }

    return true;
}

QString WebStore::storePath() const
{
    return QDir(configDirectoryPath()).filePath(AppConfigFileName);
}

QString WebStore::configDirectoryPath() const
{
    return AppPaths::configDir();
}

void WebStore::backupBrokenConfig(const QString &filePath) const
{
    QFile file(filePath);
    if (!file.exists())
    {
        return;
    }

    const QFileInfo fileInfo(filePath);
    const QString timestamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString baseName = fileInfo.completeBaseName().isEmpty()
        ? QStringLiteral("web_config")
        : fileInfo.completeBaseName();
    QString backupPath = fileInfo.dir().filePath(baseName + QStringLiteral(".broken.") + timestamp + QStringLiteral(".json"));
    int suffix = 1;
    while (QFile::exists(backupPath))
    {
        backupPath = fileInfo.dir().filePath(
            baseName
            + QStringLiteral(".broken.")
            + timestamp
            + QStringLiteral("-")
            + QString::number(suffix)
            + QStringLiteral(".json"));
        ++suffix;
    }

    if (file.rename(backupPath))
    {
        Logger::warning(QStringLiteral("Broken web config was backed up: %1").arg(backupPath));
        return;
    }

    Logger::warning(QStringLiteral("Failed to back up broken web config: %1").arg(filePath));
}
