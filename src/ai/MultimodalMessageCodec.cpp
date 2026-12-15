#include "MultimodalMessageCodec.h"

#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

namespace
{
QString normalizedTemperatureModelKey(const QString &model)
{
    QString normalized = model.trimmed().toLower();
    const int slashIdx = normalized.lastIndexOf(QLatin1Char('/'));
    if (slashIdx >= 0)
    {
        normalized = normalized.mid(slashIdx + 1);
    }
    return normalized;
}

QMutex &runtimeUnsupportedTemperatureMutex()
{
    static QMutex mutex;
    return mutex;
}

QSet<QString> &runtimeUnsupportedTemperatureModels()
{
    static QSet<QString> models;
    return models;
}

QJsonArray toAnthropicPartsArray(const QJsonValue &contentValue)
{
    if (contentValue.isArray())
    {
        return contentValue.toArray();
    }

    QJsonArray array;
    const QString text = contentValue.toString();
    if (!text.trimmed().isEmpty())
    {
        QJsonObject part;
        part.insert(QStringLiteral("type"), QStringLiteral("text"));
        part.insert(QStringLiteral("text"), text);
        array.append(part);
    }
    return array;
}

QString imageDataUrl(const ChatAttachment &attachment)
{
    return QStringLiteral("data:")
        + attachment.mimeType.trimmed()
        + QStringLiteral(";base64,")
        + QString::fromLatin1(attachment.data.toBase64());
}

QJsonObject openAITextPart(const QString &type, const QString &text)
{
    QJsonObject part;
    part.insert(QStringLiteral("type"), type);
    part.insert(QStringLiteral("text"), text);
    return part;
}
}

namespace MultimodalMessageCodec
{
QVector<ChatAttachment> validImageAttachments(const ChatMessage &message)
{
    return validImageAttachments(message.attachments);
}

QVector<ChatAttachment> validImageAttachments(const QVector<ChatAttachment> &attachments)
{
    QVector<ChatAttachment> result;
    for (const ChatAttachment &attachment : attachments)
    {
        if (attachment.isValidImage())
        {
            result.append(attachment);
        }
    }
    return result;
}

bool hasImageAttachments(const ChatMessage &message)
{
    for (const ChatAttachment &attachment : message.attachments)
    {
        if (attachment.isValidImage())
        {
            return true;
        }
    }
    return false;
}

bool requestHasImageAttachments(const ChatRequest &request)
{
    for (const ChatMessage &message : request.messages)
    {
        if (hasImageAttachments(message))
        {
            return true;
        }
    }
    return false;
}

QString attachmentSummaryPrefix(const QVector<ChatAttachment> &attachments)
{
    const QVector<ChatAttachment> valid = validImageAttachments(attachments);
    if (valid.isEmpty())
    {
        return {};
    }

    if (valid.size() == 1)
    {
        const QSize size = valid.first().pixelSize;
        if (size.isValid() && size.width() > 0 && size.height() > 0)
        {
            return QStringLiteral("[附带图片 %1×%2]").arg(size.width()).arg(size.height());
        }
        return QStringLiteral("[附带 1 张图片]");
    }

    return QStringLiteral("[附带 %1 张图片]").arg(valid.size());
}

QString decorateHistoryUserContent(const QString &userText, const QVector<ChatAttachment> &attachments)
{
    const QString trimmed = userText.trimmed();
    const QString prefix = attachmentSummaryPrefix(attachments);
    if (prefix.isEmpty())
    {
        return trimmed;
    }

    if (trimmed.startsWith(QStringLiteral("[附带")))
    {
        return trimmed;
    }

    if (trimmed.isEmpty())
    {
        return prefix;
    }

    return prefix + QStringLiteral(" ") + trimmed;
}

QString defaultImagePrompt()
{
    return QStringLiteral("请结合当前附带的图片内容，简短清晰地帮我分析或解答。");
}

QString stripLeadingThinkBlocks(QString text)
{
    const QString openTag = QStringLiteral("<think>");
    const QString closeTag = QStringLiteral("</think>");

    while (true)
    {
        const QString trimmed = text.trimmed();
        if (!trimmed.startsWith(openTag, Qt::CaseInsensitive))
        {
            break;
        }

        const int closeIndex = trimmed.indexOf(closeTag, openTag.size(), Qt::CaseInsensitive);
        if (closeIndex < 0)
        {
            break;
        }

        text = trimmed.mid(closeIndex + closeTag.size()).trimmed();
    }

    return text;
}

bool modelSupportsSamplingTemperature(const QString &model)
{
    const QString normalized = normalizedTemperatureModelKey(model);
    if (normalized.isEmpty())
    {
        return true;
    }

    {
        QMutexLocker locker(&runtimeUnsupportedTemperatureMutex());
        if (runtimeUnsupportedTemperatureModels().contains(normalized))
        {
            return false;
        }
    }

    static const QRegularExpression reasoningModelRegex(QStringLiteral("^o[134](?:$|[-_])"));
    if (reasoningModelRegex.match(normalized).hasMatch())
    {
        return false;
    }

    static const QRegularExpression fixedKimiSeriesRegex(QStringLiteral("^kimi-k(?:2\\.[5-9]|[3-9]|\\d{2,})(?:$|[-_.])"));
    if (fixedKimiSeriesRegex.match(normalized).hasMatch()
        || normalized.startsWith(QStringLiteral("kimi-thinking"))
        || normalized.startsWith(QStringLiteral("kimi-for-coding"))
        || (normalized.startsWith(QStringLiteral("kimi-")) && normalized.contains(QStringLiteral("thinking"))))
    {
        return false;
    }

    return true;
}

bool isTemperatureUnsupportedError(int httpStatus, const QString &errorMessage)
{
    if (httpStatus != 400 && httpStatus != 422)
    {
        return false;
    }

    const QString lowered = errorMessage.trimmed().toLower();
    if (!lowered.contains(QStringLiteral("temperature")))
    {
        return false;
    }

    return lowered.contains(QStringLiteral("invalid temperature"))
        || lowered.contains(QStringLiteral("only 1 is allowed"))
        || lowered.contains(QStringLiteral("not support"))
        || lowered.contains(QStringLiteral("unsupported"))
        || lowered.contains(QStringLiteral("not allowed"))
        || lowered.contains(QStringLiteral("must be 1"))
        || lowered.contains(QStringLiteral("cannot be"));
}

void markModelTemperatureUnsupported(const QString &model)
{
    const QString normalized = normalizedTemperatureModelKey(model);
    if (normalized.isEmpty())
    {
        return;
    }

    QMutexLocker locker(&runtimeUnsupportedTemperatureMutex());
    runtimeUnsupportedTemperatureModels().insert(normalized);
}

double effectiveSamplingTemperature(const AIConfig &config)
{
    const QString provider = normalizeAIProviderId(config.provider);
    const QUrl url(config.baseUrl.trimmed());
    const QString host = url.host();
    const bool isMoonshot = provider == QStringLiteral("kimi")
        || host.compare(QStringLiteral("api.moonshot.cn"), Qt::CaseInsensitive) == 0
        || host.compare(QStringLiteral("api.moonshot.ai"), Qt::CaseInsensitive) == 0;
    if (isMoonshot)
    {
        return qBound(0.0, config.temperature, 1.0);
    }

    return qBound(0.0, config.temperature, 2.0);
}

QJsonValue buildOpenAIChatContent(const ChatMessage &message)
{
    const QVector<ChatAttachment> images = validImageAttachments(message);
    if (images.isEmpty() || message.role == QStringLiteral("system"))
    {
        return QJsonValue(message.content);
    }

    QJsonArray parts;
    if (!message.content.trimmed().isEmpty())
    {
        parts.append(openAITextPart(QStringLiteral("text"), message.content));
    }

    for (const ChatAttachment &image : images)
    {
        QJsonObject imageUrl;
        imageUrl.insert(QStringLiteral("url"), imageDataUrl(image));

        QJsonObject imagePart;
        imagePart.insert(QStringLiteral("type"), QStringLiteral("image_url"));
        imagePart.insert(QStringLiteral("image_url"), imageUrl);
        parts.append(imagePart);
    }

    return parts;
}

QJsonValue buildOpenAIResponsesContent(const ChatMessage &message)
{
    const QVector<ChatAttachment> images = validImageAttachments(message);
    if (images.isEmpty() || message.role == QStringLiteral("assistant") || message.role == QStringLiteral("system"))
    {
        return QJsonValue(message.content);
    }

    QJsonArray parts;
    if (!message.content.trimmed().isEmpty())
    {
        parts.append(openAITextPart(QStringLiteral("input_text"), message.content));
    }

    for (const ChatAttachment &image : images)
    {
        QJsonObject imagePart;
        imagePart.insert(QStringLiteral("type"), QStringLiteral("input_image"));
        imagePart.insert(QStringLiteral("image_url"), imageDataUrl(image));
        parts.append(imagePart);
    }

    return parts;
}

QJsonArray buildGeminiParts(const ChatMessage &message)
{
    QJsonArray parts;
    if (!message.content.trimmed().isEmpty())
    {
        QJsonObject textObj;
        textObj.insert(QStringLiteral("text"), message.content);
        parts.append(textObj);
    }

    if (message.role == QStringLiteral("system"))
    {
        return parts;
    }

    const QVector<ChatAttachment> images = validImageAttachments(message);
    for (const ChatAttachment &image : images)
    {
        QJsonObject inlineData;
        inlineData.insert(QStringLiteral("mime_type"), image.mimeType.trimmed());
        inlineData.insert(QStringLiteral("data"), QString::fromLatin1(image.data.toBase64()));

        QJsonObject part;
        part.insert(QStringLiteral("inline_data"), inlineData);
        parts.append(part);
    }

    return parts;
}

QJsonValue buildAnthropicContent(const ChatMessage &message)
{
    const QVector<ChatAttachment> images = validImageAttachments(message);
    if (images.isEmpty() || message.role == QStringLiteral("assistant") || message.role == QStringLiteral("system"))
    {
        return QJsonValue(message.content);
    }

    QJsonArray parts;
    for (const ChatAttachment &image : images)
    {
        QJsonObject source;
        source.insert(QStringLiteral("type"), QStringLiteral("base64"));
        source.insert(QStringLiteral("media_type"), image.mimeType.trimmed());
        source.insert(QStringLiteral("data"), QString::fromLatin1(image.data.toBase64()));

        QJsonObject imagePart;
        imagePart.insert(QStringLiteral("type"), QStringLiteral("image"));
        imagePart.insert(QStringLiteral("source"), source);
        parts.append(imagePart);
    }

    if (!message.content.trimmed().isEmpty())
    {
        parts.append(openAITextPart(QStringLiteral("text"), message.content));
    }

    return parts;
}

QJsonObject buildAnthropicMessagesPayload(const ChatRequest &request, const AIConfig &config, bool stream)
{
    QStringList systemParts;
    QJsonArray messages;

    for (const ChatMessage &message : request.messages)
    {
        const QString content = message.content.trimmed();
        const bool hasImages = hasImageAttachments(message);
        if (content.isEmpty() && !hasImages)
        {
            continue;
        }

        if (message.role == QStringLiteral("system"))
        {
            if (!content.isEmpty())
            {
                systemParts.append(content);
            }
            continue;
        }

        const QString role = message.role == QStringLiteral("assistant")
            ? QStringLiteral("assistant")
            : QStringLiteral("user");
        const QJsonValue contentValue = buildAnthropicContent(message);

        if (!messages.isEmpty())
        {
            QJsonObject previous = messages.last().toObject();
            if (previous.value(QStringLiteral("role")).toString() == role)
            {
                QJsonArray mergedParts = toAnthropicPartsArray(previous.value(QStringLiteral("content")));
                const QJsonArray appendedParts = toAnthropicPartsArray(contentValue);
                for (const QJsonValue &part : appendedParts)
                {
                    mergedParts.append(part);
                }
                previous.insert(QStringLiteral("content"), mergedParts);
                messages[messages.size() - 1] = previous;
                continue;
            }
        }

        QJsonObject item;
        item.insert(QStringLiteral("role"), role);
        item.insert(QStringLiteral("content"), contentValue);
        messages.append(item);
    }

    QJsonObject payload;
    payload.insert(QStringLiteral("model"), config.model);
    payload.insert(QStringLiteral("max_tokens"), qMax(256, config.maxTokens));
    payload.insert(QStringLiteral("messages"), messages);
    payload.insert(QStringLiteral("stream"), stream);

    if (!systemParts.isEmpty())
    {
        payload.insert(QStringLiteral("system"), systemParts.join(QStringLiteral("\n\n")));
    }

    if (modelSupportsSamplingTemperature(config.model))
    {
        payload.insert(QStringLiteral("temperature"), qBound(0.0, config.temperature, 1.0));
    }

    return payload;
}

QUrl buildAnthropicMessagesUrl(const AIConfig &config)
{
    QString baseUrl = config.baseUrl.trimmed();
    while (baseUrl.endsWith(QLatin1Char('/')))
    {
        baseUrl.chop(1);
    }
    if (baseUrl.isEmpty())
    {
        return {};
    }

    QString path = config.path.trimmed();
    if (path.isEmpty())
    {
        path = QStringLiteral("/v1/messages");
    }
    if (!path.startsWith(QLatin1Char('/')))
    {
        path.prepend(QLatin1Char('/'));
    }

    if (baseUrl.endsWith(QStringLiteral("/messages"), Qt::CaseInsensitive)
        && (path.compare(QStringLiteral("/v1/messages"), Qt::CaseInsensitive) == 0
            || path.compare(QStringLiteral("/messages"), Qt::CaseInsensitive) == 0))
    {
        return QUrl(baseUrl);
    }

    if (baseUrl.endsWith(QStringLiteral("/v1"), Qt::CaseInsensitive)
        && path.startsWith(QStringLiteral("/v1/"), Qt::CaseInsensitive))
    {
        baseUrl.chop(3);
    }

    return QUrl(baseUrl + path);
}

namespace
{
bool isVisionToolConflictError(int httpStatus, const QString &trimmedError)
{
    const bool statusMatches = httpStatus == 400 || httpStatus == 415 || httpStatus == 422;
    const bool mentionsImageWord = trimmedError.contains(QStringLiteral("image"), Qt::CaseInsensitive)
        || trimmedError.contains(QStringLiteral("vision"), Qt::CaseInsensitive)
        || trimmedError.contains(QStringLiteral("multimodal"), Qt::CaseInsensitive);
    const bool mentionsToolConflict =
        (trimmedError.contains(QStringLiteral("tool"), Qt::CaseInsensitive)
         || trimmedError.contains(QStringLiteral("web_search"), Qt::CaseInsensitive)
         || trimmedError.contains(QStringLiteral("function"), Qt::CaseInsensitive))
        && mentionsImageWord;
    return statusMatches && mentionsToolConflict;
}

bool hasVisionKeywordMatch(const QString &trimmedError)
{
    return trimmedError.contains(QStringLiteral("image_url"), Qt::CaseInsensitive)
        || trimmedError.contains(QStringLiteral("input_image"), Qt::CaseInsensitive)
        || trimmedError.contains(QStringLiteral("inline_data"), Qt::CaseInsensitive)
        || trimmedError.contains(QStringLiteral("multimodal"), Qt::CaseInsensitive)
        || trimmedError.contains(QStringLiteral("vision"), Qt::CaseInsensitive)
        || trimmedError.contains(QStringLiteral("image input"), Qt::CaseInsensitive)
        || trimmedError.contains(QStringLiteral("does not support image"), Qt::CaseInsensitive)
        || trimmedError.contains(QStringLiteral("unknown variant"), Qt::CaseInsensitive)
        || trimmedError.contains(QStringLiteral("invalid content"), Qt::CaseInsensitive);
}
}

bool isKnownTextOnlyVisionTarget(
    const AIConfig &config,
    bool isDeepSeekWebTools,
    QString *userHintOut)
{
    Q_UNUSED(config);
    Q_UNUSED(isDeepSeekWebTools);
    if (userHintOut != nullptr)
    {
        userHintOut->clear();
    }
    return false;
}

bool isVisionUnsupportedError(int httpStatus, const QString &errorMessage)
{
    const QString trimmed = errorMessage.trimmed();
    if (trimmed.contains(QStringLiteral("不支持图片"))
        || trimmed.contains(QStringLiteral("不支持在同一请求中同时使用图片识别")))
    {
        return true;
    }

    if (isVisionToolConflictError(httpStatus, trimmed))
    {
        return true;
    }

    const bool statusMatches = httpStatus == 400 || httpStatus == 415 || httpStatus == 422;
    const bool mentionsImageWord = trimmed.contains(QStringLiteral("image"), Qt::CaseInsensitive)
        || trimmed.contains(QStringLiteral("vision"), Qt::CaseInsensitive)
        || trimmed.contains(QStringLiteral("multimodal"), Qt::CaseInsensitive);
    return hasVisionKeywordMatch(trimmed) || (statusMatches && mentionsImageWord);
}

QString appendVisionUnsupportedHintIfRelevant(
    int httpStatus,
    const QString &errorMessage,
    const AIConfig &config)
{
    const QString trimmed = errorMessage.trimmed();
    if (trimmed.contains(QStringLiteral("不支持图片")) || trimmed.contains(QStringLiteral("联网工具")))
    {
        return trimmed;
    }

    if (isVisionToolConflictError(httpStatus, trimmed))
    {
        const QString hint = QStringLiteral(
            "（提示：当前服务商可能不支持在同一请求中同时使用图片识别与联网工具，请先关闭输入框「联网」开关后再识图。）");
        return trimmed.isEmpty() ? hint : (trimmed + QStringLiteral("\n") + hint);
    }

    if (!isVisionUnsupportedError(httpStatus, trimmed))
    {
        return trimmed;
    }

    const QString modelName = config.model.trimmed().isEmpty() ? config.provider.trimmed() : config.model.trimmed();
    const QString hint = QStringLiteral(
        "（提示：当前模型「%1」可能不支持图片识别，请在「设置 → AI 配置」中切换多模态模型，或在「设置 → 应用」中单独指定识屏服务商。）")
                             .arg(modelName.isEmpty() ? QStringLiteral("当前配置") : modelName);
    return trimmed.isEmpty() ? hint : (trimmed + QStringLiteral("\n") + hint);
}
}
