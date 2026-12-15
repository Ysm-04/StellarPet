#pragma once

#include "LLMProvider.h"
#include "../config/AIConfig.h"
#include "../web/WebProtocolCodec.h"

#include <QByteArray>
#include <QJsonObject>
#include <QMetaObject>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QTimer>
#include <QUrl>

class QNetworkReply;

class AnthropicMessagesProvider : public LLMProvider
{
public:
    explicit AnthropicMessagesProvider(const AIConfig &config);
    ~AnthropicMessagesProvider() override;

    bool isBusy() const override;
    void sendChatRequest(const ChatRequest &request, ResponseCallback callback) override;
    void sendStreamingChatRequest(
        const ChatRequest &request,
        StreamCallback streamCallback,
        ResponseCallback callback) override;
    void cancel() override;

    static ChatResponse parseResponseBody(const QByteArray &body, int httpStatus, QString *jsonParseError = nullptr);

private:
    QUrl requestUrl() const;
    ChatResponse parseResponse(QNetworkReply *reply, const QByteArray &body) const;
    void sendChatRequestInternal(
        const ChatRequest &request,
        bool stream,
        StreamCallback streamCallback,
        ResponseCallback callback);
    void handleStreamReadyRead();
    void processStreamBuffer();
    bool handleStreamPayload(const QByteArray &payload);
    ChatResponse finishStreamingResponse(QNetworkReply *reply, const QByteArray &body);
    void finishWithError(const QString &message, int httpStatus = 0);
    void clearReply();

    AIConfig m_config;
    QNetworkAccessManager m_networkManager;
    QPointer<QNetworkReply> m_currentReply;
    QMetaObject::Connection m_replyFinishedConnection;
    QMetaObject::Connection m_readyReadConnection;
    QTimer m_timeoutTimer;
    ResponseCallback m_callback;
    StreamCallback m_streamCallback;
    WebProtocolCodec::LeadingThinkStreamFilter m_thinkFilter;
    QByteArray m_streamBuffer;
    QByteArray m_streamRawBody;
    QByteArray m_currentSseEvent;
    QString m_streamedContent;
    QString m_streamStopReason;
    bool m_streaming = false;
    bool m_streamDone = false;
    bool m_sawSseData = false;
};
