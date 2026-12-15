#pragma once

#include "../agent_bridge/AgentHookManager.h"
#include "../config/AIConfig.h"
#include "../config/AppConfig.h"
#include "../ai/LLMTypes.h"
#include "../ai/LongTermMemoryTypes.h"
#include "../character/CharacterPackageRepository.h"
#include "../character/CharacterPersonaStore.h"
#include "../web/WebConfig.h"

#include <QDialog>
#include <QMap>
#include <QVector>

#include <functional>
#include <memory>

class QCheckBox;
class QCloseEvent;
class QComboBox;
class QCompleter;
class QDoubleSpinBox;
class QKeySequenceEdit;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QProcess;
class QPushButton;
class QSpinBox;
class QStringListModel;
class AIModelListFetcher;
class LLMProvider;
class WebChatManager;

class SettingsDialog : public QDialog
{
public:
    struct LongTermMemoryCallbacks
    {
        std::function<bool(const QString &, LongTermMemoryCategory, LongTermMemoryItem *, QString *)> addItem;
        std::function<bool(const QString &, const QString &, LongTermMemoryCategory, LongTermMemoryItem *, QString *)> updateItem;
        std::function<bool(const QString &, QString *)> removeItem;
        std::function<bool(QString *)> clearAll;
    };

    explicit SettingsDialog(
        const AIConfigStore &configStore,
        const AppConfig &appConfig,
        const WebConfig &webConfig,
        const QVector<ChatMessage> &conversationHistory,
        const QVector<LongTermMemoryItem> &longTermMemories,
        std::function<bool()> aiTestBlocked,
        std::function<void()> clearConversationHistoryCallback,
        std::function<void(const QString &, double)> playReminderSoundCallback,
        LongTermMemoryCallbacks longTermMemoryCallbacks,
        std::function<void(const QString &)> characterPersonaChangedCallback = {},
        QWidget *parent = nullptr);
    ~SettingsDialog() override;

    AIConfigStore aiConfigStore() const;
    AppConfig appConfig() const;
    WebConfig webConfig() const;
    void setRuntimeShortcutStatusSummary(const QString &summary);
    void setCurrentPageIndex(int index);

protected:
    void accept() override;
    void reject() override;
    void closeEvent(QCloseEvent *event) override;

private:
    struct ProviderSnapshot
    {
        QString displayName;
        QString protocol;
        QString baseUrl;
        QString apiKey;
        QString model;
        QString path;
        int timeoutMs = 0;
        int temperatureHundredths = 0;
        int maxTokens = 0;
        bool allowPlainApiKey = false;
        QStringList favoriteModels;
    };

    ProviderSnapshot providerSnapshotFromConfig(const QString &provider, const AIConfig &config) const;
    QMap<QString, ProviderSnapshot> currentProviderSnapshots() const;
    void captureInitialSettingsSnapshot();
    bool hasUnsavedChanges() const;
    QString providerDisplayLabel(const QString &provider) const;
    void rebuildProviderComboBoxes(const QString &selectedProviderId);
    void updateCustomProviderActionButtons(const QString &provider);
    void addCustomProvider();
    void renameCurrentCustomProvider();
    void deleteCurrentCustomProvider();
    void cacheCurrentProvider();
    void loadProviderConfig(const QString &provider);
    void switchProvider(const QString &provider);
    QString activeFormProtocol(const QString &provider) const;
    void updateCustomProtocolUi(const QString &provider, const QString &protocol);
    void handleCustomProtocolChanged();
    void updateResetProviderButtonText(const QString &provider);
    void resetCurrentProviderConfig();
    bool buildAIConfigStore(AIConfigStore *store, QString *errorMessage) const;
    AIConfig configFromForm(const QString &provider, QString *errorMessage = nullptr) const;
    AIConfig runtimeConfigFromForm(const QString &provider) const;
    QString decryptedApiKey(const AIConfig &config) const;
    void testConnection();
    void setTestStatus(const QString &message, const QString &state);
    void refreshModelSuggestionsAndFavoritesUi(bool rebuildComboItems = true);
    QString currentFormModelText() const;
    void toggleCurrentModelFavorite();
    void openModelPickerDialog();
    void clearConversationHistory();
    void reloadConversationHistoryList();
    QVector<ChatMessage> filteredConversationHistory() const;
    void exportConversationHistoryMarkdown();
    void exportConversationHistoryJson();
    void reloadLongTermMemoryList();
    void updateLongTermMemoryButtons();
    void addLongTermMemory();
    void editSelectedLongTermMemory();
    void removeSelectedLongTermMemory();
    void clearAllLongTermMemories();
    void reloadCharacterList(const QString &selectedCharacterId = {});
    void importCharacterArchive();
    void importCharacterFolder();
    bool importValidatedCharacterDirectory(
        const QString &resolvedSourceDir,
        const CharacterPackageValidationResult &validation);
    void deleteSelectedCharacter();
    void exportSelectedCharacter();
    void openUserCharacterDirectory();
    void loadSelectedCharacterPersona();
    void updateCharacterPersonaUiState();
    bool hasUnsavedCharacterPersonaDraft() const;
    bool saveSelectedCharacterPersona(bool showSuccessStatus = true);
    void resetSelectedCharacterPersona();
    bool handleCharacterSelectionChanged();
    bool confirmLeaveUnsavedCharacterPersonaDraft(const QString &actionDescription);
    void reloadReminderSoundList(const QString &selectedSoundId = {});
    QString selectedReminderSoundId() const;
    void updateReminderSoundButtons();
    void importReminderSound();
    void deleteSelectedReminderSound();
    void testSelectedReminderSound();
    void refreshWebCapabilityStatus();
    void syncWebModeControlsForProvider(const QString &provider);
    void cacheCurrentProviderWebMode();
    void testWebMode();
    void refreshAgentHookStatuses();
    void handleInstallOrFixAgentHook(AgentHookTarget target);
    void handleUninstallAgentHook(AgentHookTarget target);
    void cleanupAllExternalMountsAndStartup();
    void openAgentTemplatesDirectory();
    void testAgentBridgeConnection();
    void setAgentHookActionStatus(const QString &message, const QString &state = QString());
    void updateShortcutAndVisionUiState();

    QComboBox *m_providerComboBox = nullptr;
    QPushButton *m_addCustomProviderButton = nullptr;
    QPushButton *m_renameCustomProviderButton = nullptr;
    QPushButton *m_deleteCustomProviderButton = nullptr;
    QLabel *m_protocolRowLabel = nullptr;
    QComboBox *m_protocolComboBox = nullptr;
    QLineEdit *m_baseUrlEdit = nullptr;
    QLineEdit *m_apiKeyEdit = nullptr;
    QComboBox *m_modelComboBox = nullptr;
    QCompleter *m_modelCompleter = nullptr;
    QStringListModel *m_modelCompleterModel = nullptr;
    QPushButton *m_toggleFavoriteModelButton = nullptr;
    QPushButton *m_fetchModelsButton = nullptr;
    QLabel *m_favoriteModelsHintLabel = nullptr;
    QLineEdit *m_pathEdit = nullptr;
    QSpinBox *m_timeoutSpinBox = nullptr;
    QDoubleSpinBox *m_temperatureSpinBox = nullptr;
    QSpinBox *m_maxTokensSpinBox = nullptr;
    QPushButton *m_testConnectionButton = nullptr;
    QPushButton *m_resetProviderButton = nullptr;
    QLabel *m_testStatusLabel = nullptr;
    QCheckBox *m_allowPlainApiKeyCheckBox = nullptr;
    QCheckBox *m_launchAtStartupCheckBox = nullptr;
    QSpinBox *m_scaleSpinBox = nullptr;
    QComboBox *m_performanceModeComboBox = nullptr;
    QCheckBox *m_pauseWhenHiddenCheckBox = nullptr;
    QCheckBox *m_enableLazyLoadCheckBox = nullptr;
    QCheckBox *m_enableAnimationPrewarmCheckBox = nullptr;
    QSpinBox *m_animationCacheLimitSpinBox = nullptr;
    QCheckBox *m_unloadAnimationsWhenHiddenCheckBox = nullptr;
    QSpinBox *m_requestContextMessageLimitSpinBox = nullptr;
    QCheckBox *m_requestContextUseMaxCheckBox = nullptr;
    QSpinBox *m_requestContextMaxCharsSpinBox = nullptr;
    QSpinBox *m_memoryHistoryMessageLimitSpinBox = nullptr;
    QCheckBox *m_saveConversationHistoryCheckBox = nullptr;
    QCheckBox *m_saveAllConversationHistoryCheckBox = nullptr;
    QSpinBox *m_savedHistoryMessageLimitSpinBox = nullptr;
    QCheckBox *m_enableHistoryRecallCheckBox = nullptr;
    QPushButton *m_clearConversationHistoryButton = nullptr;
    QLabel *m_clearConversationStatusLabel = nullptr;
    QLineEdit *m_historySearchEdit = nullptr;
    QComboBox *m_historyProviderFilterComboBox = nullptr;
    QComboBox *m_historyModelFilterComboBox = nullptr;
    QListWidget *m_historyListWidget = nullptr;
    QPushButton *m_exportHistoryMarkdownButton = nullptr;
    QPushButton *m_exportHistoryJsonButton = nullptr;
    QCheckBox *m_enableLongTermMemoryCheckBox = nullptr;
    QCheckBox *m_autoExtractLongTermMemoryCheckBox = nullptr;
    QComboBox *m_memoryCategoryFilterComboBox = nullptr;
    QLineEdit *m_memorySearchEdit = nullptr;
    QListWidget *m_memoryListWidget = nullptr;
    QPushButton *m_addMemoryButton = nullptr;
    QPushButton *m_editMemoryButton = nullptr;
    QPushButton *m_removeMemoryButton = nullptr;
    QPushButton *m_clearMemoriesButton = nullptr;
    QLabel *m_memoryStatusLabel = nullptr;
    QLabel *m_webCapabilityStatusLabel = nullptr;
    QCheckBox *m_webEnabledCheckBox = nullptr;
    QCheckBox *m_webRememberToggleCheckBox = nullptr;
    QCheckBox *m_webDefaultOnCheckBox = nullptr;
    QLabel *m_webProviderModeRowLabel = nullptr;
    QComboBox *m_webProviderModeComboBox = nullptr;
    QSpinBox *m_webTimeoutSpinBox = nullptr;
    QCheckBox *m_webShowCitationsCheckBox = nullptr;
    QPushButton *m_testWebButton = nullptr;
    QLabel *m_webStatusLabel = nullptr;
    QComboBox *m_characterComboBox = nullptr;
    QPushButton *m_importCharacterZipButton = nullptr;
    QPushButton *m_importCharacterButton = nullptr;
    QPushButton *m_deleteCharacterButton = nullptr;
    QPushButton *m_exportCharacterButton = nullptr;
    QPushButton *m_openUserCharacterDirButton = nullptr;
    QLabel *m_characterStatusLabel = nullptr;
    QLabel *m_characterPersonaSourceLabel = nullptr;
    QPlainTextEdit *m_characterPersonaEdit = nullptr;
    QLabel *m_characterPersonaCountLabel = nullptr;
    QPushButton *m_saveCharacterPersonaButton = nullptr;
    QPushButton *m_resetCharacterPersonaButton = nullptr;
    QLabel *m_characterPersonaStatusLabel = nullptr;
    QCheckBox *m_enableTouchInteractionCheckBox = nullptr;
    QCheckBox *m_enableCharacterEffectsCheckBox = nullptr;
    QCheckBox *m_enableStartupGreetingCheckBox = nullptr;
    QCheckBox *m_enableProactiveCareCheckBox = nullptr;
    QSpinBox *m_sedentaryReminderMinutesSpinBox = nullptr;
    QCheckBox *m_enableAgentBridgeCheckBox = nullptr;
    QCheckBox *m_showAgentStatusBarCheckBox = nullptr;
    QCheckBox *m_pinAgentStatusBarCheckBox = nullptr;
    QComboBox *m_agentBubbleNotifyLevelComboBox = nullptr;
    QCheckBox *m_agentAlertSoundEnabledCheckBox = nullptr;
    QCheckBox *m_enableGlobalShortcutsCheckBox = nullptr;
    QKeySequenceEdit *m_toggleChatShortcutEdit = nullptr;
    QPushButton *m_clearToggleChatShortcutButton = nullptr;
    QPushButton *m_resetToggleChatShortcutButton = nullptr;
    QKeySequenceEdit *m_captureScreenShortcutEdit = nullptr;
    QPushButton *m_clearCaptureShortcutButton = nullptr;
    QPushButton *m_resetCaptureShortcutButton = nullptr;
    QKeySequenceEdit *m_toggleVisibilityShortcutEdit = nullptr;
    QPushButton *m_clearToggleVisibilityShortcutButton = nullptr;
    QPushButton *m_resetToggleVisibilityShortcutButton = nullptr;
    QLabel *m_shortcutStatusHintLabel = nullptr;
    QComboBox *m_visionProviderModeComboBox = nullptr;
    QLineEdit *m_visionModelOverrideEdit = nullptr;
    QPushButton *m_resetChatInputPositionButton = nullptr;
    QLabel *m_chatInputPositionStatusLabel = nullptr;
    QString m_runtimeShortcutStatusSummary;
    bool m_chatInputPositionResetRequested = false;
    QLabel *m_codexHookNameLabel = nullptr;
    QLabel *m_codexHookStatusLabel = nullptr;
    QPushButton *m_codexHookInstallButton = nullptr;
    QPushButton *m_codexHookUninstallButton = nullptr;
    QLabel *m_antigravityHookStatusLabel = nullptr;
    QPushButton *m_antigravityHookInstallButton = nullptr;
    QPushButton *m_antigravityHookUninstallButton = nullptr;
    QLabel *m_dshHookNameLabel = nullptr;
    QLabel *m_dshHookStatusLabel = nullptr;
    QPushButton *m_dshHookInstallButton = nullptr;
    QPushButton *m_dshHookUninstallButton = nullptr;
    QPushButton *m_openDshTemplatesButton = nullptr;
    QPushButton *m_refreshAgentHookButton = nullptr;
    QPushButton *m_testAgentBridgeButton = nullptr;
    QPushButton *m_cleanupExternalMountsButton = nullptr;
    QLabel *m_agentHookActionStatusLabel = nullptr;
    QListWidget *m_navigationList = nullptr;
    QProcess *m_agentBridgeTestProcess = nullptr;
    QCheckBox *m_reminderSoundEnabledCheckBox = nullptr;
    QSpinBox *m_reminderSoundVolumeSpinBox = nullptr;
    QComboBox *m_reminderSoundComboBox = nullptr;
    QPushButton *m_importReminderSoundButton = nullptr;
    QPushButton *m_deleteReminderSoundButton = nullptr;
    QPushButton *m_testReminderSoundButton = nullptr;
    QLabel *m_reminderSoundStatusLabel = nullptr;
    AIConfigStore m_configStore;
    AIConfigStore m_acceptedConfigStore;
    AppConfig m_appConfig;
    WebConfig m_webConfig;
    QVector<ChatMessage> m_conversationHistory;
    QVector<LongTermMemoryItem> m_longTermMemories;
    QString m_currentProvider;
    std::function<bool()> m_aiTestBlocked;
    std::function<void()> m_clearConversationHistory;
    std::function<void(const QString &, double)> m_playReminderSound;
    LongTermMemoryCallbacks m_longTermMemoryCallbacks;
    std::function<void(const QString &)> m_characterPersonaChanged;
    std::unique_ptr<LLMProvider> m_testProvider;
    std::unique_ptr<AIModelListFetcher> m_modelFetcher;
    std::unique_ptr<WebChatManager> m_webTestManager;
    QString m_initialActiveProvider;
    QMap<QString, ProviderSnapshot> m_initialProviderSnapshots;
    AppConfig m_initialAppConfig;
    WebConfig m_initialWebConfig;
    QString m_loadedPersonaCharacterId;
    QString m_savedCharacterPersona;
    QString m_savedPackagePersona;
    CharacterPersonaSource m_loadedPersonaSource = CharacterPersonaSource::ProgramDefault;
    bool m_loadedPersonaHasUserOverride = false;
    bool m_loadedPersonaIsUserPackage = false;
    bool m_suppressCharacterSelectionPrompt = false;
    bool m_hasAcceptedConfigStore = false;
};
