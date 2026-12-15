#pragma once

#include "WebChatTypes.h"
#include "WebProtocolCodec.h"

#include <QByteArray>
#include <QMetaObject>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QTimer>
#include <QUrl>

#include <functional>

class QNetworkReply;

class WebChatManager
{
public:
    using StreamCallback = std::function<void(const QString &)>;
    using WebChatCallback = std::function<void(const WebChatResponse &)>;

    WebChatManager();
    ~WebChatManager();

    bool isBusy() const;
    void sendWebChat(const WebChatRequest &request, WebChatCallback callback);
    void sendStreamingWebChat(
        const WebChatRequest &request,
        StreamCallback streamCallback,
        WebChatCallback callback);
    void cancel();

private:
    void sendWebChatInternal(
        const WebChatRequest &request,
        bool stream,
        StreamCallback streamCallback,
        WebChatCallback callback);
    void startOpenAIResponses(const WebChatRequest &request);
    void startOpenAIChatSearch(const WebChatRequest &request);
    void startDeepSeekWebTools(const WebChatRequest &request);
    void startGeminiGrounding(const WebChatRequest &request);
    void startAnthropicWebSearch(const WebChatRequest &request);
    bool tryFallbackWebRequest(int httpStatus, const QString &errorMessage);
    void startRequest(const QUrl &url, const QByteArray &payload, int messageCount, const QByteArray &authorizationHeader = {});
    void handleStreamReadyRead();
    bool processStreamBuffer();
    void finishReply();
    WebChatResponse finishStreamingReply(QNetworkReply *reply);
    void finishWithError(const QString &message, int httpStatus = 0);
    void invokeCallback(const WebChatResponse &response);
    void clearReply();

    WebChatResponse parseOpenAIResponse(QNetworkReply *reply, const QByteArray &body) const;
    WebChatResponse parseOpenAIChatSearchResponse(QNetworkReply *reply, const QByteArray &body) const;
    WebChatResponse parseDeepSeekWebToolsResponse(QNetworkReply *reply, const QByteArray &body) const;
    WebChatResponse parseGeminiResponse(QNetworkReply *reply, const QByteArray &body) const;
    WebChatResponse parseAnthropicWebSearchResponse(QNetworkReply *reply, const QByteArray &body) const;

    QNetworkAccessManager m_networkManager;
    QPointer<QNetworkReply> m_currentReply;
    QMetaObject::Connection m_readyReadConnection;
    QMetaObject::Connection m_replyFinishedConnection;
    QTimer m_timeoutTimer;
    StreamCallback m_streamCallback;
    WebChatCallback m_callback;
    WebProviderKind m_currentKind = WebProviderKind::None;
    AIConfig m_currentConfig;
    WebChatRequest m_currentRequest;
    WebProtocolCodec::WebStreamAccumulator m_streamAccumulator;
    QByteArray m_streamBuffer;
    QByteArray m_streamRawBody;
    QByteArray m_currentSseEvent;
    bool m_streaming = false;
    bool m_autoNegotiated = false;
    bool m_responsesFallbackAttempted = false;
    bool m_chatOptionsFallbackAttempted = false;
    bool m_omitChatSearchOptions = false;
};
