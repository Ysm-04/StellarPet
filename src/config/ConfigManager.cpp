#include "ConfigManager.h"

#include "../system/DesktopShortcutController.h"
#include "../util/AppPaths.h"
#include "../util/Logger.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QSaveFile>
#include <QtGlobal>

namespace
{
const QString AppConfigFileName = QStringLiteral("app_config.json");
const QString AIConfigFileName = QStringLiteral("ai_config.json");
const QString ConversationHistoryFileName = QStringLiteral("conversation_history.json");
const QString LongTermMemoryFileName = QStringLiteral("long_term_memory.json");

QJsonObject windowObjectFromConfig(const AppConfig &config)
{
    QJsonObject window;
    window.insert(QStringLiteral("x"), config.windowPosition.x());
    window.insert(QStringLiteral("y"), config.windowPosition.y());
    if (config.hasChatInputPosition)
    {
        window.insert(QStringLiteral("chatInputX"), config.chatInputPosition.x());
        window.insert(QStringLiteral("chatInputY"), config.chatInputPosition.y());
    }
    window.insert(QStringLiteral("alwaysOnTop"), config.alwaysOnTop);
    window.insert(QStringLiteral("scale"), config.scale);
    return window;
}

QJsonObject systemObjectFromConfig(const AppConfig &config)
{
    QJsonObject system;
    system.insert(QStringLiteral("launchAtStartup"), config.launchAtStartup);
    return system;
}

QJsonObject performanceObjectFromConfig(const AppConfig &config)
{
    QJsonObject performance;
    performance.insert(QStringLiteral("mode"), config.performanceMode);
    performance.insert(QStringLiteral("pauseWhenHidden"), config.pauseWhenHidden);
    performance.insert(QStringLiteral("enableLazyLoad"), config.enableLazyLoad);
    performance.insert(QStringLiteral("enableAnimationPrewarm"), config.enableAnimationPrewarm);
    performance.insert(QStringLiteral("animationCacheLimitMb"), config.animationCacheLimitMb);
    performance.insert(QStringLiteral("unloadAnimationsWhenHidden"), config.unloadAnimationsWhenHidden);
    return performance;
}

QJsonObject chatObjectFromConfig(const AppConfig &config)
{
    QJsonObject chat;
    chat.insert(QStringLiteral("requestContextMessageLimit"), config.requestContextMessageLimit);
    chat.insert(QStringLiteral("requestContextUseMax"), config.requestContextUseMax);
    chat.insert(QStringLiteral("requestContextMaxChars"), config.requestContextMaxChars);
    chat.insert(QStringLiteral("memoryHistoryMessageLimit"), config.memoryHistoryMessageLimit);
    chat.insert(QStringLiteral("saveConversationHistory"), config.saveConversationHistory);
    chat.insert(QStringLiteral("saveAllConversationHistory"), config.saveAllConversationHistory);
    chat.insert(QStringLiteral("savedHistoryMessageLimit"), config.savedHistoryMessageLimit);
    chat.insert(QStringLiteral("enableHistoryRecall"), config.enableHistoryRecall);
    chat.insert(QStringLiteral("enableLongTermMemory"), config.enableLongTermMemory);
    chat.insert(QStringLiteral("autoExtractLongTermMemory"), config.autoExtractLongTermMemory);
    return chat;
}

QJsonObject characterObjectFromConfig(const AppConfig &config)
{
    QJsonObject character;
    character.insert(QStringLiteral("id"), config.characterId);
    return character;
}

QJsonObject reminderObjectFromConfig(const AppConfig &config)
{
    QJsonObject reminder;
    reminder.insert(QStringLiteral("soundId"), config.reminderSoundId);
    reminder.insert(QStringLiteral("soundEnabled"), config.reminderSoundEnabled);
    reminder.insert(QStringLiteral("soundVolume"), qBound(0.0, config.reminderSoundVolume, 1.0));
    return reminder;
}

QJsonObject interactionObjectFromConfig(const AppConfig &config)
{
    QJsonObject interaction;
    interaction.insert(QStringLiteral("enableTouchInteraction"), config.enableTouchInteraction);
    interaction.insert(QStringLiteral("enableCharacterEffects"), config.enableCharacterEffects);
    interaction.insert(QStringLiteral("enableStartupGreeting"), config.enableStartupGreeting);
    interaction.insert(QStringLiteral("enableProactiveCare"), config.enableProactiveCare);
    interaction.insert(QStringLiteral("sedentaryReminderMinutes"), qBound(30, config.sedentaryReminderMinutes, 180));
    return interaction;
}

QString normalizedAgentBubbleNotifyLevel(const QString &value)
{
    const QString lowered = value.trimmed().toLower();
    if (lowered == QStringLiteral("all") || lowered == QStringLiteral("silent"))
    {
        return lowered;
    }

    return QStringLiteral("attention");
}

QJsonObject agentBridgeObjectFromConfig(const AppConfig &config)
{
    QJsonObject agentBridge;
    agentBridge.insert(QStringLiteral("enableAgentBridge"), config.enableAgentBridge);
    agentBridge.insert(QStringLiteral("showAgentStatusBar"), config.showAgentStatusBar);
    agentBridge.insert(QStringLiteral("pinAgentStatusBar"), config.pinAgentStatusBar);
    agentBridge.insert(
        QStringLiteral("agentBubbleNotifyLevel"),
        normalizedAgentBubbleNotifyLevel(config.agentBubbleNotifyLevel));
    agentBridge.insert(QStringLiteral("agentAlertSoundEnabled"), config.agentAlertSoundEnabled);
    return agentBridge;
}

QString normalizedVisionProviderMode(const QString &value)
{
    const QString trimmed = value.trimmed().toLower();
    if (trimmed.isEmpty() || trimmed == QStringLiteral("follow"))
    {
        return QStringLiteral("follow");
    }

    const QString normalized = normalizeAIProviderId(trimmed);
    return isValidAIProviderId(normalized) ? normalized : QStringLiteral("follow");
}

QJsonObject visionAndShortcutsObjectFromConfig(const AppConfig &config)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("enableGlobalShortcuts"), config.enableGlobalShortcuts);
    obj.insert(QStringLiteral("toggleChatShortcut"), config.toggleChatShortcut.trimmed());
    obj.insert(QStringLiteral("captureScreenShortcut"), config.captureScreenShortcut.trimmed());
    obj.insert(QStringLiteral("toggleVisibilityShortcut"), config.toggleVisibilityShortcut.trimmed());
    obj.insert(QStringLiteral("visionProviderMode"), normalizedVisionProviderMode(config.visionProviderMode));
    obj.insert(QStringLiteral("visionModelOverride"), config.visionModelOverride.trimmed());
    return obj;
}

QString normalizedProviderName(const QString &provider)
{
    const QString normalized = normalizeAIProviderId(provider);
    return isValidAIProviderId(normalized) ? normalized : QStringLiteral("custom");
}

QJsonObject objectFromAIProviderConfig(const AIConfig &config)
{
    const QString provider = normalizedProviderName(config.provider);
    QJsonObject root;
    root.insert(QStringLiteral("provider"), provider);
    const QString customName = config.displayName.trimmed().left(40);
    if (isCustomAIProviderId(provider) && !customName.isEmpty())
    {
        root.insert(QStringLiteral("displayName"), customName);
    }
    root.insert(QStringLiteral("protocol"), config.protocol);
    root.insert(QStringLiteral("baseUrl"), config.baseUrl);
    root.insert(QStringLiteral("model"), config.model);
    root.insert(QStringLiteral("path"), config.path);
    root.insert(QStringLiteral("apiKeyStorage"), config.apiKeyStorage);
    root.insert(QStringLiteral("apiKeyEncrypted"), config.apiKeyEncrypted);
    root.insert(QStringLiteral("allowPlainApiKey"), config.allowPlainApiKey);
    if (config.allowPlainApiKey && config.apiKeyStorage == QStringLiteral("plain-json"))
    {
        root.insert(QStringLiteral("apiKey"), config.apiKey);
    }
    root.insert(QStringLiteral("stream"), config.stream);
    root.insert(QStringLiteral("timeoutMs"), config.timeoutMs);
    root.insert(QStringLiteral("temperature"), config.temperature);
    root.insert(QStringLiteral("maxTokens"), config.maxTokens);
    const QStringList favorites = sanitizeAIModelList(config.favoriteModels, MaxFavoriteAIModels);
    if (!favorites.isEmpty())
    {
        QJsonArray favArray;
        for (const QString &model : favorites)
        {
            favArray.append(model);
        }
        root.insert(QStringLiteral("favoriteModels"), favArray);
    }
    const QStringList cached = sanitizeAIModelList(config.cachedModels, MaxCachedAIModels);
    if (!cached.isEmpty())
    {
        QJsonArray cacheArray;
        for (const QString &model : cached)
        {
            cacheArray.append(model);
        }
        root.insert(QStringLiteral("cachedModels"), cacheArray);
    }
    return root;
}

QJsonObject objectFromAIConfigStore(const AIConfigStore &store)
{
    QJsonObject providers;
    for (auto iterator = store.providers.constBegin(); iterator != store.providers.constEnd(); ++iterator)
    {
        const QString provider = normalizedProviderName(iterator.key());
        AIConfig config = iterator.value();
        config.provider = provider;
        providers.insert(provider, objectFromAIProviderConfig(config));
    }

    QJsonObject root;
    const QString activeProvider = normalizedProviderName(store.activeProvider);
    root.insert(QStringLiteral("activeProvider"), activeProvider);
    root.insert(QStringLiteral("providers"), providers);
    return root;
}

AIConfig aiProviderConfigFromObject(const QString &provider, const QJsonObject &root)
{
    const QString normalizedProvider = normalizedProviderName(provider);
    AIConfig config = defaultAIConfigForProvider(normalizedProvider);
    config.provider = normalizedProvider;
    if (isCustomAIProviderId(normalizedProvider))
    {
        config.displayName = root.value(QStringLiteral("displayName")).toString().trimmed().left(40);
    }
    config.protocol = root.value(QStringLiteral("protocol")).toString(config.protocol);
    config.baseUrl = root.value(QStringLiteral("baseUrl")).toString(config.baseUrl);
    config.model = root.value(QStringLiteral("model")).toString(config.model);
    config.path = root.value(QStringLiteral("path")).toString(config.path);
    config.apiKeyStorage = root.value(QStringLiteral("apiKeyStorage")).toString(config.apiKeyStorage);
    config.apiKeyEncrypted = root.value(QStringLiteral("apiKeyEncrypted")).toString(config.apiKeyEncrypted);
    config.allowPlainApiKey = root.value(QStringLiteral("allowPlainApiKey")).toBool(config.allowPlainApiKey);
    if (config.allowPlainApiKey && config.apiKeyStorage == QStringLiteral("plain-json"))
    {
        config.apiKey = root.value(QStringLiteral("apiKey")).toString(config.apiKey);
    }
    config.stream = root.value(QStringLiteral("stream")).toBool(config.stream);
    config.timeoutMs = root.value(QStringLiteral("timeoutMs")).toInt(config.timeoutMs);
    config.temperature = root.value(QStringLiteral("temperature")).toDouble(config.temperature);
    config.maxTokens = root.value(QStringLiteral("maxTokens")).toInt(config.maxTokens);
    const auto readStringList = [](const QJsonArray &array, int maxCount) {
        QStringList raw;
        raw.reserve(array.size());
        for (const QJsonValue &val : array)
        {
            if (val.isString())
            {
                raw.append(val.toString());
            }
        }
        return sanitizeAIModelList(raw, maxCount);
    };
    config.favoriteModels = readStringList(root.value(QStringLiteral("favoriteModels")).toArray(), MaxFavoriteAIModels);
    config.cachedModels = readStringList(root.value(QStringLiteral("cachedModels")).toArray(), MaxCachedAIModels);
    return config;
}

AIConfig activeAIProviderConfig(const AIConfigStore &store)
{
    const QString activeProvider = normalizedProviderName(store.activeProvider);
    const auto iterator = store.providers.constFind(activeProvider);
    if (iterator != store.providers.constEnd())
    {
        return iterator.value();
    }

    return defaultAIConfigForProvider(activeProvider);
}
}

ConfigManager::ConfigManager() = default;

AppConfig ConfigManager::loadAppConfig() const
{
    AppConfig config;

    QFile file(appConfigPath());
    if (!file.exists())
    {
        return config;
    }

    if (!file.open(QIODevice::ReadOnly))
    {
        Logger::warning(QStringLiteral("Unable to read app config."));
        return config;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
    {
        file.close();
        backupBrokenConfig(appConfigPath(), QStringLiteral("app config"));
        Logger::warning(QStringLiteral("App config is broken; default config will be used."));
        return config;
    }

    const QJsonObject root = document.object();
    const QJsonObject window = root.value(QStringLiteral("window")).toObject();
    if (window.contains(QStringLiteral("x")) && window.contains(QStringLiteral("y")))
    {
        config.windowPosition = QPoint(
            window.value(QStringLiteral("x")).toInt(config.windowPosition.x()),
            window.value(QStringLiteral("y")).toInt(config.windowPosition.y()));
        config.hasWindowPosition = true;
    }

    if (window.contains(QStringLiteral("chatInputX")) && window.contains(QStringLiteral("chatInputY")))
    {
        config.chatInputPosition = QPoint(
            window.value(QStringLiteral("chatInputX")).toInt(),
            window.value(QStringLiteral("chatInputY")).toInt());
        config.hasChatInputPosition = true;
    }

    if (window.contains(QStringLiteral("alwaysOnTop")))
    {
        config.alwaysOnTop = window.value(QStringLiteral("alwaysOnTop")).toBool(config.alwaysOnTop);
    }

    if (window.contains(QStringLiteral("scale")))
    {
        config.scale = window.value(QStringLiteral("scale")).toDouble(config.scale);
    }

    const QJsonObject system = root.value(QStringLiteral("system")).toObject();
    if (system.contains(QStringLiteral("launchAtStartup")))
    {
        config.launchAtStartup = system.value(QStringLiteral("launchAtStartup")).toBool(config.launchAtStartup);
    }

    const QJsonObject performance = root.value(QStringLiteral("performance")).toObject();
    if (performance.contains(QStringLiteral("mode")))
    {
        config.performanceMode = performance.value(QStringLiteral("mode")).toString(config.performanceMode);
    }

    if (performance.contains(QStringLiteral("pauseWhenHidden")))
    {
        config.pauseWhenHidden = performance.value(QStringLiteral("pauseWhenHidden")).toBool(config.pauseWhenHidden);
    }

    if (performance.contains(QStringLiteral("enableLazyLoad")))
    {
        config.enableLazyLoad = performance.value(QStringLiteral("enableLazyLoad")).toBool(config.enableLazyLoad);
    }

    if (performance.contains(QStringLiteral("enableAnimationPrewarm")))
    {
        config.enableAnimationPrewarm = performance.value(QStringLiteral("enableAnimationPrewarm")).toBool(config.enableAnimationPrewarm);
    }

    if (performance.contains(QStringLiteral("animationCacheLimitMb")))
    {
        config.animationCacheLimitMb = performance.value(QStringLiteral("animationCacheLimitMb")).toInt(config.animationCacheLimitMb);
    }

    if (performance.contains(QStringLiteral("unloadAnimationsWhenHidden")))
    {
        config.unloadAnimationsWhenHidden = performance.value(QStringLiteral("unloadAnimationsWhenHidden")).toBool(config.unloadAnimationsWhenHidden);
    }

    const QJsonObject chat = root.value(QStringLiteral("chat")).toObject();
    if (chat.contains(QStringLiteral("requestContextMessageLimit")))
    {
        config.requestContextMessageLimit = chat.value(QStringLiteral("requestContextMessageLimit")).toInt(config.requestContextMessageLimit);
    }

    if (chat.contains(QStringLiteral("requestContextUseMax")))
    {
        config.requestContextUseMax = chat.value(QStringLiteral("requestContextUseMax")).toBool(config.requestContextUseMax);
    }

    if (chat.contains(QStringLiteral("requestContextMaxChars")))
    {
        config.requestContextMaxChars = qBound(
            4000,
            chat.value(QStringLiteral("requestContextMaxChars")).toInt(config.requestContextMaxChars),
            120000);
    }

    if (chat.contains(QStringLiteral("memoryHistoryMessageLimit")))
    {
        config.memoryHistoryMessageLimit = chat.value(QStringLiteral("memoryHistoryMessageLimit")).toInt(config.memoryHistoryMessageLimit);
    }

    if (chat.contains(QStringLiteral("saveConversationHistory")))
    {
        config.saveConversationHistory = chat.value(QStringLiteral("saveConversationHistory")).toBool(config.saveConversationHistory);
    }

    if (chat.contains(QStringLiteral("saveAllConversationHistory")))
    {
        config.saveAllConversationHistory = chat.value(QStringLiteral("saveAllConversationHistory")).toBool(config.saveAllConversationHistory);
    }

    if (chat.contains(QStringLiteral("savedHistoryMessageLimit")))
    {
        config.savedHistoryMessageLimit = chat.value(QStringLiteral("savedHistoryMessageLimit")).toInt(config.savedHistoryMessageLimit);
    }

    if (chat.contains(QStringLiteral("enableHistoryRecall")))
    {
        config.enableHistoryRecall = chat.value(QStringLiteral("enableHistoryRecall")).toBool(config.enableHistoryRecall);
    }

    if (chat.contains(QStringLiteral("enableLongTermMemory")))
    {
        config.enableLongTermMemory = chat.value(QStringLiteral("enableLongTermMemory")).toBool(config.enableLongTermMemory);
    }

    if (chat.contains(QStringLiteral("autoExtractLongTermMemory")))
    {
        config.autoExtractLongTermMemory = chat.value(QStringLiteral("autoExtractLongTermMemory")).toBool(config.autoExtractLongTermMemory);
    }

    const QJsonObject character = root.value(QStringLiteral("character")).toObject();
    if (character.contains(QStringLiteral("id")))
    {
        config.characterId = character.value(QStringLiteral("id")).toString(config.characterId).trimmed();
    }

    const QJsonObject reminder = root.value(QStringLiteral("reminder")).toObject();
    if (reminder.contains(QStringLiteral("soundId")))
    {
        config.reminderSoundId = reminder.value(QStringLiteral("soundId")).toString(config.reminderSoundId).trimmed();
        if (config.reminderSoundId.isEmpty())
        {
            config.reminderSoundId = QStringLiteral("reminder_default");
        }
    }

    if (reminder.contains(QStringLiteral("soundEnabled")))
    {
        config.reminderSoundEnabled = reminder.value(QStringLiteral("soundEnabled")).toBool(config.reminderSoundEnabled);
    }

    if (reminder.contains(QStringLiteral("soundVolume")))
    {
        config.reminderSoundVolume = qBound(0.0, reminder.value(QStringLiteral("soundVolume")).toDouble(config.reminderSoundVolume), 1.0);
    }

    const QJsonObject interaction = root.value(QStringLiteral("interaction")).toObject();
    config.enableCharacterEffects = interaction.value(QStringLiteral("enableCharacterEffects")).toBool(true);
    if (interaction.contains(QStringLiteral("enableTouchInteraction")))
    {
        config.enableTouchInteraction = interaction.value(QStringLiteral("enableTouchInteraction")).toBool(config.enableTouchInteraction);
    }

    if (interaction.contains(QStringLiteral("enableStartupGreeting")))
    {
        config.enableStartupGreeting = interaction.value(QStringLiteral("enableStartupGreeting")).toBool(config.enableStartupGreeting);
    }

    if (interaction.contains(QStringLiteral("enableProactiveCare")))
    {
        config.enableProactiveCare = interaction.value(QStringLiteral("enableProactiveCare")).toBool(config.enableProactiveCare);
    }

    if (interaction.contains(QStringLiteral("sedentaryReminderMinutes")))
    {
        config.sedentaryReminderMinutes = qBound(
            30,
            interaction.value(QStringLiteral("sedentaryReminderMinutes")).toInt(config.sedentaryReminderMinutes),
            180);
    }

    const QJsonObject agentBridge = root.value(QStringLiteral("agentBridge")).toObject();
    if (agentBridge.contains(QStringLiteral("enableAgentBridge")))
    {
        config.enableAgentBridge = agentBridge.value(QStringLiteral("enableAgentBridge")).toBool(config.enableAgentBridge);
    }

    if (agentBridge.contains(QStringLiteral("showAgentStatusBar")))
    {
        config.showAgentStatusBar = agentBridge.value(QStringLiteral("showAgentStatusBar")).toBool(config.showAgentStatusBar);
    }

    if (agentBridge.contains(QStringLiteral("pinAgentStatusBar")))
    {
        config.pinAgentStatusBar = agentBridge.value(QStringLiteral("pinAgentStatusBar")).toBool(config.pinAgentStatusBar);
    }

    if (agentBridge.contains(QStringLiteral("agentBubbleNotifyLevel")))
    {
        config.agentBubbleNotifyLevel = normalizedAgentBubbleNotifyLevel(
            agentBridge.value(QStringLiteral("agentBubbleNotifyLevel")).toString(config.agentBubbleNotifyLevel));
    }

    if (agentBridge.contains(QStringLiteral("agentAlertSoundEnabled")))
    {
        config.agentAlertSoundEnabled = agentBridge.value(QStringLiteral("agentAlertSoundEnabled")).toBool(config.agentAlertSoundEnabled);
    }

    const QJsonObject visionAndShortcuts = root.value(QStringLiteral("visionAndShortcuts")).toObject();
    if (visionAndShortcuts.contains(QStringLiteral("enableGlobalShortcuts")))
    {
        config.enableGlobalShortcuts = visionAndShortcuts.value(QStringLiteral("enableGlobalShortcuts")).toBool(config.enableGlobalShortcuts);
    }
    if (visionAndShortcuts.contains(QStringLiteral("toggleChatShortcut")))
    {
        const QString rawToggle = visionAndShortcuts.value(QStringLiteral("toggleChatShortcut")).toString().trimmed();
        if (rawToggle.isEmpty())
        {
            config.toggleChatShortcut.clear();
        }
        else
        {
            const QString normalized = DesktopShortcutController::normalizeShortcutText(rawToggle);
            config.toggleChatShortcut = normalized.isEmpty() ? config.toggleChatShortcut : normalized;
        }
    }
    if (visionAndShortcuts.contains(QStringLiteral("captureScreenShortcut")))
    {
        const QString rawCapture = visionAndShortcuts.value(QStringLiteral("captureScreenShortcut")).toString().trimmed();
        if (rawCapture.isEmpty())
        {
            config.captureScreenShortcut.clear();
        }
        else
        {
            const QString normalized = DesktopShortcutController::normalizeShortcutText(rawCapture);
            config.captureScreenShortcut = normalized.isEmpty() ? config.captureScreenShortcut : normalized;
        }
    }
    if (visionAndShortcuts.contains(QStringLiteral("toggleVisibilityShortcut")))
    {
        const QString rawHide = visionAndShortcuts.value(QStringLiteral("toggleVisibilityShortcut")).toString().trimmed();
        if (rawHide.isEmpty())
        {
            config.toggleVisibilityShortcut.clear();
        }
        else
        {
            const QString normalized = DesktopShortcutController::normalizeShortcutText(rawHide);
            config.toggleVisibilityShortcut = normalized.isEmpty() ? config.toggleVisibilityShortcut : normalized;
        }
    }
    if (visionAndShortcuts.contains(QStringLiteral("visionProviderMode")))
    {
        config.visionProviderMode = normalizedVisionProviderMode(
            visionAndShortcuts.value(QStringLiteral("visionProviderMode")).toString(config.visionProviderMode));
    }
    if (visionAndShortcuts.contains(QStringLiteral("visionModelOverride")))
    {
        config.visionModelOverride = visionAndShortcuts.value(QStringLiteral("visionModelOverride")).toString().trimmed();
    }

    return config;
}

AIConfigStore ConfigManager::loadAIConfigStore() const
{
    AIConfigStore store;

    QFile file(aiConfigPath());
    if (!file.exists())
    {
        return store;
    }

    if (!file.open(QIODevice::ReadOnly))
    {
        Logger::warning(QStringLiteral("Unable to read AI config."));
        return store;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
    {
        file.close();
        backupBrokenConfig(aiConfigPath(), QStringLiteral("AI config"));
        Logger::warning(QStringLiteral("AI config is broken; default config will be used."));
        return store;
    }

    const QJsonObject root = document.object();
    store.activeProvider = normalizedProviderName(root.value(QStringLiteral("activeProvider")).toString(store.activeProvider));

    const QJsonObject providers = root.value(QStringLiteral("providers")).toObject();
    for (auto iterator = providers.constBegin(); iterator != providers.constEnd(); ++iterator)
    {
        if (!iterator.value().isObject())
        {
            continue;
        }

        const QString provider = normalizedProviderName(iterator.key());
        store.providers.insert(provider, aiProviderConfigFromObject(provider, iterator.value().toObject()));
    }

    return store;
}

AIConfig ConfigManager::loadAIConfig() const
{
    return activeAIProviderConfig(loadAIConfigStore());
}

bool ConfigManager::saveAppConfig(const AppConfig &config) const
{
    const QString directoryPath = configDirectoryPath();
    QDir directory(directoryPath);
    if (!directory.exists() && !directory.mkpath(QStringLiteral(".")))
    {
        Logger::warning(QStringLiteral("Unable to create config directory."));
        return false;
    }

    QJsonObject root;
    QFile existingFile(appConfigPath());
    if (existingFile.exists() && existingFile.open(QIODevice::ReadOnly))
    {
        QJsonParseError parseError;
        const QJsonDocument existingDoc = QJsonDocument::fromJson(existingFile.readAll(), &parseError);
        existingFile.close();
        if (parseError.error == QJsonParseError::NoError && existingDoc.isObject())
        {
            const QJsonObject existingRoot = existingDoc.object();
            if (existingRoot.value(QStringLiteral("web")).isObject())
            {
                root.insert(QStringLiteral("web"), existingRoot.value(QStringLiteral("web")));
            }
            if (existingRoot.value(QStringLiteral("characterPersonas")).isObject())
            {
                root.insert(
                    QStringLiteral("characterPersonas"),
                    existingRoot.value(QStringLiteral("characterPersonas")));
            }
        }
    }
    root.insert(QStringLiteral("window"), windowObjectFromConfig(config));
    root.insert(QStringLiteral("system"), systemObjectFromConfig(config));
    root.insert(QStringLiteral("performance"), performanceObjectFromConfig(config));
    root.insert(QStringLiteral("chat"), chatObjectFromConfig(config));
    root.insert(QStringLiteral("character"), characterObjectFromConfig(config));
    root.insert(QStringLiteral("reminder"), reminderObjectFromConfig(config));
    root.insert(QStringLiteral("interaction"), interactionObjectFromConfig(config));
    root.insert(QStringLiteral("agentBridge"), agentBridgeObjectFromConfig(config));
    root.insert(QStringLiteral("visionAndShortcuts"), visionAndShortcutsObjectFromConfig(config));

    QSaveFile file(appConfigPath());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        Logger::warning(QStringLiteral("Unable to open app config for writing."));
        return false;
    }

    const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (file.write(payload) != payload.size() || !file.commit())
    {
        file.cancelWriting();
        Logger::warning(QStringLiteral("Unable to commit app config atomically."));
        return false;
    }

    return true;
}

bool ConfigManager::saveAIConfigStore(const AIConfigStore &store) const
{
    const QString directoryPath = configDirectoryPath();
    QDir directory(directoryPath);
    if (!directory.exists() && !directory.mkpath(QStringLiteral(".")))
    {
        Logger::warning(QStringLiteral("Unable to create config directory."));
        return false;
    }

    QSaveFile file(aiConfigPath());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        Logger::warning(QStringLiteral("Unable to open AI config for writing."));
        return false;
    }

    const QByteArray payload = QJsonDocument(objectFromAIConfigStore(store)).toJson(QJsonDocument::Indented);
    if (file.write(payload) != payload.size() || !file.commit())
    {
        file.cancelWriting();
        Logger::warning(QStringLiteral("Unable to commit AI config atomically."));
        return false;
    }

    return true;
}

QString ConfigManager::appConfigPath() const
{
    return QDir(configDirectoryPath()).filePath(AppConfigFileName);
}

QString ConfigManager::aiConfigPath() const
{
    return QDir(configDirectoryPath()).filePath(AIConfigFileName);
}

QString ConfigManager::conversationHistoryPath() const
{
    return QDir(configDirectoryPath()).filePath(ConversationHistoryFileName);
}

QString ConfigManager::longTermMemoryPath() const
{
    return QDir(configDirectoryPath()).filePath(LongTermMemoryFileName);
}

QString ConfigManager::characterPersonasPath() const
{
    return appConfigPath();
}

QString ConfigManager::configDirectoryPath() const
{
    return AppPaths::configDir();
}

void ConfigManager::backupBrokenConfig(const QString &filePath, const QString &configName) const
{
    QFile file(filePath);
    if (!file.exists())
    {
        return;
    }

    const QFileInfo fileInfo(filePath);
    const QString timestamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    QString backupPath = fileInfo.dir().filePath(
        fileInfo.completeBaseName() + QStringLiteral(".broken.") + timestamp + QStringLiteral(".json"));
    int suffix = 1;
    while (QFile::exists(backupPath))
    {
        backupPath = fileInfo.dir().filePath(
            fileInfo.completeBaseName()
            + QStringLiteral(".broken.")
            + timestamp
            + QStringLiteral("-")
            + QString::number(suffix)
            + QStringLiteral(".json"));
        ++suffix;
    }

    if (file.rename(backupPath))
    {
        Logger::warning(QStringLiteral("Broken %1 was backed up: %2").arg(configName, backupPath));
        return;
    }

    Logger::warning(QStringLiteral("Failed to back up broken %1: %2").arg(configName, filePath));
}
