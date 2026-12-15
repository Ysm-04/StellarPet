#pragma once

#include "../ai/LLMTypes.h"
#include "../config/AIConfig.h"
#include "WebChatTypes.h"

#include <QByteArray>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QUrl>
#include <QVector>

namespace WebProtocolCodec
{
class LeadingThinkStreamFilter
{
public:
    void reset();
    QString feed(const QString &chunk);
    QString flush();

private:
    enum class State
    {
        InspectingStart,
        InsideThinkBlock,
        Passthrough
    };

    State m_state = State::InspectingStart;
    QString m_pending;
    bool m_strippedAny = false;
};

class WebStreamAccumulator
{
public:
    void reset(WebProviderKind kind);

    bool sawSseData() const;
    bool isDone() const;
    bool hasContent() const;

    bool feedSseEvent(
        const QByteArray &eventType,
        const QByteArray &dataPayload,
        QString *textDeltaOut = nullptr,
        QString *errorMessageOut = nullptr);

    WebChatResponse finalize(int httpStatus, QString *tailDeltaOut = nullptr);

private:
    WebProviderKind m_kind = WebProviderKind::None;
    LeadingThinkStreamFilter m_thinkFilter;
    QString m_content;
    QVector<WebCitation> m_citations;
    QSet<QString> m_seenUrls;
    QString m_blockReason;
    bool m_usedWeb = false;
    bool m_sawSseData = false;
    bool m_done = false;
    bool m_hitTokenLimit = false;
};

QUrl buildOpenAIResponsesUrl(const AIConfig &config);
QUrl buildOpenAIChatUrl(const AIConfig &config);
QUrl buildGeminiGroundingUrl(const AIConfig &config, bool stream = false);
QUrl buildAnthropicWebSearchUrl(const AIConfig &config);

QJsonObject buildOpenAIResponsesPayload(const ChatRequest &request, const AIConfig &config, bool stream = false);
QJsonObject buildOpenAIChatSearchPayload(
    const ChatRequest &request,
    const AIConfig &config,
    bool stream = false,
    bool includeWebSearchOptions = true);
QJsonObject buildDeepSeekWebToolsPayload(const ChatRequest &request, const AIConfig &config, bool stream = false);
QJsonObject buildGeminiGroundingPayload(const ChatRequest &request, const AIConfig &config);
QJsonObject buildAnthropicWebSearchPayload(const ChatRequest &request, const AIConfig &config, bool stream = false);

bool hasExplicitOfflineDisclaimer(const QString &text);

WebChatResponse parseOpenAIResponsesBody(const QByteArray &body, int httpStatus, QString *jsonParseError = nullptr);
WebChatResponse parseOpenAIChatSearchBody(const QByteArray &body, int httpStatus, QString *jsonParseError = nullptr);
WebChatResponse parseDeepSeekWebToolsBody(const QByteArray &body, int httpStatus, QString *jsonParseError = nullptr);
WebChatResponse parseGeminiGroundingBody(const QByteArray &body, int httpStatus, QString *jsonParseError = nullptr);
WebChatResponse parseAnthropicWebSearchBody(const QByteArray &body, int httpStatus, QString *jsonParseError = nullptr);
}
