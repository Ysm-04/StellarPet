#include "AIModelListFetcher.h"

#include "AIDiagnostics.h"
#include "../config/SecretStore.h"
#include "../util/Logger.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrlQuery>
#include <QtGlobal>

#include <utility>

namespace
{
QString trimTrailingSlashes(QString url)
{
    url = url.trimmed();
    while (url.endsWith(QLatin1Char('/')))
    {
        url.chop(1);
    }
    return url;
}

QString ensureLeadingSlash(QString path)
{
    if (!path.isEmpty() && !path.startsWith(QLatin1Char('/')))
    {
        path.prepend(QLatin1Char('/'));
    }
    return path;
}

bool endsWithVersionSegment(const QString &baseUrl)
{
    return baseUrl.endsWith(QStringLiteral("/v1"), Qt::CaseInsensitive)
        || baseUrl.endsWith(QStringLiteral("/v2"), Qt::CaseInsensitive)
        || baseUrl.endsWith(QStringLiteral("/v3"), Qt::CaseInsensitive)
        || baseUrl.endsWith(QStringLiteral("/v4"), Qt::CaseInsensitive);
}

QString stripGeminiModelPrefix(QString modelId)
{
    modelId = modelId.trimmed();
    if (modelId.startsWith(QStringLiteral("models/"), Qt::CaseInsensitive))
    {
        modelId.remove(0, QStringLiteral("models/").size());
    }
    return modelId.trimmed();
}

bool prepareKeyForModelFetch(AIConfig &config, QString *errorMessage)
{
    if (!config.apiKey.trimmed().isEmpty())
    {
        return true;
    }

    if (config.apiKeyStorage == QStringLiteral("windows-dpapi"))
    {
        if (config.apiKeyEncrypted.trimmed().isEmpty())
        {
            if (errorMessage != nullptr)
            {
                *errorMessage = QStringLiteral("请先填写 API Key。");
            }
            return false;
        }
        const SecretStore::Result result = SecretStore::unprotectText(config.apiKeyEncrypted);
        if (!result.success)
        {
            if (errorMessage != nullptr)
            {
                *errorMessage = QStringLiteral("API Key 解密失败，请重新输入 API Key。");
            }
            return false;
        }
        config.apiKey = result.value;
    }

    if (config.apiKey.trimmed().isEmpty())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("请先填写 API Key。");
        }
        return false;
    }
    return true;
}

bool supportsGeminiGenerateContent(const QJsonObject &modelObj)
{
    const QJsonArray methods = modelObj.value(QStringLiteral("supportedGenerationMethods")).toArray();
    if (methods.isEmpty())
    {
        return true;
    }

    for (const QJsonValue &methodVal : methods)
    {
        if (methodVal.toString().compare(QStringLiteral("generateContent"), Qt::CaseInsensitive) == 0)
        {
            return true;
        }
    }
    return false;
}
}

AIModelListFetcher::AIModelListFetcher()
{
    m_timeoutTimer.setSingleShot(true);
    QObject::connect(&m_timeoutTimer, &QTimer::timeout, [this]() {
        QPointer<QNetworkReply> reply = m_currentReply;
        clearReply();
        if (!reply.isNull())
        {
            reply->abort();
        }
        invokeCallback({false, {}, 0, 0, QStringLiteral("获取上游模型列表超时。")});
    });
}

AIModelListFetcher::~AIModelListFetcher()
{
    cancel();
}

bool AIModelListFetcher::isBusy() const
{
    return !m_currentReply.isNull();
}

void AIModelListFetcher::cancel()
{
    m_callback = nullptr;
    QPointer<QNetworkReply> reply = m_currentReply;
    clearReply();
    if (!reply.isNull())
    {
        reply->abort();
    }
}

QUrl AIModelListFetcher::buildModelsEndpointUrl(const AIConfig &config)
{
    const QString protocol = config.protocol.trimmed();
    QString baseUrl = trimTrailingSlashes(config.baseUrl);
    if (baseUrl.isEmpty())
    {
        return {};
    }

    if (protocol == QStringLiteral("google-generative-language"))
    {
        const qsizetype modelsIdx = baseUrl.indexOf(QStringLiteral("/models/"), 0, Qt::CaseInsensitive);
        if (modelsIdx >= 0)
        {
            baseUrl = baseUrl.left(modelsIdx) + QStringLiteral("/models");
        }
        else if (!baseUrl.endsWith(QStringLiteral("/models"), Qt::CaseInsensitive))
        {
            if (baseUrl.endsWith(QStringLiteral("/v1beta"), Qt::CaseInsensitive)
                || baseUrl.endsWith(QStringLiteral("/v1"), Qt::CaseInsensitive))
            {
                baseUrl += QStringLiteral("/models");
            }
            else
            {
                baseUrl += QStringLiteral("/v1beta/models");
            }
        }

        QUrl url(baseUrl);
        QUrlQuery query(url);
        if (!query.hasQueryItem(QStringLiteral("pageSize")))
        {
            query.addQueryItem(QStringLiteral("pageSize"), QStringLiteral("200"));
        }
        url.setQuery(query);
        return url;
    }

    if (protocol == QStringLiteral("anthropic-messages"))
    {
        if (baseUrl.endsWith(QStringLiteral("/v1/messages"), Qt::CaseInsensitive))
        {
            baseUrl.replace(baseUrl.size() - 12, 12, QStringLiteral("/v1/models"));
        }
        else if (baseUrl.endsWith(QStringLiteral("/messages"), Qt::CaseInsensitive))
        {
            baseUrl.replace(baseUrl.size() - 9, 9, QStringLiteral("/v1/models"));
        }
        else if (!baseUrl.endsWith(QStringLiteral("/models"), Qt::CaseInsensitive))
        {
            if (baseUrl.endsWith(QStringLiteral("/v1"), Qt::CaseInsensitive))
            {
                baseUrl += QStringLiteral("/models");
            }
            else
            {
                baseUrl += QStringLiteral("/v1/models");
            }
        }
        return QUrl(baseUrl);
    }

    // OpenAI Compatible 及其它兼容网关
    if (baseUrl.endsWith(QStringLiteral("/chat/completions"), Qt::CaseInsensitive))
    {
        baseUrl.replace(baseUrl.size() - 17, 17, QStringLiteral("/models"));
        return QUrl(baseUrl);
    }
    if (baseUrl.endsWith(QStringLiteral("/responses"), Qt::CaseInsensitive))
    {
        baseUrl.replace(baseUrl.size() - 10, 10, QStringLiteral("/models"));
        return QUrl(baseUrl);
    }
    if (baseUrl.endsWith(QStringLiteral("/models"), Qt::CaseInsensitive))
    {
        return QUrl(baseUrl);
    }

    const QString rawPath = ensureLeadingSlash(config.path.trimmed());
    QString pathPrefix;
    if (rawPath.endsWith(QStringLiteral("/chat/completions"), Qt::CaseInsensitive))
    {
        pathPrefix = rawPath.left(rawPath.size() - QStringLiteral("/chat/completions").size());
    }
    else if (rawPath.endsWith(QStringLiteral("/responses"), Qt::CaseInsensitive))
    {
        pathPrefix = rawPath.left(rawPath.size() - QStringLiteral("/responses").size());
    }

    if (!pathPrefix.isEmpty() && !baseUrl.endsWith(pathPrefix, Qt::CaseInsensitive))
    {
        return QUrl(baseUrl + pathPrefix + QStringLiteral("/models"));
    }

    if (endsWithVersionSegment(baseUrl))
    {
        return QUrl(baseUrl + QStringLiteral("/models"));
    }

    return QUrl(baseUrl + QStringLiteral("/v1/models"));
}

bool AIModelListFetcher::isLikelyNonChatModelId(const QString &modelId)
{
    const QString lower = modelId.trimmed().toLower();
    if (lower.isEmpty())
    {
        return true;
    }

    static const QStringList nonChatMarkers = {
        QStringLiteral("embedding"),
        QStringLiteral("rerank"),
        QStringLiteral("bge-"),
        QStringLiteral("moderation"),
        QStringLiteral("whisper"),
        QStringLiteral("tts-"),
        QStringLiteral("-tts"),
        QStringLiteral("cosyvoice"),
        QStringLiteral("paraformer"),
        QStringLiteral("sensevoice"),
        QStringLiteral("dall-e"),
        QStringLiteral("flux-"),
        QStringLiteral("stable-diffusion"),
        QStringLiteral("wanx"),
        QStringLiteral("cogview"),
        QStringLiteral("babbage-002"),
        QStringLiteral("davinci-002"),
    };

    for (const QString &marker : nonChatMarkers)
    {
        if (lower.contains(marker))
        {
            return true;
        }
    }
    return false;
}

AIModelFetchResult AIModelListFetcher::parseModelsResponse(
    const QString &protocol,
    const QByteArray &body,
    int httpStatus)
{
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || (!doc.isObject() && !doc.isArray()))
    {
        return {false, {}, 0, httpStatus, QStringLiteral("上游返回的模型列表不是有效 JSON。")};
    }

    if (doc.isObject())
    {
        const QJsonObject root = doc.object();
        if (AIDiagnostics::hasErrorPayload(root))
        {
            const QString bodyError = AIDiagnostics::errorMessageFromBody(body);
            return {
                false,
                {},
                0,
                httpStatus,
                bodyError.isEmpty() ? QStringLiteral("获取模型列表被上游拒绝。") : bodyError
            };
        }
    }

    if (protocol.trimmed() == QStringLiteral("google-generative-language"))
    {
        const QJsonArray modelsArray = doc.isObject()
            ? doc.object().value(QStringLiteral("models")).toArray()
            : doc.array();
        QStringList rawModels;
        int filteredOut = 0;
        for (const QJsonValue &val : modelsArray)
        {
            if (val.isString())
            {
                rawModels.append(stripGeminiModelPrefix(val.toString()));
                continue;
            }
            if (!val.isObject())
            {
                continue;
            }
            const QJsonObject obj = val.toObject();
            if (!supportsGeminiGenerateContent(obj))
            {
                ++filteredOut;
                continue;
            }
            QString id = stripGeminiModelPrefix(obj.value(QStringLiteral("name")).toString());
            if (id.isEmpty())
            {
                id = stripGeminiModelPrefix(obj.value(QStringLiteral("id")).toString());
            }
            if (!id.isEmpty())
            {
                rawModels.append(id);
            }
        }

        const QStringList sanitized = sanitizeAIModelList(rawModels, MaxCachedAIModels);
        if (sanitized.isEmpty())
        {
            return {false, {}, filteredOut, httpStatus, QStringLiteral("上游未返回可用对话模型。")};
        }
        return {true, sanitized, filteredOut, httpStatus, {}};
    }

    QJsonArray listArray;
    if (doc.isArray())
    {
        listArray = doc.array();
    }
    else
    {
        const QJsonObject root = doc.object();
        if (root.value(QStringLiteral("data")).isArray())
        {
            listArray = root.value(QStringLiteral("data")).toArray();
        }
        else if (root.value(QStringLiteral("models")).isArray())
        {
            listArray = root.value(QStringLiteral("models")).toArray();
        }
    }

    QStringList allModels;
    QStringList chatModels;
    int filteredOut = 0;
    for (const QJsonValue &val : listArray)
    {
        QString id;
        if (val.isString())
        {
            id = val.toString().trimmed();
        }
        else if (val.isObject())
        {
            const QJsonObject obj = val.toObject();
            id = obj.value(QStringLiteral("id")).toString().trimmed();
            if (id.isEmpty())
            {
                id = obj.value(QStringLiteral("name")).toString().trimmed();
            }
        }

        if (id.isEmpty())
        {
            continue;
        }
        allModels.append(id);
        if (isLikelyNonChatModelId(id))
        {
            ++filteredOut;
        }
        else
        {
            chatModels.append(id);
        }
    }

    if (!chatModels.isEmpty())
    {
        return {true, sanitizeAIModelList(chatModels, MaxCachedAIModels), filteredOut, httpStatus, {}};
    }

    const QStringList fallback = sanitizeAIModelList(allModels, MaxCachedAIModels);
    if (fallback.isEmpty())
    {
        return {false, {}, 0, httpStatus, QStringLiteral("上游返回的模型列表为空。")};
    }
    return {true, fallback, 0, httpStatus, {}};
}

void AIModelListFetcher::fetchModels(const AIConfig &runtimeConfig, FetchCallback callback)
{
    if (isBusy())
    {
        if (callback)
        {
            callback({false, {}, 0, 0, QStringLiteral("正在拉取模型列表，请稍候。")});
        }
        return;
    }

    m_callback = std::move(callback);

    AIConfig prepared = runtimeConfig;
    const QString protocol = prepared.protocol.trimmed();
    if (protocol != QStringLiteral("openai-compatible")
        && protocol != QStringLiteral("anthropic-messages")
        && protocol != QStringLiteral("google-generative-language"))
    {
        invokeCallback({false, {}, 0, 0, QStringLiteral("当前接口协议不支持模型列表拉取。")});
        return;
    }

    if (prepared.baseUrl.trimmed().isEmpty())
    {
        invokeCallback({false, {}, 0, 0, QStringLiteral("请先填写 Base URL。")});
        return;
    }

    QString keyError;
    if (!prepareKeyForModelFetch(prepared, &keyError))
    {
        invokeCallback({false, {}, 0, 0, keyError});
        return;
    }

    const QUrl url = buildModelsEndpointUrl(prepared);
    if (!url.isValid())
    {
        invokeCallback({false, {}, 0, 0, QStringLiteral("无法构建有效的模型列表请求地址。")});
        return;
    }

    m_currentConfig = prepared;
    QNetworkRequest request(url);
    request.setRawHeader("Accept", "application/json");
    if (protocol == QStringLiteral("anthropic-messages"))
    {
        request.setRawHeader("x-api-key", prepared.apiKey.toUtf8());
        request.setRawHeader("anthropic-version", "2023-06-01");
    }
    else if (protocol == QStringLiteral("google-generative-language"))
    {
        request.setRawHeader("x-goog-api-key", prepared.apiKey.toUtf8());
    }
    else
    {
        request.setRawHeader("Authorization", QByteArray("Bearer ") + prepared.apiKey.toUtf8());
    }

    Logger::info(QStringLiteral("Fetching upstream model list: provider=%1 protocol=%2 url=%3")
        .arg(prepared.provider, protocol, url.toString(QUrl::RemoveQuery)));

    m_currentReply = m_networkManager.get(request);
    m_finishedConnection = QObject::connect(m_currentReply, &QNetworkReply::finished, [this]() {
        finishReply();
    });
    m_timeoutTimer.start(qBound(5000, prepared.timeoutMs, 30000));
}

void AIModelListFetcher::finishReply()
{
    if (m_currentReply.isNull())
    {
        return;
    }

    QNetworkReply *reply = m_currentReply;
    const QByteArray body = reply->readAll();
    const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

    AIModelFetchResult result;
    if (reply->error() != QNetworkReply::NoError)
    {
        const QString bodyError = AIDiagnostics::errorMessageFromBody(body);
        QString errMsg = bodyError.isEmpty() ? reply->errorString() : bodyError;
        if (httpStatus == 404 || httpStatus == 405 || httpStatus == 501)
        {
            errMsg += QStringLiteral("（该中转站或模型网关可能未开放 /models 查询接口，仍可在输入框中手动填写模型名）");
        }
        Logger::warning(QStringLiteral("Model list fetch failed: provider=%1 httpStatus=%2 error=\"%3\"")
            .arg(m_currentConfig.provider)
            .arg(httpStatus)
            .arg(AIDiagnostics::oneLine(errMsg)));
        result = {false, {}, 0, httpStatus, errMsg};
    }
    else
    {
        result = parseModelsResponse(m_currentConfig.protocol, body, httpStatus);
        if (result.success)
        {
            Logger::info(QStringLiteral("Model list fetched: provider=%1 count=%2 filtered=%3")
                .arg(m_currentConfig.provider)
                .arg(result.models.size())
                .arg(result.filteredOutCount));
        }
    }

    clearReply();
    invokeCallback(result);
}

void AIModelListFetcher::clearReply()
{
    m_timeoutTimer.stop();
    QObject::disconnect(m_finishedConnection);
    m_finishedConnection = {};
    if (!m_currentReply.isNull())
    {
        QNetworkReply *reply = m_currentReply;
        m_currentReply.clear();
        reply->deleteLater();
    }
}

void AIModelListFetcher::invokeCallback(const AIModelFetchResult &result)
{
    FetchCallback callback = std::move(m_callback);
    m_callback = nullptr;
    if (callback)
    {
        callback(result);
    }
}
