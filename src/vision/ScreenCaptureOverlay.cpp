#include "ScreenCaptureOverlay.h"

#include <QColor>
#include <QFont>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QPen>
#include <QScreen>
#include <QtGlobal>

#include <utility>

namespace
{
constexpr int MinSelectionSidePx = 8;
}

ScreenCaptureOverlay::ScreenCaptureOverlay(
    QScreen *screen,
    const QPixmap &screenPixmap,
    CaptureCallback onCaptured,
    CancelCallback onCanceled,
    QWidget *parent)
    : QWidget(parent)
    , m_screenPixmap(screenPixmap)
    , m_onCaptured(std::move(onCaptured))
    , m_onCanceled(std::move(onCanceled))
{
    setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_DeleteOnClose, false);
    setMouseTracking(true);
    setCursor(Qt::CrossCursor);
    setFocusPolicy(Qt::StrongFocus);

    if (screen != nullptr)
    {
        setGeometry(screen->geometry());
    }
}

void ScreenCaptureOverlay::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    if (!m_screenPixmap.isNull())
    {
        painter.drawPixmap(rect(), m_screenPixmap);
    }

    painter.fillRect(rect(), QColor(15, 23, 42, 118));

    QFont badgeFont = painter.font();
    badgeFont.setPointSize(10);
    badgeFont.setWeight(QFont::DemiBold);
    painter.setFont(badgeFont);

    if (m_selecting && m_selectionRect.width() > 1 && m_selectionRect.height() > 1)
    {
        const QRect boundedSelection = m_selectionRect.intersected(rect());
        if (!boundedSelection.isEmpty())
        {
            const qreal dpr = m_screenPixmap.isNull() ? 1.0 : qMax<qreal>(1.0, m_screenPixmap.devicePixelRatio());
            const QRectF sourceRect(
                boundedSelection.x() * dpr,
                boundedSelection.y() * dpr,
                boundedSelection.width() * dpr,
                boundedSelection.height() * dpr);
            painter.drawPixmap(QRectF(boundedSelection), m_screenPixmap, sourceRect);

            QPen borderPen(QColor(59, 130, 246), 2.0);
            painter.setPen(borderPen);
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(boundedSelection.adjusted(0, 0, -1, -1));

            const int physicalWidth = qRound(boundedSelection.width() * dpr);
            const int physicalHeight = qRound(boundedSelection.height() * dpr);
            const QString tipText = QStringLiteral("%1 × %2  松手完成 · Esc/右键取消")
                                        .arg(physicalWidth)
                                        .arg(physicalHeight);
            const QFontMetrics metrics(badgeFont);
            const QSize badgeSize(metrics.horizontalAdvance(tipText) + 18, metrics.height() + 10);

            int badgeX = boundedSelection.left();
            int badgeY = boundedSelection.top() - badgeSize.height() - 6;
            if (badgeY < 6)
            {
                badgeY = boundedSelection.bottom() + 6;
            }
            if (badgeY + badgeSize.height() > height() - 6)
            {
                badgeY = qMax(6, boundedSelection.top() + 8);
            }
            badgeX = qBound(6, badgeX, qMax(6, width() - badgeSize.width() - 6));

            const QRect badgeRect(QPoint(badgeX, badgeY), badgeSize);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(15, 23, 42, 220));
            painter.drawRoundedRect(badgeRect, 6, 6);
            painter.setPen(QColor(248, 250, 252));
            painter.drawText(badgeRect, Qt::AlignCenter, tipText);
            return;
        }
    }

    if (m_hasCursorPos)
    {
        const QString idleTip = QStringLiteral("拖拽框选识屏 · Esc/右键取消");
        const QFontMetrics metrics(badgeFont);
        const QSize badgeSize(metrics.horizontalAdvance(idleTip) + 18, metrics.height() + 10);
        const int badgeX = qBound(8, m_cursorPos.x() + 14, qMax(8, width() - badgeSize.width() - 8));
        const int badgeY = qBound(8, m_cursorPos.y() + 18, qMax(8, height() - badgeSize.height() - 8));
        const QRect badgeRect(QPoint(badgeX, badgeY), badgeSize);

        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(15, 23, 42, 210));
        painter.drawRoundedRect(badgeRect, 6, 6);
        painter.setPen(QColor(248, 250, 252));
        painter.drawText(badgeRect, Qt::AlignCenter, idleTip);
    }
}

void ScreenCaptureOverlay::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::RightButton)
    {
        if (m_onCanceled)
        {
            m_onCanceled();
        }
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton)
    {
        m_selecting = true;
        m_originPos = event->pos();
        m_cursorPos = event->pos();
        m_hasCursorPos = true;
        m_selectionRect = QRect(m_originPos, m_originPos);
        update();
        event->accept();
        return;
    }

    QWidget::mousePressEvent(event);
}

void ScreenCaptureOverlay::mouseMoveEvent(QMouseEvent *event)
{
    m_cursorPos = event->pos();
    m_hasCursorPos = true;
    if (m_selecting)
    {
        m_selectionRect = QRect(m_originPos, event->pos()).normalized();
    }
    update();
    event->accept();
}

void ScreenCaptureOverlay::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_selecting)
    {
        m_selectionRect = QRect(m_originPos, event->pos()).normalized().intersected(rect());
        m_selecting = false;

        if (m_selectionRect.width() >= MinSelectionSidePx && m_selectionRect.height() >= MinSelectionSidePx)
        {
            const QImage cropped = cropSelectedImage();
            if (!cropped.isNull() && m_onCaptured)
            {
                m_onCaptured(cropped);
                event->accept();
                return;
            }
        }

        m_selectionRect = QRect();
        update();
        event->accept();
        return;
    }

    QWidget::mouseReleaseEvent(event);
}

void ScreenCaptureOverlay::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape)
    {
        if (m_onCanceled)
        {
            m_onCanceled();
        }
        event->accept();
        return;
    }

    QWidget::keyPressEvent(event);
}

QImage ScreenCaptureOverlay::cropSelectedImage() const
{
    if (m_screenPixmap.isNull() || m_selectionRect.isEmpty())
    {
        return {};
    }

    const QImage fullImage = m_screenPixmap.toImage();
    if (fullImage.isNull())
    {
        return {};
    }

    const qreal dpr = qMax<qreal>(1.0, m_screenPixmap.devicePixelRatio());
    const QRect physicalRect(
        qRound(m_selectionRect.left() * dpr),
        qRound(m_selectionRect.top() * dpr),
        qMax(1, qRound(m_selectionRect.width() * dpr)),
        qMax(1, qRound(m_selectionRect.height() * dpr)));
    const QRect bounded = physicalRect.intersected(fullImage.rect());
    if (bounded.isEmpty())
    {
        return {};
    }

    return fullImage.copy(bounded);
}
