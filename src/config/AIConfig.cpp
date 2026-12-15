#include "AIConfig.h"

#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace
{
int customNumericSuffix(const QString &id, bool *ok)
{
    if (ok != nullptr)
    {
        *ok = false;
    }
    if (!id.startsWith(QStringLiteral("custom_")))
    {
        return 0;
    }

    bool parsedOk = false;
    const int value = id.mid(QStringLiteral("custom_").size()).toInt(&parsedOk);
    if (ok != nullptr)
    {
        *ok = parsedOk && value >= 0;
    }
    return value;
}
}

QString normalizeAIProviderId(const QString &provider)
{
    const QString normalized = provider.trimmed().toLower();
    if (normalized == QStringLiteral("calude"))
    {
        return QStringLiteral("claude");
    }
    return normalized.isEmpty() ? QStringLiteral("custom") : normalized;
}

QStringList builtInAIProviderIds()
{
    return {
        QStringLiteral("claude"),
        QStringLiteral("openai"),
        QStringLiteral("google"),
        QStringLiteral("deepseek"),
        QStringLiteral("glm"),
        QStringLiteral("grok"),
        QStringLiteral("kimi"),
        QStringLiteral("qwen"),
    };
}

bool isBuiltInAIProviderId(const QString &provider)
{
    return builtInAIProviderIds().contains(normalizeAIProviderId(provider));
}

bool isCustomAIProviderId(const QString &provider)
{
    const QString normalized = normalizeAIProviderId(provider);
    if (normalized == QStringLiteral("custom"))
    {
        return true;
    }

    static const QRegularExpression customIdRegex(QStringLiteral("^custom_[a-z0-9_-]{1,32}$"));
    return customIdRegex.match(normalized).hasMatch();
}

bool isValidAIProviderId(const QString &provider)
{
    const QString normalized = normalizeAIProviderId(provider);
    return isBuiltInAIProviderId(normalized) || isCustomAIProviderId(normalized);
}

QString aiProviderDisplayName(const QString &provider, const QString &customDisplayName)
{
    const QString normalized = normalizeAIProviderId(provider);
    if (normalized == QStringLiteral("claude"))
    {
        return QStringLiteral("Anthropic (Claude)");
    }
    if (normalized == QStringLiteral("openai"))
    {
        return QStringLiteral("OpenAI");
    }
    if (normalized == QStringLiteral("google"))
    {
        return QStringLiteral("Google");
    }
    if (normalized == QStringLiteral("deepseek"))
    {
        return QStringLiteral("DeepSeek");
    }
    if (normalized == QStringLiteral("glm"))
    {
        return QStringLiteral("智谱 GLM");
    }
    if (normalized == QStringLiteral("grok"))
    {
        return QStringLiteral("xAI (Grok)");
    }
    if (normalized == QStringLiteral("kimi"))
    {
        return QStringLiteral("Moonshot (Kimi)");
    }
    if (normalized == QStringLiteral("qwen"))
    {
        return QStringLiteral("阿里云百炼 (千问 Qwen)");
    }

    const QString trimmedCustom = customDisplayName.trimmed();
    if (!trimmedCustom.isEmpty())
    {
        return QStringLiteral("Custom · ") + trimmedCustom;
    }

    if (normalized == QStringLiteral("custom"))
    {
        return QStringLiteral("Custom");
    }

    if (isCustomAIProviderId(normalized))
    {
        return QStringLiteral("Custom (%1)").arg(normalized);
    }

    return provider.trimmed().isEmpty() ? QStringLiteral("Custom") : provider.trimmed();
}

QStringList orderedCustomAIProviderIds(const AIConfigStore &store)
{
    QStringList customIds;
    for (auto it = store.providers.constBegin(); it != store.providers.constEnd(); ++it)
    {
        const QString normalized = normalizeAIProviderId(it.key());
        if (isCustomAIProviderId(normalized) && !customIds.contains(normalized))
        {
            customIds.append(normalized);
        }
    }

    if (customIds.isEmpty())
    {
        return {QStringLiteral("custom")};
    }

    std::sort(customIds.begin(), customIds.end(), [](const QString &left, const QString &right) {
        if (left == right)
        {
            return false;
        }
        if (left == QStringLiteral("custom"))
        {
            return true;
        }
        if (right == QStringLiteral("custom"))
        {
            return false;
        }

        bool leftNumeric = false;
        bool rightNumeric = false;
        const int leftNum = customNumericSuffix(left, &leftNumeric);
        const int rightNum = customNumericSuffix(right, &rightNumeric);
        if (leftNumeric && rightNumeric && leftNum != rightNum)
        {
            return leftNum < rightNum;
        }
        if (leftNumeric != rightNumeric)
        {
            return leftNumeric;
        }

        return left < right;
    });

    return customIds;
}

QString nextCustomAIProviderId(const AIConfigStore &store)
{
    for (int index = 1;; ++index)
    {
        const QString candidate = QStringLiteral("custom_") + QString::number(index);
        if (!store.providers.contains(candidate))
        {
            return candidate;
        }
    }
}

AIConfig defaultAIConfigForProvider(const QString &provider)
{
    AIConfig config;
    const QString normalizedProvider = normalizeAIProviderId(provider);
    config.provider = normalizedProvider;

    if (normalizedProvider == QStringLiteral("claude"))
    {
        config.protocol = QStringLiteral("anthropic-messages");
        config.baseUrl = QStringLiteral("https://api.anthropic.com");
        config.path = QStringLiteral("/v1/messages");
        return config;
    }

    if (normalizedProvider == QStringLiteral("openai"))
    {
        config.protocol = QStringLiteral("openai-compatible");
        config.baseUrl = QStringLiteral("https://api.openai.com/v1");
        config.path = QStringLiteral("/chat/completions");
        return config;
    }

    if (normalizedProvider == QStringLiteral("deepseek"))
    {
        config.protocol = QStringLiteral("openai-compatible");
        config.baseUrl = QStringLiteral("https://api.deepseek.com/v1");
        config.path = QStringLiteral("/chat/completions");
        return config;
    }

    if (normalizedProvider == QStringLiteral("google"))
    {
        config.protocol = QStringLiteral("google-generative-language");
        config.baseUrl = QStringLiteral("https://generativelanguage.googleapis.com");
        config.path = QStringLiteral("/v1beta/models/{model}:generateContent");
        return config;
    }

    if (normalizedProvider == QStringLiteral("glm"))
    {
        config.protocol = QStringLiteral("openai-compatible");
        config.baseUrl = QStringLiteral("https://open.bigmodel.cn/api/paas/v4");
        config.path = QStringLiteral("/chat/completions");
        return config;
    }

    if (normalizedProvider == QStringLiteral("grok"))
    {
        config.protocol = QStringLiteral("openai-compatible");
        config.baseUrl = QStringLiteral("https://api.x.ai/v1");
        config.path = QStringLiteral("/chat/completions");
        return config;
    }

    if (normalizedProvider == QStringLiteral("kimi"))
    {
        config.protocol = QStringLiteral("openai-compatible");
        config.baseUrl = QStringLiteral("https://api.moonshot.cn/v1");
        config.path = QStringLiteral("/chat/completions");
        config.temperature = 1.0;
        return config;
    }

    if (normalizedProvider == QStringLiteral("qwen"))
    {
        config.protocol = QStringLiteral("openai-compatible");
        config.baseUrl = QStringLiteral("https://dashscope.aliyuncs.com/compatible-mode/v1");
        config.path = QStringLiteral("/chat/completions");
        return config;
    }

    config.provider = isCustomAIProviderId(normalizedProvider)
        ? normalizedProvider
        : QStringLiteral("custom");
    config.protocol = QStringLiteral("openai-compatible");
    config.path = QStringLiteral("/chat/completions");
    return config;
}

QStringList sanitizeAIModelList(const QStringList &models, int maxCount)
{
    if (maxCount <= 0)
    {
        return {};
    }

    QStringList result;
    QSet<QString> seen;
    for (const QString &raw : models)
    {
        const QString trimmed = raw.trimmed();
        if (trimmed.isEmpty() || trimmed.size() > 200 || seen.contains(trimmed))
        {
            continue;
        }
        seen.insert(trimmed);
        result.append(trimmed);
        if (result.size() >= maxCount)
        {
            break;
        }
    }
    return result;
}
