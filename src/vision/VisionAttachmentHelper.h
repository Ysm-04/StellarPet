#pragma once

#include "../ai/LLMTypes.h"

#include <QImage>
#include <QPixmap>
#include <QSize>
#include <QString>
#include <QVector>

class QMimeData;

namespace VisionAttachmentHelper
{
inline constexpr int MaxAttachmentsPerMessage = 3;
inline constexpr int MaxImageLongEdgePx = 1600;
inline constexpr int JpegQuality = 85;

bool isSupportedImageFile(const QString &filePath);

bool fromImage(
    const QImage &image,
    const QString &suggestedName,
    ChatAttachment *outAttachment,
    QString *errorMessage = nullptr);

bool fromImageFile(
    const QString &filePath,
    ChatAttachment *outAttachment,
    QString *errorMessage = nullptr);

QVector<ChatAttachment> extractFromMimeData(
    const QMimeData *mimeData,
    int maxCount,
    QString *warningOut = nullptr);

QPixmap makeThumbnailPixmap(
    const ChatAttachment &attachment,
    const QSize &logicalSize,
    qreal dpr = 1.0);
}
