#include "WebCapabilityDetector.h"

#include <QUrl>

namespace
{
QString normalizedProviderName(const QString &provider)
{
    return normalizeAIProviderId(provider);
}

bool isOfficialHost(const QString &baseUrl, const QString &expectedHost)
{
    const QUrl url(baseUrl.trimmed());
    const QString scheme = url.scheme().toLower();
    return url.isValid()
        && (scheme == QStringLiteral("https") || scheme == QStringLiteral("http"))
        && url.host().compare(expectedHost, Qt::CaseInsensitive) == 0;
}

bool isMoonshotOfficialHost(const QString &baseUrl)
{
    return isOfficialHost(baseUrl, QStringLiteral("api.moonshot.cn"))
        || isOfficialHost(baseUrl, QStringLiteral("api.moonshot.ai"));
}

bool isDashScopeCompatibleHost(const QString &baseUrl)
{
    const QUrl url(baseUrl.trimmed());
    const QString scheme = url.scheme().toLower();
    if (!url.isValid() || (scheme != QStringLiteral("https") && scheme != QStringLiteral("http")))
    {
        return false;
    }

    const QString host = url.host();
    return host.compare(QStringLiteral("dashscope.aliyuncs.com"), Qt::CaseInsensitive) == 0
        || host.compare(QStringLiteral("dashscope-intl.aliyuncs.com"), Qt::CaseInsensitive) == 0
        || host.compare(QStringLiteral("dashscope-us.aliyuncs.com"), Qt::CaseInsensitive) == 0
        || host.endsWith(QStringLiteral(".maas.aliyuncs.com"), Qt::CaseInsensitive);
}

bool prefersOpenAIResponsesInAutoMode(const AIConfig &config)
{
    const QString trimmedBase = config.baseUrl.trimmed();
    const QString trimmedPath = config.path.trimmed();
    if (trimmedBase.endsWith(QStringLiteral("/responses"), Qt::CaseInsensitive)
        || trimmedPath.endsWith(QStringLiteral("/responses"), Qt::CaseInsensitive))
    {
        return true;
    }

    const QString rawModel = config.model.trimmed().toLower();
    QString model = rawModel;
    const qsizetype slashPos = model.lastIndexOf(QLatin1Char('/'));
    if (slashPos >= 0)
    {
        model = model.mid(slashPos + 1);
    }

    const bool explicitChatSearchModel =
        rawModel.contains(QStringLiteral("search"))
        || rawModel.contains(QStringLiteral(":online"))
        || rawModel.endsWith(QStringLiteral("-online"))
        || rawModel.startsWith(QStringLiteral("perplexity/"))
        || model.startsWith(QStringLiteral("sonar"));
    if (explicitChatSearchModel)
    {
        return false;
    }

    return model.startsWith(QStringLiteral("gpt-4.1"))
        || model.startsWith(QStringLiteral("gpt-5"))
        || model.startsWith(QStringLiteral("gpt-6"))
        || model.startsWith(QStringLiteral("gpt-7"))
        || model.startsWith(QStringLiteral("o1"))
        || model.startsWith(QStringLiteral("o3"))
        || model.startsWith(QStringLiteral("o4"))
        || model.startsWith(QStringLiteral("codex"));
}

bool isOpenAICompatibleProtocol(const AIConfig &config)
{
    return config.protocol == QStringLiteral("openai-compatible");
}

bool isGeminiProtocol(const AIConfig &config)
{
    return config.protocol == QStringLiteral("google-generative-language");
}

bool isAnthropicProtocol(const AIConfig &config)
{
    return config.protocol == QStringLiteral("anthropic-messages");
}

QString protocolDisplayName(const AIConfig &config)
{
    if (isAnthropicProtocol(config))
    {
        return QStringLiteral("Anthropic Messages 原生");
    }
    if (isGeminiProtocol(config))
    {
        return QStringLiteral("Google Gemini 原生");
    }
    return QStringLiteral("OpenAI Compatible");
}

bool hasApiKeyReference(const AIConfig &config)
{
    return !config.apiKey.trimmed().isEmpty()
        || !config.apiKeyEncrypted.trimmed().isEmpty();
}

bool hasCompleteAIConfig(const AIConfig &config)
{
    return !config.baseUrl.trimmed().isEmpty()
        && !config.model.trimmed().isEmpty()
        && hasApiKeyReference(config);
}

WebCapability missingAIConfigCapability()
{
    return {
        false,
        WebProviderKind::None,
        QStringLiteral("AI 未配置完整"),
        QStringLiteral("请先在设置页配置当前 AI Provider 的 Base URL、Model 和 API Key。")
    };
}

WebCapability protocolMismatchCapability(const QString &expectedWebName, const QString &currentProtocolName)
{
    return {
        false,
        WebProviderKind::None,
        QStringLiteral("联网协议与当前 AI 协议冲突"),
        QStringLiteral("当前联网模式手动选择了 %1，与当前 AI 接口协议（%2）不匹配。请切回“自动”或选择匹配的协议。")
            .arg(expectedWebName, currentProtocolName)
    };
}

WebCapability detectManualMode(const AIConfig &config, const QString &mode)
{
    if (!hasCompleteAIConfig(config))
    {
        return missingAIConfigCapability();
    }

    if (mode == QStringLiteral("openai-responses"))
    {
        if (!isOpenAICompatibleProtocol(config))
        {
            return protocolMismatchCapability(
                QStringLiteral("OpenAI Responses"),
                protocolDisplayName(config));
        }

        if (isOfficialHost(config.baseUrl, QStringLiteral("api.openai.com")))
        {
            return {
                true,
                WebProviderKind::OpenAIResponses,
                QStringLiteral("OpenAI 官方联网能力可用"),
                QStringLiteral("当前 OpenAI 官方配置支持联网模式。")
            };
        }

        return {
            true,
            WebProviderKind::OpenAIResponses,
            QStringLiteral("OpenAI Responses 联网可用（中转/自定义）"),
            QStringLiteral("已手动指定 OpenAI Responses 联网（/v1/responses + web_search），建议先在设置页点击“测试联网模式”确认中转站支持透传。")
        };
    }

    if (mode == QStringLiteral("openai-chat-search"))
    {
        if (!isOpenAICompatibleProtocol(config))
        {
            return protocolMismatchCapability(
                QStringLiteral("OpenAI Chat 兼容"),
                protocolDisplayName(config));
        }

        return {
            true,
            WebProviderKind::OpenAIChatSearch,
            QStringLiteral("OpenAI Chat 兼容联网已启用（老中转/搜索模型）"),
            QStringLiteral("已手动指定 OpenAI Chat 兼容联网（/chat/completions + web_search_options），适用于不支持 /v1/responses 的中转站或搜索模型，建议先点击测试确认。")
        };
    }

    if (mode == QStringLiteral("deepseek-web-tools"))
    {
        if (!isOpenAICompatibleProtocol(config))
        {
            return protocolMismatchCapability(
                QStringLiteral("DeepSeek 原生联网"),
                protocolDisplayName(config));
        }

        if (isOfficialHost(config.baseUrl, QStringLiteral("api.deepseek.com")))
        {
            return {
                true,
                WebProviderKind::DeepSeekWebTools,
                QStringLiteral("DeepSeek 官方联网能力可用"),
                QStringLiteral("当前 DeepSeek 官方配置支持原生联网工具（deepseek_web_search），建议使用支持 Web Tools 的新版模型（如 deepseek-flash）。")
            };
        }

        return {
            true,
            WebProviderKind::DeepSeekWebTools,
            QStringLiteral("DeepSeek 原生联网已启用（中转/自定义）"),
            QStringLiteral("已手动指定 DeepSeek 原生联网（deepseek_web_search），中转站需直连或透传官方 Web Tools，建议先点击测试确认。")
        };
    }

    if (mode == QStringLiteral("gemini-grounding"))
    {
        if (!isGeminiProtocol(config))
        {
            return {
                false,
                WebProviderKind::None,
                QStringLiteral("联网协议与当前 AI 协议冲突"),
                QStringLiteral("当前联网模式手动选择了 Gemini 原生联网，但当前 AI 接口协议为 OpenAI Compatible。若使用 Gemini 原生反代，请在 Google 分组配置或将 Custom 接口协议切为“Google Gemini 原生”；否则请在联网页改回“自动”或匹配的协议。")
            };
        }

        if (isOfficialHost(config.baseUrl, QStringLiteral("generativelanguage.googleapis.com")))
        {
            return {
                true,
                WebProviderKind::GeminiGrounding,
                QStringLiteral("Gemini 官方联网能力可用"),
                QStringLiteral("当前 Gemini 官方配置支持联网模式。")
            };
        }

        return {
            true,
            WebProviderKind::GeminiGrounding,
            QStringLiteral("Gemini 原生联网可用（中转/自定义）"),
            QStringLiteral("已指定 Gemini 原生联网（google_search），当前为自定义/中转地址，建议先在设置页点击“测试联网模式”确认。")
        };
    }

    if (mode == QStringLiteral("anthropic-web-search"))
    {
        if (!isAnthropicProtocol(config))
        {
            return protocolMismatchCapability(
                QStringLiteral("Anthropic 原生联网"),
                protocolDisplayName(config));
        }

        if (isOfficialHost(config.baseUrl, QStringLiteral("api.anthropic.com")))
        {
            return {
                true,
                WebProviderKind::AnthropicWebSearch,
                QStringLiteral("Anthropic Claude 官方联网能力可用"),
                QStringLiteral("当前 Claude 官方配置支持原生联网工具（web_search）。")
            };
        }

        return {
            true,
            WebProviderKind::AnthropicWebSearch,
            QStringLiteral("Anthropic 原生联网已启用（中转/自定义）"),
            QStringLiteral("已手动指定 Anthropic 原生联网（web_search_20250305），中转站需直连或透传官方工具，建议先点击测试确认。")
        };
    }

    return {
        false,
        WebProviderKind::None,
        QStringLiteral("当前 AI 配置不支持联网模式"),
        QStringLiteral("当前 AI 配置没有可用的原生联网功能。")
    };
}
}

namespace WebCapabilityDetector
{
QString providerKindName(WebProviderKind kind)
{
    switch (kind)
    {
    case WebProviderKind::OpenAIResponses:
        return QStringLiteral("OpenAI Web Search (Responses)");
    case WebProviderKind::OpenAIChatSearch:
        return QStringLiteral("OpenAI Web Search (Chat Completions)");
    case WebProviderKind::GeminiGrounding:
        return QStringLiteral("Gemini Google Search");
    case WebProviderKind::DeepSeekWebTools:
        return QStringLiteral("DeepSeek Web Search");
    case WebProviderKind::AnthropicWebSearch:
        return QStringLiteral("Anthropic Web Search");
    case WebProviderKind::None:
        return QStringLiteral("None");
    }

    return QStringLiteral("None");
}

QString normalizedProviderMode(const QString &mode)
{
    const QString normalized = mode.trimmed().toLower();
    if (normalized == QStringLiteral("openai") || normalized == QStringLiteral("openai-responses"))
    {
        return QStringLiteral("openai-responses");
    }
    if (normalized == QStringLiteral("openai-chat-search"))
    {
        return QStringLiteral("openai-chat-search");
    }
    if (normalized == QStringLiteral("gemini") || normalized == QStringLiteral("gemini-grounding"))
    {
        return QStringLiteral("gemini-grounding");
    }
    if (normalized == QStringLiteral("deepseek") || normalized == QStringLiteral("deepseek-web-tools"))
    {
        return QStringLiteral("deepseek-web-tools");
    }
    if (normalized == QStringLiteral("anthropic")
        || normalized == QStringLiteral("claude")
        || normalized == QStringLiteral("anthropic-web-search"))
    {
        return QStringLiteral("anthropic-web-search");
    }
    return QStringLiteral("auto");
}

WebCapability detect(const AIConfig &config, const WebConfig &webConfig)
{
    if (!webConfig.enabled)
    {
        return {
            false,
            WebProviderKind::None,
            QStringLiteral("联网模式已关闭"),
            QStringLiteral("联网模式已在设置页关闭。")
        };
    }

    const QString provider = normalizedProviderName(config.provider);
    const QString mode = normalizedProviderMode(webConfig.modeForProvider(provider));
    if (mode != QStringLiteral("auto"))
    {
        return detectManualMode(config, mode);
    }

    if (isAnthropicProtocol(config))
    {
        if (!hasCompleteAIConfig(config))
        {
            return missingAIConfigCapability();
        }

        if (isOfficialHost(config.baseUrl, QStringLiteral("api.anthropic.com")))
        {
            return {
                true,
                WebProviderKind::AnthropicWebSearch,
                QStringLiteral("Anthropic Claude 官方联网能力可用"),
                QStringLiteral("当前 Claude 官方配置支持原生联网工具（web_search）。")
            };
        }

        return {
            true,
            WebProviderKind::AnthropicWebSearch,
            QStringLiteral("Anthropic 协议联网自动适配（中转/自定义）"),
            QStringLiteral("当前为 Anthropic 协议自定义/中转地址，自动启用原生 web_search 工具，建议点击“测试联网模式”确认。"),
            true
        };
    }

    if (isGeminiProtocol(config))
    {
        if (!hasCompleteAIConfig(config))
        {
            return missingAIConfigCapability();
        }

        if (isOfficialHost(config.baseUrl, QStringLiteral("generativelanguage.googleapis.com")))
        {
            return {
                true,
                WebProviderKind::GeminiGrounding,
                QStringLiteral("Gemini 官方联网能力可用"),
                QStringLiteral("当前 Gemini 官方配置支持联网模式。")
            };
        }

        return {
            true,
            WebProviderKind::GeminiGrounding,
            QStringLiteral("Gemini 协议联网可用（中转/自定义）"),
            QStringLiteral("当前为 Gemini 原生协议自定义/中转地址，将尝试发送 Google Search 联网参数，建议先在设置页点击“测试联网模式”确认。"),
            true
        };
    }

    if (isOpenAICompatibleProtocol(config))
    {
        if (!hasCompleteAIConfig(config))
        {
            return missingAIConfigCapability();
        }

        if (isMoonshotOfficialHost(config.baseUrl))
        {
            return {
                false,
                WebProviderKind::None,
                QStringLiteral("Kimi 官方多轮联网暂未内置"),
                QStringLiteral("Moonshot 官方 $web_search 需多轮工具回传，当前直连暂未内置；切至直连 Kimi 时输入框“联网”开关将自动置灰，常规对话与多模态识图正常可用。若通过自带单轮搜索的中转站调用 Kimi 模型仍可使用联网。")
            };
        }

        if (isOfficialHost(config.baseUrl, QStringLiteral("api.deepseek.com")))
        {
            return {
                true,
                WebProviderKind::DeepSeekWebTools,
                QStringLiteral("DeepSeek 官方联网能力可用"),
                QStringLiteral("当前 DeepSeek 官方配置支持原生联网工具（deepseek_web_search），建议使用支持 Web Tools 的新版模型（如 deepseek-flash）。")
            };
        }

        if (isOfficialHost(config.baseUrl, QStringLiteral("api.openai.com")))
        {
            const bool useChatSearch = config.model.trimmed().contains(QStringLiteral("search"), Qt::CaseInsensitive);
            return {
                true,
                useChatSearch ? WebProviderKind::OpenAIChatSearch : WebProviderKind::OpenAIResponses,
                QStringLiteral("OpenAI 官方联网能力可用"),
                QStringLiteral("当前 OpenAI 官方配置支持联网模式。")
            };
        }

        if (isDashScopeCompatibleHost(config.baseUrl))
        {
            return {
                true,
                WebProviderKind::OpenAIResponses,
                QStringLiteral("阿里百炼 Responses 联网能力可用"),
                QStringLiteral("当前阿里百炼兼容接口自动启用 OpenAI Responses 联网（/responses + web_search）。")
            };
        }

        const bool preferResponses = prefersOpenAIResponsesInAutoMode(config);
        return {
            true,
            preferResponses ? WebProviderKind::OpenAIResponses : WebProviderKind::OpenAIChatSearch,
            QStringLiteral("OpenAI 兼容联网自动适配（中转/自定义）"),
            QStringLiteral("已按当前接口与模型自动适配联网协议（如遇端点不兼容将自动单次回退兼容），建议点击“测试联网模式”验证。"),
            true
        };
    }

    return {
        false,
        WebProviderKind::None,
        QStringLiteral("当前 AI 配置不支持联网模式"),
        QStringLiteral("当前 AI 配置没有可用的原生联网功能。")
    };
}
}
