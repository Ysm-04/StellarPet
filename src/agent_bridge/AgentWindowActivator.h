#pragma once

#include "AgentStatusTypes.h"

#include <QSet>
#include <QString>
#include <QVector>
#include <QtGlobal>

struct CandidateWindowInfo
{
    quintptr windowHandle = 0;
    quint32 processId = 0;
    QString processName;
    QString windowTitle;
    bool isMinimized = false;
};

struct AgentWindowSwitchResult
{
    bool switched = false;
    bool launchedOrTrayWoken = false;
    bool restoredFromMinimized = false;
    quintptr targetWindowHandle = 0;
    QString matchedWindowTitle;
    QString message;
};

class AgentWindowActivator
{
public:
    static bool isHelperOrServiceExclusion(const QString &processNameLower);

    static int scoreCandidateWindow(
        const AgentSessionSnapshot &session,
        const CandidateWindowInfo &candidate,
        const QSet<quint32> &expandedSessionPidFamily);

    static int selectBestCandidateIndex(
        const AgentSessionSnapshot &session,
        const QVector<CandidateWindowInfo> &candidates,
        const QSet<quint32> &expandedSessionPidFamily);

    static AgentWindowSwitchResult activateSessionWindow(
        const AgentSessionSnapshot &session,
        bool allowLaunchOrWake = true);
    static bool sendCtrlVPasteToWindow(quintptr expectedWindowHandle);
    static bool isSessionHostDefinitelyExited(const AgentSessionSnapshot &session);
};
