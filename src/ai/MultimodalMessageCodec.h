#pragma once

#include "LLMTypes.h"
#include "../config/AIConfig.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QUrl>
#include <QVector>

namespace MultimodalMessageCodec
{
QVector<ChatAttachment> validImageAttachments(const ChatMessage &message);
QVector<ChatAttachment> validImageAttachments(const QVector<ChatAttachment> &attachments);
bool hasImageAttachments(const ChatMessage &message);
bool requestHasImageAttachments(const ChatRequest &request);

QString attachmentSummaryPrefix(const QVector<ChatAttachment> &attachments);
QString decorateHistoryUserContent(const QString &userText, const QVector<ChatAttachment> &attachments);
QString defaultImagePrompt();
QString stripLeadingThinkBlocks(QString text);
bool modelSupportsSamplingTemperature(const QString &model);
bool isTemperatureUnsupportedError(int httpStatus, const QString &errorMessage);
void markModelTemperatureUnsupported(const QString &model);
double effectiveSamplingTemperature(const AIConfig &config);

QJsonValue buildOpenAIChatContent(const ChatMessage &message);
QJsonValue buildOpenAIResponsesContent(const ChatMessage &message);
QJsonArray buildGeminiParts(const ChatMessage &message);
QJsonValue buildAnthropicContent(const ChatMessage &message);
QJsonObject buildAnthropicMessagesPayload(const ChatRequest &request, const AIConfig &config, bool stream);
QUrl buildAnthropicMessagesUrl(const AIConfig &config);

bool isKnownTextOnlyVisionTarget(
    const AIConfig &config,
    bool isDeepSeekWebTools,
    QString *userHintOut = nullptr);

bool isVisionUnsupportedError(int httpStatus, const QString &errorMessage);

QString appendVisionUnsupportedHintIfRelevant(
    int httpStatus,
    const QString &errorMessage,
    const AIConfig &config);
}
