#pragma once

#include <QMap>
#include <QString>
#include <QStringList>

struct AIConfig
{
    QString provider = QStringLiteral("custom");
    QString displayName;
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
    QStringList favoriteModels;
    QStringList cachedModels;
};

constexpr int MaxFavoriteAIModels = 12;
constexpr int MaxCachedAIModels = 1000;

QStringList sanitizeAIModelList(const QStringList &models, int maxCount);

struct AIConfigStore
{
    QString activeProvider = QStringLiteral("custom");
    QMap<QString, AIConfig> providers;
};

QString normalizeAIProviderId(const QString &provider);
QStringList builtInAIProviderIds();
bool isBuiltInAIProviderId(const QString &provider);
bool isCustomAIProviderId(const QString &provider);
bool isValidAIProviderId(const QString &provider);
QString aiProviderDisplayName(const QString &provider, const QString &customDisplayName = {});
QStringList orderedCustomAIProviderIds(const AIConfigStore &store);
QString nextCustomAIProviderId(const AIConfigStore &store);
AIConfig defaultAIConfigForProvider(const QString &provider);
