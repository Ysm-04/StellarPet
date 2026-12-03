#include "MultimodalMessageCodec.h"

#include <QJsonObject>
#include <QRegularExpression>

namespace
{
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
    QString normalized = model.trimmed().toLower();
    const int slashIdx = normalized.lastIndexOf(QLatin1Char('/'));
    if (slashIdx >= 0)
    {
        normalized = normalized.mid(slashIdx + 1);
    }

    static const QRegularExpression reasoningModelRegex(QStringLiteral("^o[134](?:$|[-_])"));
    return !reasoningModelRegex.match(normalized).hasMatch();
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
