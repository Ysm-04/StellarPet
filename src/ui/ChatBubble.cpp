#include "ChatBubble.h"

#include "MarkdownViewHelper.h"

#include <QCursor>
#include <QEvent>
#include <QFrame>
#include <QGuiApplication>
#include <QHideEvent>
#include <QRect>
#include <QScreen>
#include <QScrollBar>
#include <QSize>
#include <QTextBrowser>
#include <QTextCharFormat>
#include <QTextDocument>
#include <QUrl>
#include <QVBoxLayout>
#include <QtGlobal>

namespace
{
constexpr int MinBubbleWidth = 120;
constexpr int MaxBubbleWidth = 420;
constexpr int MaxBubbleHeight = 220;
constexpr int BubblePaddingWidth = 28;
constexpr int BubblePaddingHeight = 24;
constexpr int BubbleWidthSafetyMargin = 12;
constexpr int ScreenEdgeMarginPx = 6;

void configureDocument(
    QTextDocument *document,
    const QTextBrowser *browser,
    const QString &message,
    bool renderMarkdown,
    bool isHtml = false)
{
    if (document == nullptr || browser == nullptr)
    {
        return;
    }

    document->setDefaultTextOption(browser->document()->defaultTextOption());
    document->setDocumentMargin(browser->document()->documentMargin());
    if (isHtml)
    {
        document->setDefaultStyleSheet(QString());
        document->setDefaultFont(browser->font());
        document->setHtml(message);
        return;
    }
    if (renderMarkdown)
    {
        MarkdownViewHelper::applyMarkdownToDocument(document, message, browser->font(), true);
        return;
    }

    document->setDefaultStyleSheet(QString());
    document->setDefaultFont(browser->font());
    document->setPlainText(message);
}

QSizeF documentSizeForWidth(
    const QTextBrowser *browser,
    const QString &message,
    int width,
    bool renderMarkdown,
    bool isHtml = false)
{
    QTextDocument document;
    configureDocument(&document, browser, message, renderMarkdown, isHtml);
    document.setTextWidth(width);
    return document.size();
}
}

ChatBubble::ChatBubble(QWidget *parent)
    : QWidget(parent)
    , m_textBrowser(new QTextBrowser(this))
{
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);

    m_textBrowser->setReadOnly(true);
    m_textBrowser->setOpenExternalLinks(false);
    m_textBrowser->setOpenLinks(false);
    m_textBrowser->setFrameShape(QFrame::NoFrame);
    m_textBrowser->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_textBrowser->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_textBrowser->setLineWrapMode(QTextEdit::WidgetWidth);
    m_textBrowser->setTextInteractionFlags(Qt::TextBrowserInteraction);
    m_textBrowser->document()->setDocumentMargin(2.0);
    m_textBrowser->installEventFilter(this);
    m_textBrowser->viewport()->installEventFilter(this);
    m_textBrowser->verticalScrollBar()->installEventFilter(this);
    m_textBrowser->setStyleSheet(QStringLiteral(
        "QTextBrowser {"
        "background: rgba(255, 255, 255, 232);"
        "color: #202124;"
        "border: 1px solid rgba(32, 33, 36, 48);"
        "border-radius: 8px;"
        "padding: 10px 12px;"
        "}"
        "QScrollBar:vertical {"
        "background: transparent;"
        "width: 8px;"
        "margin: 8px 4px 8px 0;"
        "}"
        "QScrollBar::handle:vertical {"
        "background: rgba(32, 33, 36, 80);"
        "border-radius: 4px;"
        "}"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {"
        "height: 0;"
        "}"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_textBrowser);

    connect(m_textBrowser, &QTextBrowser::anchorClicked, this, [this](const QUrl &url) {
        if (url.scheme() == QStringLiteral("stellarpet"))
        {
            const auto callback = m_internalLinkCallback;
            hideBubble();
            if (callback)
            {
                callback(url);
            }
            return;
        }
        resetAutoHideTimer();
        MarkdownViewHelper::openExternalUrlIfSafe(url);
    });

    m_hideTimer.setSingleShot(true);
    connect(&m_hideTimer, &QTimer::timeout, this, [this]() {
        m_currentPriority = BubblePriority::MicroInteraction;
        hide();
    });
}

void ChatBubble::setInternalLinkCallback(std::function<void(const QUrl &)> callback)
{
    m_internalLinkCallback = std::move(callback);
}

void ChatBubble::showMessage(
    const QString &message,
    const QPoint &anchorPosition,
    int durationMs,
    bool scrollToBottom,
    bool renderMarkdown,
    BubblePriority priority)
{
    if (isVisible() && static_cast<int>(priority) < static_cast<int>(m_currentPriority))
    {
        return;
    }

    m_currentPriority = priority;
    m_anchorPosition = anchorPosition;
    m_autoHideDurationMs = durationMs;
    const QString trimmed = message.trimmed();
    m_textBrowser->clear();
    m_textBrowser->setCurrentCharFormat(QTextCharFormat());
    m_textBrowser->document()->setDefaultStyleSheet(QString());
    m_textBrowser->document()->setDefaultFont(m_textBrowser->font());
    m_textBrowser->viewport()->setCursor(Qt::IBeamCursor);
    if (renderMarkdown)
    {
        MarkdownViewHelper::applyMarkdownToDocument(m_textBrowser->document(), trimmed, m_textBrowser->font(), true);
    }
    else
    {
        m_textBrowser->document()->setPlainText(trimmed);
    }

    const QSize bubbleSize = preferredBubbleSize(trimmed, renderMarkdown, false);
    const int documentWidth = bubbleSize.width() - BubblePaddingWidth;
    const QSizeF documentSize = documentSizeForWidth(m_textBrowser, trimmed, documentWidth, renderMarkdown, false);
    const bool needsVerticalScroll = documentSize.height() + BubblePaddingHeight > MaxBubbleHeight;
    m_textBrowser->setVerticalScrollBarPolicy(needsVerticalScroll ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
    m_textBrowser->setFixedSize(bubbleSize);
    setFixedSize(bubbleSize);
    updatePosition();
    show();
    raise();

    m_textBrowser->verticalScrollBar()->setValue(
        scrollToBottom ? m_textBrowser->verticalScrollBar()->maximum() : 0);

    if (durationMs > 0)
    {
        m_hideTimer.start(durationMs);
    }
    else
    {
        m_hideTimer.stop();
    }
}

void ChatBubble::showActionableMessage(
    const QString &plainMessage,
    const QString &actionLabel,
    const QUrl &actionUrl,
    const QPoint &anchorPosition,
    int durationMs,
    BubblePriority priority)
{
    if (isVisible() && static_cast<int>(priority) < static_cast<int>(m_currentPriority))
    {
        return;
    }

    const QString trimmed = plainMessage.trimmed();
    if (actionLabel.trimmed().isEmpty() || !actionUrl.isValid())
    {
        showMessage(trimmed, anchorPosition, durationMs, false, false, priority);
        return;
    }

    m_currentPriority = priority;

    QString escapedBody = trimmed.toHtmlEscaped();
    escapedBody.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    escapedBody.replace(QLatin1Char('\n'), QStringLiteral("<br>"));
    const QString href = QString::fromLatin1(actionUrl.toEncoded()).toHtmlEscaped();
    const QString html = QStringLiteral("%1 <a href=\"%2\" style=\"color:#2563eb;text-decoration:none;font-weight:600;\">%3</a>")
        .arg(escapedBody, href, actionLabel.trimmed().toHtmlEscaped());

    m_anchorPosition = anchorPosition;
    m_autoHideDurationMs = durationMs;
    m_textBrowser->clear();
    m_textBrowser->setCurrentCharFormat(QTextCharFormat());
    m_textBrowser->document()->setDefaultStyleSheet(QString());
    m_textBrowser->document()->setDefaultFont(m_textBrowser->font());
    m_textBrowser->viewport()->setCursor(Qt::PointingHandCursor);
    m_textBrowser->document()->setHtml(html);

    const QSize bubbleSize = preferredBubbleSize(html, false, true);
    const int documentWidth = bubbleSize.width() - BubblePaddingWidth;
    const QSizeF documentSize = documentSizeForWidth(m_textBrowser, html, documentWidth, false, true);
    const bool needsVerticalScroll = documentSize.height() + BubblePaddingHeight > MaxBubbleHeight;
    m_textBrowser->setVerticalScrollBarPolicy(needsVerticalScroll ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
    m_textBrowser->setFixedSize(bubbleSize);
    setFixedSize(bubbleSize);
    updatePosition();
    show();
    raise();
    m_textBrowser->verticalScrollBar()->setValue(0);

    if (durationMs > 0)
    {
        m_hideTimer.start(durationMs);
    }
    else
    {
        m_hideTimer.stop();
    }
}

void ChatBubble::updateAnchorPosition(const QPoint &anchorPosition)
{
    m_anchorPosition = anchorPosition;
    if (isVisible())
    {
        updatePosition();
    }
}

void ChatBubble::setAvoidRect(const QRect &avoidRect)
{
    if (m_avoidRect == avoidRect)
    {
        return;
    }

    m_avoidRect = avoidRect;
    if (isVisible())
    {
        updatePosition();
    }
}

void ChatBubble::setAlwaysOnTop(bool enabled)
{
    const bool currentlyOnTop = windowFlags().testFlag(Qt::WindowStaysOnTopHint);
    if (currentlyOnTop == enabled)
    {
        return;
    }

    const bool wasVisible = isVisible();
    Qt::WindowFlags flags = windowFlags();
    if (enabled)
    {
        flags |= Qt::WindowStaysOnTopHint;
    }
    else
    {
        flags &= ~Qt::WindowStaysOnTopHint;
    }

    m_updatingWindowFlags = true;
    setWindowFlags(flags);
    m_updatingWindowFlags = false;
    if (wasVisible)
    {
        updatePosition();
        show();
        raise();
    }
}

void ChatBubble::resetAutoHideTimer()
{
    if (isVisible() && m_autoHideDurationMs > 0)
    {
        m_hideTimer.start(m_autoHideDurationMs);
    }
}

void ChatBubble::hideBubble()
{
    m_hideTimer.stop();
    m_currentPriority = BubblePriority::MicroInteraction;
    hide();
}

ChatBubble::BubblePriority ChatBubble::currentPriority() const
{
    return m_currentPriority;
}

bool ChatBubble::hasVisiblePriorityAtLeast(BubblePriority minimumPriority) const
{
    return isVisible() && static_cast<int>(m_currentPriority) >= static_cast<int>(minimumPriority);
}

void ChatBubble::hideEvent(QHideEvent *event)
{
    if (m_updatingWindowFlags)
    {
        QWidget::hideEvent(event);
        return;
    }

    m_currentPriority = BubblePriority::MicroInteraction;
    QWidget::hideEvent(event);
}

bool ChatBubble::eventFilter(QObject *watched, QEvent *event)
{
    if ((watched == m_textBrowser
            || watched == m_textBrowser->viewport()
            || watched == m_textBrowser->verticalScrollBar())
        && isUserInteractionEvent(event))
    {
        resetAutoHideTimer();
    }

    return QWidget::eventFilter(watched, event);
}

bool ChatBubble::isUserInteractionEvent(QEvent *event) const
{
    switch (event->type())
    {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
    case QEvent::MouseButtonDblClick:
    case QEvent::MouseMove:
    case QEvent::Wheel:
    case QEvent::KeyPress:
        return true;
    default:
        return false;
    }
}

QSize ChatBubble::preferredBubbleSize(const QString &message, bool renderMarkdown, bool isHtml) const
{
    QTextDocument singleLineDocument;
    configureDocument(&singleLineDocument, m_textBrowser, message, renderMarkdown, isHtml);
    singleLineDocument.setTextWidth(-1);

    const int singleLineWidth = qCeil(singleLineDocument.idealWidth())
        + BubblePaddingWidth
        + BubbleWidthSafetyMargin;
    int preferredWidth = qBound(MinBubbleWidth, singleLineWidth, MaxBubbleWidth);

    QSizeF documentSize = documentSizeForWidth(
        m_textBrowser,
        message,
        preferredWidth - BubblePaddingWidth,
        renderMarkdown,
        isHtml);
    int preferredHeight = qCeil(documentSize.height()) + BubblePaddingHeight;
    if (preferredHeight > MaxBubbleHeight)
    {
        const int scrollbarWidth = m_textBrowser->verticalScrollBar()->sizeHint().width();
        preferredWidth = qMin(MaxBubbleWidth, preferredWidth + scrollbarWidth);
        documentSize = documentSizeForWidth(
            m_textBrowser,
            message,
            preferredWidth - BubblePaddingWidth - scrollbarWidth,
            renderMarkdown,
            isHtml);
        preferredHeight = qCeil(documentSize.height()) + BubblePaddingHeight;
    }

    return QSize(preferredWidth, qMin(preferredHeight, MaxBubbleHeight));
}

void ChatBubble::updatePosition()
{
    constexpr int AvoidClearancePx = 8;
    int targetX = m_anchorPosition.x() - width() / 2;
    int targetY = m_anchorPosition.y() - height();

    QScreen *screen = m_avoidRect.isValid() ? QGuiApplication::screenAt(m_avoidRect.center()) : nullptr;
    if (screen == nullptr)
    {
        screen = QGuiApplication::screenAt(m_anchorPosition);
    }
    if (screen == nullptr)
    {
        screen = QGuiApplication::screenAt(frameGeometry().center());
    }
    if (screen == nullptr)
    {
        screen = QGuiApplication::primaryScreen();
    }

    if (screen != nullptr)
    {
        const QRect bounds = screen->availableGeometry();
        const int minX = bounds.left() + ScreenEdgeMarginPx;
        const int maxX = qMax(minX, bounds.right() - width() - ScreenEdgeMarginPx + 1);
        targetX = qBound(minX, targetX, maxX);

        const int minY = bounds.top() + ScreenEdgeMarginPx;
        const int maxY = qMax(minY, bounds.bottom() - height() - ScreenEdgeMarginPx + 1);
        targetY = qBound(minY, targetY, maxY);

        if (m_avoidRect.isValid() && QRect(targetX, targetY, width(), height()).intersects(m_avoidRect))
        {
            const int leftSpace = m_avoidRect.left() - AvoidClearancePx - minX;
            const int rightSpace = (bounds.right() - ScreenEdgeMarginPx + 1)
                - (m_avoidRect.right() + 1 + AvoidClearancePx);
            const int bottomSpace = (bounds.bottom() - ScreenEdgeMarginPx + 1)
                - (m_avoidRect.bottom() + 1 + AvoidClearancePx);
            const int sideY = qBound(minY, m_avoidRect.top() + 8, maxY);

            if (rightSpace >= width() && (leftSpace < width() || rightSpace >= leftSpace))
            {
                targetX = qBound(minX, m_avoidRect.right() + 1 + AvoidClearancePx, maxX);
                targetY = sideY;
            }
            else if (leftSpace >= width())
            {
                targetX = qBound(minX, m_avoidRect.left() - AvoidClearancePx - width(), maxX);
                targetY = sideY;
            }
            else if (bottomSpace >= height())
            {
                targetY = qBound(minY, m_avoidRect.bottom() + 1 + AvoidClearancePx, maxY);
            }
            else if (rightSpace >= leftSpace)
            {
                targetX = qBound(minX, m_avoidRect.right() + 1 + AvoidClearancePx, maxX);
                targetY = sideY;
            }
            else
            {
                targetX = qBound(minX, m_avoidRect.left() - AvoidClearancePx - width(), maxX);
                targetY = sideY;
            }
        }
    }

    move(targetX, targetY);
}
