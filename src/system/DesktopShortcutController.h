#pragma once

#include <QAbstractNativeEventFilter>
#include <QByteArray>
#include <QString>

#include <functional>

enum class DesktopShortcutAction
{
    ToggleChatInput,
    CaptureScreenRegion,
    TogglePetVisibility
};

struct DesktopShortcutSlotStatus
{
    bool enabled = false;
    bool registered = false;
    bool conflict = false;
    QString shortcutText;
    QString message;
};

class DesktopShortcutController : public QAbstractNativeEventFilter
{
public:
    using ActionCallback = std::function<void()>;

    DesktopShortcutController();
    ~DesktopShortcutController() override;

    static QString defaultToggleChatShortcut();
    static QString defaultCaptureScreenShortcut();
    static QString defaultToggleVisibilityShortcut();
    static QString normalizeShortcutText(const QString &text);
    static bool validateShortcutText(const QString &text, QString *errorMessage = nullptr);

    void setActionCallback(DesktopShortcutAction action, ActionCallback callback);
    void applyShortcuts(
        bool enabled,
        const QString &toggleChatShortcut,
        const QString &captureShortcut,
        const QString &toggleVisibilityShortcut = defaultToggleVisibilityShortcut());
    void unregisterAll();

    DesktopShortcutSlotStatus slotStatus(DesktopShortcutAction action) const;
    QString statusSummary() const;

    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override;

private:
    DesktopShortcutSlotStatus registerSlot(
        int hotKeyId,
        const QString &shortcutText,
        const QString &actionTitle,
        bool isOffscreenPlatform);

    ActionCallback m_toggleChatCallback;
    ActionCallback m_captureScreenCallback;
    ActionCallback m_toggleVisibilityCallback;
    DesktopShortcutSlotStatus m_toggleChatStatus;
    DesktopShortcutSlotStatus m_captureScreenStatus;
    DesktopShortcutSlotStatus m_toggleVisibilityStatus;
    bool m_filterInstalled = false;
};
