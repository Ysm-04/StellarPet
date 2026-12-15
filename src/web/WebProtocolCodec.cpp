#include "WebProtocolCodec.h"

#include "../ai/AIDiagnostics.h"
#include "../ai/MultimodalMessageCodec.h"
#include "../util/MarkdownFormatter.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QStringView>
#include <QUrlQuery>
#include <QtGlobal>

namespace
{
QString normalizedBaseUrl(QString baseUrl)
{
    baseUrl = baseUrl.trimmed();
    while (baseUrl.endsWith(QLatin1Char('/')))
    {
        baseUrl.chop(1);
    }
    return baseUrl;
}

QString ensureLeadingSlash(QString path)
{
    if (!path.startsWith(QLatin1Char('/')))
    {
        path.prepend(QLatin1Char('/'));
    }
    return path;
}

QString normalizedGeminiModel(QString model)
{
    model = model.trimmed();
    if (model.startsWith(QStringLiteral("models/")))
    {
        model.remove(0, QStringLiteral("models/").size());
    }
    return model;
}

QString geminiRole(const QString &role)
{
    if (role == QStringLiteral("assistant") || role == QStringLiteral("model"))
    {
        return QStringLiteral("model");
    }
    return QStringLiteral("user");
}

QJsonObject textPart(const QString &text)
{
    QJsonObject part;
    part.insert(QStringLiteral("text"), text);
    return part;
}

QJsonArray openAIChatMessagesArray(const ChatRequest &request)
{
    QJsonArray messages;
    for (const ChatMessage &message : request.messages)
    {
        const QString content = message.content.trimmed();
        if (content.isEmpty() && !MultimodalMessageCodec::hasImageAttachments(message))
        {
            continue;
        }

        QJsonObject item;
        item.insert(QStringLiteral("role"), message.role.trimmed().isEmpty() ? QStringLiteral("user") : message.role.trimmed());
        item.insert(QStringLiteral("content"), MultimodalMessageCodec::buildOpenAIChatContent(message));
        messages.append(item);
    }
    return messages;
}

QJsonObject openAIInputMessage(const ChatMessage &message)
{
    QJsonObject item;
    item.insert(QStringLiteral("role"), message.role == QStringLiteral("assistant") ? QStringLiteral("assistant") : QStringLiteral("user"));
    item.insert(QStringLiteral("content"), MultimodalMessageCodec::buildOpenAIResponsesContent(message));
    return item;
}

bool isThinkingContentType(const QString &type)
{
    return type.contains(QStringLiteral("reasoning"), Qt::CaseInsensitive)
        || type.contains(QStringLiteral("thinking"), Qt::CaseInsensitive)
        || type.compare(QStringLiteral("thought"), Qt::CaseInsensitive) == 0
        || type.compare(QStringLiteral("summary_text"), Qt::CaseInsensitive) == 0
        || type.compare(QStringLiteral("refusal"), Qt::CaseInsensitive) == 0;
}

QString extractMessageText(const QJsonObject &message)
{
    const QJsonValue contentValue = message.value(QStringLiteral("content"));
    if (contentValue.isString())
    {
        return MultimodalMessageCodec::stripLeadingThinkBlocks(contentValue.toString());
    }

    if (!contentValue.isArray())
    {
        return {};
    }

    QString result;
    const QJsonArray parts = contentValue.toArray();
    for (const QJsonValue &partValue : parts)
    {
        if (partValue.isString())
        {
            result += partValue.toString();
            continue;
        }
        if (!partValue.isObject())
        {
            continue;
        }

        const QJsonObject partObject = partValue.toObject();
        const QString partType = partObject.value(QStringLiteral("type")).toString();
        if (partObject.value(QStringLiteral("thought")).toBool(false) || isThinkingContentType(partType))
        {
            continue;
        }

        const QString text = partObject.value(QStringLiteral("text")).toString();
        if (!text.isEmpty())
        {
            result += text;
        }
    }
    return MultimodalMessageCodec::stripLeadingThinkBlocks(result);
}

QString rawTextFromGeminiCandidate(const QJsonObject &candidate)
{
    const QJsonObject content = candidate.value(QStringLiteral("content")).toObject();
    const QJsonArray parts = content.value(QStringLiteral("parts")).toArray();

    QString result;
    for (const QJsonValue &partValue : parts)
    {
        if (!partValue.isObject())
        {
            continue;
        }

        const QJsonObject partObject = partValue.toObject();
        if (partObject.value(QStringLiteral("thought")).toBool(false))
        {
            continue;
        }

        const QString text = partObject.value(QStringLiteral("text")).toString();
        if (!text.isEmpty())
        {
            result += text;
        }
    }

    return result;
}

QString textFromGeminiCandidate(const QJsonObject &candidate)
{
    return MultimodalMessageCodec::stripLeadingThinkBlocks(rawTextFromGeminiCandidate(candidate));
}

QString extractChatDeltaText(const QJsonObject &delta)
{
    const QJsonValue contentValue = delta.value(QStringLiteral("content"));
    if (contentValue.isString())
    {
        return contentValue.toString();
    }

    if (!contentValue.isArray())
    {
        return {};
    }

    QString result;
    const QJsonArray parts = contentValue.toArray();
    for (const QJsonValue &partValue : parts)
    {
        if (partValue.isString())
        {
            result += partValue.toString();
            continue;
        }
        if (!partValue.isObject())
        {
            continue;
        }

        const QJsonObject partObject = partValue.toObject();
        const QString partType = partObject.value(QStringLiteral("type")).toString();
        if (partObject.value(QStringLiteral("thought")).toBool(false) || isThinkingContentType(partType))
        {
            continue;
        }

        const QString text = partObject.value(QStringLiteral("text")).toString();
        if (!text.isEmpty())
        {
            result += text;
        }
    }
    return result;
}

bool isHttpUrl(const QString &url)
{
    return url.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive)
        || url.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive);
}

void appendCitation(
    QVector<WebCitation> *citations,
    QSet<QString> *seenUrls,
    QString title,
    QString url,
    const QString &sourceName)
{
    if (citations == nullptr || seenUrls == nullptr)
    {
        return;
    }

    title = title.trimmed();
    url = url.trimmed();
    if (url.isEmpty() || seenUrls->contains(url))
    {
        return;
    }

    WebCitation citation;
    citation.index = citations->size() + 1;
    citation.title = title.isEmpty() ? url : title;
    citation.url = url;
    citation.sourceName = sourceName;
    citations->append(citation);
    seenUrls->insert(url);
}

QString urlFromObject(const QJsonObject &object)
{
    QString url = object.value(QStringLiteral("url")).toString().trimmed();
    if (url.isEmpty())
    {
        url = object.value(QStringLiteral("uri")).toString().trimmed();
    }
    if (url.isEmpty())
    {
        url = object.value(QStringLiteral("link")).toString().trimmed();
    }
    return url;
}

bool isPlaceholderOrLocalHost(const QString &url)
{
    const QString host = QUrl(url).host().trimmed().toLower();
    if (host.isEmpty())
    {
        return true;
    }

    return host == QStringLiteral("localhost")
        || host == QStringLiteral("127.0.0.1")
        || host == QStringLiteral("::1")
        || host == QStringLiteral("example.com")
        || host == QStringLiteral("example.org")
        || host == QStringLiteral("example.net")
        || host.endsWith(QStringLiteral(".example.com"))
        || host.endsWith(QStringLiteral(".example.org"))
        || host.endsWith(QStringLiteral(".example.net"));
}

QString stripTrailingUrlPunctuation(QString url)
{
    static const QString trailingChars = QStringLiteral(".,;:!?)】》。，；！？'\"");
    while (!url.isEmpty() && trailingChars.contains(url.back()))
    {
        url.chop(1);
    }
    return url;
}

QVector<WebCitation> extractInlineExternalCitations(const QString &text, const QString &sourceName)
{
    QVector<WebCitation> citations;
    QSet<QString> seenUrls;
    constexpr int MaxInlineCitations = 12;

    static const QRegularExpression markdownLinkRe(
        QStringLiteral("\\[([^\\]\\r\\n]{1,160})\\]\\((https?://[^\\s<>\\)\"'\\]]+)\\)"),
        QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatchIterator mdIt = markdownLinkRe.globalMatch(text);
    while (mdIt.hasNext() && citations.size() < MaxInlineCitations)
    {
        const QRegularExpressionMatch match = mdIt.next();
        const QString title = match.captured(1).trimmed();
        const QString url = stripTrailingUrlPunctuation(match.captured(2).trimmed());
        if (!isPlaceholderOrLocalHost(url) && MarkdownFormatter::isSafeExternalWebUrl(QUrl(url)))
        {
            appendCitation(&citations, &seenUrls, title, url, sourceName);
        }
    }

    static const QRegularExpression bareUrlRe(
        QStringLiteral("(https?://[^\\s<>\\)\"'\\]]+)"),
        QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatchIterator bareIt = bareUrlRe.globalMatch(text);
    while (bareIt.hasNext() && citations.size() < MaxInlineCitations)
    {
        const QRegularExpressionMatch match = bareIt.next();
        const QString url = stripTrailingUrlPunctuation(match.captured(1).trimmed());
        if (!isPlaceholderOrLocalHost(url) && MarkdownFormatter::isSafeExternalWebUrl(QUrl(url)))
        {
            appendCitation(&citations, &seenUrls, QString(), url, sourceName);
        }
    }

    return citations;
}

void collectGatewaySearchEvidence(
    const QJsonObject &obj,
    QVector<WebCitation> *citations,
    QSet<QString> *seenUrls,
    const QString &sourceName,
    bool *usedWebOut)
{
    if (obj.isEmpty())
    {
        return;
    }

    const QJsonObject usage = obj.value(QStringLiteral("usage")).toObject();
    if (!usage.isEmpty())
    {
        if (usage.value(QStringLiteral("server_tool_use")).toObject().value(QStringLiteral("web_search_requests")).toInt(0) > 0
            || usage.value(QStringLiteral("web_search_requests")).toInt(0) > 0
            || usage.value(QStringLiteral("num_search_queries")).toInt(0) > 0
            || !usage.value(QStringLiteral("search_context_size")).toString().trimmed().isEmpty())
        {
            if (usedWebOut != nullptr)
            {
                *usedWebOut = true;
            }
        }
    }

    static const QStringList arrayKeys = {
        QStringLiteral("search_results"),
        QStringLiteral("web_search"),
        QStringLiteral("sources"),
        QStringLiteral("references"),
    };
    for (const QString &key : arrayKeys)
    {
        const QJsonArray arr = obj.value(key).toArray();
        if (arr.isEmpty())
        {
            continue;
        }
        for (const QJsonValue &item : arr)
        {
            if (item.isString())
            {
                const QString url = item.toString().trimmed();
                if (isHttpUrl(url))
                {
                    appendCitation(citations, seenUrls, QString(), url, sourceName);
                    if (usedWebOut != nullptr)
                    {
                        *usedWebOut = true;
                    }
                }
            }
            else if (item.isObject())
            {
                if (usedWebOut != nullptr)
                {
                    *usedWebOut = true;
                }
                const QJsonObject itemObj = item.toObject();
                const QString url = urlFromObject(itemObj);
                if (isHttpUrl(url))
                {
                    QString title = itemObj.value(QStringLiteral("title")).toString().trimmed();
                    if (title.isEmpty())
                    {
                        title = itemObj.value(QStringLiteral("name")).toString().trimmed();
                    }
                    appendCitation(citations, seenUrls, title, url, sourceName);
                }
            }
        }
    }

    const auto inspectGroundingObject = [citations, seenUrls, sourceName, usedWebOut](const QJsonObject &grounding) {
        if (grounding.isEmpty())
        {
            return;
        }
        const QJsonArray queries = grounding.value(QStringLiteral("webSearchQueries")).toArray();
        const QJsonArray chunks = grounding.value(QStringLiteral("groundingChunks")).toArray();
        if (!queries.isEmpty() || !chunks.isEmpty() || !grounding.value(QStringLiteral("groundingSupports")).toArray().isEmpty())
        {
            if (usedWebOut != nullptr)
            {
                *usedWebOut = true;
            }
        }
        for (const QJsonValue &chunkVal : chunks)
        {
            if (!chunkVal.isObject())
            {
                continue;
            }
            const QJsonObject web = chunkVal.toObject().value(QStringLiteral("web")).toObject();
            const QString url = urlFromObject(web);
            if (isHttpUrl(url))
            {
                appendCitation(citations, seenUrls, web.value(QStringLiteral("title")).toString(), url, sourceName);
            }
        }
    };
    inspectGroundingObject(obj.value(QStringLiteral("groundingMetadata")).toObject());
    inspectGroundingObject(obj.value(QStringLiteral("grounding_metadata")).toObject());

    const QJsonObject providerSpecific = obj.value(QStringLiteral("provider_specific_fields")).toObject();
    if (!providerSpecific.isEmpty())
    {
        collectGatewaySearchEvidence(providerSpecific, citations, seenUrls, sourceName, usedWebOut);
    }
}

void applyInlineCitationFallback(
    const QString &content,
    const QString &sourceName,
    bool usedWeb,
    QVector<WebCitation> *citations,
    bool *inferredFromContentOut)
{
    if (inferredFromContentOut != nullptr)
    {
        *inferredFromContentOut = false;
    }
    if (usedWeb
        || citations == nullptr
        || !citations->isEmpty()
        || content.trimmed().isEmpty()
        || WebProtocolCodec::hasExplicitOfflineDisclaimer(content))
    {
        return;
    }

    const QVector<WebCitation> inlineCitations = extractInlineExternalCitations(content, sourceName);
    if (!inlineCitations.isEmpty())
    {
        *citations = inlineCitations;
        if (inferredFromContentOut != nullptr)
        {
            *inferredFromContentOut = true;
        }
    }
}

QUrl buildAnthropicWebSearchUrl(const AIConfig &config)
{
    return MultimodalMessageCodec::buildAnthropicMessagesUrl(config);
}

void collectOpenAIAnnotations(
    const QJsonArray &annotations,
    QVector<WebCitation> *citations,
    QSet<QString> *seenUrls)
{
    for (const QJsonValue &annotationValue : annotations)
    {
        if (!annotationValue.isObject())
        {
            continue;
        }

        const QJsonObject annotation = annotationValue.toObject();
        const QString type = annotation.value(QStringLiteral("type")).toString();
        if (type != QStringLiteral("url_citation"))
        {
            continue;
        }

        appendCitation(
            citations,
            seenUrls,
            annotation.value(QStringLiteral("title")).toString(),
            annotation.value(QStringLiteral("url")).toString(),
            QStringLiteral("OpenAI Web Search"));
    }
}

void collectSourceObjectsRecursive(
    const QJsonValue &value,
    QVector<WebCitation> *citations,
    QSet<QString> *seenUrls,
    const QString &sourceName)
{
    if (value.isArray())
    {
        const QJsonArray array = value.toArray();
        for (const QJsonValue &item : array)
        {
            collectSourceObjectsRecursive(item, citations, seenUrls, sourceName);
        }
        return;
    }

    if (!value.isObject())
    {
        return;
    }

    const QJsonObject object = value.toObject();
    const auto appendSourceArray = [&object, citations, seenUrls, &sourceName](const QString &fieldName) {
        const QJsonArray sources = object.value(fieldName).toArray();
        for (const QJsonValue &sourceValue : sources)
        {
            if (!sourceValue.isObject())
            {
                continue;
            }

            const QJsonObject source = sourceValue.toObject();
            appendCitation(
                citations,
                seenUrls,
                source.value(QStringLiteral("title")).toString(),
                urlFromObject(source),
                sourceName);
        }
    };

    appendSourceArray(QStringLiteral("sources"));
    appendSourceArray(QStringLiteral("results"));

    for (auto iterator = object.constBegin(); iterator != object.constEnd(); ++iterator)
    {
        collectSourceObjectsRecursive(iterator.value(), citations, seenUrls, sourceName);
    }
}

void collectChatAnnotations(
    const QJsonArray &annotations,
    QVector<WebCitation> *citations,
    QSet<QString> *seenUrls,
    const QString &sourceName,
    bool allowWebSearchResultLocation)
{
    for (const QJsonValue &annotationValue : annotations)
    {
        if (!annotationValue.isObject())
        {
            continue;
        }

        const QJsonObject annotation = annotationValue.toObject();
        const QJsonValue nestedValue = annotation.value(QStringLiteral("url_citation"));
        if (nestedValue.isObject())
        {
            const QJsonObject nested = nestedValue.toObject();
            appendCitation(
                citations,
                seenUrls,
                nested.value(QStringLiteral("title")).toString(),
                urlFromObject(nested),
                sourceName);
            continue;
        }

        const QString type = annotation.value(QStringLiteral("type")).toString();
        const QString directUrl = urlFromObject(annotation);
        const bool typeMatches = type == QStringLiteral("url_citation")
            || (allowWebSearchResultLocation && type == QStringLiteral("web_search_result_location"))
            || (type.isEmpty() && !directUrl.isEmpty());
        if (typeMatches)
        {
            appendCitation(
                citations,
                seenUrls,
                annotation.value(QStringLiteral("title")).toString(),
                directUrl,
                sourceName);
        }
    }
}

void collectRootCitationsArray(
    const QJsonObject &root,
    QVector<WebCitation> *citations,
    QSet<QString> *seenUrls,
    const QString &sourceName)
{
    const QJsonArray array = root.value(QStringLiteral("citations")).toArray();
    for (const QJsonValue &item : array)
    {
        if (item.isString())
        {
            const QString url = item.toString().trimmed();
            if (isHttpUrl(url))
            {
                appendCitation(citations, seenUrls, QString(), url, sourceName);
            }
            continue;
        }

        if (!item.isObject())
        {
            continue;
        }

        const QJsonObject obj = item.toObject();
        const QString url = urlFromObject(obj);
        if (isHttpUrl(url))
        {
            appendCitation(citations, seenUrls, obj.value(QStringLiteral("title")).toString(), url, sourceName);
        }
    }
}

void collectGeminiGroundingCitations(
    const QJsonObject &candidate,
    QVector<WebCitation> *citations,
    QSet<QString> *seenUrls)
{
    const QJsonObject grounding = candidate.value(QStringLiteral("groundingMetadata")).toObject();
    const QJsonArray chunks = grounding.value(QStringLiteral("groundingChunks")).toArray();
    for (const QJsonValue &chunkValue : chunks)
    {
        if (!chunkValue.isObject())
        {
            continue;
        }

        const QJsonObject web = chunkValue.toObject().value(QStringLiteral("web")).toObject();
        appendCitation(
            citations,
            seenUrls,
            web.value(QStringLiteral("title")).toString(),
            web.value(QStringLiteral("uri")).toString(),
            QStringLiteral("Google Search"));
    }

    const QJsonObject citationMetadata = candidate.value(QStringLiteral("citationMetadata")).toObject();
    const QJsonArray citationSources = citationMetadata.value(QStringLiteral("citationSources")).toArray();
    for (const QJsonValue &sourceValue : citationSources)
    {
        if (!sourceValue.isObject())
        {
            continue;
        }

        const QJsonObject source = sourceValue.toObject();
        appendCitation(
            citations,
            seenUrls,
            source.value(QStringLiteral("title")).toString(),
            source.value(QStringLiteral("uri")).toString(),
            QStringLiteral("Google Search"));
    }
}

bool parseJsonObject(
    const QByteArray &body,
    int httpStatus,
    QJsonObject *rootOut,
    WebChatResponse *errorResponseOut,
    QString *jsonParseErrorOut)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
    {
        if (jsonParseErrorOut != nullptr)
        {
            *jsonParseErrorOut = parseError.errorString();
        }
        if (errorResponseOut != nullptr)
        {
            *errorResponseOut = {false, false, {}, QStringLiteral("联网响应不是有效 JSON。"), {}, httpStatus};
        }
        return false;
    }

    const QJsonObject root = document.object();
    if (AIDiagnostics::hasErrorPayload(root))
    {
        const QString bodyError = AIDiagnostics::errorMessageFromBody(body);
        if (errorResponseOut != nullptr)
        {
            *errorResponseOut = {
                false,
                false,
                {},
                bodyError.isEmpty() ? QStringLiteral("联网响应返回错误。") : bodyError,
                {},
                httpStatus
            };
        }
        return false;
    }

    if (rootOut != nullptr)
    {
        *rootOut = root;
    }
    return true;
}

bool isDeepSeekWebSearchCall(const QJsonObject &call)
{
    const QString type = call.value(QStringLiteral("type")).toString();
    const QString kind = call.value(QStringLiteral("kind")).toString();
    const QString name = call.value(QStringLiteral("name")).toString();
    return type.contains(QStringLiteral("web_search"), Qt::CaseInsensitive)
        || kind.compare(QStringLiteral("search"), Qt::CaseInsensitive) == 0
        || kind.compare(QStringLiteral("web_search"), Qt::CaseInsensitive) == 0
        || name.contains(QStringLiteral("web_search"), Qt::CaseInsensitive);
}

bool hasGeminiGroundingEvidence(const QJsonObject &candidate)
{
    const QJsonObject grounding = candidate.value(QStringLiteral("groundingMetadata")).toObject();
    return !grounding.value(QStringLiteral("webSearchQueries")).toArray().isEmpty()
        || !grounding.value(QStringLiteral("groundingChunks")).toArray().isEmpty()
        || !grounding.value(QStringLiteral("groundingSupports")).toArray().isEmpty()
        || !grounding.value(QStringLiteral("searchEntryPoint")).toObject().isEmpty();
}

QString maxTokensExhaustedMessage()
{
    return QStringLiteral("模型思考耗尽了当前最大输出长度（Max Tokens），未生成正式回复。请在「设置 → AI 配置」中调大 Max Tokens（建议 8192）。");
}

bool isResponsesTokenLimitHit(const QJsonObject &responseObj)
{
    const QString status = responseObj.value(QStringLiteral("status")).toString().trimmed();
    const QString reason = responseObj.value(QStringLiteral("incomplete_details"))
        .toObject()
        .value(QStringLiteral("reason"))
        .toString()
        .trimmed();
    return reason == QStringLiteral("max_output_tokens")
        || status == QStringLiteral("incomplete");
}

WebChatResponse parseOpenAIResponsesObject(const QJsonObject &root, int httpStatus)
{
    QString content = root.value(QStringLiteral("output_text")).toString();
    const bool hasTopLevelOutputText = !content.trimmed().isEmpty();
    QString collectedOutputText;
    QVector<WebCitation> citations;
    QSet<QString> seenUrls;
    bool usedWeb = false;

    const QJsonArray output = root.value(QStringLiteral("output")).toArray();
    for (const QJsonValue &outputValue : output)
    {
        if (!outputValue.isObject())
        {
            continue;
        }

        const QJsonObject outputItem = outputValue.toObject();
        const QString type = outputItem.value(QStringLiteral("type")).toString();
        if (type.contains(QStringLiteral("web_search"), Qt::CaseInsensitive))
        {
            usedWeb = true;
            collectSourceObjectsRecursive(outputItem, &citations, &seenUrls, QStringLiteral("OpenAI Web Search"));
        }

        const bool collectTextFromItem = type.isEmpty()
            || type.compare(QStringLiteral("message"), Qt::CaseInsensitive) == 0;
        const QJsonArray contentItems = outputItem.value(QStringLiteral("content")).toArray();
        for (const QJsonValue &contentValue : contentItems)
        {
            if (!contentValue.isObject())
            {
                continue;
            }

            const QJsonObject contentItem = contentValue.toObject();
            const QString contentType = contentItem.value(QStringLiteral("type")).toString();
            const QString text = contentItem.value(QStringLiteral("text")).toString();
            if (collectTextFromItem
                && !hasTopLevelOutputText
                && !isThinkingContentType(contentType)
                && !text.isEmpty())
            {
                collectedOutputText += text;
            }
            collectOpenAIAnnotations(contentItem.value(QStringLiteral("annotations")).toArray(), &citations, &seenUrls);
        }
    }

    if (!hasTopLevelOutputText)
    {
        content = collectedOutputText;
    }
    content = MultimodalMessageCodec::stripLeadingThinkBlocks(content);
    collectGatewaySearchEvidence(root, &citations, &seenUrls, QStringLiteral("OpenAI Web Search"), &usedWeb);

    usedWeb = usedWeb || !citations.isEmpty();
    if (content.trimmed().isEmpty())
    {
        const QString errorMsg = isResponsesTokenLimitHit(root)
            ? maxTokensExhaustedMessage()
            : QStringLiteral("联网响应内容为空。");
        return {false, usedWeb, {}, errorMsg, citations, httpStatus};
    }

    bool inferredFromContent = false;
    applyInlineCitationFallback(content, QStringLiteral("OpenAI Web Search"), usedWeb, &citations, &inferredFromContent);
    return {true, usedWeb, content, {}, citations, httpStatus, inferredFromContent};
}

QString extractStreamErrorMessage(const QJsonObject &root, const QByteArray &dataPayload)
{
    const QString directError = AIDiagnostics::errorMessageFromBody(dataPayload);
    if (!directError.isEmpty())
    {
        return directError;
    }

    const QJsonObject nestedError = root.value(QStringLiteral("response"))
        .toObject()
        .value(QStringLiteral("error"))
        .toObject();
    const QString nestedMessage = nestedError.value(QStringLiteral("message")).toString().trimmed();
    if (!nestedMessage.isEmpty())
    {
        return nestedMessage;
    }

    const QString rootMessage = root.value(QStringLiteral("message")).toString().trimmed();
    if (!rootMessage.isEmpty())
    {
        return rootMessage;
    }

    return QStringLiteral("联网流式响应返回错误。");
}

QString emptyContentErrorMessageForKind(WebProviderKind kind)
{
    if (kind == WebProviderKind::DeepSeekWebTools)
    {
        return QStringLiteral("DeepSeek 联网响应内容为空。");
    }
    if (kind == WebProviderKind::GeminiGrounding)
    {
        return QStringLiteral("Gemini 联网响应内容为空。");
    }
    if (kind == WebProviderKind::AnthropicWebSearch)
    {
        return QStringLiteral("Anthropic 联网响应内容为空。");
    }
    return QStringLiteral("联网响应内容为空。");
}

void collectAnthropicCitations(
    const QJsonArray &citationsArray,
    QVector<WebCitation> *citations,
    QSet<QString> *seenUrls)
{
    for (const QJsonValue &value : citationsArray)
    {
        if (!value.isObject())
        {
            continue;
        }
        const QJsonObject obj = value.toObject();
        const QString url = obj.value(QStringLiteral("url")).toString().trimmed();
        if (url.isEmpty())
        {
            continue;
        }
        appendCitation(
            citations,
            seenUrls,
            obj.value(QStringLiteral("title")).toString(),
            url,
            QStringLiteral("Anthropic Web Search"));
    }
}
}

namespace WebProtocolCodec
{
bool hasExplicitOfflineDisclaimer(const QString &text)
{
    const QString lower = text.toLower();
    static const QStringList markers = {
        QStringLiteral("无法联网"),
        QStringLiteral("不能联网"),
        QStringLiteral("无法访问互联网"),
        QStringLiteral("不能访问互联网"),
        QStringLiteral("没有联网"),
        QStringLiteral("不具备联网"),
        QStringLiteral("无法实时获取"),
        QStringLiteral("知识截止"),
        QStringLiteral("cannot browse"),
        QStringLiteral("unable to access the internet"),
        QStringLiteral("don't have internet"),
        QStringLiteral("do not have access to the internet"),
    };
    for (const QString &marker : markers)
    {
        if (lower.contains(marker))
        {
            return true;
        }
    }
    return false;
}

void LeadingThinkStreamFilter::reset()
{
    m_state = State::InspectingStart;
    m_pending.clear();
    m_strippedAny = false;
}

QString LeadingThinkStreamFilter::feed(const QString &chunk)
{
    if (chunk.isEmpty())
    {
        return {};
    }

    if (m_state == State::Passthrough)
    {
        return chunk;
    }

    m_pending += chunk;
    QString output;
    while (true)
    {
        if (m_state == State::InspectingStart)
        {
            int firstNonSpace = 0;
            while (firstNonSpace < m_pending.size() && m_pending.at(firstNonSpace).isSpace())
            {
                ++firstNonSpace;
            }

            if (firstNonSpace >= m_pending.size())
            {
                if (m_strippedAny)
                {
                    m_pending.clear();
                }
                else if (m_pending.size() > 64)
                {
                    m_state = State::Passthrough;
                    output += m_pending;
                    m_pending.clear();
                }
                break;
            }

            const QStringView view = QStringView(m_pending).mid(firstNonSpace);
            const QString openTag = QStringLiteral("<think>");
            if (view.size() < openTag.size())
            {
                if (QStringView(openTag).left(view.size()).compare(view, Qt::CaseInsensitive) == 0)
                {
                    break;
                }

                m_state = State::Passthrough;
                if (m_strippedAny)
                {
                    m_pending.remove(0, firstNonSpace);
                }
                output += m_pending;
                m_pending.clear();
                break;
            }

            if (view.left(openTag.size()).compare(QStringView(openTag), Qt::CaseInsensitive) == 0)
            {
                m_pending.remove(0, firstNonSpace + openTag.size());
                m_state = State::InsideThinkBlock;
                continue;
            }

            m_state = State::Passthrough;
            if (m_strippedAny)
            {
                m_pending.remove(0, firstNonSpace);
            }
            output += m_pending;
            m_pending.clear();
            break;
        }

        if (m_state == State::InsideThinkBlock)
        {
            const QString closeTag = QStringLiteral("</think>");
            const int closeIdx = m_pending.indexOf(closeTag, 0, Qt::CaseInsensitive);
            if (closeIdx >= 0)
            {
                m_pending.remove(0, closeIdx + closeTag.size());
                m_strippedAny = true;
                m_state = State::InspectingStart;
                continue;
            }

            const int keepTail = closeTag.size() - 1;
            if (m_pending.size() > keepTail)
            {
                m_pending.remove(0, m_pending.size() - keepTail);
            }
            break;
        }

        break;
    }

    return output;
}

QString LeadingThinkStreamFilter::flush()
{
    if (m_state == State::InspectingStart && !m_pending.isEmpty())
    {
        QString result;
        if (m_strippedAny)
        {
            int firstNonSpace = 0;
            while (firstNonSpace < m_pending.size() && m_pending.at(firstNonSpace).isSpace())
            {
                ++firstNonSpace;
            }
            result = m_pending.mid(firstNonSpace);
        }
        else
        {
            result = m_pending;
        }
        m_pending.clear();
        m_state = State::Passthrough;
        return result;
    }

    m_pending.clear();
    return {};
}

void WebStreamAccumulator::reset(WebProviderKind kind)
{
    m_kind = kind;
    m_thinkFilter.reset();
    m_content.clear();
    m_citations.clear();
    m_seenUrls.clear();
    m_blockReason.clear();
    m_usedWeb = false;
    m_sawSseData = false;
    m_done = false;
    m_hitTokenLimit = false;
}

bool WebStreamAccumulator::sawSseData() const
{
    return m_sawSseData;
}

bool WebStreamAccumulator::isDone() const
{
    return m_done;
}

bool WebStreamAccumulator::hasContent() const
{
    return !m_content.trimmed().isEmpty();
}

bool WebStreamAccumulator::feedSseEvent(
    const QByteArray &eventType,
    const QByteArray &dataPayload,
    QString *textDeltaOut,
    QString *errorMessageOut)
{
    if (textDeltaOut != nullptr)
    {
        textDeltaOut->clear();
    }
    if (errorMessageOut != nullptr)
    {
        errorMessageOut->clear();
    }

    m_sawSseData = true;
    const QByteArray trimmedPayload = dataPayload.trimmed();
    if (trimmedPayload.isEmpty())
    {
        return true;
    }

    if (trimmedPayload == "[DONE]")
    {
        m_done = true;
        return true;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(trimmedPayload, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
    {
        return true;
    }

    const QJsonObject root = document.object();
    const QString rootType = root.value(QStringLiteral("type")).toString();
    const QString eventName = rootType.isEmpty() ? QString::fromUtf8(eventType.trimmed()) : rootType;

    if (eventType.trimmed() == "error"
        || eventName == QStringLiteral("error")
        || eventName == QStringLiteral("response.failed")
        || AIDiagnostics::hasErrorPayload(root))
    {
        if (errorMessageOut != nullptr)
        {
            *errorMessageOut = extractStreamErrorMessage(root, trimmedPayload);
        }
        return false;
    }

    const auto appendRawDelta = [this, textDeltaOut](const QString &rawDelta) {
        if (rawDelta.isEmpty())
        {
            return;
        }
        const QString filtered = m_thinkFilter.feed(rawDelta);
        if (!filtered.isEmpty())
        {
            m_content += filtered;
            if (textDeltaOut != nullptr)
            {
                *textDeltaOut += filtered;
            }
        }
    };

    if (m_kind == WebProviderKind::OpenAIResponses)
    {
        if (eventName == QStringLiteral("response.output_text.delta"))
        {
            appendRawDelta(root.value(QStringLiteral("delta")).toString());
            return true;
        }

        if (eventName.contains(QStringLiteral("web_search"), Qt::CaseInsensitive))
        {
            m_usedWeb = true;
            collectSourceObjectsRecursive(root, &m_citations, &m_seenUrls, QStringLiteral("OpenAI Web Search"));
        }

        if (eventName == QStringLiteral("response.output_item.added")
            || eventName == QStringLiteral("response.output_item.done"))
        {
            const QJsonObject item = root.value(QStringLiteral("item")).toObject();
            const QString itemType = item.value(QStringLiteral("type")).toString();
            if (itemType.contains(QStringLiteral("web_search"), Qt::CaseInsensitive))
            {
                m_usedWeb = true;
                collectSourceObjectsRecursive(item, &m_citations, &m_seenUrls, QStringLiteral("OpenAI Web Search"));
            }

            const QJsonArray contentItems = item.value(QStringLiteral("content")).toArray();
            for (const QJsonValue &contentValue : contentItems)
            {
                if (contentValue.isObject())
                {
                    collectOpenAIAnnotations(
                        contentValue.toObject().value(QStringLiteral("annotations")).toArray(),
                        &m_citations,
                        &m_seenUrls);
                }
            }
            return true;
        }

        if (eventName == QStringLiteral("response.output_text.annotation.added"))
        {
            const QJsonObject annotation = root.value(QStringLiteral("annotation")).toObject();
            if (!annotation.isEmpty())
            {
                QJsonArray wrapper;
                wrapper.append(annotation);
                collectOpenAIAnnotations(wrapper, &m_citations, &m_seenUrls);
            }
            return true;
        }

        if (eventName == QStringLiteral("response.content_part.added")
            || eventName == QStringLiteral("response.content_part.done"))
        {
            const QJsonObject part = root.value(QStringLiteral("part")).toObject();
            collectOpenAIAnnotations(part.value(QStringLiteral("annotations")).toArray(), &m_citations, &m_seenUrls);
            return true;
        }

        if (eventName == QStringLiteral("response.completed")
            || eventName == QStringLiteral("response.done")
            || eventName == QStringLiteral("response.incomplete"))
        {
            m_done = true;
            if (eventName == QStringLiteral("response.incomplete"))
            {
                m_hitTokenLimit = true;
            }
            const QJsonObject responseObj = root.value(QStringLiteral("response")).toObject();
            if (!responseObj.isEmpty())
            {
                if (isResponsesTokenLimitHit(responseObj))
                {
                    m_hitTokenLimit = true;
                }
                const WebChatResponse completed = parseOpenAIResponsesObject(responseObj, 200);
                if (completed.usedWeb)
                {
                    m_usedWeb = true;
                }
                for (const WebCitation &citation : completed.citations)
                {
                    appendCitation(&m_citations, &m_seenUrls, citation.title, citation.url, citation.sourceName);
                }
                if (m_content.trimmed().isEmpty())
                {
                    const QString flushed = m_thinkFilter.flush();
                    if (!flushed.isEmpty())
                    {
                        m_content += flushed;
                        if (textDeltaOut != nullptr)
                        {
                            *textDeltaOut += flushed;
                        }
                    }
                    if (m_content.trimmed().isEmpty() && completed.success && !completed.content.trimmed().isEmpty())
                    {
                        m_content = completed.content;
                        if (textDeltaOut != nullptr)
                        {
                            *textDeltaOut += completed.content;
                        }
                    }
                }
            }
            return true;
        }

        return true;
    }

    if (m_kind == WebProviderKind::OpenAIChatSearch || m_kind == WebProviderKind::DeepSeekWebTools)
    {
        const bool isDeepSeek = (m_kind == WebProviderKind::DeepSeekWebTools);
        const QString sourceName = isDeepSeek
            ? QStringLiteral("DeepSeek Web Search")
            : QStringLiteral("OpenAI Web Search");

        collectRootCitationsArray(root, &m_citations, &m_seenUrls, sourceName);
        collectGatewaySearchEvidence(root, &m_citations, &m_seenUrls, sourceName, &m_usedWeb);

        const QJsonArray choices = root.value(QStringLiteral("choices")).toArray();
        if (choices.isEmpty() || !choices.first().isObject())
        {
            return true;
        }

        const QJsonObject choice = choices.first().toObject();
        const QJsonObject delta = choice.value(QStringLiteral("delta")).toObject();
        const QJsonObject message = choice.value(QStringLiteral("message")).toObject();

        collectGatewaySearchEvidence(choice, &m_citations, &m_seenUrls, sourceName, &m_usedWeb);
        collectGatewaySearchEvidence(delta, &m_citations, &m_seenUrls, sourceName, &m_usedWeb);
        collectGatewaySearchEvidence(message, &m_citations, &m_seenUrls, sourceName, &m_usedWeb);
        collectChatAnnotations(delta.value(QStringLiteral("annotations")).toArray(), &m_citations, &m_seenUrls, sourceName, isDeepSeek);
        collectChatAnnotations(message.value(QStringLiteral("annotations")).toArray(), &m_citations, &m_seenUrls, sourceName, isDeepSeek);

        if (isDeepSeek)
        {
            const auto collectDeepSeekToolCalls = [this](const QJsonArray &calls) {
                for (const QJsonValue &callValue : calls)
                {
                    if (!callValue.isObject())
                    {
                        continue;
                    }
                    const QJsonObject call = callValue.toObject();
                    if (isDeepSeekWebSearchCall(call))
                    {
                        m_usedWeb = true;
                        collectSourceObjectsRecursive(call, &m_citations, &m_seenUrls, QStringLiteral("DeepSeek Web Search"));
                    }
                }
            };
            collectDeepSeekToolCalls(delta.value(QStringLiteral("server_tool_calls")).toArray());
            collectDeepSeekToolCalls(message.value(QStringLiteral("server_tool_calls")).toArray());
            collectDeepSeekToolCalls(choice.value(QStringLiteral("server_tool_calls")).toArray());
        }

        QString rawDelta = extractChatDeltaText(delta);
        if (rawDelta.isEmpty() && m_content.isEmpty() && !message.isEmpty())
        {
            rawDelta = extractMessageText(message);
        }
        appendRawDelta(rawDelta);

        const QString finishReason = choice.value(QStringLiteral("finish_reason")).toString().trimmed();
        if (!finishReason.isEmpty())
        {
            m_done = true;
            if (finishReason == QStringLiteral("length"))
            {
                m_hitTokenLimit = true;
            }
        }
        return true;
    }

    if (m_kind == WebProviderKind::GeminiGrounding)
    {
        const QString blockReason = root.value(QStringLiteral("promptFeedback"))
            .toObject()
            .value(QStringLiteral("blockReason"))
            .toString()
            .trimmed();
        if (!blockReason.isEmpty())
        {
            m_blockReason = blockReason;
        }

        const QJsonArray candidates = root.value(QStringLiteral("candidates")).toArray();
        if (candidates.isEmpty() || !candidates.first().isObject())
        {
            return true;
        }

        const QJsonObject candidate = candidates.first().toObject();
        collectGeminiGroundingCitations(candidate, &m_citations, &m_seenUrls);
        if (hasGeminiGroundingEvidence(candidate))
        {
            m_usedWeb = true;
        }

        appendRawDelta(rawTextFromGeminiCandidate(candidate));
        const QString finishReason = candidate.value(QStringLiteral("finishReason")).toString().trimmed();
        if (!finishReason.isEmpty())
        {
            m_done = true;
            if (finishReason == QStringLiteral("MAX_TOKENS"))
            {
                m_hitTokenLimit = true;
            }
        }
        return true;
    }

    if (m_kind == WebProviderKind::AnthropicWebSearch)
    {
        collectGatewaySearchEvidence(root, &m_citations, &m_seenUrls, QStringLiteral("Anthropic Web Search"), &m_usedWeb);
        if (eventName == QStringLiteral("content_block_start"))
        {
            const QJsonObject block = root.value(QStringLiteral("content_block")).toObject();
            const QString blockType = block.value(QStringLiteral("type")).toString();
            const QString blockName = block.value(QStringLiteral("name")).toString();
            if ((blockType == QStringLiteral("server_tool_use") && blockName == QStringLiteral("web_search"))
                || blockType == QStringLiteral("web_search_tool_result"))
            {
                m_usedWeb = true;
                collectSourceObjectsRecursive(block, &m_citations, &m_seenUrls, QStringLiteral("Anthropic Web Search"));
            }
            return true;
        }

        if (eventName == QStringLiteral("content_block_delta"))
        {
            const QJsonObject delta = root.value(QStringLiteral("delta")).toObject();
            const QString deltaType = delta.value(QStringLiteral("type")).toString();
            if (deltaType == QStringLiteral("text_delta"))
            {
                appendRawDelta(delta.value(QStringLiteral("text")).toString());
            }
            else if (deltaType == QStringLiteral("citations_delta"))
            {
                const QJsonObject citationObj = delta.value(QStringLiteral("citation")).toObject();
                const QString url = citationObj.value(QStringLiteral("url")).toString().trimmed();
                if (!url.isEmpty())
                {
                    m_usedWeb = true;
                    appendCitation(
                        &m_citations,
                        &m_seenUrls,
                        citationObj.value(QStringLiteral("title")).toString(),
                        url,
                        QStringLiteral("Anthropic Web Search"));
                }
            }
            return true;
        }

        if (eventName == QStringLiteral("message_delta"))
        {
            const QString stopReason = root.value(QStringLiteral("delta"))
                .toObject()
                .value(QStringLiteral("stop_reason"))
                .toString()
                .trimmed();
            if (stopReason == QStringLiteral("max_tokens"))
            {
                m_hitTokenLimit = true;
            }
            return true;
        }

        if (eventName == QStringLiteral("message_stop"))
        {
            m_done = true;
            return true;
        }

        return true;
    }

    return true;
}

WebChatResponse WebStreamAccumulator::finalize(int httpStatus, QString *tailDeltaOut)
{
    if (tailDeltaOut != nullptr)
    {
        tailDeltaOut->clear();
    }

    const QString tail = m_thinkFilter.flush();
    if (!tail.isEmpty())
    {
        m_content += tail;
        if (tailDeltaOut != nullptr)
        {
            *tailDeltaOut = tail;
        }
    }

    const bool usedWeb = m_usedWeb || !m_citations.isEmpty();
    const QString cleanContent = MultimodalMessageCodec::stripLeadingThinkBlocks(m_content);
    if (cleanContent.trimmed().isEmpty())
    {
        QString errorMsg;
        if (!m_blockReason.isEmpty())
        {
            errorMsg = QStringLiteral("Gemini 联网请求被安全策略拦截（%1）。").arg(m_blockReason);
        }
        else if (m_hitTokenLimit)
        {
            errorMsg = maxTokensExhaustedMessage();
        }
        else
        {
            errorMsg = emptyContentErrorMessageForKind(m_kind);
        }
        return {false, usedWeb, {}, errorMsg, m_citations, httpStatus};
    }

    QVector<WebCitation> finalCitations = m_citations;
    bool inferredFromContent = false;
    QString sourceLabel = QStringLiteral("Web Search");
    if (m_kind == WebProviderKind::AnthropicWebSearch)
    {
        sourceLabel = QStringLiteral("Anthropic Web Search");
    }
    else if (m_kind == WebProviderKind::GeminiGrounding)
    {
        sourceLabel = QStringLiteral("Google Search");
    }
    else if (m_kind == WebProviderKind::DeepSeekWebTools)
    {
        sourceLabel = QStringLiteral("DeepSeek Web Search");
    }
    else if (m_kind == WebProviderKind::OpenAIResponses || m_kind == WebProviderKind::OpenAIChatSearch)
    {
        sourceLabel = QStringLiteral("OpenAI Web Search");
    }
    applyInlineCitationFallback(cleanContent, sourceLabel, usedWeb, &finalCitations, &inferredFromContent);
    return {true, usedWeb, cleanContent, {}, finalCitations, httpStatus, inferredFromContent};
}

QUrl buildOpenAIResponsesUrl(const AIConfig &config)
{
    const QString baseUrl = normalizedBaseUrl(config.baseUrl);
    if (baseUrl.isEmpty())
    {
        return {};
    }

    if (baseUrl.endsWith(QStringLiteral("/responses"), Qt::CaseInsensitive))
    {
        return QUrl(baseUrl);
    }

    const QString path = config.path.trimmed();
    if (path.endsWith(QStringLiteral("/responses"), Qt::CaseInsensitive))
    {
        return QUrl(baseUrl + ensureLeadingSlash(path));
    }

    const QString chatSuffix = QStringLiteral("/chat/completions");
    if (path.endsWith(chatSuffix, Qt::CaseInsensitive))
    {
        const QString prefix = path.left(path.size() - chatSuffix.size());
        if (!prefix.isEmpty())
        {
            return QUrl(baseUrl + ensureLeadingSlash(prefix) + QStringLiteral("/responses"));
        }
    }

    if (baseUrl.endsWith(QStringLiteral("/v1"), Qt::CaseInsensitive))
    {
        return QUrl(baseUrl + QStringLiteral("/responses"));
    }

    return QUrl(baseUrl + QStringLiteral("/v1/responses"));
}

QUrl buildOpenAIChatUrl(const AIConfig &config)
{
    const QString baseUrl = normalizedBaseUrl(config.baseUrl);
    if (baseUrl.isEmpty())
    {
        return {};
    }

    QString path = config.path.trimmed();
    if (path.isEmpty())
    {
        path = QStringLiteral("/chat/completions");
    }

    const QString normalizedPath = ensureLeadingSlash(path);
    if (baseUrl.endsWith(QStringLiteral("/chat/completions"), Qt::CaseInsensitive)
        && normalizedPath.compare(QStringLiteral("/chat/completions"), Qt::CaseInsensitive) == 0)
    {
        return QUrl(baseUrl);
    }

    return QUrl(baseUrl + normalizedPath);
}

QUrl buildGeminiGroundingUrl(const AIConfig &config, bool stream)
{
    QString baseUrl = normalizedBaseUrl(config.baseUrl);
    if (baseUrl.isEmpty())
    {
        return {};
    }

    const QString encodedModel = QString::fromUtf8(QUrl::toPercentEncoding(normalizedGeminiModel(config.model)));
    QString fullUrl;
    if (baseUrl.contains(QStringLiteral(":generateContent"), Qt::CaseInsensitive)
        || baseUrl.contains(QStringLiteral(":streamGenerateContent"), Qt::CaseInsensitive))
    {
        if (stream)
        {
            baseUrl.replace(QStringLiteral(":generateContent"), QStringLiteral(":streamGenerateContent"), Qt::CaseInsensitive);
        }
        else
        {
            baseUrl.replace(QStringLiteral(":streamGenerateContent"), QStringLiteral(":generateContent"), Qt::CaseInsensitive);
        }
        baseUrl.replace(QStringLiteral("{model}"), encodedModel);
        fullUrl = baseUrl;
    }
    else
    {
        QString path = config.path.trimmed();
        if (path.isEmpty())
        {
            path = stream
                ? QStringLiteral("/v1beta/models/{model}:streamGenerateContent")
                : QStringLiteral("/v1beta/models/{model}:generateContent");
        }

        path = ensureLeadingSlash(path);
        if (baseUrl.endsWith(QStringLiteral("/v1beta"), Qt::CaseInsensitive)
            && path.startsWith(QStringLiteral("/v1beta/"), Qt::CaseInsensitive))
        {
            baseUrl.chop(7);
        }
        else if (baseUrl.endsWith(QStringLiteral("/v1"), Qt::CaseInsensitive)
            && (path.startsWith(QStringLiteral("/v1/"), Qt::CaseInsensitive)
                || path.startsWith(QStringLiteral("/v1beta/"), Qt::CaseInsensitive)))
        {
            baseUrl.chop(3);
        }

        if (stream && path.contains(QStringLiteral(":generateContent"), Qt::CaseInsensitive))
        {
            path.replace(QStringLiteral(":generateContent"), QStringLiteral(":streamGenerateContent"), Qt::CaseInsensitive);
        }
        else if (!stream && path.contains(QStringLiteral(":streamGenerateContent"), Qt::CaseInsensitive))
        {
            path.replace(QStringLiteral(":streamGenerateContent"), QStringLiteral(":generateContent"), Qt::CaseInsensitive);
        }

        path.replace(QStringLiteral("{model}"), encodedModel);
        fullUrl = baseUrl + path;
    }

    QUrl url(fullUrl);
    if (stream)
    {
        QUrlQuery query(url);
        if (!query.hasQueryItem(QStringLiteral("alt")))
        {
            query.addQueryItem(QStringLiteral("alt"), QStringLiteral("sse"));
        }
        url.setQuery(query);
    }

    return url;
}

QUrl buildAnthropicWebSearchUrl(const AIConfig &config)
{
    return MultimodalMessageCodec::buildAnthropicMessagesUrl(config);
}

QJsonObject buildOpenAIResponsesPayload(const ChatRequest &request, const AIConfig &config, bool stream)
{
    QStringList instructions;
    QJsonArray input;
    for (const ChatMessage &message : request.messages)
    {
        const QString content = message.content.trimmed();
        const bool hasImages = MultimodalMessageCodec::hasImageAttachments(message);
        if (content.isEmpty() && !hasImages)
        {
            continue;
        }

        if (message.role == QStringLiteral("system"))
        {
            if (!content.isEmpty())
            {
                instructions.append(content);
            }
            continue;
        }

        input.append(openAIInputMessage(message));
    }

    QJsonArray tools;
    QJsonObject webSearchTool;
    webSearchTool.insert(QStringLiteral("type"), QStringLiteral("web_search"));
    tools.append(webSearchTool);

    QJsonObject payload;
    payload.insert(QStringLiteral("model"), config.model);
    payload.insert(QStringLiteral("input"), input);
    payload.insert(QStringLiteral("tools"), tools);
    const QUrl endpointUrl(config.baseUrl.trimmed());
    if (endpointUrl.isValid()
        && endpointUrl.host().compare(QStringLiteral("api.openai.com"), Qt::CaseInsensitive) == 0)
    {
        QJsonArray include;
        include.append(QStringLiteral("web_search_call.action.sources"));
        payload.insert(QStringLiteral("include"), include);
    }
    if (stream)
    {
        payload.insert(QStringLiteral("stream"), true);
    }
    if (MultimodalMessageCodec::modelSupportsSamplingTemperature(config.model))
    {
        payload.insert(QStringLiteral("temperature"), MultimodalMessageCodec::effectiveSamplingTemperature(config));
    }
    payload.insert(QStringLiteral("max_output_tokens"), config.maxTokens);
    if (!instructions.isEmpty())
    {
        payload.insert(QStringLiteral("instructions"), instructions.join(QStringLiteral("\n\n")));
    }
    return payload;
}

QJsonObject buildOpenAIChatSearchPayload(
    const ChatRequest &request,
    const AIConfig &config,
    bool stream,
    bool includeWebSearchOptions)
{
    QJsonObject payload;
    payload.insert(QStringLiteral("model"), config.model);
    payload.insert(QStringLiteral("messages"), openAIChatMessagesArray(request));
    if (includeWebSearchOptions)
    {
        QJsonObject webSearchOptions;
        webSearchOptions.insert(QStringLiteral("search_context_size"), QStringLiteral("medium"));
        payload.insert(QStringLiteral("web_search_options"), webSearchOptions);
    }
    payload.insert(QStringLiteral("stream"), stream);
    payload.insert(QStringLiteral("max_tokens"), config.maxTokens);
    return payload;
}

QJsonObject buildDeepSeekWebToolsPayload(const ChatRequest &request, const AIConfig &config, bool stream)
{
    QJsonArray tools;
    QJsonObject searchTool;
    searchTool.insert(QStringLiteral("type"), QStringLiteral("deepseek_web_search"));
    searchTool.insert(QStringLiteral("name"), QStringLiteral("deepseek_web_search"));
    tools.append(searchTool);

    QJsonObject payload;
    payload.insert(QStringLiteral("model"), config.model);
    payload.insert(QStringLiteral("messages"), openAIChatMessagesArray(request));
    payload.insert(QStringLiteral("tools"), tools);
    payload.insert(QStringLiteral("stream"), stream);
    payload.insert(QStringLiteral("temperature"), config.temperature);
    payload.insert(QStringLiteral("max_tokens"), config.maxTokens);
    return payload;
}

QJsonObject buildGeminiGroundingPayload(const ChatRequest &request, const AIConfig &config)
{
    QStringList systemParts;
    QJsonArray contents;

    for (const ChatMessage &message : request.messages)
    {
        const QString content = message.content.trimmed();
        const bool hasImages = MultimodalMessageCodec::hasImageAttachments(message);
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

        const QJsonArray parts = MultimodalMessageCodec::buildGeminiParts(message);
        if (parts.isEmpty())
        {
            continue;
        }

        QJsonObject item;
        item.insert(QStringLiteral("role"), geminiRole(message.role));
        item.insert(QStringLiteral("parts"), parts);
        contents.append(item);
    }

    QJsonArray tools;
    QJsonObject googleSearchTool;
    googleSearchTool.insert(QStringLiteral("google_search"), QJsonObject());
    tools.append(googleSearchTool);

    QJsonObject payload;
    payload.insert(QStringLiteral("contents"), contents);
    payload.insert(QStringLiteral("tools"), tools);

    if (!systemParts.isEmpty())
    {
        QJsonArray parts;
        parts.append(textPart(systemParts.join(QStringLiteral("\n\n"))));

        QJsonObject systemInstruction;
        systemInstruction.insert(QStringLiteral("parts"), parts);
        payload.insert(QStringLiteral("systemInstruction"), systemInstruction);
    }

    QJsonObject generationConfig;
    generationConfig.insert(QStringLiteral("temperature"), config.temperature);
    generationConfig.insert(QStringLiteral("maxOutputTokens"), config.maxTokens);
    payload.insert(QStringLiteral("generationConfig"), generationConfig);
    return payload;
}

QJsonObject buildAnthropicWebSearchPayload(const ChatRequest &request, const AIConfig &config, bool stream)
{
    QJsonObject payload = MultimodalMessageCodec::buildAnthropicMessagesPayload(request, config, stream);
    QJsonArray tools;
    QJsonObject webSearchTool;
    webSearchTool.insert(QStringLiteral("type"), QStringLiteral("web_search_20250305"));
    webSearchTool.insert(QStringLiteral("name"), QStringLiteral("web_search"));
    webSearchTool.insert(QStringLiteral("max_uses"), 5);
    tools.append(webSearchTool);
    payload.insert(QStringLiteral("tools"), tools);
    return payload;
}

WebChatResponse parseOpenAIResponsesBody(const QByteArray &body, int httpStatus, QString *jsonParseError)
{
    QJsonObject root;
    WebChatResponse errorResponse;
    if (!parseJsonObject(body, httpStatus, &root, &errorResponse, jsonParseError))
    {
        return errorResponse;
    }

    return parseOpenAIResponsesObject(root, httpStatus);
}

WebChatResponse parseOpenAIChatSearchBody(const QByteArray &body, int httpStatus, QString *jsonParseError)
{
    QJsonObject root;
    WebChatResponse errorResponse;
    if (!parseJsonObject(body, httpStatus, &root, &errorResponse, jsonParseError))
    {
        return errorResponse;
    }

    const QJsonArray choices = root.value(QStringLiteral("choices")).toArray();
    if (choices.isEmpty() || !choices.first().isObject())
    {
        return {false, false, {}, QStringLiteral("联网响应没有候选结果。"), {}, httpStatus};
    }

    const QJsonObject choice = choices.first().toObject();
    const QJsonObject message = choice.value(QStringLiteral("message")).toObject();
    const QString content = extractMessageText(message);
    QVector<WebCitation> citations;
    QSet<QString> seenUrls;

    bool usedWeb = false;
    collectChatAnnotations(
        message.value(QStringLiteral("annotations")).toArray(),
        &citations,
        &seenUrls,
        QStringLiteral("OpenAI Web Search"),
        false);
    collectRootCitationsArray(root, &citations, &seenUrls, QStringLiteral("OpenAI Web Search"));
    collectGatewaySearchEvidence(root, &citations, &seenUrls, QStringLiteral("OpenAI Web Search"), &usedWeb);
    collectGatewaySearchEvidence(choice, &citations, &seenUrls, QStringLiteral("OpenAI Web Search"), &usedWeb);
    collectGatewaySearchEvidence(message, &citations, &seenUrls, QStringLiteral("OpenAI Web Search"), &usedWeb);

    usedWeb = usedWeb || !citations.isEmpty();
    if (content.trimmed().isEmpty())
    {
        const QString errorMsg = choice.value(QStringLiteral("finish_reason")).toString().trimmed() == QStringLiteral("length")
            ? maxTokensExhaustedMessage()
            : QStringLiteral("联网响应内容为空。");
        return {false, usedWeb, {}, errorMsg, citations, httpStatus};
    }

    bool inferredFromContent = false;
    applyInlineCitationFallback(content, QStringLiteral("OpenAI Web Search"), usedWeb, &citations, &inferredFromContent);
    return {true, usedWeb, content, {}, citations, httpStatus, inferredFromContent};
}

WebChatResponse parseDeepSeekWebToolsBody(const QByteArray &body, int httpStatus, QString *jsonParseError)
{
    QJsonObject root;
    WebChatResponse errorResponse;
    if (!parseJsonObject(body, httpStatus, &root, &errorResponse, jsonParseError))
    {
        return errorResponse;
    }

    const QJsonArray choices = root.value(QStringLiteral("choices")).toArray();
    if (choices.isEmpty() || !choices.first().isObject())
    {
        return {false, false, {}, QStringLiteral("DeepSeek 联网响应没有候选结果。"), {}, httpStatus};
    }

    const QJsonObject choice = choices.first().toObject();
    const QJsonObject message = choice.value(QStringLiteral("message")).toObject();
    const QString content = extractMessageText(message);
    QVector<WebCitation> citations;
    QSet<QString> seenUrls;
    bool usedWeb = false;

    collectChatAnnotations(
        message.value(QStringLiteral("annotations")).toArray(),
        &citations,
        &seenUrls,
        QStringLiteral("DeepSeek Web Search"),
        true);

    const QJsonArray serverToolCalls = message.value(QStringLiteral("server_tool_calls")).toArray();
    for (const QJsonValue &callValue : serverToolCalls)
    {
        if (!callValue.isObject())
        {
            continue;
        }

        const QJsonObject call = callValue.toObject();
        if (isDeepSeekWebSearchCall(call))
        {
            usedWeb = true;
            collectSourceObjectsRecursive(call, &citations, &seenUrls, QStringLiteral("DeepSeek Web Search"));
        }
    }

    usedWeb = usedWeb || !citations.isEmpty();
    if (content.trimmed().isEmpty())
    {
        const QString errorMsg = choice.value(QStringLiteral("finish_reason")).toString().trimmed() == QStringLiteral("length")
            ? maxTokensExhaustedMessage()
            : QStringLiteral("DeepSeek 联网响应内容为空。");
        return {false, usedWeb, {}, errorMsg, citations, httpStatus};
    }

    return {true, usedWeb, content, {}, citations, httpStatus};
}

WebChatResponse parseGeminiGroundingBody(const QByteArray &body, int httpStatus, QString *jsonParseError)
{
    QJsonObject root;
    WebChatResponse errorResponse;
    if (!parseJsonObject(body, httpStatus, &root, &errorResponse, jsonParseError))
    {
        return errorResponse;
    }

    const QString blockReason = root.value(QStringLiteral("promptFeedback"))
        .toObject()
        .value(QStringLiteral("blockReason"))
        .toString()
        .trimmed();

    const QJsonArray candidates = root.value(QStringLiteral("candidates")).toArray();
    if (candidates.isEmpty() || !candidates.first().isObject())
    {
        const QString errorMsg = !blockReason.isEmpty()
            ? QStringLiteral("Gemini 联网请求被安全策略拦截（%1）。").arg(blockReason)
            : QStringLiteral("Gemini 联网响应没有候选结果。");
        return {false, false, {}, errorMsg, {}, httpStatus};
    }

    const QJsonObject candidate = candidates.first().toObject();
    const QString content = textFromGeminiCandidate(candidate);
    QVector<WebCitation> citations;
    QSet<QString> seenUrls;
    collectGeminiGroundingCitations(candidate, &citations, &seenUrls);

    const bool usedWeb = hasGeminiGroundingEvidence(candidate) || !citations.isEmpty();

    if (content.trimmed().isEmpty())
    {
        QString errorMsg;
        if (!blockReason.isEmpty())
        {
            errorMsg = QStringLiteral("Gemini 联网请求被安全策略拦截（%1）。").arg(blockReason);
        }
        else if (candidate.value(QStringLiteral("finishReason")).toString().trimmed() == QStringLiteral("MAX_TOKENS"))
        {
            errorMsg = maxTokensExhaustedMessage();
        }
        else
        {
            errorMsg = QStringLiteral("Gemini 联网响应内容为空。");
        }
        return {false, usedWeb, {}, errorMsg, citations, httpStatus};
    }

    return {true, usedWeb, content, {}, citations, httpStatus};
}

WebChatResponse parseAnthropicWebSearchBody(const QByteArray &body, int httpStatus, QString *jsonParseError)
{
    QJsonObject root;
    WebChatResponse errorResponse;
    if (!parseJsonObject(body, httpStatus, &root, &errorResponse, jsonParseError))
    {
        return errorResponse;
    }

    const QJsonArray contentBlocks = root.value(QStringLiteral("content")).toArray();
    QString rawText;
    QVector<WebCitation> citations;
    QSet<QString> seenUrls;
    bool usedWeb = false;

    for (const QJsonValue &blockValue : contentBlocks)
    {
        if (!blockValue.isObject())
        {
            continue;
        }

        const QJsonObject block = blockValue.toObject();
        const QString blockType = block.value(QStringLiteral("type")).toString();
        if (blockType == QStringLiteral("server_tool_use")
            && block.value(QStringLiteral("name")).toString() == QStringLiteral("web_search"))
        {
            usedWeb = true;
            continue;
        }

        if (blockType == QStringLiteral("web_search_tool_result"))
        {
            usedWeb = true;
            collectSourceObjectsRecursive(block, &citations, &seenUrls, QStringLiteral("Anthropic Web Search"));
            continue;
        }

        if (blockType == QStringLiteral("text"))
        {
            const QString text = block.value(QStringLiteral("text")).toString();
            if (!text.isEmpty())
            {
                rawText += text;
            }
            collectAnthropicCitations(block.value(QStringLiteral("citations")).toArray(), &citations, &seenUrls);
        }
    }

    collectGatewaySearchEvidence(root, &citations, &seenUrls, QStringLiteral("Anthropic Web Search"), &usedWeb);
    usedWeb = usedWeb || !citations.isEmpty();
    const QString content = MultimodalMessageCodec::stripLeadingThinkBlocks(rawText);
    if (content.trimmed().isEmpty())
    {
        const QString stopReason = root.value(QStringLiteral("stop_reason")).toString().trimmed();
        const QString errorMsg = stopReason == QStringLiteral("max_tokens")
            ? maxTokensExhaustedMessage()
            : QStringLiteral("Anthropic 联网响应内容为空。");
        return {false, usedWeb, {}, errorMsg, citations, httpStatus};
    }

    bool inferredFromContent = false;
    applyInlineCitationFallback(content, QStringLiteral("Anthropic Web Search"), usedWeb, &citations, &inferredFromContent);
    return {true, usedWeb, content, {}, citations, httpStatus, inferredFromContent};
}
}
