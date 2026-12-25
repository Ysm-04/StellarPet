#pragma once

#include <QTimer>
#include <QUrl>
#include <QWidget>

#include <functional>

class QEvent;
class QHideEvent;
class QTextBrowser;

class ChatBubble : public QWidget
{
public:
    enum class BubblePriority : int
    {
        MicroInteraction = 10,
        AgentStatus = 20,
        UserChat = 30,
        Reminder = 40,
    };

    explicit ChatBubble(QWidget *parent = nullptr);

    void setInternalLinkCallback(std::function<void(const QUrl &)> callback);
    void showMessage(
        const QString &message,
        const QPoint &anchorPosition,
        int durationMs = 10000,
        bool scrollToBottom = false,
        bool renderMarkdown = false,
        BubblePriority priority = BubblePriority::UserChat);
    void showActionableMessage(
        const QString &plainMessage,
        const QString &actionLabel,
        const QUrl &actionUrl,
        const QPoint &anchorPosition,
        int durationMs = 6000,
        BubblePriority priority = BubblePriority::AgentStatus);
    void updateAnchorPosition(const QPoint &anchorPosition);
    void setAvoidRect(const QRect &avoidRect);
    void setAlwaysOnTop(bool enabled);
    void resetAutoHideTimer();
    void hideBubble();
    BubblePriority currentPriority() const;
    bool hasVisiblePriorityAtLeast(BubblePriority minimumPriority) const;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    bool isUserInteractionEvent(QEvent *event) const;
    QSize preferredBubbleSize(const QString &message, bool renderMarkdown, bool isHtml = false) const;
    void updatePosition();

    QTextBrowser *m_textBrowser = nullptr;
    QTimer m_hideTimer;
    QPoint m_anchorPosition;
    QRect m_avoidRect;
    int m_autoHideDurationMs = 0;
    bool m_updatingWindowFlags = false;
    BubblePriority m_currentPriority = BubblePriority::MicroInteraction;
    std::function<void(const QUrl &)> m_internalLinkCallback;
};
