#include "VisionAttachmentHelper.h"

#include <QBuffer>
#include <QFileInfo>
#include <QImageReader>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QSet>
#include <QStringList>
#include <QUrl>
#include <QtGlobal>

namespace
{
bool imageHasEffectiveAlpha(const QImage &image)
{
    if (!image.hasAlphaChannel())
    {
        return false;
    }

    const QImage rgba = image.format() == QImage::Format_ARGB32
        ? image
        : image.convertToFormat(QImage::Format_ARGB32);
    const int width = rgba.width();
    const int height = rgba.height();
    const int stepY = qMax(1, height / 64);
    const int stepX = qMax(1, width / 64);

    for (int y = 0; y < height; y += stepY)
    {
        const QRgb *line = reinterpret_cast<const QRgb *>(rgba.constScanLine(y));
        for (int x = 0; x < width; x += stepX)
        {
            if (qAlpha(line[x]) < 250)
            {
                return true;
            }
        }
    }
    return false;
}

QSet<QString> supportedImageExtensions()
{
    return {
        QStringLiteral("png"),
        QStringLiteral("jpg"),
        QStringLiteral("jpeg"),
        QStringLiteral("webp"),
        QStringLiteral("bmp"),
    };
}
}

namespace VisionAttachmentHelper
{
bool isSupportedImageFile(const QString &filePath)
{
    const QFileInfo info(filePath);
    if (!info.exists() || !info.isFile())
    {
        return false;
    }

    const QString suffix = info.suffix().trimmed().toLower();
    return supportedImageExtensions().contains(suffix);
}

bool fromImage(
    const QImage &image,
    const QString &suggestedName,
    ChatAttachment *outAttachment,
    QString *errorMessage)
{
    if (outAttachment == nullptr)
    {
        return false;
    }

    if (image.isNull() || image.width() <= 0 || image.height() <= 0)
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("图片内容为空或无法解码。");
        }
        return false;
    }

    QImage scaled = image;
    const int longEdge = qMax(scaled.width(), scaled.height());
    if (longEdge > MaxImageLongEdgePx)
    {
        scaled = scaled.scaled(
            MaxImageLongEdgePx,
            MaxImageLongEdgePx,
            Qt::KeepAspectRatio,
            Qt::SmoothTransformation);
    }

    const bool keepPng = imageHasEffectiveAlpha(scaled);
    QByteArray encoded;
    QBuffer buffer(&encoded);
    buffer.open(QIODevice::WriteOnly);

    QString mimeType;
    if (keepPng)
    {
        if (!scaled.save(&buffer, "PNG"))
        {
            if (errorMessage != nullptr)
            {
                *errorMessage = QStringLiteral("PNG 图片编码失败。");
            }
            return false;
        }
        mimeType = QStringLiteral("image/png");
    }
    else
    {
        const QImage rgb = scaled.format() == QImage::Format_RGB32 || scaled.format() == QImage::Format_RGB888
            ? scaled
            : scaled.convertToFormat(QImage::Format_RGB888);
        if (!rgb.save(&buffer, "JPEG", JpegQuality))
        {
            if (errorMessage != nullptr)
            {
                *errorMessage = QStringLiteral("JPEG 图片编码失败。");
            }
            return false;
        }
        mimeType = QStringLiteral("image/jpeg");
    }

    ChatAttachment attachment;
    attachment.kind = ChatAttachmentKind::Image;
    attachment.name = suggestedName.trimmed().isEmpty() ? QStringLiteral("screenshot") : suggestedName.trimmed();
    attachment.mimeType = mimeType;
    attachment.data = encoded;
    attachment.pixelSize = scaled.size();
    *outAttachment = attachment;
    return true;
}

bool fromImageFile(
    const QString &filePath,
    ChatAttachment *outAttachment,
    QString *errorMessage)
{
    const QFileInfo info(filePath);
    if (!info.exists() || !info.isFile())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("图片文件不存在。");
        }
        return false;
    }

    if (!isSupportedImageFile(filePath))
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("暂不支持该文件格式，当前仅支持图片（PNG/JPG/WebP/BMP）。");
        }
        return false;
    }

    QImageReader reader(filePath);
    reader.setAutoTransform(true);
    const QImage image = reader.read();
    if (image.isNull())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = reader.errorString().trimmed().isEmpty()
                ? QStringLiteral("无法读取图片文件。")
                : reader.errorString().trimmed();
        }
        return false;
    }

    return fromImage(image, info.fileName(), outAttachment, errorMessage);
}

QVector<ChatAttachment> extractFromMimeData(
    const QMimeData *mimeData,
    int maxCount,
    QString *warningOut)
{
    QVector<ChatAttachment> results;
    if (mimeData == nullptr || maxCount <= 0)
    {
        return results;
    }

    QStringList warnings;
    if (mimeData->hasUrls())
    {
        const QList<QUrl> urls = mimeData->urls();
        for (const QUrl &url : urls)
        {
            if (!url.isLocalFile())
            {
                continue;
            }

            if (results.size() >= maxCount)
            {
                warnings.append(QStringLiteral("单次最多附带 %1 张图片，已忽略多余文件。").arg(MaxAttachmentsPerMessage));
                break;
            }

            const QString localFile = url.toLocalFile();
            if (!isSupportedImageFile(localFile))
            {
                warnings.append(QStringLiteral("暂不支持该文件格式，当前仅支持图片（PNG/JPG/WebP/BMP）。"));
                continue;
            }

            ChatAttachment attachment;
            QString error;
            if (fromImageFile(localFile, &attachment, &error))
            {
                results.append(attachment);
            }
            else if (!error.isEmpty())
            {
                warnings.append(error);
            }
        }
    }

    if (results.isEmpty() && mimeData->hasImage())
    {
        const QImage image = qvariant_cast<QImage>(mimeData->imageData());
        if (!image.isNull())
        {
            ChatAttachment attachment;
            QString error;
            if (fromImage(image, QStringLiteral("clipboard"), &attachment, &error))
            {
                results.append(attachment);
            }
            else if (!error.isEmpty())
            {
                warnings.append(error);
            }
        }
    }

    if (warningOut != nullptr && !warnings.isEmpty())
    {
        *warningOut = warnings.first();
    }
    return results;
}

QPixmap makeThumbnailPixmap(
    const ChatAttachment &attachment,
    const QSize &logicalSize,
    qreal dpr)
{
    if (!attachment.isValidImage() || !logicalSize.isValid() || logicalSize.width() <= 0 || logicalSize.height() <= 0)
    {
        return {};
    }

    QImage source;
    if (!source.loadFromData(attachment.data))
    {
        return {};
    }

    const qreal effectiveDpr = qMax<qreal>(1.0, dpr);
    const QSize targetPx(
        qRound(logicalSize.width() * effectiveDpr),
        qRound(logicalSize.height() * effectiveDpr));

    const QImage scaled = source.scaled(
        targetPx,
        Qt::KeepAspectRatioByExpanding,
        Qt::SmoothTransformation);
    const int offsetX = qMax(0, (scaled.width() - targetPx.width()) / 2);
    const int offsetY = qMax(0, (scaled.height() - targetPx.height()) / 2);
    const QImage cropped = scaled.copy(offsetX, offsetY, targetPx.width(), targetPx.height());

    QImage rounded(targetPx, QImage::Format_ARGB32_Premultiplied);
    rounded.fill(Qt::transparent);

    QPainter painter(&rounded);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath clipPath;
    const qreal radius = 6.0 * effectiveDpr;
    clipPath.addRoundedRect(QRectF(0, 0, targetPx.width(), targetPx.height()), radius, radius);
    painter.setClipPath(clipPath);
    painter.drawImage(0, 0, cropped);
    painter.end();

    QPixmap pixmap = QPixmap::fromImage(rounded);
    pixmap.setDevicePixelRatio(effectiveDpr);
    return pixmap;
}
}
