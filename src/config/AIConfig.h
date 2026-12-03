#pragma once

#include <QMap>
#include <QString>

struct AIConfig
{
    QString provider = QStringLiteral("custom");
    QString protocol = QStringLiteral("openai-compatible");
    QString baseUrl;
    QString model;
    QString path = QStringLiteral("/chat/completions");
    QString apiKeyStorage = QStringLiteral("none");
    QString apiKeyEncrypted;
    QString apiKey;
    bool allowPlainApiKey = false;
    bool stream = false;
    int timeoutMs = 60000;
    double temperature = 0.7;
    int maxTokens = 8192;
};

struct AIConfigStore
{
    QString activeProvider = QStringLiteral("custom");
    QMap<QString, AIConfig> providers;
};

AIConfig defaultAIConfigForProvider(const QString &provider);
