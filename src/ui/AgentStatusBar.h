#pragma once

#include "../agent_bridge/AgentStatusTypes.h"

#include <QMap>
#include <QRect>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVector>
#include <QWidget>
#include <QtGlobal>

#include <functional>
#include <memory>

class QEvent;
class QGridLayout;
class QLabel;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

class AgentStatusBar : public QWidget
{
public:
    explicit AgentStatusBar(QWidget *parent = nullptr);
    ~AgentStatusBar() override;

    void setDismissSessionCallback(std::function<void(const QString &sessionKey)> callback);
    void setPauseSessionCallback(std::function<void(const QString &sessionKey)> callback);
    void setActivateSessionCallback(std::function<void(const QString &sessionKey)> callback);
    void setActivateSourceCallback(std::function<void(const QString &source)> callback);
    void setCaptureForSessionCallback(std::function<void(const QString &sessionKey)> callback);
    void setCaptureForSourceCallback(std::function<void(const QString &source)> callback);
    void setClearAllCallback(std::function<void()> callback);
    void setClearCompletedCallback(std::function<void()> callback);
    void setTogglePinCallback(std::function<void(bool pinned)> callback);

    void setPinnedSources(const QStringList &sources, bool pinned);
    void setSessions(const QVector<AgentSessionSnapshot> &sessions, qint64 nowMs);
    void updateAnchorRect(const QRect &petVisibleRect);
    void setAlwaysOnTop(bool enabled);
    void hideDetailPopup();
    void hideAll();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void rebuildCapsules();
    void rebuildDetailPopup(qint64 nowMs);
    void handleCapsuleLeftClicked(const QString &source);
    void toggleDetailPopup(const QString &source = {});
    void updatePosition();
    void updateDetailPopupPosition();

    QVector<AgentSessionSnapshot> m_sessions;
    QRect m_anchorRect;
    qint64 m_lastNowMs = 0;
    QGridLayout *m_capsuleLayout = nullptr;
    std::unique_ptr<QWidget> m_detailPopup;
    QLabel *m_titleLabel = nullptr;
    QLabel *m_countLabel = nullptr;
    QTreeWidget *m_tree = nullptr;
    QMap<QString, QPushButton *> m_capsules;
    QMap<QString, QTreeWidgetItem *> m_rows;
    QSet<QString> m_showAllActivities;
    QString m_selectedSource;
    QTimer m_pendingCapsuleClickTimer;
    QString m_pendingCapsuleSource;
    QString m_suppressedClickSource;
    std::function<void()> m_clearCompletedCallback;
    std::function<void(const QString &)> m_dismissSessionCallback;
    std::function<void(const QString &)> m_pauseSessionCallback;
    std::function<void(const QString &)> m_activateSessionCallback;
    std::function<void(const QString &)> m_activateSourceCallback;
    std::function<void(const QString &)> m_captureForSessionCallback;
    std::function<void(const QString &)> m_captureForSourceCallback;
    std::function<void()> m_clearAllCallback;
    std::function<void(bool)> m_togglePinCallback;
    QStringList m_pinnedSources;
    bool m_pinned = false;
};
