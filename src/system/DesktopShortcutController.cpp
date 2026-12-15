#include "DesktopShortcutController.h"

#include "../util/Logger.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QKeySequence>
#include <QStringList>
#include <QTimer>
#include <QtGlobal>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

#include <utility>

namespace
{
constexpr int ToggleChatHotKeyId = 0x5101;
constexpr int CaptureScreenHotKeyId = 0x5102;
constexpr int ToggleVisibilityHotKeyId = 0x5103;

bool isModifierOnlyKey(int key)
{
    return key == Qt::Key_Control
        || key == Qt::Key_Shift
        || key == Qt::Key_Alt
        || key == Qt::Key_Meta
        || key == Qt::Key_AltGr;
}

bool isFunctionKey(int key)
{
    return key >= Qt::Key_F1 && key <= Qt::Key_F24;
}

#ifdef Q_OS_WIN
bool qtKeyToWinVirtualKey(int qtKey, UINT *vkOut)
{
    if (vkOut == nullptr)
    {
        return false;
    }

    if (qtKey >= Qt::Key_A && qtKey <= Qt::Key_Z)
    {
        *vkOut = static_cast<UINT>('A' + (qtKey - Qt::Key_A));
        return true;
    }
    if (qtKey >= Qt::Key_0 && qtKey <= Qt::Key_9)
    {
        *vkOut = static_cast<UINT>('0' + (qtKey - Qt::Key_0));
        return true;
    }
    if (qtKey >= Qt::Key_F1 && qtKey <= Qt::Key_F24)
    {
        *vkOut = static_cast<UINT>(VK_F1 + (qtKey - Qt::Key_F1));
        return true;
    }

    switch (qtKey)
    {
    case Qt::Key_Space:
        *vkOut = VK_SPACE;
        return true;
    case Qt::Key_Tab:
        *vkOut = VK_TAB;
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        *vkOut = VK_RETURN;
        return true;
    case Qt::Key_Escape:
        *vkOut = VK_ESCAPE;
        return true;
    case Qt::Key_Backspace:
        *vkOut = VK_BACK;
        return true;
    case Qt::Key_Insert:
        *vkOut = VK_INSERT;
        return true;
    case Qt::Key_Delete:
        *vkOut = VK_DELETE;
        return true;
    case Qt::Key_Home:
        *vkOut = VK_HOME;
        return true;
    case Qt::Key_End:
        *vkOut = VK_END;
        return true;
    case Qt::Key_PageUp:
        *vkOut = VK_PRIOR;
        return true;
    case Qt::Key_PageDown:
        *vkOut = VK_NEXT;
        return true;
    case Qt::Key_Left:
        *vkOut = VK_LEFT;
        return true;
    case Qt::Key_Right:
        *vkOut = VK_RIGHT;
        return true;
    case Qt::Key_Up:
        *vkOut = VK_UP;
        return true;
    case Qt::Key_Down:
        *vkOut = VK_DOWN;
        return true;
    case Qt::Key_QuoteLeft:
    case Qt::Key_AsciiTilde:
        *vkOut = VK_OEM_3;
        return true;
    case Qt::Key_Minus:
    case Qt::Key_Underscore:
        *vkOut = VK_OEM_MINUS;
        return true;
    case Qt::Key_Equal:
    case Qt::Key_Plus:
        *vkOut = VK_OEM_PLUS;
        return true;
    case Qt::Key_BracketLeft:
    case Qt::Key_BraceLeft:
        *vkOut = VK_OEM_4;
        return true;
    case Qt::Key_BracketRight:
    case Qt::Key_BraceRight:
        *vkOut = VK_OEM_6;
        return true;
    case Qt::Key_Backslash:
    case Qt::Key_Bar:
        *vkOut = VK_OEM_5;
        return true;
    case Qt::Key_Semicolon:
    case Qt::Key_Colon:
        *vkOut = VK_OEM_1;
        return true;
    case Qt::Key_Apostrophe:
    case Qt::Key_QuoteDbl:
        *vkOut = VK_OEM_7;
        return true;
    case Qt::Key_Comma:
    case Qt::Key_Less:
        *vkOut = VK_OEM_COMMA;
        return true;
    case Qt::Key_Period:
    case Qt::Key_Greater:
        *vkOut = VK_OEM_PERIOD;
        return true;
    case Qt::Key_Slash:
    case Qt::Key_Question:
        *vkOut = VK_OEM_2;
        return true;
    default:
        return false;
    }
}

bool parseWinShortcut(const QString &normalizedText, UINT *modifiersOut, UINT *vkOut)
{
    if (modifiersOut == nullptr || vkOut == nullptr || normalizedText.trimmed().isEmpty())
    {
        return false;
    }

    const QKeySequence sequence = QKeySequence::fromString(normalizedText, QKeySequence::PortableText);
    if (sequence.count() != 1)
    {
        return false;
    }

    const QKeyCombination combination = sequence[0];
    const Qt::KeyboardModifiers qtMods = combination.keyboardModifiers();
    const int qtKey = combination.key();

    UINT vk = 0;
    if (!qtKeyToWinVirtualKey(qtKey, &vk))
    {
        return false;
    }

    UINT winMods = MOD_NOREPEAT;
    if (qtMods.testFlag(Qt::AltModifier))
    {
        winMods |= MOD_ALT;
    }
    if (qtMods.testFlag(Qt::ControlModifier))
    {
        winMods |= MOD_CONTROL;
    }
    if (qtMods.testFlag(Qt::ShiftModifier))
    {
        winMods |= MOD_SHIFT;
    }
    if (qtMods.testFlag(Qt::MetaModifier))
    {
        winMods |= MOD_WIN;
    }

    *modifiersOut = winMods;
    *vkOut = vk;
    return true;
}
#endif
}

DesktopShortcutController::DesktopShortcutController()
{
    if (QCoreApplication::instance() != nullptr)
    {
        QCoreApplication::instance()->installNativeEventFilter(this);
        m_filterInstalled = true;
    }
}

DesktopShortcutController::~DesktopShortcutController()
{
    unregisterAll();
    if (m_filterInstalled && QCoreApplication::instance() != nullptr)
    {
        QCoreApplication::instance()->removeNativeEventFilter(this);
        m_filterInstalled = false;
    }
}

QString DesktopShortcutController::defaultToggleChatShortcut()
{
    return QStringLiteral("Alt+Q");
}

QString DesktopShortcutController::defaultCaptureScreenShortcut()
{
    return QStringLiteral("Alt+S");
}

QString DesktopShortcutController::defaultToggleVisibilityShortcut()
{
    return QStringLiteral("Alt+H");
}

QString DesktopShortcutController::normalizeShortcutText(const QString &text)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
    {
        return {};
    }

    const QKeySequence sequence = QKeySequence::fromString(trimmed, QKeySequence::PortableText);
    if (sequence.isEmpty() || sequence.count() != 1)
    {
        return {};
    }

    const QKeyCombination combination = sequence[0];
    const int key = combination.key();
    const Qt::KeyboardModifiers mods = combination.keyboardModifiers();
    if (key == 0 || key == Qt::Key_unknown || isModifierOnlyKey(key))
    {
        return {};
    }

    const bool hasModifier = mods.testFlag(Qt::ControlModifier)
        || mods.testFlag(Qt::AltModifier)
        || mods.testFlag(Qt::ShiftModifier)
        || mods.testFlag(Qt::MetaModifier);
    if (!hasModifier && !isFunctionKey(key))
    {
        return {};
    }

    return sequence.toString(QKeySequence::PortableText);
}

bool DesktopShortcutController::validateShortcutText(const QString &text, QString *errorMessage)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
    {
        return true;
    }

    const QKeySequence sequence = QKeySequence::fromString(trimmed, QKeySequence::PortableText);
    if (sequence.isEmpty() || sequence.count() != 1)
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("无法识别快捷键“%1”，请使用单组组合键（例如 Alt+Q）。").arg(trimmed);
        }
        return false;
    }

    const QKeyCombination combination = sequence[0];
    const int key = combination.key();
    const Qt::KeyboardModifiers mods = combination.keyboardModifiers();
    if (key == 0 || key == Qt::Key_unknown || isModifierOnlyKey(key))
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("快捷键缺少有效主键，请补充字母、数字或功能键。");
        }
        return false;
    }

    const bool hasModifier = mods.testFlag(Qt::ControlModifier)
        || mods.testFlag(Qt::AltModifier)
        || mods.testFlag(Qt::ShiftModifier)
        || mods.testFlag(Qt::MetaModifier);
    if (!hasModifier && !isFunctionKey(key))
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("全局快捷键不能只用单个普通按键（“%1”），请搭配 Ctrl/Alt/Shift 或使用 F1–F12。").arg(trimmed);
        }
        return false;
    }

    return true;
}

void DesktopShortcutController::setActionCallback(DesktopShortcutAction action, ActionCallback callback)
{
    if (action == DesktopShortcutAction::ToggleChatInput)
    {
        m_toggleChatCallback = std::move(callback);
        return;
    }

    if (action == DesktopShortcutAction::TogglePetVisibility)
    {
        m_toggleVisibilityCallback = std::move(callback);
        return;
    }

    m_captureScreenCallback = std::move(callback);
}

void DesktopShortcutController::applyShortcuts(
    bool enabled,
    const QString &toggleChatShortcut,
    const QString &captureShortcut,
    const QString &toggleVisibilityShortcut)
{
    unregisterAll();

    const QString normalizedToggle = normalizeShortcutText(toggleChatShortcut);
    const QString normalizedCapture = normalizeShortcutText(captureShortcut);
    const QString normalizedVisibility = normalizeShortcutText(toggleVisibilityShortcut);

    if (!enabled)
    {
        m_toggleChatStatus = {false, false, false, normalizedToggle, QStringLiteral("全局快捷键已关闭")};
        m_captureScreenStatus = {false, false, false, normalizedCapture, QStringLiteral("全局快捷键已关闭")};
        m_toggleVisibilityStatus = {false, false, false, normalizedVisibility, QStringLiteral("全局快捷键已关闭")};
        return;
    }

    const bool hasGuiApp = qobject_cast<QGuiApplication *>(QCoreApplication::instance()) != nullptr;
    const bool isOffscreenPlatform = !hasGuiApp
        || QGuiApplication::platformName().compare(QStringLiteral("offscreen"), Qt::CaseInsensitive) == 0;

    m_toggleChatStatus = registerSlot(
        ToggleChatHotKeyId,
        normalizedToggle,
        QStringLiteral("呼出/收起对话"),
        isOffscreenPlatform);

    if (!normalizedCapture.isEmpty() && normalizedCapture == normalizedToggle)
    {
        m_captureScreenStatus = {
            true,
            false,
            true,
            normalizedCapture,
            QStringLiteral("框选识屏（%1）：与呼出对话快捷键重复").arg(normalizedCapture)
        };
    }
    else
    {
        m_captureScreenStatus = registerSlot(
            CaptureScreenHotKeyId,
            normalizedCapture,
            QStringLiteral("框选识屏"),
            isOffscreenPlatform);
    }

    if (!normalizedVisibility.isEmpty() && normalizedVisibility == normalizedToggle)
    {
        m_toggleVisibilityStatus = {
            true,
            false,
            true,
            normalizedVisibility,
            QStringLiteral("隐藏/显示桌宠（%1）：与呼出对话快捷键重复").arg(normalizedVisibility)
        };
    }
    else if (!normalizedVisibility.isEmpty() && normalizedVisibility == normalizedCapture)
    {
        m_toggleVisibilityStatus = {
            true,
            false,
            true,
            normalizedVisibility,
            QStringLiteral("隐藏/显示桌宠（%1）：与框选识屏快捷键重复").arg(normalizedVisibility)
        };
    }
    else
    {
        m_toggleVisibilityStatus = registerSlot(
            ToggleVisibilityHotKeyId,
            normalizedVisibility,
            QStringLiteral("隐藏/显示桌宠"),
            isOffscreenPlatform);
    }
}

void DesktopShortcutController::unregisterAll()
{
#ifdef Q_OS_WIN
    UnregisterHotKey(nullptr, ToggleChatHotKeyId);
    UnregisterHotKey(nullptr, CaptureScreenHotKeyId);
    UnregisterHotKey(nullptr, ToggleVisibilityHotKeyId);
#endif
}

DesktopShortcutSlotStatus DesktopShortcutController::slotStatus(DesktopShortcutAction action) const
{
    if (action == DesktopShortcutAction::ToggleChatInput)
    {
        return m_toggleChatStatus;
    }
    if (action == DesktopShortcutAction::TogglePetVisibility)
    {
        return m_toggleVisibilityStatus;
    }
    return m_captureScreenStatus;
}

QString DesktopShortcutController::statusSummary() const
{
    if (!m_toggleChatStatus.enabled && !m_captureScreenStatus.enabled && !m_toggleVisibilityStatus.enabled)
    {
        return QStringLiteral("全局快捷键当前已关闭。");
    }

    return QStringList{
        m_toggleChatStatus.message,
        m_captureScreenStatus.message,
        m_toggleVisibilityStatus.message
    }.join(QStringLiteral("；"));
}

bool DesktopShortcutController::nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result)
{
    Q_UNUSED(result);
#ifdef Q_OS_WIN
    if ((eventType == "windows_generic_MSG" || eventType == "windows_dispatcher_MSG") && message != nullptr)
    {
        const MSG *winMsg = static_cast<const MSG *>(message);
        if (winMsg->message == WM_HOTKEY)
        {
            const int hotKeyId = static_cast<int>(winMsg->wParam);
            if (hotKeyId == ToggleChatHotKeyId && m_toggleChatCallback)
            {
                const ActionCallback callback = m_toggleChatCallback;
                QTimer::singleShot(0, [callback]() {
                    callback();
                });
                return true;
            }
            if (hotKeyId == CaptureScreenHotKeyId && m_captureScreenCallback)
            {
                const ActionCallback callback = m_captureScreenCallback;
                QTimer::singleShot(0, [callback]() {
                    callback();
                });
                return true;
            }
            if (hotKeyId == ToggleVisibilityHotKeyId && m_toggleVisibilityCallback)
            {
                const ActionCallback callback = m_toggleVisibilityCallback;
                QTimer::singleShot(0, [callback]() {
                    callback();
                });
                return true;
            }
        }
    }
#else
    Q_UNUSED(eventType);
    Q_UNUSED(message);
#endif
    return false;
}

DesktopShortcutSlotStatus DesktopShortcutController::registerSlot(
    int hotKeyId,
    const QString &shortcutText,
    const QString &actionTitle,
    bool isOffscreenPlatform)
{
    if (shortcutText.isEmpty())
    {
        return {true, false, false, {}, QStringLiteral("%1：未设置快捷键").arg(actionTitle)};
    }

    if (isOffscreenPlatform)
    {
        return {true, true, false, shortcutText, QStringLiteral("%1（%2）：离线测试跳过系统注册").arg(actionTitle, shortcutText)};
    }

#ifdef Q_OS_WIN
    UINT modifiers = 0;
    UINT vk = 0;
    if (!parseWinShortcut(shortcutText, &modifiers, &vk))
    {
        return {
            true,
            false,
            true,
            shortcutText,
            QStringLiteral("%1（%2）：当前键位不受系统热键支持").arg(actionTitle, shortcutText)
        };
    }

    if (!RegisterHotKey(nullptr, hotKeyId, modifiers, vk))
    {
        const DWORD lastError = GetLastError();
        Logger::warning(QStringLiteral("RegisterHotKey failed: action=%1 shortcut=%2 winError=%3")
            .arg(actionTitle, shortcutText)
            .arg(static_cast<qulonglong>(lastError)));
        return {
            true,
            false,
            true,
            shortcutText,
            QStringLiteral("%1（%2）：已被其他程序占用，请在设置中更换").arg(actionTitle, shortcutText)
        };
    }

    return {true, true, false, shortcutText, QStringLiteral("%1（%2）：已生效").arg(actionTitle, shortcutText)};
#else
    Q_UNUSED(hotKeyId);
    return {true, false, false, shortcutText, QStringLiteral("%1（%2）：仅 Windows 支持全局热键").arg(actionTitle, shortcutText)};
#endif
}
