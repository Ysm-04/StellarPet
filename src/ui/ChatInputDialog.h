#pragma once

#include "../ai/LLMTypes.h"

#include <QDialog>
#include <QPoint>
#include <QString>
#include <QVector>

#include <functional>

class QCheckBox;
class QDragEnterEvent;
class QDropEvent;
class QEvent;
class QHBoxLayout;
class QLabel;
class QMouseEvent;
class QPushButton;
class QTextEdit;
class QVBoxLayout;
class QWidget;

class ChatInputDialog : public QDialog
{
public:
    using SubmitCallback = std::function<bool(const QString &, const QVector<ChatAttachment> &, bool)>;
    using WebToggleChangedCallback = std::function<void(bool)>;
    using RequestCaptureCallback = std::function<void()>;
    using PositionChangedCallback = std::function<void(const QPoint &)>;

    explicit ChatInputDialog(int maxLength, QWidget *parent = nullptr);

    QString message() const;
    QVector<ChatAttachment> attachments() const;
    bool webEnabled() const;
    bool isWebToggleAvailable() const;
    QPoint bottomLeftAnchor() const;
    void setWebEnabled(bool enabled);
    void setWebToggleAvailable(bool available, const QString &toolTip = QString());
    void setSubmitCallback(SubmitCallback callback);
    void setWebToggleChangedCallback(WebToggleChangedCallback callback);
    void setRequestCaptureCallback(RequestCaptureCallback callback);
    void setPositionChangedCallback(PositionChangedCallback callback);
    void setCaptureSuspended(bool suspended);
    void addAttachments(const QVector<ChatAttachment> &attachments, const QString &warningMessage = QString());
    void clearAttachments();
    void showAt(const QPoint &anchorPosition);
    void showAtBottomLeftAnchor(const QPoint &bottomLeftAnchor, const QRect &availableScreenRect);

protected:
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    bool canSend() const;
    bool submitIfValid();
    void clearMessage();
    void removeAttachmentAt(int index);
    void rebuildAttachmentBar();
    void applyTargetHeight(int targetHeight);
    void updateCounter();
    void beginDrag(const QPoint &globalPosition);
    bool updateDrag(const QPoint &globalPosition);
    void endDrag();

    QTextEdit *m_textEdit = nullptr;
    QLabel *m_counterLabel = nullptr;
    QPushButton *m_captureButton = nullptr;
    QCheckBox *m_webToggleCheckBox = nullptr;
    QPushButton *m_sendButton = nullptr;
    QWidget *m_attachmentBar = nullptr;
    QHBoxLayout *m_attachmentChipsLayout = nullptr;
    QVBoxLayout *m_panelLayout = nullptr;
    QLabel *m_attachmentHintLabel = nullptr;
    QVector<ChatAttachment> m_attachments;
    QString m_attachmentWarning;
    SubmitCallback m_submitCallback;
    WebToggleChangedCallback m_webToggleChangedCallback;
    RequestCaptureCallback m_requestCaptureCallback;
    PositionChangedCallback m_positionChangedCallback;
    QPoint m_dragStartPosition;
    QPoint m_dragWindowPosition;
    int m_maxLength = 0;
    bool m_dragging = false;
    bool m_dragCandidate = false;
    bool m_captureSuspended = false;
};
