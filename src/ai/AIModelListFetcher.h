#pragma once

#include "../config/AIConfig.h"

#include <QMetaObject>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>

#include <functional>

class QNetworkReply;

struct AIModelFetchResult
{
    bool success = false;
    QStringList models;
    int filteredOutCount = 0;
    int httpStatus = 0;
    QString errorMessage;
};

class AIModelListFetcher
{
public:
    using FetchCallback = std::function<void(const AIModelFetchResult &)>;

    AIModelListFetcher();
    ~AIModelListFetcher();

    bool isBusy() const;
    void cancel();
    void fetchModels(const AIConfig &runtimeConfig, FetchCallback callback);

    static QUrl buildModelsEndpointUrl(const AIConfig &config);
    static bool isLikelyNonChatModelId(const QString &modelId);
    static AIModelFetchResult parseModelsResponse(
        const QString &protocol,
        const QByteArray &body,
        int httpStatus);

private:
    void finishReply();
    void clearReply();
    void invokeCallback(const AIModelFetchResult &result);

    QNetworkAccessManager m_networkManager;
    QPointer<QNetworkReply> m_currentReply;
    QMetaObject::Connection m_finishedConnection;
    QTimer m_timeoutTimer;
    AIConfig m_currentConfig;
    FetchCallback m_callback;
};
