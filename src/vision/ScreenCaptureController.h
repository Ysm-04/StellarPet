#pragma once

#include "../ai/LLMTypes.h"

#include <QPointer>
#include <QString>
#include <QVector>

#include <functional>
#include <memory>

class QWidget;
class ScreenCaptureOverlay;

struct ScreenCaptureResult
{
    bool captured = false;
    bool canceled = false;
    ChatAttachment attachment;
    QString errorMessage;
};

class ScreenCaptureController
{
public:
    using CaptureCallback = std::function<void(const ScreenCaptureResult &)>;

    ScreenCaptureController();
    ~ScreenCaptureController();

    bool isCapturing() const;

    void captureRegion(
        const QVector<QWidget *> &windowsToHide,
        std::function<void()> beforeHideHook,
        CaptureCallback callback);

    void captureCurrentScreen(
        QWidget *referenceWidget,
        const QVector<QWidget *> &windowsToHide,
        std::function<void()> beforeHideHook,
        CaptureCallback callback);

    void cancel();

private:
    void prepareHiddenWindows(const QVector<QWidget *> &windowsToHide);
    void restoreHiddenWindows();
    void clearOverlays();
    void finishWithResult(const ScreenCaptureResult &result);

    bool m_capturing = false;
    int m_sessionId = 0;
    std::shared_ptr<bool> m_aliveToken;
    QVector<QPointer<QWidget>> m_hiddenWindows;
    QVector<QPointer<ScreenCaptureOverlay>> m_overlays;
    CaptureCallback m_callback;
};
