#pragma once

#include <QImage>
#include <QPixmap>
#include <QPoint>
#include <QRect>
#include <QWidget>

#include <functional>

class QKeyEvent;
class QMouseEvent;
class QPaintEvent;
class QScreen;

class ScreenCaptureOverlay : public QWidget
{
public:
    using CaptureCallback = std::function<void(const QImage &)>;
    using CancelCallback = std::function<void()>;

    ScreenCaptureOverlay(
        QScreen *screen,
        const QPixmap &screenPixmap,
        CaptureCallback onCaptured,
        CancelCallback onCanceled,
        QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    QImage cropSelectedImage() const;

    QPixmap m_screenPixmap;
    QPoint m_originPos;
    QPoint m_cursorPos;
    QRect m_selectionRect;
    bool m_selecting = false;
    bool m_hasCursorPos = false;
    CaptureCallback m_onCaptured;
    CancelCallback m_onCanceled;
};
