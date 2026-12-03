#pragma once

#include <QMap>
#include <QString>

struct WebConfig
{
    bool enabled = true;
    bool rememberLastToggle = true;
    bool defaultToggleOn = false;
    bool lastToggleOn = false;
    QString providerMode = QStringLiteral("auto");
    QMap<QString, QString> providerModes;
    int timeoutMs = 60000;
    bool showCitations = true;

    QString modeForProvider(const QString &provider) const
    {
        const QString key = provider.trimmed().toLower();
        const QString normalizedKey = key.isEmpty() ? QStringLiteral("custom") : key;
        const auto it = providerModes.constFind(normalizedKey);
        if (it != providerModes.constEnd() && !it.value().trimmed().isEmpty())
        {
            return it.value().trimmed();
        }

        return providerMode;
    }

    void setModeForProvider(const QString &provider, const QString &mode)
    {
        const QString key = provider.trimmed().toLower();
        const QString normalizedKey = key.isEmpty() ? QStringLiteral("custom") : key;
        const QString normalizedMode = mode.trimmed().isEmpty() ? QStringLiteral("auto") : mode.trimmed();
        providerModes.insert(normalizedKey, normalizedMode);
    }
};
