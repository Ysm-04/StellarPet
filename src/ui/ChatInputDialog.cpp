#include "ChatInputDialog.h"

#include "../vision/VisionAttachmentHelper.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QMimeData>
#include <QMouseEvent>
#include <QPushButton>
#include <QRect>
#include <QScreen>
#include <QSignalBlocker>
#include <QTextEdit>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>
#include <QtGlobal>

#include <utility>

namespace
{
constexpr int PanelWidthPx = 580;
constexpr int CompactHeightPx = 74;
constexpr int AttachmentBarHeightPx = 42;
constexpr int ExpandedHeightPx = 116;
constexpr int ThumbnailLogicalSizePx = 32;
constexpr int ScreenEdgeMarginPx = 8;

QPoint clampedTopLeft(const QPoint &desiredTopLeft, const QSize &windowSize, const QRect &availableRect)
{
    if (!availableRect.isValid())
    {
        return desiredTopLeft;
    }

    const int minX = availableRect.left() + ScreenEdgeMarginPx;
    const int maxX = qMax(minX, availableRect.right() - windowSize.width() - ScreenEdgeMarginPx + 1);
    const int minY = availableRect.top() + ScreenEdgeMarginPx;
    const int maxY = qMax(minY, availableRect.bottom() - windowSize.height() - ScreenEdgeMarginPx + 1);
    return QPoint(
        qBound(minX, desiredTopLeft.x(), maxX),
        qBound(minY, desiredTopLeft.y(), maxY));
}
}

ChatInputDialog::ChatInputDialog(int maxLength, QWidget *parent)
    : QDialog(parent)
    , m_textEdit(new QTextEdit(this))
    , m_counterLabel(new QLabel(this))
    , m_captureButton(new QPushButton(QStringLiteral("截屏"), this))
    , m_webToggleCheckBox(new QCheckBox(QStringLiteral("联网"), this))
    , m_sendButton(new QPushButton(QStringLiteral("↗"), this))
    , m_attachmentBar(new QWidget(this))
    , m_attachmentHintLabel(new QLabel(this))
    , m_maxLength(maxLength)
{
    m_webToggleCheckBox->setObjectName(QStringLiteral("WebToggle"));
    m_captureButton->setObjectName(QStringLiteral("CaptureButton"));
    m_sendButton->setObjectName(QStringLiteral("SendButton"));
    m_attachmentBar->setObjectName(QStringLiteral("AttachmentBar"));
    m_attachmentHintLabel->setObjectName(QStringLiteral("AttachmentHint"));

    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setAcceptDrops(true);
    setModal(false);
    setStyleSheet(QStringLiteral(
        "QDialog {"
        "background: transparent;"
        "}"
        "QFrame#InputPanel {"
        "background: rgba(246, 249, 253, 228);"
        "border: 1px solid rgba(32, 33, 36, 38);"
        "border-radius: 12px;"
        "}"
        "QWidget#AttachmentBar {"
        "background: transparent;"
        "}"
        "QFrame#AttachmentChip {"
        "background: rgba(255, 255, 255, 232);"
        "border: 1px solid rgba(32, 33, 36, 30);"
        "border-radius: 8px;"
        "}"
        "QLabel#AttachmentSizeLabel {"
        "color: #475467;"
        "font-size: 11px;"
        "}"
        "QLabel#AttachmentHint {"
        "color: #667085;"
        "font-size: 12px;"
        "}"
        "QPushButton#AttachmentRemoveButton {"
        "min-width: 18px;"
        "max-width: 18px;"
        "min-height: 18px;"
        "max-height: 18px;"
        "border: none;"
        "border-radius: 9px;"
        "background: rgba(15, 23, 42, 24);"
        "color: #344054;"
        "font-size: 12px;"
        "font-weight: 700;"
        "padding: 0;"
        "}"
        "QPushButton#AttachmentRemoveButton:hover {"
        "background: rgba(180, 35, 24, 38);"
        "color: #b42318;"
        "}"
        "QTextEdit {"
        "background: transparent;"
        "color: #202124;"
        "border: none;"
        "padding: 8px 10px;"
        "selection-background-color: rgba(66, 133, 244, 90);"
        "font-size: 20px;"
        "}"
        "QPushButton#SendButton {"
        "min-width: 34px;"
        "max-width: 34px;"
        "min-height: 34px;"
        "max-height: 34px;"
        "border: 1px solid rgba(32, 33, 36, 45);"
        "border-radius: 17px;"
        "background: rgba(255, 255, 255, 236);"
        "color: rgba(32, 33, 36, 190);"
        "font-size: 18px;"
        "font-weight: 600;"
        "padding: 0;"
        "}"
        "QPushButton#SendButton:hover {"
        "background: rgba(255, 255, 255, 255);"
        "}"
        "QPushButton#SendButton:disabled {"
        "color: rgba(32, 33, 36, 80);"
        "background: rgba(255, 255, 255, 170);"
        "}"
        "QPushButton#CaptureButton {"
        "min-height: 30px;"
        "max-height: 30px;"
        "padding: 0 10px;"
        "border: 1px solid rgba(32, 33, 36, 42);"
        "border-radius: 15px;"
        "background: rgba(255, 255, 255, 224);"
        "color: #344054;"
        "font-size: 13px;"
        "font-weight: 600;"
        "}"
        "QPushButton#CaptureButton:hover {"
        "background: #ffffff;"
        "border: 1px solid #175cd3;"
        "color: #175cd3;"
        "}"
        "QCheckBox#WebToggle {"
        "color: #202124;"
        "font-size: 13px;"
        "font-weight: 600;"
        "spacing: 5px;"
        "}"
        "QCheckBox#WebToggle::indicator {"
        "width: 16px;"
        "height: 16px;"
        "border: 1px solid rgba(32, 33, 36, 70);"
        "border-radius: 8px;"
        "background: rgba(255, 255, 255, 235);"
        "}"
        "QCheckBox#WebToggle::indicator:checked {"
        "background: #175cd3;"
        "border: 1px solid #175cd3;"
        "}"
        "QCheckBox#WebToggle::indicator:disabled {"
        "background: rgba(255, 255, 255, 120);"
        "border: 1px solid rgba(32, 33, 36, 28);"
        "}"));

    m_textEdit->setPlaceholderText(QStringLiteral("输入消息，Enter 发送，Shift+Enter 换行"));
    m_textEdit->setLineWrapMode(QTextEdit::WidgetWidth);
    m_textEdit->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_textEdit->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_textEdit->setAcceptDrops(false);
    m_textEdit->setFixedHeight(52);
    m_textEdit->installEventFilter(this);
    m_textEdit->viewport()->installEventFilter(this);

    m_counterLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_counterLabel->setStyleSheet(QStringLiteral("color: #b3261e; font-size: 12px;"));
    m_counterLabel->setVisible(false);

    m_captureButton->setToolTip(QStringLiteral("框选屏幕识屏（也可 Ctrl+V 粘贴截图或拖入图片）"));
    m_webToggleCheckBox->setToolTip(QStringLiteral("开启后使用当前 AI Provider 的原生联网能力。"));

    connect(m_captureButton, &QPushButton::clicked, this, [this]() {
        if (m_requestCaptureCallback)
        {
            m_requestCaptureCallback();
        }
    });
    connect(m_sendButton, &QPushButton::clicked, this, [this]() {
        submitIfValid();
    });
    connect(m_textEdit, &QTextEdit::textChanged, this, [this]() {
        updateCounter();
    });
    connect(m_webToggleCheckBox, &QCheckBox::toggled, this, [this](bool checked) {
        if (m_webToggleChangedCallback)
        {
            m_webToggleChangedCallback(checked);
        }
    });

    auto *attachmentBarLayout = new QHBoxLayout(m_attachmentBar);
    attachmentBarLayout->setContentsMargins(12, 2, 10, 0);
    attachmentBarLayout->setSpacing(6);
    m_attachmentChipsLayout = new QHBoxLayout();
    m_attachmentChipsLayout->setContentsMargins(0, 0, 0, 0);
    m_attachmentChipsLayout->setSpacing(6);
    attachmentBarLayout->addLayout(m_attachmentChipsLayout);
    attachmentBarLayout->addWidget(m_attachmentHintLabel, 1);
    m_attachmentBar->setFixedHeight(AttachmentBarHeightPx);
    m_attachmentBar->setVisible(false);

    auto *panel = new QFrame(this);
    panel->setObjectName(QStringLiteral("InputPanel"));
    panel->installEventFilter(this);

    auto *inputRowLayout = new QHBoxLayout();
    inputRowLayout->setContentsMargins(16, 4, 8, 4);
    inputRowLayout->setSpacing(8);
    inputRowLayout->addWidget(m_textEdit, 1);
    inputRowLayout->addWidget(m_counterLabel);
    inputRowLayout->addWidget(m_captureButton);
    inputRowLayout->addWidget(m_webToggleCheckBox);
    inputRowLayout->addWidget(m_sendButton);

    m_panelLayout = new QVBoxLayout(panel);
    m_panelLayout->setContentsMargins(0, 2, 0, 2);
    m_panelLayout->setSpacing(2);
    m_panelLayout->addWidget(m_attachmentBar);
    m_panelLayout->addLayout(inputRowLayout);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(panel);

    setFixedSize(PanelWidthPx, CompactHeightPx);
    updateCounter();
    m_textEdit->setFocus();
}

QString ChatInputDialog::message() const
{
    return m_textEdit->toPlainText().trimmed();
}

QVector<ChatAttachment> ChatInputDialog::attachments() const
{
    return m_attachments;
}

bool ChatInputDialog::webEnabled() const
{
    return m_webToggleCheckBox != nullptr
        && m_webToggleCheckBox->isEnabled()
        && m_webToggleCheckBox->isChecked();
}

bool ChatInputDialog::isWebToggleAvailable() const
{
    return m_webToggleCheckBox != nullptr && m_webToggleCheckBox->isEnabled();
}

void ChatInputDialog::setWebEnabled(bool enabled)
{
    if (m_webToggleCheckBox)
    {
        const QSignalBlocker blocker(m_webToggleCheckBox);
        m_webToggleCheckBox->setChecked(enabled);
    }
}

void ChatInputDialog::setWebToggleAvailable(bool available, const QString &toolTip)
{
    if (!m_webToggleCheckBox)
    {
        return;
    }

    const QSignalBlocker blocker(m_webToggleCheckBox);
    m_webToggleCheckBox->setEnabled(available);
    if (!available)
    {
        m_webToggleCheckBox->setChecked(false);
    }
    m_webToggleCheckBox->setToolTip(toolTip.trimmed().isEmpty()
        ? QStringLiteral("开启后使用当前 AI Provider 的原生联网能力。")
        : toolTip);
}

void ChatInputDialog::setSubmitCallback(SubmitCallback callback)
{
    m_submitCallback = std::move(callback);
}

void ChatInputDialog::setWebToggleChangedCallback(WebToggleChangedCallback callback)
{
    m_webToggleChangedCallback = std::move(callback);
}

void ChatInputDialog::setRequestCaptureCallback(RequestCaptureCallback callback)
{
    m_requestCaptureCallback = std::move(callback);
}

void ChatInputDialog::setPositionChangedCallback(PositionChangedCallback callback)
{
    m_positionChangedCallback = std::move(callback);
}

QPoint ChatInputDialog::bottomLeftAnchor() const
{
    return QPoint(x(), y() + height());
}

void ChatInputDialog::setCaptureSuspended(bool suspended)
{
    m_captureSuspended = suspended;
}

void ChatInputDialog::addAttachments(const QVector<ChatAttachment> &attachments, const QString &warningMessage)
{
    m_attachmentWarning = warningMessage.trimmed();
    bool addedAny = false;
    for (const ChatAttachment &attachment : attachments)
    {
        if (!attachment.isValidImage())
        {
            continue;
        }
        if (m_attachments.size() >= VisionAttachmentHelper::MaxAttachmentsPerMessage)
        {
            m_attachmentWarning = QStringLiteral("单次最多附带 %1 张图片。")
                .arg(VisionAttachmentHelper::MaxAttachmentsPerMessage);
            break;
        }
        m_attachments.append(attachment);
        addedAny = true;
    }

    if (addedAny || !m_attachmentWarning.isEmpty())
    {
        rebuildAttachmentBar();
        updateCounter();
    }
}

void ChatInputDialog::clearAttachments()
{
    m_attachments.clear();
    m_attachmentWarning.clear();
    rebuildAttachmentBar();
    updateCounter();
}

void ChatInputDialog::showAt(const QPoint &anchorPosition)
{
    const bool showBar = !m_attachments.isEmpty() || !m_attachmentWarning.isEmpty();
    applyTargetHeight(showBar ? ExpandedHeightPx : CompactHeightPx);
    move(anchorPosition.x() - width() / 2, anchorPosition.y() - height() / 2);
    show();
    if (m_panelLayout)
    {
        m_panelLayout->activate();
    }
    if (layout())
    {
        layout()->activate();
    }
    update();
    raise();
    activateWindow();
    m_textEdit->setFocus();
}

void ChatInputDialog::showAtBottomLeftAnchor(const QPoint &bottomLeftAnchor, const QRect &availableScreenRect)
{
    const bool showBar = !m_attachments.isEmpty() || !m_attachmentWarning.isEmpty();
    applyTargetHeight(showBar ? ExpandedHeightPx : CompactHeightPx);
    const QPoint desiredTopLeft(bottomLeftAnchor.x(), bottomLeftAnchor.y() - height());
    move(clampedTopLeft(desiredTopLeft, size(), availableScreenRect));
    show();
    if (m_panelLayout)
    {
        m_panelLayout->activate();
    }
    if (layout())
    {
        layout()->activate();
    }
    update();
    raise();
    activateWindow();
    m_textEdit->setFocus();
}

bool ChatInputDialog::event(QEvent *event)
{
    if (event->type() == QEvent::WindowDeactivate)
    {
        if (!m_captureSuspended)
        {
            hide();
        }
        return true;
    }

    return QDialog::event(event);
}

bool ChatInputDialog::eventFilter(QObject *watched, QEvent *event)
{
    if ((watched == m_textEdit || watched == m_textEdit->viewport()) && event->type() == QEvent::KeyPress)
    {
        auto *keyEvent = static_cast<QKeyEvent *>(event);
        if (keyEvent->matches(QKeySequence::Paste))
        {
            const QClipboard *clipboard = QGuiApplication::clipboard();
            const QMimeData *mimeData = clipboard != nullptr ? clipboard->mimeData() : nullptr;
            if (mimeData != nullptr && (mimeData->hasImage() || mimeData->hasUrls()))
            {
                const int remainingSlots = qMax(0, VisionAttachmentHelper::MaxAttachmentsPerMessage - m_attachments.size());
                if (mimeData->hasImage() || (mimeData->hasUrls() && !mimeData->urls().isEmpty()))
                {
                    if (remainingSlots == 0)
                    {
                        addAttachments({}, QStringLiteral("单次最多附带 %1 张图片。").arg(VisionAttachmentHelper::MaxAttachmentsPerMessage));
                        return true;
                    }
                    QString warning;
                    const QVector<ChatAttachment> pasted = VisionAttachmentHelper::extractFromMimeData(
                        mimeData,
                        remainingSlots,
                        &warning);
                    if (!pasted.isEmpty() || !warning.isEmpty())
                    {
                        addAttachments(pasted, warning);
                        return true;
                    }
                }
            }
        }

        if (keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter)
        {
            if (keyEvent->modifiers() & Qt::ShiftModifier)
            {
                return false;
            }

            submitIfValid();
            return true;
        }
    }

    if ((watched == m_textEdit->viewport() || watched == m_textEdit->parentWidget())
        && event->type() == QEvent::MouseButtonPress)
    {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        if (mouseEvent->button() == Qt::LeftButton)
        {
            beginDrag(mouseEvent->globalPosition().toPoint());
            return false;
        }
    }

    if ((watched == m_textEdit->viewport() || watched == m_textEdit->parentWidget())
        && event->type() == QEvent::MouseMove)
    {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        if (mouseEvent->buttons() & Qt::LeftButton)
        {
            return updateDrag(mouseEvent->globalPosition().toPoint());
        }
    }

    if ((watched == m_textEdit->viewport() || watched == m_textEdit->parentWidget())
        && event->type() == QEvent::MouseButtonRelease)
    {
        endDrag();
    }

    return QDialog::eventFilter(watched, event);
}

void ChatInputDialog::dragEnterEvent(QDragEnterEvent *event)
{
    const QMimeData *mimeData = event != nullptr ? event->mimeData() : nullptr;
    if (mimeData != nullptr && (mimeData->hasImage() || mimeData->hasUrls()))
    {
        event->acceptProposedAction();
        return;
    }

    QDialog::dragEnterEvent(event);
}

void ChatInputDialog::dropEvent(QDropEvent *event)
{
    const QMimeData *mimeData = event != nullptr ? event->mimeData() : nullptr;
    if (mimeData == nullptr)
    {
        return;
    }

    const int remainingSlots = qMax(0, VisionAttachmentHelper::MaxAttachmentsPerMessage - m_attachments.size());
    if (remainingSlots == 0)
    {
        addAttachments({}, QStringLiteral("单次最多附带 %1 张图片。").arg(VisionAttachmentHelper::MaxAttachmentsPerMessage));
        event->acceptProposedAction();
        return;
    }

    QString warning;
    const QVector<ChatAttachment> dropped = VisionAttachmentHelper::extractFromMimeData(
        mimeData,
        remainingSlots,
        &warning);
    if (!dropped.isEmpty() || !warning.isEmpty())
    {
        addAttachments(dropped, warning);
        event->acceptProposedAction();
        return;
    }

    QDialog::dropEvent(event);
}

void ChatInputDialog::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
    {
        beginDrag(event->globalPosition().toPoint());
    }

    QDialog::mousePressEvent(event);
}

void ChatInputDialog::mouseMoveEvent(QMouseEvent *event)
{
    if ((event->buttons() & Qt::LeftButton) && updateDrag(event->globalPosition().toPoint()))
    {
        event->accept();
        return;
    }

    QDialog::mouseMoveEvent(event);
}

void ChatInputDialog::mouseReleaseEvent(QMouseEvent *event)
{
    endDrag();
    QDialog::mouseReleaseEvent(event);
}

bool ChatInputDialog::canSend() const
{
    const int length = message().size();
    const bool hasContent = length > 0 || !m_attachments.isEmpty();
    return hasContent && (m_maxLength <= 0 || length <= m_maxLength);
}

bool ChatInputDialog::submitIfValid()
{
    if (!canSend())
    {
        return false;
    }

    const QString submittedMessage = message();
    const QVector<ChatAttachment> submittedAttachments = m_attachments;
    const bool accepted = m_submitCallback
        ? m_submitCallback(submittedMessage, submittedAttachments, webEnabled())
        : true;
    if (accepted)
    {
        clearMessage();
        clearAttachments();
        show();
        raise();
        activateWindow();
        m_textEdit->setFocus();
    }

    return accepted;
}

void ChatInputDialog::clearMessage()
{
    m_textEdit->clear();
}

void ChatInputDialog::removeAttachmentAt(int index)
{
    if (index < 0 || index >= m_attachments.size())
    {
        return;
    }

    m_attachments.removeAt(index);
    m_attachmentWarning.clear();
    rebuildAttachmentBar();
    updateCounter();
    m_textEdit->setFocus();
}

void ChatInputDialog::rebuildAttachmentBar()
{
    if (m_attachmentChipsLayout == nullptr || m_attachmentBar == nullptr)
    {
        return;
    }

    while (QLayoutItem *item = m_attachmentChipsLayout->takeAt(0))
    {
        if (QWidget *widget = item->widget())
        {
            widget->hide();
            widget->setParent(nullptr);
            widget->deleteLater();
        }
        delete item;
    }

    const qreal dpr = devicePixelRatioF();
    for (int index = 0; index < m_attachments.size(); ++index)
    {
        const ChatAttachment &attachment = m_attachments.at(index);
        auto *chip = new QFrame(m_attachmentBar);
        chip->setObjectName(QStringLiteral("AttachmentChip"));
        auto *chipLayout = new QHBoxLayout(chip);
        chipLayout->setContentsMargins(5, 3, 5, 3);
        chipLayout->setSpacing(5);

        auto *thumbLabel = new QLabel(chip);
        thumbLabel->setFixedSize(ThumbnailLogicalSizePx, ThumbnailLogicalSizePx);
        thumbLabel->setPixmap(VisionAttachmentHelper::makeThumbnailPixmap(
            attachment,
            QSize(ThumbnailLogicalSizePx, ThumbnailLogicalSizePx),
            dpr));
        chipLayout->addWidget(thumbLabel);

        auto *sizeLabel = new QLabel(chip);
        sizeLabel->setObjectName(QStringLiteral("AttachmentSizeLabel"));
        sizeLabel->setText(attachment.pixelSize.isValid()
            ? QStringLiteral("%1×%2").arg(attachment.pixelSize.width()).arg(attachment.pixelSize.height())
            : QStringLiteral("图片"));
        chipLayout->addWidget(sizeLabel);

        auto *removeButton = new QPushButton(QStringLiteral("×"), chip);
        removeButton->setObjectName(QStringLiteral("AttachmentRemoveButton"));
        removeButton->setToolTip(QStringLiteral("移除此图片"));
        connect(removeButton, &QPushButton::clicked, this, [this, index]() {
            removeAttachmentAt(index);
        });
        chipLayout->addWidget(removeButton);

        m_attachmentChipsLayout->addWidget(chip);
    }

    const bool hasAttachments = !m_attachments.isEmpty();
    const bool showBar = hasAttachments || !m_attachmentWarning.isEmpty();
    m_attachmentBar->setVisible(showBar);

    if (!m_attachmentWarning.isEmpty())
    {
        m_attachmentHintLabel->setText(m_attachmentWarning);
        m_attachmentHintLabel->setStyleSheet(QStringLiteral("color: #b42318; font-size: 12px;"));
    }
    else if (hasAttachments)
    {
        m_attachmentHintLabel->setText(
            QStringLiteral("%1/%2 · 可直接按 Enter 分析")
                .arg(m_attachments.size())
                .arg(VisionAttachmentHelper::MaxAttachmentsPerMessage));
        m_attachmentHintLabel->setStyleSheet(QStringLiteral("color: #667085; font-size: 12px;"));
    }
    else
    {
        m_attachmentHintLabel->clear();
    }

    m_textEdit->setPlaceholderText(hasAttachments
        ? QStringLiteral("针对图片提问（可直接按 Enter 分析）")
        : QStringLiteral("输入消息，Enter 发送，Shift+Enter 换行"));

    applyTargetHeight(showBar ? ExpandedHeightPx : CompactHeightPx);
}

void ChatInputDialog::applyTargetHeight(int targetHeight)
{
    const bool wasVisible = isVisible();
    const int previousBottomY = y() + height();

    if (m_attachmentBar && m_attachmentBar->layout())
    {
        m_attachmentBar->layout()->invalidate();
        m_attachmentBar->layout()->activate();
    }
    if (m_panelLayout)
    {
        m_panelLayout->invalidate();
        m_panelLayout->activate();
    }
    if (layout())
    {
        layout()->invalidate();
        layout()->activate();
    }

    const bool heightChanged =
        (height() != targetHeight)
        || (minimumHeight() != targetHeight)
        || (maximumHeight() != targetHeight);

    setFixedSize(PanelWidthPx, targetHeight);

    if (wasVisible && heightChanged)
    {
        const QPoint desiredTopLeft(x(), previousBottomY - targetHeight);
        QScreen *screen = QGuiApplication::screenAt(QPoint(x() + width() / 2, previousBottomY - 20));
        if (screen == nullptr)
        {
            screen = QGuiApplication::primaryScreen();
        }
        const QRect avail = screen != nullptr ? screen->availableGeometry() : QRect();
        move(clampedTopLeft(desiredTopLeft, size(), avail));
    }
}

void ChatInputDialog::updateCounter()
{
    const int length = message().size();
    m_sendButton->setEnabled(canSend());

    if (m_maxLength > 0)
    {
        m_counterLabel->setVisible(length > m_maxLength);
        if (length > m_maxLength)
        {
            m_counterLabel->setText(QString::number(length) + QStringLiteral("/") + QString::number(m_maxLength));
        }
        return;
    }

    m_counterLabel->setVisible(false);
}

void ChatInputDialog::beginDrag(const QPoint &globalPosition)
{
    m_dragCandidate = true;
    m_dragging = false;
    m_dragStartPosition = globalPosition;
    m_dragWindowPosition = pos();
}

bool ChatInputDialog::updateDrag(const QPoint &globalPosition)
{
    if (!m_dragCandidate)
    {
        return false;
    }

    const QPoint delta = globalPosition - m_dragStartPosition;
    if (!m_dragging && delta.manhattanLength() < QApplication::startDragDistance())
    {
        return false;
    }

    m_dragging = true;
    move(m_dragWindowPosition + delta);
    return true;
}

void ChatInputDialog::endDrag()
{
    const bool dragged = m_dragging;
    m_dragCandidate = false;
    m_dragging = false;
    if (dragged && m_positionChangedCallback)
    {
        m_positionChangedCallback(bottomLeftAnchor());
    }
}
