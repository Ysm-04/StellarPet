#include "ScreenCaptureController.h"

#include "ScreenCaptureOverlay.h"
#include "VisionAttachmentHelper.h"

#include <QCursor>
#include <QDateTime>
#include <QGuiApplication>
#include <QPixmap>
#include <QScreen>
#include <QTimer>
#include <QWidget>
#include <QtGlobal>

#include <utility>

namespace
{
constexpr int HideSettleDelayMs = 60;

QScreen *targetScreenForWidget(const QWidget *referenceWidget)
{
    if (referenceWidget != nullptr)
    {
        if (QScreen *screen = QGuiApplication::screenAt(referenceWidget->frameGeometry().center()))
        {
            return screen;
        }
    }

    if (QScreen *cursorScreen = QGuiApplication::screenAt(QCursor::pos()))
    {
        return cursorScreen;
    }

    return QGuiApplication::primaryScreen();
}
}

ScreenCaptureController::ScreenCaptureController()
    : m_aliveToken(std::make_shared<bool>(true))
{
}

ScreenCaptureController::~ScreenCaptureController()
{
    if (m_aliveToken)
    {
        *m_aliveToken = false;
    }
    cancel();
}

bool ScreenCaptureController::isCapturing() const
{
    return m_capturing;
}

void ScreenCaptureController::captureRegion(
    const QVector<QWidget *> &windowsToHide,
    std::function<void()> beforeHideHook,
    CaptureCallback callback)
{
    if (m_capturing)
    {
        if (callback)
        {
            callback({false, true, {}, QStringLiteral("当前正在进行截屏。")});
        }
        return;
    }

    m_capturing = true;
    ++m_sessionId;
    const int sessionId = m_sessionId;
    const std::weak_ptr<bool> aliveWeak = m_aliveToken;
    m_callback = std::move(callback);

    if (beforeHideHook)
    {
        beforeHideHook();
    }
    prepareHiddenWindows(windowsToHide);

    QTimer::singleShot(HideSettleDelayMs, [this, aliveWeak, sessionId]() {
        const auto alive = aliveWeak.lock();
        if (!alive || !*alive || !m_capturing || sessionId != m_sessionId)
        {
            return;
        }

        const QList<QScreen *> screens = QGuiApplication::screens();
        if (screens.isEmpty())
        {
            finishWithResult({false, false, {}, QStringLiteral("未检测到可用显示器。")});
            return;
        }

        for (QScreen *screen : screens)
        {
            if (screen == nullptr)
            {
                continue;
            }

            const QPixmap shot = screen->grabWindow(0);
            if (shot.isNull())
            {
                continue;
            }

            auto *overlay = new ScreenCaptureOverlay(
                screen,
                shot,
                [this, aliveWeak, sessionId](const QImage &cropped) {
                    const auto aliveLock = aliveWeak.lock();
                    if (!aliveLock || !*aliveLock || !m_capturing || sessionId != m_sessionId)
                    {
                        return;
                    }

                    ChatAttachment attachment;
                    QString errorMessage;
                    const QString suggestedName = QStringLiteral("capture_%1")
                        .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
                    if (!VisionAttachmentHelper::fromImage(cropped, suggestedName, &attachment, &errorMessage))
                    {
                        finishWithResult({false, false, {}, errorMessage});
                        return;
                    }

                    finishWithResult({true, false, attachment, {}});
                },
                [this, aliveWeak, sessionId]() {
                    const auto aliveLock = aliveWeak.lock();
                    if (!aliveLock || !*aliveLock || !m_capturing || sessionId != m_sessionId)
                    {
                        return;
                    }

                    finishWithResult({false, true, {}, {}});
                });

            m_overlays.append(overlay);
        }

        if (m_overlays.isEmpty())
        {
            finishWithResult({false, false, {}, QStringLiteral("抓取屏幕图像失败。")});
            return;
        }

        for (const QPointer<ScreenCaptureOverlay> &overlay : m_overlays)
        {
            if (!overlay.isNull())
            {
                overlay->show();
                overlay->raise();
            }
        }

        QScreen *cursorScreen = QGuiApplication::screenAt(QCursor::pos());
        for (const QPointer<ScreenCaptureOverlay> &overlay : m_overlays)
        {
            if (!overlay.isNull() && (cursorScreen == nullptr || overlay->geometry().contains(QCursor::pos())))
            {
                overlay->activateWindow();
                overlay->setFocus();
                break;
            }
        }
    });
}

void ScreenCaptureController::captureCurrentScreen(
    QWidget *referenceWidget,
    const QVector<QWidget *> &windowsToHide,
    std::function<void()> beforeHideHook,
    CaptureCallback callback)
{
    if (m_capturing)
    {
        if (callback)
        {
            callback({false, true, {}, QStringLiteral("当前正在进行截屏。")});
        }
        return;
    }

    m_capturing = true;
    ++m_sessionId;
    const int sessionId = m_sessionId;
    const std::weak_ptr<bool> aliveWeak = m_aliveToken;
    m_callback = std::move(callback);

    QPointer<QWidget> referenceGuard(referenceWidget);
    if (beforeHideHook)
    {
        beforeHideHook();
    }
    prepareHiddenWindows(windowsToHide);

    QTimer::singleShot(HideSettleDelayMs, [this, aliveWeak, sessionId, referenceGuard]() {
        const auto alive = aliveWeak.lock();
        if (!alive || !*alive || !m_capturing || sessionId != m_sessionId)
        {
            return;
        }

        QScreen *screen = targetScreenForWidget(referenceGuard.data());
        if (screen == nullptr)
        {
            finishWithResult({false, false, {}, QStringLiteral("未检测到可用显示器。")});
            return;
        }

        const QPixmap shot = screen->grabWindow(0);
        if (shot.isNull())
        {
            finishWithResult({false, false, {}, QStringLiteral("抓取当前屏幕失败。")});
            return;
        }

        ChatAttachment attachment;
        QString errorMessage;
        const QString suggestedName = QStringLiteral("screen_%1")
            .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
        if (!VisionAttachmentHelper::fromImage(shot.toImage(), suggestedName, &attachment, &errorMessage))
        {
            finishWithResult({false, false, {}, errorMessage});
            return;
        }

        finishWithResult({true, false, attachment, {}});
    });
}

void ScreenCaptureController::cancel()
{
    if (!m_capturing)
    {
        clearOverlays();
        m_hiddenWindows.clear();
        m_callback = nullptr;
        return;
    }

    finishWithResult({false, true, {}, {}});
}

void ScreenCaptureController::prepareHiddenWindows(const QVector<QWidget *> &windowsToHide)
{
    m_hiddenWindows.clear();
    for (QWidget *widget : windowsToHide)
    {
        if (widget != nullptr && widget->isVisible())
        {
            m_hiddenWindows.append(widget);
            widget->hide();
        }
    }
}

void ScreenCaptureController::restoreHiddenWindows()
{
    for (const QPointer<QWidget> &widget : m_hiddenWindows)
    {
        if (!widget.isNull())
        {
            widget->show();
        }
    }
    m_hiddenWindows.clear();
}

void ScreenCaptureController::clearOverlays()
{
    for (const QPointer<ScreenCaptureOverlay> &overlay : m_overlays)
    {
        if (!overlay.isNull())
        {
            overlay->hide();
            overlay->deleteLater();
        }
    }
    m_overlays.clear();
}

void ScreenCaptureController::finishWithResult(const ScreenCaptureResult &result)
{
    m_capturing = false;
    ++m_sessionId;
    clearOverlays();
    restoreHiddenWindows();

    if (m_callback)
    {
        const CaptureCallback callback = std::move(m_callback);
        m_callback = nullptr;
        callback(result);
    }
}
