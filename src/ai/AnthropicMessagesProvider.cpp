#include "AnthropicMessagesProvider.h"

#include "AIDiagnostics.h"
#include "MultimodalMessageCodec.h"
#include "../util/Logger.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkReply>
#include <QNetworkRequest>

#include <utility>

namespace
{
QString extractAnthropicText(const QJsonObject &root)
{
    const QJsonArray content = root.value(QStringLiteral("content")).toArray();
    QString result;
    for (const QJsonValue &partValue : content)
    {
        if (!partValue.isObject())
        {
            continue;
        }
        const QJsonObject part = partValue.toObject();
        if (part.value(QStringLiteral("type")).toString() != QStringLiteral("text"))
        {
            continue;
        }
        const QString text = part.value(QStringLiteral("text")).toString();
        if (!text.isEmpty())
        {
            result += text;
        }
    }
    return MultimodalMessageCodec::stripLeadingThinkBlocks(result);
}

QString anthropicEmptyReason(const QString &stopReason)
{
    const QString trimmed = stopReason.trimmed();
    if (trimmed == QStringLiteral("max_tokens"))
    {
        return QStringLiteral("AI 思考或输出耗尽了 Max Tokens，未生成正文。请在「设置 → AI 配置」中调大 Max Tokens（建议 8192）。");
    }
    if (!trimmed.isEmpty())
    {
        return QStringLiteral("Anthropic response content is empty (stop_reason=%1).").arg(trimmed);
    }
    return QStringLiteral("Anthropic response content is empty.");
}
}

AnthropicMessagesProvider::AnthropicMessagesProvider(const AIConfig &config)
    : m_config(config)
{
    m_timeoutTimer.setSingleShot(true);
    QObject::connect(&m_timeoutTimer, &QTimer::timeout, [this]() {
        finishWithError(QStringLiteral("AI request timed out."));
    });
}

AnthropicMessagesProvider::~AnthropicMessagesProvider()
{
    cancel();
}

bool AnthropicMessagesProvider::isBusy() const
{
    return !m_currentReply.isNull();
}

void AnthropicMessagesProvider::sendChatRequest(const ChatRequest &request, ResponseCallback callback)
{
    sendChatRequestInternal(request, false, nullptr, std::move(callback));
}

void AnthropicMessagesProvider::sendStreamingChatRequest(
    const ChatRequest &request,
    StreamCallback streamCallback,
    ResponseCallback callback)
{
    sendChatRequestInternal(request, true, std::move(streamCallback), std::move(callback));
}

void AnthropicMessagesProvider::sendChatRequestInternal(
    const ChatRequest &request,
    bool stream,
    StreamCallback streamCallback,
    ResponseCallback callback)
{
    if (isBusy())
    {
        if (callback)
        {
            callback({false, {}, QStringLiteral("AI request is already running."), 0});
        }
        return;
    }

    if (m_config.baseUrl.trimmed().isEmpty())
    {
        if (callback)
        {
            callback({false, {}, QStringLiteral("Base URL is empty."), 0});
        }
        return;
    }

    if (m_config.model.trimmed().isEmpty())
    {
        if (callback)
        {
            callback({false, {}, QStringLiteral("Model is empty."), 0});
        }
        return;
    }

    if (m_config.apiKey.trimmed().isEmpty())
    {
        if (callback)
        {
            callback({false, {}, QStringLiteral("API Key is empty."), 0});
        }
        return;
    }

    m_callback = std::move(callback);
    m_streamCallback = std::move(streamCallback);
    m_streaming = stream;
    m_streamDone = false;
    m_sawSseData = false;
    m_thinkFilter.reset();
    m_streamBuffer.clear();
    m_streamRawBody.clear();
    m_currentSseEvent.clear();
    m_streamedContent.clear();
    m_streamStopReason.clear();

    const QUrl url = requestUrl();
    QNetworkRequest networkRequest(url);
    networkRequest.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    networkRequest.setRawHeader("x-api-key", m_config.apiKey.toUtf8());
    networkRequest.setRawHeader("anthropic-version", "2023-06-01");
    if (stream)
    {
        networkRequest.setRawHeader("Accept", "text/event-stream");
    }

    const QJsonDocument document(MultimodalMessageCodec::buildAnthropicMessagesPayload(request, m_config, stream));
    const QByteArray payload = document.toJson(QJsonDocument::Compact);
    Logger::info(QStringLiteral("AI request started: %1 stream=%2 messageCount=%3 payloadBytes=%4")
        .arg(AIDiagnostics::diagnosticContext(m_config, url))
        .arg(stream ? QStringLiteral("true") : QStringLiteral("false"))
        .arg(QString::number(request.messages.size()))
        .arg(QString::number(payload.size())));

    m_currentReply = m_networkManager.post(networkRequest, payload);
    if (stream)
    {
        m_readyReadConnection = QObject::connect(m_currentReply, &QNetworkReply::readyRead, [this]() {
            handleStreamReadyRead();
        });
    }

    m_replyFinishedConnection = QObject::connect(m_currentReply, &QNetworkReply::finished, [this]() {
        if (m_currentReply.isNull())
        {
            return;
        }

        QNetworkReply *reply = m_currentReply;
        const QByteArray body = reply->readAll();
        ChatResponse response;
        if (m_streaming)
        {
            if (!body.isEmpty())
            {
                m_streamRawBody.append(body);
            }
            if (reply->error() == QNetworkReply::NoError && !body.isEmpty())
            {
                m_streamBuffer.append(body);
                processStreamBuffer();
                if (m_currentReply.isNull())
                {
                    return;
                }
            }
            if (reply->error() == QNetworkReply::NoError && !m_streamBuffer.isEmpty())
            {
                m_streamBuffer.append('\n');
                processStreamBuffer();
                if (m_currentReply.isNull())
                {
                    return;
                }
            }
            response = finishStreamingResponse(reply, body);
        }
        else
        {
            response = parseResponse(reply, body);
        }
        clearReply();

        if (m_callback)
        {
            const ResponseCallback callback = std::move(m_callback);
            m_callback = nullptr;
            callback(response);
        }
    });

    m_timeoutTimer.start(m_config.timeoutMs);
}

void AnthropicMessagesProvider::cancel()
{
    m_callback = nullptr;
    QPointer<QNetworkReply> reply = m_currentReply;
    if (!reply.isNull())
    {
        Logger::info(QStringLiteral("AI request canceled: %1")
            .arg(AIDiagnostics::diagnosticContext(m_config, reply->request().url())));
    }
    clearReply();

    if (!reply.isNull())
    {
        reply->abort();
    }
}

QUrl AnthropicMessagesProvider::requestUrl() const
{
    return MultimodalMessageCodec::buildAnthropicMessagesUrl(m_config);
}

ChatResponse AnthropicMessagesProvider::parseResponseBody(
    const QByteArray &body,
    int httpStatus,
    QString *jsonParseError)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
    {
        if (jsonParseError != nullptr)
        {
            *jsonParseError = parseError.errorString();
        }
        return {false, {}, QStringLiteral("AI response is not valid JSON."), httpStatus};
    }

    const QJsonObject root = document.object();
    if (AIDiagnostics::hasErrorPayload(root))
    {
        const QString bodyError = AIDiagnostics::errorMessageFromBody(body);
        return {false, {}, bodyError.isEmpty() ? QStringLiteral("AI response returned an error.") : bodyError, httpStatus};
    }

    const QString content = extractAnthropicText(root);
    if (content.trimmed().isEmpty())
    {
        return {false, {}, anthropicEmptyReason(root.value(QStringLiteral("stop_reason")).toString()), httpStatus};
    }

    return {true, content, {}, httpStatus};
}

ChatResponse AnthropicMessagesProvider::parseResponse(QNetworkReply *reply, const QByteArray &body) const
{
    const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply->error() != QNetworkReply::NoError)
    {
        const QString bodyError = AIDiagnostics::errorMessageFromBody(body);
        Logger::warning(QStringLiteral("AI request network error: %1 qtError=%2 errorString=\"%3\" httpStatus=%4 bodySummary=\"%5\"")
            .arg(AIDiagnostics::diagnosticContext(m_config, reply->request().url()))
            .arg(static_cast<int>(reply->error()))
            .arg(AIDiagnostics::oneLine(reply->errorString()))
            .arg(httpStatus)
            .arg(AIDiagnostics::responseBodySummary(body)));

        return {false, {}, bodyError.isEmpty() ? reply->errorString() : bodyError, httpStatus};
    }

    QString jsonParseError;
    const ChatResponse response = parseResponseBody(body, httpStatus, &jsonParseError);
    if (!jsonParseError.isEmpty())
    {
        Logger::warning(QStringLiteral("AI response JSON parse failed: %1 httpStatus=%2 parseError=\"%3\" bodySummary=\"%4\"")
            .arg(AIDiagnostics::diagnosticContext(m_config, reply->request().url()))
            .arg(httpStatus)
            .arg(AIDiagnostics::oneLine(jsonParseError))
            .arg(AIDiagnostics::responseBodySummary(body)));
        return response;
    }

    if (!response.success)
    {
        Logger::warning(QStringLiteral("AI response returned error or empty content: %1 httpStatus=%2 reason=\"%3\"")
            .arg(AIDiagnostics::diagnosticContext(m_config, reply->request().url()))
            .arg(httpStatus)
            .arg(AIDiagnostics::safeTextSummary(response.errorMessage)));
        return response;
    }

    Logger::info(QStringLiteral("AI request completed: %1 httpStatus=%2 responseChars=%3 responseBytes=%4")
        .arg(AIDiagnostics::diagnosticContext(m_config, reply->request().url()))
        .arg(httpStatus)
        .arg(QString::number(response.content.size()))
        .arg(QString::number(body.size())));
    return response;
}

void AnthropicMessagesProvider::handleStreamReadyRead()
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

    m_timeoutTimer.start(m_config.timeoutMs);
    m_streamRawBody.append(chunk);
    m_streamBuffer.append(chunk);
    processStreamBuffer();
}

void AnthropicMessagesProvider::processStreamBuffer()
{
    while (true)
    {
        const int lineEnd = m_streamBuffer.indexOf('\n');
        if (lineEnd < 0)
        {
            return;
        }

        QByteArray line = m_streamBuffer.left(lineEnd);
        m_streamBuffer.remove(0, lineEnd + 1);
        line = line.trimmed();
        if (line.isEmpty())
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

        const QByteArray payload = line.mid(5).trimmed();
        if (!handleStreamPayload(payload))
        {
            return;
        }
    }
}

bool AnthropicMessagesProvider::handleStreamPayload(const QByteArray &payload)
{
    m_sawSseData = true;
    if (payload == "[DONE]")
    {
        m_streamDone = true;
        return true;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(payload, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
    {
        Logger::warning(QStringLiteral("AI stream chunk JSON parse failed: %1 parseError=\"%2\" chunkBytes=%3")
            .arg(AIDiagnostics::diagnosticContext(m_config, requestUrl()))
            .arg(AIDiagnostics::oneLine(parseError.errorString()))
            .arg(QString::number(payload.size())));
        return true;
    }

    const QJsonObject root = document.object();
    const QString eventType = root.value(QStringLiteral("type")).toString(QString::fromUtf8(m_currentSseEvent));
    if (eventType == QStringLiteral("error") || AIDiagnostics::hasErrorPayload(root))
    {
        const QString bodyError = AIDiagnostics::errorMessageFromBody(payload);
        finishWithError(bodyError.isEmpty() ? QStringLiteral("AI stream returned an error.") : bodyError);
        return false;
    }

    if (eventType == QStringLiteral("content_block_delta"))
    {
        const QJsonObject delta = root.value(QStringLiteral("delta")).toObject();
        if (delta.value(QStringLiteral("type")).toString() == QStringLiteral("text_delta"))
        {
            const QString rawDelta = delta.value(QStringLiteral("text")).toString();
            if (!rawDelta.isEmpty())
            {
                const QString filtered = m_thinkFilter.feed(rawDelta);
                if (!filtered.isEmpty())
                {
                    m_streamedContent += filtered;
                    if (m_streamCallback)
                    {
                        m_streamCallback(filtered);
                        if (m_currentReply.isNull())
                        {
                            return false;
                        }
                    }
                }
            }
        }
        return true;
    }

    if (eventType == QStringLiteral("message_delta"))
    {
        const QString stopReason = root.value(QStringLiteral("delta"))
            .toObject()
            .value(QStringLiteral("stop_reason"))
            .toString()
            .trimmed();
        if (!stopReason.isEmpty())
        {
            m_streamStopReason = stopReason;
        }
        return true;
    }

    if (eventType == QStringLiteral("message_stop"))
    {
        m_streamDone = true;
        return true;
    }

    return true;
}

ChatResponse AnthropicMessagesProvider::finishStreamingResponse(QNetworkReply *reply, const QByteArray &body)
{
    Q_UNUSED(body);
    const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

    if (reply->error() != QNetworkReply::NoError)
    {
        const QString tail = m_thinkFilter.flush();
        if (!tail.isEmpty())
        {
            m_streamedContent += tail;
            if (m_streamCallback)
            {
                m_streamCallback(tail);
            }
        }

        const QString cleanStreamed = MultimodalMessageCodec::stripLeadingThinkBlocks(m_streamedContent);
        if (m_streamDone && !cleanStreamed.trimmed().isEmpty())
        {
            return {true, cleanStreamed, {}, httpStatus};
        }

        const QString bodyError = AIDiagnostics::errorMessageFromBody(m_streamRawBody);
        Logger::warning(QStringLiteral("AI stream network error: %1 qtError=%2 errorString=\"%3\" httpStatus=%4 bodySummary=\"%5\"")
            .arg(AIDiagnostics::diagnosticContext(m_config, reply->request().url()))
            .arg(static_cast<int>(reply->error()))
            .arg(AIDiagnostics::oneLine(reply->errorString()))
            .arg(httpStatus)
            .arg(AIDiagnostics::responseBodySummary(m_streamRawBody)));
        return {false, {}, bodyError.isEmpty() ? reply->errorString() : bodyError, httpStatus};
    }

    if (!m_sawSseData)
    {
        const ChatResponse fallback = parseResponse(reply, m_streamRawBody);
        if (fallback.success && !fallback.content.isEmpty() && m_streamCallback)
        {
            m_streamCallback(fallback.content);
        }
        return fallback;
    }

    const QString tail = m_thinkFilter.flush();
    if (!tail.isEmpty())
    {
        m_streamedContent += tail;
        if (m_streamCallback)
        {
            m_streamCallback(tail);
        }
    }

    const QString cleanContent = MultimodalMessageCodec::stripLeadingThinkBlocks(m_streamedContent);
    if (cleanContent.trimmed().isEmpty())
    {
        const QString reason = anthropicEmptyReason(m_streamStopReason);
        Logger::warning(QStringLiteral("AI stream response content is empty: %1 httpStatus=%2 reason=\"%3\"")
            .arg(AIDiagnostics::diagnosticContext(m_config, reply->request().url()))
            .arg(httpStatus)
            .arg(AIDiagnostics::safeTextSummary(reason)));
        return {false, {}, reason, httpStatus};
    }

    Logger::info(QStringLiteral("AI stream completed: %1 httpStatus=%2 responseChars=%3 responseBytes=%4")
        .arg(AIDiagnostics::diagnosticContext(m_config, reply->request().url()))
        .arg(httpStatus)
        .arg(QString::number(cleanContent.size()))
        .arg(QString::number(m_streamRawBody.size())));
    return {true, cleanContent, {}, httpStatus};
}

void AnthropicMessagesProvider::finishWithError(const QString &message, int httpStatus)
{
    QPointer<QNetworkReply> reply = m_currentReply;
    const QUrl url = reply.isNull() ? QUrl() : reply->request().url();
    Logger::warning(QStringLiteral("AI request finished with error: %1 httpStatus=%2 error=\"%3\"")
        .arg(AIDiagnostics::diagnosticContext(m_config, url))
        .arg(httpStatus)
        .arg(AIDiagnostics::safeTextSummary(message)));

    clearReply();
    if (!reply.isNull())
    {
        reply->abort();
    }

    if (m_callback)
    {
        const ResponseCallback callback = std::move(m_callback);
        m_callback = nullptr;
        callback({false, {}, message, httpStatus});
    }
}

void AnthropicMessagesProvider::clearReply()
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
    m_streamCallback = nullptr;
    m_streaming = false;
    m_streamDone = false;
    m_sawSseData = false;
    m_thinkFilter.reset();
    m_streamBuffer.clear();
    m_streamRawBody.clear();
    m_currentSseEvent.clear();
    m_streamedContent.clear();
    m_streamStopReason.clear();
}
