#include "WebChatManager.h"

#include "../ai/AIDiagnostics.h"
#include "../ai/AIProviderFactory.h"
#include "../ai/MultimodalMessageCodec.h"
#include "../util/Logger.h"
#include "WebCapabilityDetector.h"
#include "WebProtocolCodec.h"

#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QtGlobal>

#include <utility>

namespace
{
using BodyParserFn = WebChatResponse (*)(const QByteArray &, int, QString *);

WebChatResponse parseProviderResponse(
    const AIConfig &config,
    QNetworkReply *reply,
    const QByteArray &body,
    const QString &protocolLabel,
    BodyParserFn parser)
{
    const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString context = AIDiagnostics::diagnosticContext(config, reply->request().url());

    if (reply->error() != QNetworkReply::NoError)
    {
        const QString bodyError = AIDiagnostics::errorMessageFromBody(body);
        Logger::warning(QStringLiteral("Web chat %1 request network error: %2 qtError=%3 errorString=\"%4\" httpStatus=%5 bodySummary=\"%6\"")
            .arg(protocolLabel, context)
            .arg(static_cast<int>(reply->error()))
            .arg(AIDiagnostics::oneLine(reply->errorString()))
            .arg(httpStatus)
            .arg(AIDiagnostics::responseBodySummary(body)));
        return {false, false, {}, bodyError.isEmpty() ? reply->errorString() : bodyError, {}, httpStatus};
    }

    QString jsonParseError;
    const WebChatResponse response = parser(body, httpStatus, &jsonParseError);
    if (!jsonParseError.isEmpty())
    {
        Logger::warning(QStringLiteral("Web chat %1 response JSON parse failed: %2 parseError=\"%3\" bodySummary=\"%4\"")
            .arg(protocolLabel, context, AIDiagnostics::oneLine(jsonParseError), AIDiagnostics::responseBodySummary(body)));
        return response;
    }

    if (!response.success)
    {
        Logger::warning(QStringLiteral("Web chat %1 response failed: %2 httpStatus=%3 error=\"%4\"")
            .arg(protocolLabel, context)
            .arg(httpStatus)
            .arg(AIDiagnostics::safeTextSummary(response.errorMessage)));
        return response;
    }

    Logger::info(QStringLiteral("Web chat %1 request completed: %2 httpStatus=%3 responseChars=%4 citations=%5 usedWeb=%6")
        .arg(protocolLabel, context)
        .arg(httpStatus)
        .arg(QString::number(response.content.size()))
        .arg(QString::number(response.citations.size()))
        .arg(response.usedWeb ? QStringLiteral("true") : QStringLiteral("false")));

    return response;
}
}

WebChatManager::WebChatManager()
{
    m_timeoutTimer.setSingleShot(true);
    QObject::connect(&m_timeoutTimer, &QTimer::timeout, [this]() {
        finishWithError(QStringLiteral("联网请求超时。"));
    });
}

WebChatManager::~WebChatManager()
{
    cancel();
}

bool WebChatManager::isBusy() const
{
    return !m_currentReply.isNull();
}

void WebChatManager::sendWebChat(const WebChatRequest &request, WebChatCallback callback)
{
    sendWebChatInternal(request, false, nullptr, std::move(callback));
}

void WebChatManager::sendStreamingWebChat(
    const WebChatRequest &request,
    StreamCallback streamCallback,
    WebChatCallback callback)
{
    sendWebChatInternal(request, true, std::move(streamCallback), std::move(callback));
}

void WebChatManager::sendWebChatInternal(
    const WebChatRequest &request,
    bool stream,
    StreamCallback streamCallback,
    WebChatCallback callback)
{
    if (isBusy())
    {
        if (callback)
        {
            callback({false, false, {}, QStringLiteral("联网请求正在进行，请稍后。"), {}, 0});
        }
        return;
    }

    m_callback = std::move(callback);
    m_streamCallback = std::move(streamCallback);
    m_streaming = stream;
    m_streamBuffer.clear();
    m_streamRawBody.clear();
    m_currentSseEvent.clear();

    AIConfig runtimeConfig = request.aiConfig;
    WebConfig webConfig = request.webConfig;
    const WebCapability capability = WebCapabilityDetector::detect(runtimeConfig, webConfig);
    if (!capability.supported)
    {
        invokeCallback({false, false, {}, capability.userMessage, {}, 0});
        return;
    }

    QString errorMessage;
    if (!AIProviderFactory::prepareRuntimeConfig(runtimeConfig, &errorMessage))
    {
        invokeCallback({false, false, {}, errorMessage, {}, 0});
        return;
    }
    runtimeConfig.timeoutMs = qBound(3000, webConfig.timeoutMs, 120000);

    if (request.chatRequest.messages.isEmpty())
    {
        invokeCallback({false, false, {}, QStringLiteral("联网请求内容为空。"), {}, 0});
        return;
    }

    if (MultimodalMessageCodec::requestHasImageAttachments(request.chatRequest))
    {
        QString visionHint;
        if (MultimodalMessageCodec::isKnownTextOnlyVisionTarget(
                runtimeConfig,
                capability.kind == WebProviderKind::DeepSeekWebTools,
                &visionHint))
        {
            invokeCallback({false, false, {}, visionHint, {}, 0});
            return;
        }
    }

    m_currentConfig = runtimeConfig;
    m_currentRequest = {request.chatRequest, runtimeConfig, webConfig};
    m_currentKind = capability.kind;
    m_autoNegotiated = capability.autoNegotiated;
    m_responsesFallbackAttempted = false;
    m_chatOptionsFallbackAttempted = false;
    m_omitChatSearchOptions = false;
    m_streamAccumulator.reset(capability.kind);

    if (capability.kind == WebProviderKind::OpenAIResponses)
    {
        startOpenAIResponses(m_currentRequest);
        return;
    }

    if (capability.kind == WebProviderKind::OpenAIChatSearch)
    {
        startOpenAIChatSearch(m_currentRequest);
        return;
    }

    if (capability.kind == WebProviderKind::DeepSeekWebTools)
    {
        startDeepSeekWebTools(m_currentRequest);
        return;
    }

    if (capability.kind == WebProviderKind::GeminiGrounding)
    {
        startGeminiGrounding(m_currentRequest);
        return;
    }

    if (capability.kind == WebProviderKind::AnthropicWebSearch)
    {
        startAnthropicWebSearch(m_currentRequest);
        return;
    }

    m_currentKind = WebProviderKind::None;
    invokeCallback({false, false, {}, QStringLiteral("当前 AI 配置没有可用的原生联网功能。"), {}, 0});
}

void WebChatManager::cancel()
{
    m_callback = nullptr;
    m_streamCallback = nullptr;
    QPointer<QNetworkReply> reply = m_currentReply;
    if (!reply.isNull())
    {
        Logger::info(QStringLiteral("Web chat request canceled: %1")
            .arg(AIDiagnostics::diagnosticContext(m_currentConfig, reply->request().url())));
    }
    clearReply();

    if (!reply.isNull())
    {
        reply->abort();
    }
}

void WebChatManager::startOpenAIResponses(const WebChatRequest &request)
{
    const QUrl url = WebProtocolCodec::buildOpenAIResponsesUrl(request.aiConfig);
    const QByteArray payload = QJsonDocument(
        WebProtocolCodec::buildOpenAIResponsesPayload(request.chatRequest, request.aiConfig, m_streaming))
        .toJson(QJsonDocument::Compact);
    startRequest(url, payload, request.chatRequest.messages.size(), QByteArray("Bearer ") + request.aiConfig.apiKey.toUtf8());
}

void WebChatManager::startOpenAIChatSearch(const WebChatRequest &request)
{
    const QUrl url = WebProtocolCodec::buildOpenAIChatUrl(request.aiConfig);
    const QByteArray payload = QJsonDocument(
        WebProtocolCodec::buildOpenAIChatSearchPayload(
            request.chatRequest,
            request.aiConfig,
            m_streaming,
            !m_omitChatSearchOptions))
        .toJson(QJsonDocument::Compact);
    startRequest(url, payload, request.chatRequest.messages.size(), QByteArray("Bearer ") + request.aiConfig.apiKey.toUtf8());
}

void WebChatManager::startDeepSeekWebTools(const WebChatRequest &request)
{
    const QUrl url = WebProtocolCodec::buildOpenAIChatUrl(request.aiConfig);
    const QByteArray payload = QJsonDocument(
        WebProtocolCodec::buildDeepSeekWebToolsPayload(request.chatRequest, request.aiConfig, m_streaming))
        .toJson(QJsonDocument::Compact);
    startRequest(url, payload, request.chatRequest.messages.size(), QByteArray("Bearer ") + request.aiConfig.apiKey.toUtf8());
}

void WebChatManager::startGeminiGrounding(const WebChatRequest &request)
{
    const QUrl url = WebProtocolCodec::buildGeminiGroundingUrl(request.aiConfig, m_streaming);
    const QByteArray payload = QJsonDocument(
        WebProtocolCodec::buildGeminiGroundingPayload(request.chatRequest, request.aiConfig))
        .toJson(QJsonDocument::Compact);
    startRequest(url, payload, request.chatRequest.messages.size());
}

void WebChatManager::startAnthropicWebSearch(const WebChatRequest &request)
{
    const QUrl url = WebProtocolCodec::buildAnthropicWebSearchUrl(request.aiConfig);
    const QByteArray payload = QJsonDocument(
        WebProtocolCodec::buildAnthropicWebSearchPayload(request.chatRequest, request.aiConfig, m_streaming))
        .toJson(QJsonDocument::Compact);
    startRequest(url, payload, request.chatRequest.messages.size());
}

void WebChatManager::startRequest(const QUrl &url, const QByteArray &payload, int messageCount, const QByteArray &authorizationHeader)
{
    if (!url.isValid())
    {
        clearReply();
        invokeCallback({false, false, {}, QStringLiteral("联网请求 URL 无效。"), {}, 0});
        return;
    }

    QNetworkRequest networkRequest(url);
    networkRequest.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    if (!authorizationHeader.isEmpty())
    {
        networkRequest.setRawHeader("Authorization", authorizationHeader);
    }
    if (m_currentKind == WebProviderKind::GeminiGrounding)
    {
        networkRequest.setRawHeader("x-goog-api-key", m_currentConfig.apiKey.toUtf8());
    }
    if (m_currentKind == WebProviderKind::AnthropicWebSearch)
    {
        networkRequest.setRawHeader("x-api-key", m_currentConfig.apiKey.toUtf8());
        networkRequest.setRawHeader("anthropic-version", "2023-06-01");
    }
    if (m_streaming)
    {
        networkRequest.setRawHeader("Accept", "text/event-stream");
    }

    Logger::info(QStringLiteral("Web chat request started: %1 kind=%2 stream=%3 messageCount=%4 payloadBytes=%5")
        .arg(AIDiagnostics::diagnosticContext(m_currentConfig, url))
        .arg(WebCapabilityDetector::providerKindName(m_currentKind))
        .arg(m_streaming ? QStringLiteral("true") : QStringLiteral("false"))
        .arg(QString::number(messageCount))
        .arg(QString::number(payload.size())));

    m_currentReply = m_networkManager.post(networkRequest, payload);
    if (m_streaming)
    {
        m_readyReadConnection = QObject::connect(m_currentReply, &QNetworkReply::readyRead, [this]() {
            handleStreamReadyRead();
        });
    }
    m_replyFinishedConnection = QObject::connect(m_currentReply, &QNetworkReply::finished, [this]() {
        finishReply();
    });
    m_timeoutTimer.start(qBound(3000, m_currentConfig.timeoutMs, 120000));
}

void WebChatManager::handleStreamReadyRead()
{
    if (m_currentReply.isNull())
    {
        return;
    }

    const QByteArray chunk = m_currentReply->readAll();
    if (chunk.isEmpty())
    {
        return;
    }

    m_timeoutTimer.start(qBound(3000, m_currentConfig.timeoutMs, 120000));
    m_streamRawBody.append(chunk);
    m_streamBuffer.append(chunk);
    processStreamBuffer();
}

bool WebChatManager::processStreamBuffer()
{
    while (true)
    {
        const int lineEnd = m_streamBuffer.indexOf('\n');
        if (lineEnd < 0)
        {
            return true;
        }

        QByteArray line = m_streamBuffer.left(lineEnd);
        m_streamBuffer.remove(0, lineEnd + 1);
        if (line.endsWith('\r'))
        {
            line.chop(1);
        }

        if (line.trimmed().isEmpty())
        {
            m_currentSseEvent.clear();
            continue;
        }

        if (line.startsWith(':'))
        {
            continue;
        }

        if (line.startsWith("event:"))
        {
            m_currentSseEvent = line.mid(6).trimmed();
            continue;
        }

        if (!line.startsWith("data:"))
        {
            continue;
        }

        const QByteArray dataPayload = line.mid(5).trimmed();
        QString delta;
        QString errorMessage;
        if (!m_streamAccumulator.feedSseEvent(m_currentSseEvent, dataPayload, &delta, &errorMessage))
        {
            const int httpStatus = m_currentReply.isNull()
                ? 0
                : m_currentReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            finishWithError(errorMessage, httpStatus);
            return false;
        }

        if (!delta.isEmpty() && m_streamCallback)
        {
            m_streamCallback(delta);
            if (m_currentReply.isNull())
            {
                return false;
            }
        }
    }
}

bool WebChatManager::tryFallbackWebRequest(int httpStatus, const QString &errorMessage)
{
    if (m_callback == nullptr || m_streamAccumulator.hasContent())
    {
        return false;
    }

    if (httpStatus == 401 || httpStatus == 403 || httpStatus == 429)
    {
        return false;
    }

    const QString lowerMsg = errorMessage.toLower();
    const bool optionRejected = lowerMsg.contains(QStringLiteral("web_search_options"))
        || lowerMsg.contains(QStringLiteral("unrecognized"))
        || lowerMsg.contains(QStringLiteral("unknown"))
        || lowerMsg.contains(QStringLiteral("extra_forbidden"))
        || lowerMsg.contains(QStringLiteral("extra inputs"))
        || lowerMsg.contains(QStringLiteral("unsupported"))
        || lowerMsg.contains(QStringLiteral("not supported"))
        || lowerMsg.contains(QStringLiteral("not found"))
        || lowerMsg.contains(QStringLiteral("invalid field"))
        || lowerMsg.contains(QStringLiteral("invalid parameter"))
        || lowerMsg.contains(QStringLiteral("tool_choice"))
        || lowerMsg.contains(QStringLiteral("literal_error"))
        || lowerMsg.contains(QStringLiteral("unexpected"));

    WebProviderKind nextKind = WebProviderKind::None;
    bool nextOmitOptions = false;
    if (m_currentKind == WebProviderKind::OpenAIResponses
        && m_autoNegotiated
        && !m_responsesFallbackAttempted)
    {
        const bool stage1Retryable = httpStatus == 400
            || httpStatus == 404
            || httpStatus == 405
            || httpStatus == 415
            || httpStatus == 422
            || httpStatus == 500
            || httpStatus == 501
            || httpStatus == 200
            || optionRejected;
        if (!stage1Retryable)
        {
            return false;
        }
        m_responsesFallbackAttempted = true;
        nextKind = WebProviderKind::OpenAIChatSearch;
        nextOmitOptions = false;
    }
    else if (m_currentKind == WebProviderKind::OpenAIChatSearch
        && !m_omitChatSearchOptions
        && !m_chatOptionsFallbackAttempted
        && (m_autoNegotiated || optionRejected))
    {
        const bool stage2Retryable = httpStatus == 400
            || httpStatus == 422
            || ((httpStatus == 0 || httpStatus == 200) && optionRejected);
        if (!stage2Retryable)
        {
            return false;
        }
        m_chatOptionsFallbackAttempted = true;
        nextKind = WebProviderKind::OpenAIChatSearch;
        nextOmitOptions = true;
    }
    else
    {
        return false;
    }

    const bool streamMode = m_streaming;
    QPointer<QNetworkReply> oldReply = m_currentReply;
    Logger::info(QStringLiteral("Web chat protocol fallback triggered: from=%1 to=%2 omitOptions=%3 httpStatus=%4")
        .arg(WebCapabilityDetector::providerKindName(m_currentKind),
             WebCapabilityDetector::providerKindName(nextKind),
             nextOmitOptions ? QStringLiteral("true") : QStringLiteral("false"))
        .arg(httpStatus));

    clearReply();
    if (!oldReply.isNull())
    {
        oldReply->abort();
    }

    m_streaming = streamMode;
    m_currentKind = nextKind;
    m_omitChatSearchOptions = nextOmitOptions;
    m_streamAccumulator.reset(nextKind);
    startOpenAIChatSearch(m_currentRequest);
    return true;
}

void WebChatManager::finishReply()
{
    if (m_currentReply.isNull())
    {
        return;
    }

    QPointer<QNetworkReply> reply = m_currentReply;
    WebChatResponse response;
    if (m_streaming)
    {
        response = finishStreamingReply(reply.data());
        if (m_currentReply.isNull() || m_currentReply.data() != reply.data())
        {
            return;
        }
    }
    else
    {
        const QByteArray body = reply->readAll();
        if (m_currentKind == WebProviderKind::OpenAIResponses)
        {
            response = parseOpenAIResponse(reply.data(), body);
        }
        else if (m_currentKind == WebProviderKind::OpenAIChatSearch)
        {
            response = parseOpenAIChatSearchResponse(reply.data(), body);
        }
        else if (m_currentKind == WebProviderKind::DeepSeekWebTools)
        {
            response = parseDeepSeekWebToolsResponse(reply.data(), body);
        }
        else if (m_currentKind == WebProviderKind::GeminiGrounding)
        {
            response = parseGeminiResponse(reply.data(), body);
        }
        else if (m_currentKind == WebProviderKind::AnthropicWebSearch)
        {
            response = parseAnthropicWebSearchResponse(reply.data(), body);
        }
        else
        {
            response = {false, false, {}, QStringLiteral("未知联网 Provider。"), {}, 0};
        }
    }

    if (!response.success && tryFallbackWebRequest(response.httpStatus, response.errorMessage))
    {
        return;
    }

    clearReply();
    invokeCallback(response);
}

WebChatResponse WebChatManager::finishStreamingReply(QNetworkReply *reply)
{
    const QByteArray body = reply->readAll();
    if (!body.isEmpty())
    {
        m_streamRawBody.append(body);
        if (reply->error() == QNetworkReply::NoError)
        {
            m_streamBuffer.append(body);
        }
    }

    if (reply->error() == QNetworkReply::NoError)
    {
        if (!processStreamBuffer() || m_currentReply.isNull())
        {
            return {};
        }
        if (!m_streamBuffer.trimmed().isEmpty())
        {
            m_streamBuffer.append('\n');
            if (!processStreamBuffer() || m_currentReply.isNull())
            {
                return {};
            }
        }
    }

    const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString context = AIDiagnostics::diagnosticContext(m_currentConfig, reply->request().url());
    const QString protocolLabel = WebCapabilityDetector::providerKindName(m_currentKind);

    if (reply->error() != QNetworkReply::NoError)
    {
        if (m_streamAccumulator.isDone() && m_streamAccumulator.hasContent())
        {
            QString tailDelta;
            const WebChatResponse finalized = m_streamAccumulator.finalize(httpStatus, &tailDelta);
            if (!tailDelta.isEmpty() && m_streamCallback)
            {
                m_streamCallback(tailDelta);
            }
            Logger::info(QStringLiteral("Web chat stream completed (after close): %1 kind=%2 httpStatus=%3 responseChars=%4 citations=%5 usedWeb=%6")
                .arg(context, protocolLabel)
                .arg(httpStatus)
                .arg(QString::number(finalized.content.size()))
                .arg(QString::number(finalized.citations.size()))
                .arg(finalized.usedWeb ? QStringLiteral("true") : QStringLiteral("false")));
            return finalized;
        }

        const QString bodyError = AIDiagnostics::errorMessageFromBody(m_streamRawBody);
        Logger::warning(QStringLiteral("Web chat stream network error: %1 kind=%2 qtError=%3 errorString=\"%4\" httpStatus=%5 bodySummary=\"%6\"")
            .arg(context, protocolLabel)
            .arg(static_cast<int>(reply->error()))
            .arg(AIDiagnostics::oneLine(reply->errorString()))
            .arg(httpStatus)
            .arg(AIDiagnostics::responseBodySummary(m_streamRawBody)));
        return {false, false, {}, bodyError.isEmpty() ? reply->errorString() : bodyError, {}, httpStatus};
    }

    if (!m_streamAccumulator.sawSseData())
    {
        WebChatResponse fallback;
        if (m_currentKind == WebProviderKind::OpenAIResponses)
        {
            fallback = parseOpenAIResponse(reply, m_streamRawBody);
        }
        else if (m_currentKind == WebProviderKind::OpenAIChatSearch)
        {
            fallback = parseOpenAIChatSearchResponse(reply, m_streamRawBody);
        }
        else if (m_currentKind == WebProviderKind::DeepSeekWebTools)
        {
            fallback = parseDeepSeekWebToolsResponse(reply, m_streamRawBody);
        }
        else if (m_currentKind == WebProviderKind::GeminiGrounding)
        {
            fallback = parseGeminiResponse(reply, m_streamRawBody);
        }
        else if (m_currentKind == WebProviderKind::AnthropicWebSearch)
        {
            fallback = parseAnthropicWebSearchResponse(reply, m_streamRawBody);
        }
        else
        {
            fallback = {false, false, {}, QStringLiteral("未知联网 Provider。"), {}, httpStatus};
        }

        if (fallback.success && !fallback.content.isEmpty() && m_streamCallback)
        {
            m_streamCallback(fallback.content);
        }
        return fallback;
    }

    QString tailDelta;
    const WebChatResponse response = m_streamAccumulator.finalize(httpStatus, &tailDelta);
    if (!tailDelta.isEmpty() && m_streamCallback)
    {
        m_streamCallback(tailDelta);
    }

    if (response.success)
    {
        Logger::info(QStringLiteral("Web chat stream completed: %1 kind=%2 httpStatus=%3 responseChars=%4 citations=%5 usedWeb=%6")
            .arg(context, protocolLabel)
            .arg(httpStatus)
            .arg(QString::number(response.content.size()))
            .arg(QString::number(response.citations.size()))
            .arg(response.usedWeb ? QStringLiteral("true") : QStringLiteral("false")));
    }
    else
    {
        Logger::warning(QStringLiteral("Web chat stream empty/failed: %1 kind=%2 httpStatus=%3 error=\"%4\" bodySummary=\"%5\"")
            .arg(context, protocolLabel)
            .arg(httpStatus)
            .arg(AIDiagnostics::safeTextSummary(response.errorMessage))
            .arg(AIDiagnostics::responseBodySummary(m_streamRawBody)));
    }
    return response;
}

void WebChatManager::finishWithError(const QString &message, int httpStatus)
{
    if (tryFallbackWebRequest(httpStatus, message))
    {
        return;
    }

    QPointer<QNetworkReply> reply = m_currentReply;
    const QUrl url = reply.isNull() ? QUrl() : reply->request().url();
    Logger::warning(QStringLiteral("Web chat request finished with error: %1 httpStatus=%2 error=\"%3\"")
        .arg(AIDiagnostics::diagnosticContext(m_currentConfig, url))
        .arg(httpStatus)
        .arg(AIDiagnostics::safeTextSummary(message)));

    clearReply();
    if (!reply.isNull())
    {
        reply->abort();
    }

    invokeCallback({false, false, {}, message, {}, httpStatus});
}

void WebChatManager::invokeCallback(const WebChatResponse &response)
{
    m_streamCallback = nullptr;
    m_streaming = false;
    if (!m_callback)
    {
        return;
    }

    const WebChatCallback callback = std::move(m_callback);
    m_callback = nullptr;
    callback(response);
}

void WebChatManager::clearReply()
{
    m_timeoutTimer.stop();
    if (m_readyReadConnection)
    {
        QObject::disconnect(m_readyReadConnection);
        m_readyReadConnection = {};
    }
    if (m_replyFinishedConnection)
    {
        QObject::disconnect(m_replyFinishedConnection);
        m_replyFinishedConnection = {};
    }

    if (!m_currentReply.isNull())
    {
        m_currentReply->deleteLater();
        m_currentReply.clear();
    }
    m_currentKind = WebProviderKind::None;
    m_streaming = false;
    m_streamBuffer.clear();
    m_streamRawBody.clear();
    m_currentSseEvent.clear();
    m_streamAccumulator.reset(WebProviderKind::None);
}

WebChatResponse WebChatManager::parseOpenAIResponse(QNetworkReply *reply, const QByteArray &body) const
{
    return parseProviderResponse(
        m_currentConfig,
        reply,
        body,
        QStringLiteral("OpenAI Responses"),
        &WebProtocolCodec::parseOpenAIResponsesBody);
}

WebChatResponse WebChatManager::parseOpenAIChatSearchResponse(QNetworkReply *reply, const QByteArray &body) const
{
    return parseProviderResponse(
        m_currentConfig,
        reply,
        body,
        QStringLiteral("OpenAI Chat Search"),
        &WebProtocolCodec::parseOpenAIChatSearchBody);
}

WebChatResponse WebChatManager::parseDeepSeekWebToolsResponse(QNetworkReply *reply, const QByteArray &body) const
{
    return parseProviderResponse(
        m_currentConfig,
        reply,
        body,
        QStringLiteral("DeepSeek Web Tools"),
        &WebProtocolCodec::parseDeepSeekWebToolsBody);
}

WebChatResponse WebChatManager::parseGeminiResponse(QNetworkReply *reply, const QByteArray &body) const
{
    return parseProviderResponse(
        m_currentConfig,
        reply,
        body,
        QStringLiteral("Gemini"),
        &WebProtocolCodec::parseGeminiGroundingBody);
}

WebChatResponse WebChatManager::parseAnthropicWebSearchResponse(QNetworkReply *reply, const QByteArray &body) const
{
    return parseProviderResponse(
        m_currentConfig,
        reply,
        body,
        QStringLiteral("Anthropic Web Search"),
        &WebProtocolCodec::parseAnthropicWebSearchBody);
}
