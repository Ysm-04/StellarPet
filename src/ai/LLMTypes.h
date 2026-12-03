#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QSize>
#include <QString>
#include <QVector>

enum class ChatAttachmentKind
{
    Image,
    TextFile // 保留字段
};

struct ChatAttachment
{
    ChatAttachmentKind kind = ChatAttachmentKind::Image;
    QString name;
    QString mimeType;
    QByteArray data;      // 仅内存保留近 5 轮（最多 4 张），落盘时剥离
    QSize pixelSize;
    QString textContent;  // 保留字段

    bool isValidImage() const
    {
        return kind == ChatAttachmentKind::Image && !data.isEmpty() && !mimeType.trimmed().isEmpty();
    }
};

struct ChatMessage
{
    QString role;
    QString content;
    QDateTime timestamp;
    QString provider;
    QString model;
    QString characterId;
    QVector<ChatAttachment> attachments = {};
};

struct ChatRequest
{
    QVector<ChatMessage> messages;
};

struct ChatResponse
{
    bool success = false;
    QString content;
    QString errorMessage;
    int httpStatus = 0;
};
