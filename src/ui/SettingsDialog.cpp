#include "SettingsDialog.h"

#include "../ai/AIModelListFetcher.h"
#include "../ai/AIProviderFactory.h"
#include "../ai/LLMTypes.h"
#include "../ai/LongTermMemoryStore.h"
#include "../character/CharacterPackage.h"
#include "../character/CharacterPackageRepository.h"
#include "../config/SecretStore.h"
#include "../reminder/ReminderSoundRepository.h"
#include "../system/DesktopShortcutController.h"
#include "../system/StartupManager.h"
#include "../web/WebCapabilityDetector.h"
#include "../web/WebChatManager.h"
#include "../web/WebProtocolCodec.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QCompleter>
#include <QCoreApplication>
#include <QDate>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeySequence>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QPair>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFileInfo>
#include <QSaveFile>
#include <QScrollArea>
#include <QSet>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStringListModel>
#include <QStyle>
#include <QStringList>
#include <QTextStream>
#include <QTime>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>
#include <QtGlobal>

#include <algorithm>
#include <limits>
#include <utility>

namespace
{
QString normalizedProviderName(const QString &provider)
{
    const QString normalized = normalizeAIProviderId(provider);
    return isValidAIProviderId(normalized) ? normalized : QStringLiteral("custom");
}

QString providerDisplayName(const QString &provider)
{
    return aiProviderDisplayName(normalizedProviderName(provider));
}

void initializeProviderWebModes(WebConfig &webConfig, const AIConfigStore &store)
{
    QStringList providers = builtInAIProviderIds();
    providers.append(orderedCustomAIProviderIds(store));
    for (auto it = store.providers.constBegin(); it != store.providers.constEnd(); ++it)
    {
        const QString normalized = normalizedProviderName(it.key());
        if (!providers.contains(normalized))
        {
            providers.append(normalized);
        }
    }

    const QString legacyGlobalMode = WebCapabilityDetector::normalizedProviderMode(webConfig.providerMode);
    for (const QString &provider : providers)
    {
        const auto existingIt = webConfig.providerModes.constFind(provider);
        if (existingIt != webConfig.providerModes.constEnd())
        {
            webConfig.setModeForProvider(provider, WebCapabilityDetector::normalizedProviderMode(existingIt.value()));
            continue;
        }

        QString modeForGroup = QStringLiteral("auto");
        if (legacyGlobalMode != QStringLiteral("auto"))
        {
            AIConfig aiConfig = store.providers.value(provider, defaultAIConfigForProvider(provider));
            aiConfig.provider = provider;

            WebConfig autoProbe = webConfig;
            autoProbe.enabled = true;
            autoProbe.providerMode = QStringLiteral("auto");
            autoProbe.providerModes.clear();

            WebConfig manualProbe = webConfig;
            manualProbe.enabled = true;
            manualProbe.providerMode = legacyGlobalMode;
            manualProbe.providerModes.clear();

            const WebCapability autoCap = WebCapabilityDetector::detect(aiConfig, autoProbe);
            const WebCapability manualCap = WebCapabilityDetector::detect(aiConfig, manualProbe);
            if (!autoCap.supported && manualCap.supported)
            {
                modeForGroup = legacyGlobalMode;
            }
        }
        webConfig.setModeForProvider(provider, modeForGroup);
    }
}

QString userVisibleErrorMessage(const ChatResponse &response)
{
    QString message = response.errorMessage.trimmed();
    if (message.isEmpty())
    {
        message = QStringLiteral("未知错误。");
    }

    if (response.httpStatus > 0)
    {
        message = QStringLiteral("HTTP ") + QString::number(response.httpStatus) + QStringLiteral("：") + message;
    }

    return message;
}

const LongTermMemoryItem *findLongTermMemoryById(const QVector<LongTermMemoryItem> &items, const QString &id)
{
    for (const LongTermMemoryItem &item : items)
    {
        if (item.id == id)
        {
            return &item;
        }
    }

    return nullptr;
}

QString longTermMemoryTimeText(const QDateTime &dateTime)
{
    return dateTime.isValid()
        ? dateTime.toString(QStringLiteral("yyyy-MM-dd HH:mm"))
        : QStringLiteral("-");
}

QString webCapabilityDisplayText(const QString &providerDisplay, const WebCapability &capability)
{
    const QString state = capability.supported ? QStringLiteral("可用") : QStringLiteral("不可用");
    return QStringLiteral("当前服务商 [%1] 联网能力：%2。%3").arg(providerDisplay, state, capability.userMessage);
}

QString chatRoleDisplayText(const QString &role)
{
    if (role == QStringLiteral("user"))
    {
        return QStringLiteral("用户");
    }
    if (role == QStringLiteral("assistant"))
    {
        return QStringLiteral("桌宠");
    }
    if (role == QStringLiteral("system"))
    {
        return QStringLiteral("系统");
    }
    return role.trimmed().isEmpty() ? QStringLiteral("未知") : role.trimmed();
}

QString chatMetaText(const ChatMessage &message)
{
    QStringList parts;
    if (message.timestamp.isValid())
    {
        parts.append(message.timestamp.toString(QStringLiteral("yyyy-MM-dd HH:mm")));
    }
    if (!message.provider.trimmed().isEmpty())
    {
        parts.append(message.provider.trimmed());
    }
    if (!message.model.trimmed().isEmpty())
    {
        parts.append(message.model.trimmed());
    }
    return parts.join(QStringLiteral(" / "));
}

QString compactChatContent(const QString &content)
{
    QString compact = content.simplified();
    if (compact.size() > 120)
    {
        compact = compact.left(120) + QStringLiteral("...");
    }
    return compact;
}

QString markdownEscaped(QString text)
{
    text.replace(QLatin1Char('\r'), QString());
    return text;
}

QJsonObject jsonFromChatMessage(const ChatMessage &message)
{
    QJsonObject object;
    object.insert(QStringLiteral("role"), message.role);
    object.insert(QStringLiteral("content"), message.content);
    if (message.timestamp.isValid())
    {
        object.insert(QStringLiteral("timestamp"), message.timestamp.toString(Qt::ISODate));
    }
    if (!message.provider.trimmed().isEmpty())
    {
        object.insert(QStringLiteral("provider"), message.provider.trimmed());
    }
    if (!message.model.trimmed().isEmpty())
    {
        object.insert(QStringLiteral("model"), message.model.trimmed());
    }
    return object;
}

bool writeBytesAtomically(const QString &filePath, const QByteArray &payload, QString *errorMessage)
{
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly))
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("无法写入文件。");
        }
        return false;
    }

    const qint64 written = file.write(payload);
    if (written != payload.size())
    {
        file.cancelWriting();
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("写入文件不完整。");
        }
        return false;
    }

    if (!file.commit())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = QStringLiteral("提交文件失败。");
        }
        return false;
    }

    return true;
}

class LongTermMemoryEditDialog : public QDialog
{
public:
    explicit LongTermMemoryEditDialog(
        const LongTermMemoryItem *existingItem = nullptr,
        QWidget *parent = nullptr)
        : QDialog(parent)
        , m_categoryComboBox(new QComboBox(this))
        , m_contentEdit(new QPlainTextEdit(this))
        , m_lengthHintLabel(new QLabel(this))
    {
        setWindowTitle(existingItem == nullptr ? QStringLiteral("新增长期记忆") : QStringLiteral("编辑长期记忆"));
        setModal(true);
        resize(460, 260);

        m_categoryComboBox->addItem(QStringLiteral("个人画像"), longTermMemoryCategoryToString(LongTermMemoryCategory::Profile));
        m_categoryComboBox->addItem(QStringLiteral("偏好习惯"), longTermMemoryCategoryToString(LongTermMemoryCategory::Preference));
        m_categoryComboBox->addItem(QStringLiteral("项目背景"), longTermMemoryCategoryToString(LongTermMemoryCategory::Project));
        m_categoryComboBox->addItem(QStringLiteral("重要事实"), longTermMemoryCategoryToString(LongTermMemoryCategory::Fact));

        const LongTermMemoryCategory initialCategory = existingItem != nullptr
            ? existingItem->category
            : LongTermMemoryCategory::Fact;
        const int categoryIndex = m_categoryComboBox->findData(longTermMemoryCategoryToString(initialCategory));
        m_categoryComboBox->setCurrentIndex(categoryIndex >= 0 ? categoryIndex : 3);

        m_contentEdit->setPlaceholderText(QStringLiteral("例如：我偏好简洁直接的回答风格 / 目前正在开发 StellarPet 项目"));
        if (existingItem != nullptr)
        {
            m_contentEdit->setPlainText(existingItem->content);
        }

        m_lengthHintLabel->setObjectName(QStringLiteral("HintLabel"));
        m_lengthHintLabel->setWordWrap(true);
        updateLengthHint();

        auto *formLayout = new QFormLayout();
        formLayout->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
        formLayout->addRow(QStringLiteral("分类"), m_categoryComboBox);
        formLayout->addRow(QStringLiteral("内容"), m_contentEdit);

        auto *buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
        connect(buttonBox, &QDialogButtonBox::accepted, this, [this]() {
            accept();
        });
        connect(buttonBox, &QDialogButtonBox::rejected, this, [this]() {
            reject();
        });
        connect(m_contentEdit, &QPlainTextEdit::textChanged, this, [this]() {
            updateLengthHint();
        });

        auto *layout = new QVBoxLayout(this);
        layout->addLayout(formLayout);
        layout->addWidget(m_lengthHintLabel);
        layout->addWidget(buttonBox);
    }

    LongTermMemoryCategory category() const
    {
        return longTermMemoryCategoryFromString(m_categoryComboBox->currentData().toString());
    }

    QString content() const
    {
        return m_contentEdit->toPlainText().simplified();
    }

protected:
    void accept() override
    {
        const QString cleaned = content();
        if (cleaned.size() < 2)
        {
            QMessageBox::warning(this, windowTitle(), QStringLiteral("记忆内容至少需要 2 个有效字符。"));
            return;
        }

        if (cleaned.size() > LongTermMemoryStore::MaxContentChars)
        {
            QMessageBox::warning(
                this,
                windowTitle(),
                QStringLiteral("每条长期记忆最多 %1 字，当前为 %2 字，请适当精简。")
                    .arg(LongTermMemoryStore::MaxContentChars)
                    .arg(cleaned.size()));
            return;
        }

        if (LongTermMemoryStore::containsSensitiveSecret(cleaned))
        {
            QMessageBox::warning(
                this,
                windowTitle(),
                QStringLiteral("检测到疑似密钥、Token 或密码等敏感信息，长期记忆不会明文保存此类内容。"));
            return;
        }

        QDialog::accept();
    }

private:
    void updateLengthHint()
    {
        const int length = content().size();
        m_lengthHintLabel->setText(
            QStringLiteral("当前 %1 / %2 字（至少 2 字；严禁填写 API Key、Token 或密码等敏感凭据）。")
                .arg(length)
                .arg(LongTermMemoryStore::MaxContentChars));
    }

    QComboBox *m_categoryComboBox = nullptr;
    QPlainTextEdit *m_contentEdit = nullptr;
    QLabel *m_lengthHintLabel = nullptr;
};

class ScrollWheelGuard : public QObject
{
public:
    explicit ScrollWheelGuard(QObject *parent = nullptr)
        : QObject(parent)
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event != nullptr && event->type() == QEvent::Wheel)
        {
            if (auto *combo = qobject_cast<QComboBox *>(watched); combo != nullptr && combo->isEditable())
            {
                event->ignore();
                return true;
            }
            if (auto *editor = qobject_cast<QLineEdit *>(watched);
                editor != nullptr && qobject_cast<QComboBox *>(editor->parentWidget()) != nullptr)
            {
                event->ignore();
                return true;
            }
            if (auto *widget = qobject_cast<QWidget *>(watched); widget != nullptr && !widget->hasFocus())
            {
                event->ignore();
                return true;
            }
        }
        return QObject::eventFilter(watched, event);
    }
};

QScrollArea *wrapInScrollArea(QWidget *page, QWidget *parent)
{
    if (page != nullptr)
    {
        page->setObjectName(QStringLiteral("SettingsPageContent"));
    }

    auto *scrollArea = new QScrollArea(parent);
    scrollArea->setObjectName(QStringLiteral("SettingsPageScrollArea"));
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scrollArea->setWidget(page);
    return scrollArea;
}

void applyAgentHookStatusToRow(
    const AgentHookStatus &status,
    QLabel *statusLabel,
    QPushButton *installButton,
    QPushButton *uninstallButton)
{
    if (statusLabel == nullptr || installButton == nullptr || uninstallButton == nullptr)
    {
        return;
    }

    QString badgeText;
    QString badgeColor = QStringLiteral("#667085");
    QString installText = QStringLiteral("一键接入");
    bool canUninstall = false;

    switch (status.state)
    {
    case AgentHookInstallState::NotDetected:
        badgeText = QStringLiteral("未检测到目录");
        badgeColor = QStringLiteral("#667085");
        break;
    case AgentHookInstallState::NotInstalled:
        badgeText = QStringLiteral("未接入");
        badgeColor = QStringLiteral("#475467");
        break;
    case AgentHookInstallState::Installed:
        badgeText = QStringLiteral("已接入");
        badgeColor = QStringLiteral("#067647");
        installText = QStringLiteral("重新写入");
        canUninstall = true;
        break;
    case AgentHookInstallState::PathMismatch:
        badgeText = QStringLiteral("路径待修复");
        badgeColor = QStringLiteral("#b54708");
        installText = QStringLiteral("修复路径");
        canUninstall = true;
        break;
    case AgentHookInstallState::ConfigInvalid:
        badgeText = QStringLiteral("配置格式异常");
        badgeColor = QStringLiteral("#b42318");
        break;
    }

    statusLabel->setText(badgeText);
    statusLabel->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(badgeColor));
    statusLabel->setToolTip(QStringLiteral("%1\n配置文件：%2").arg(status.detail, status.configPath));
    installButton->setText(installText);
    uninstallButton->setEnabled(canUninstall);
}

QString locateAgentTemplatesDirectory()
{
    QStringList candidates;
    const QDir appDir(QCoreApplication::applicationDirPath());
    candidates.append(appDir.filePath(QStringLiteral("examples/agent_bridge")));
#ifdef PET_SOURCE_DIR
    candidates.append(QDir(QStringLiteral(PET_SOURCE_DIR)).filePath(QStringLiteral("examples/agent_bridge")));
#endif
    candidates.append(appDir.filePath(QStringLiteral("../examples/agent_bridge")));
    candidates.append(appDir.filePath(QStringLiteral("../../examples/agent_bridge")));

    for (const QString &candidate : candidates)
    {
        const QFileInfo info(candidate);
        if (info.exists() && info.isDir())
        {
            return QDir::cleanPath(info.absoluteFilePath());
        }
    }
    return {};
}

bool sameAppConfigForSettings(const AppConfig &left, const AppConfig &right)
{
    return left.hasChatInputPosition == right.hasChatInputPosition
        && (!left.hasChatInputPosition || left.chatInputPosition == right.chatInputPosition)
        && qRound(left.scale * 100.0) == qRound(right.scale * 100.0)
        && left.launchAtStartup == right.launchAtStartup
        && left.performanceMode == right.performanceMode
        && left.pauseWhenHidden == right.pauseWhenHidden
        && left.enableLazyLoad == right.enableLazyLoad
        && left.enableAnimationPrewarm == right.enableAnimationPrewarm
        && left.animationCacheLimitMb == right.animationCacheLimitMb
        && left.unloadAnimationsWhenHidden == right.unloadAnimationsWhenHidden
        && left.requestContextMessageLimit == right.requestContextMessageLimit
        && left.requestContextUseMax == right.requestContextUseMax
        && left.requestContextMaxChars == right.requestContextMaxChars
        && left.memoryHistoryMessageLimit == right.memoryHistoryMessageLimit
        && left.saveConversationHistory == right.saveConversationHistory
        && left.saveAllConversationHistory == right.saveAllConversationHistory
        && left.savedHistoryMessageLimit == right.savedHistoryMessageLimit
        && left.enableHistoryRecall == right.enableHistoryRecall
        && left.enableLongTermMemory == right.enableLongTermMemory
        && left.autoExtractLongTermMemory == right.autoExtractLongTermMemory
        && left.characterId == right.characterId
        && left.reminderSoundId == right.reminderSoundId
        && left.reminderSoundEnabled == right.reminderSoundEnabled
        && qRound(left.reminderSoundVolume * 100.0) == qRound(right.reminderSoundVolume * 100.0)
        && left.enableCharacterEffects == right.enableCharacterEffects
        && left.enableTouchInteraction == right.enableTouchInteraction
        && left.enableStartupGreeting == right.enableStartupGreeting
        && left.enableProactiveCare == right.enableProactiveCare
        && left.sedentaryReminderMinutes == right.sedentaryReminderMinutes
        && left.enableAgentBridge == right.enableAgentBridge
        && left.showAgentStatusBar == right.showAgentStatusBar
        && left.pinAgentStatusBar == right.pinAgentStatusBar
        && left.agentBubbleNotifyLevel == right.agentBubbleNotifyLevel
        && left.agentAlertSoundEnabled == right.agentAlertSoundEnabled
        && left.enableGlobalShortcuts == right.enableGlobalShortcuts
        && left.toggleChatShortcut == right.toggleChatShortcut
        && left.captureScreenShortcut == right.captureScreenShortcut
        && left.toggleVisibilityShortcut == right.toggleVisibilityShortcut
        && left.visionProviderMode == right.visionProviderMode
        && left.visionModelOverride == right.visionModelOverride;
}

bool sameWebConfigForSettings(const WebConfig &left, const WebConfig &right)
{
    return left.enabled == right.enabled
        && left.rememberLastToggle == right.rememberLastToggle
        && left.defaultToggleOn == right.defaultToggleOn
        && left.providerMode == right.providerMode
        && left.providerModes == right.providerModes
        && left.timeoutMs == right.timeoutMs
        && left.showCitations == right.showCitations;
}
}

SettingsDialog::SettingsDialog(
    const AIConfigStore &configStore,
    const AppConfig &appConfig,
    const WebConfig &webConfig,
    const QVector<ChatMessage> &conversationHistory,
    const QVector<LongTermMemoryItem> &longTermMemories,
    std::function<bool()> aiTestBlocked,
    std::function<void()> clearConversationHistoryCallback,
    std::function<void(const QString &, double)> playReminderSoundCallback,
    LongTermMemoryCallbacks longTermMemoryCallbacks,
    std::function<void(const QString &)> characterPersonaChangedCallback,
    QWidget *parent)
    : QDialog(parent)
    , m_providerComboBox(new QComboBox(this))
    , m_addCustomProviderButton(new QPushButton(QStringLiteral("+ 新增"), this))
    , m_renameCustomProviderButton(new QPushButton(QStringLiteral("重命名"), this))
    , m_deleteCustomProviderButton(new QPushButton(QStringLiteral("删除"), this))
    , m_protocolRowLabel(new QLabel(QStringLiteral("接口协议"), this))
    , m_protocolComboBox(new QComboBox(this))
    , m_baseUrlEdit(new QLineEdit(this))
    , m_apiKeyEdit(new QLineEdit(this))
    , m_modelComboBox(new QComboBox(this))
    , m_modelCompleter(new QCompleter(this))
    , m_modelCompleterModel(new QStringListModel(this))
    , m_toggleFavoriteModelButton(new QPushButton(QStringLiteral("☆ 收藏"), this))
    , m_fetchModelsButton(new QPushButton(QStringLiteral("获取 / 选择模型..."), this))
    , m_favoriteModelsHintLabel(new QLabel(this))
    , m_pathEdit(new QLineEdit(this))
    , m_timeoutSpinBox(new QSpinBox(this))
    , m_temperatureSpinBox(new QDoubleSpinBox(this))
    , m_maxTokensSpinBox(new QSpinBox(this))
    , m_testConnectionButton(new QPushButton(QStringLiteral("测试连接"), this))
    , m_resetProviderButton(new QPushButton(this))
    , m_allowPlainApiKeyCheckBox(new QCheckBox(QStringLiteral("允许在非 Windows 环境明文保存 API Key"), this))
    , m_launchAtStartupCheckBox(new QCheckBox(QStringLiteral("开机自启动"), this))
    , m_scaleSpinBox(new QSpinBox(this))
    , m_performanceModeComboBox(new QComboBox(this))
    , m_pauseWhenHiddenCheckBox(new QCheckBox(QStringLiteral("隐藏到托盘时暂停动画"), this))
    , m_enableLazyLoadCheckBox(new QCheckBox(QStringLiteral("启用动画懒加载"), this))
    , m_enableAnimationPrewarmCheckBox(new QCheckBox(QStringLiteral("启动后预热常用动画"), this))
    , m_animationCacheLimitSpinBox(new QSpinBox(this))
    , m_unloadAnimationsWhenHiddenCheckBox(new QCheckBox(QStringLiteral("隐藏时释放动画缓存"), this))
    , m_requestContextMessageLimitSpinBox(new QSpinBox(this))
    , m_requestContextUseMaxCheckBox(new QCheckBox(QStringLiteral("尽量全量发送（MAX，带安全字数保护）"), this))
    , m_requestContextMaxCharsSpinBox(new QSpinBox(this))
    , m_memoryHistoryMessageLimitSpinBox(new QSpinBox(this))
    , m_saveConversationHistoryCheckBox(new QCheckBox(QStringLiteral("保存聊天记录到本地"), this))
    , m_saveAllConversationHistoryCheckBox(new QCheckBox(QStringLiteral("全量保存本地记录（不限制条数）"), this))
    , m_savedHistoryMessageLimitSpinBox(new QSpinBox(this))
    , m_enableHistoryRecallCheckBox(new QCheckBox(QStringLiteral("启用早期对话按需检索（提问时从本地历史存档中召回相关旧对话）"), this))
    , m_clearConversationHistoryButton(new QPushButton(QStringLiteral("清空聊天记录"), this))
    , m_historySearchEdit(new QLineEdit(this))
    , m_historyProviderFilterComboBox(new QComboBox(this))
    , m_historyModelFilterComboBox(new QComboBox(this))
    , m_historyListWidget(new QListWidget(this))
    , m_exportHistoryMarkdownButton(new QPushButton(QStringLiteral("导出 Markdown"), this))
    , m_exportHistoryJsonButton(new QPushButton(QStringLiteral("导出 JSON"), this))
    , m_enableLongTermMemoryCheckBox(new QCheckBox(QStringLiteral("启用长期记忆（每轮对话自动附带已保存的个人偏好与背景）"), this))
    , m_autoExtractLongTermMemoryCheckBox(new QCheckBox(QStringLiteral("对话结束后后台自动提炼长期记忆（默认关闭，开启后会额外消耗少量 Token）"), this))
    , m_memoryCategoryFilterComboBox(new QComboBox(this))
    , m_memorySearchEdit(new QLineEdit(this))
    , m_memoryListWidget(new QListWidget(this))
    , m_addMemoryButton(new QPushButton(QStringLiteral("新增记忆"), this))
    , m_editMemoryButton(new QPushButton(QStringLiteral("编辑记忆"), this))
    , m_removeMemoryButton(new QPushButton(QStringLiteral("删除选中"), this))
    , m_clearMemoriesButton(new QPushButton(QStringLiteral("清空全部"), this))
    , m_memoryStatusLabel(new QLabel(this))
    , m_webCapabilityStatusLabel(new QLabel(this))
    , m_webEnabledCheckBox(new QCheckBox(QStringLiteral("启用联网模式"), this))
    , m_webRememberToggleCheckBox(new QCheckBox(QStringLiteral("记住输入框联网开关状态"), this))
    , m_webDefaultOnCheckBox(new QCheckBox(QStringLiteral("默认打开输入框联网开关"), this))
    , m_webProviderModeRowLabel(new QLabel(QStringLiteral("Provider 模式"), this))
    , m_webProviderModeComboBox(new QComboBox(this))
    , m_webTimeoutSpinBox(new QSpinBox(this))
    , m_webShowCitationsCheckBox(new QCheckBox(QStringLiteral("显示来源引用"), this))
    , m_testWebButton(new QPushButton(QStringLiteral("测试联网模式"), this))
    , m_webStatusLabel(new QLabel(this))
    , m_characterComboBox(new QComboBox(this))
    , m_importCharacterZipButton(new QPushButton(QStringLiteral("导入角色包 (.zip)"), this))
    , m_importCharacterButton(new QPushButton(QStringLiteral("导入文件夹"), this))
    , m_deleteCharacterButton(new QPushButton(QStringLiteral("删除角色"), this))
    , m_exportCharacterButton(new QPushButton(QStringLiteral("导出角色"), this))
    , m_openUserCharacterDirButton(new QPushButton(QStringLiteral("打开用户角色目录"), this))
    , m_characterStatusLabel(new QLabel(this))
    , m_characterPersonaSourceLabel(new QLabel(this))
    , m_characterPersonaEdit(new QPlainTextEdit(this))
    , m_characterPersonaCountLabel(new QLabel(this))
    , m_saveCharacterPersonaButton(new QPushButton(QStringLiteral("保存人设"), this))
    , m_resetCharacterPersonaButton(new QPushButton(QStringLiteral("恢复角色包默认"), this))
    , m_characterPersonaStatusLabel(new QLabel(this))
    , m_enableCharacterEffectsCheckBox(new QCheckBox(QStringLiteral("角色轻动效，仅对已声明角色生效"), this))
    , m_enableTouchInteractionCheckBox(new QCheckBox(QStringLiteral("启用触摸与拖拽微互动（单击身体、摸头与拖拽放手反馈，0 Token）"), this))
    , m_enableStartupGreetingCheckBox(new QCheckBox(QStringLiteral("启动时按当前时段问候一次"), this))
    , m_enableProactiveCareCheckBox(new QCheckBox(QStringLiteral("启用轻量久坐与深夜休息关怀（忙碌或隐藏时自动避让）"), this))
    , m_sedentaryReminderMinutesSpinBox(new QSpinBox(this))
    , m_enableAgentBridgeCheckBox(new QCheckBox(QStringLiteral("启用外部编程 Agent 本地状态联动（只读副屏，监听 StellarPet.AgentStatus.v1）"), this))
    , m_showAgentStatusBarCheckBox(new QCheckBox(QStringLiteral("在桌宠旁显示并行微型状态胶囊条"), this))
    , m_pinAgentStatusBarCheckBox(new QCheckBox(QStringLiteral("常驻显示已接入的 Agent 胶囊（空闲时也可双击唤起客户端）"), this))
    , m_agentBubbleNotifyLevelComboBox(new QComboBox(this))
    , m_agentAlertSoundEnabledCheckBox(new QCheckBox(QStringLiteral("待确认或异常时播放提示音（默认关闭，不发重复托盘通知）"), this))
    , m_enableGlobalShortcutsCheckBox(new QCheckBox(QStringLiteral("启用全局快捷键（Windows 桌面全局呼出、识屏与一键隐藏）"), this))
    , m_toggleChatShortcutEdit(new QKeySequenceEdit(this))
    , m_clearToggleChatShortcutButton(new QPushButton(QStringLiteral("清空"), this))
    , m_resetToggleChatShortcutButton(new QPushButton(QStringLiteral("默认 Alt+Q"), this))
    , m_captureScreenShortcutEdit(new QKeySequenceEdit(this))
    , m_clearCaptureShortcutButton(new QPushButton(QStringLiteral("清空"), this))
    , m_resetCaptureShortcutButton(new QPushButton(QStringLiteral("默认 Alt+S"), this))
    , m_toggleVisibilityShortcutEdit(new QKeySequenceEdit(this))
    , m_clearToggleVisibilityShortcutButton(new QPushButton(QStringLiteral("清空"), this))
    , m_resetToggleVisibilityShortcutButton(new QPushButton(QStringLiteral("默认 Alt+H"), this))
    , m_shortcutStatusHintLabel(new QLabel(this))
    , m_visionProviderModeComboBox(new QComboBox(this))
    , m_visionModelOverrideEdit(new QLineEdit(this))
    , m_resetChatInputPositionButton(new QPushButton(QStringLiteral("重置默认位置"), this))
    , m_chatInputPositionStatusLabel(new QLabel(this))
    , m_codexHookNameLabel(new QLabel(QStringLiteral("Codex"), this))
    , m_codexHookStatusLabel(new QLabel(this))
    , m_codexHookInstallButton(new QPushButton(QStringLiteral("一键接入"), this))
    , m_codexHookUninstallButton(new QPushButton(QStringLiteral("解除接入"), this))
    , m_antigravityHookStatusLabel(new QLabel(this))
    , m_antigravityHookInstallButton(new QPushButton(QStringLiteral("一键接入"), this))
    , m_antigravityHookUninstallButton(new QPushButton(QStringLiteral("解除接入"), this))
    , m_dshHookNameLabel(new QLabel(QStringLiteral("DSH"), this))
    , m_dshHookStatusLabel(new QLabel(this))
    , m_dshHookInstallButton(new QPushButton(QStringLiteral("一键接入"), this))
    , m_dshHookUninstallButton(new QPushButton(QStringLiteral("解除接入"), this))
    , m_openDshTemplatesButton(new QPushButton(QStringLiteral("打开模板目录"), this))
    , m_refreshAgentHookButton(new QPushButton(QStringLiteral("刷新状态"), this))
    , m_testAgentBridgeButton(new QPushButton(QStringLiteral("测试联动"), this))
    , m_cleanupExternalMountsButton(new QPushButton(QStringLiteral("一键清理外部挂载与自启"), this))
    , m_agentHookActionStatusLabel(new QLabel(this))
    , m_reminderSoundEnabledCheckBox(new QCheckBox(QStringLiteral("启用通知提示音（需在上方开启 Agent 待确认/异常提示音）"), this))
    , m_reminderSoundVolumeSpinBox(new QSpinBox(this))
    , m_reminderSoundComboBox(new QComboBox(this))
    , m_importReminderSoundButton(new QPushButton(QStringLiteral("导入音效"), this))
    , m_deleteReminderSoundButton(new QPushButton(QStringLiteral("删除音效"), this))
    , m_testReminderSoundButton(new QPushButton(QStringLiteral("试听"), this))
    , m_reminderSoundStatusLabel(new QLabel(this))
    , m_configStore(configStore)
    , m_appConfig(appConfig)
    , m_webConfig(webConfig)
    , m_conversationHistory(conversationHistory)
    , m_longTermMemories(longTermMemories)
    , m_aiTestBlocked(std::move(aiTestBlocked))
    , m_clearConversationHistory(std::move(clearConversationHistoryCallback))
    , m_playReminderSound(std::move(playReminderSoundCallback))
    , m_longTermMemoryCallbacks(std::move(longTermMemoryCallbacks))
    , m_characterPersonaChanged(std::move(characterPersonaChangedCallback))
    , m_modelFetcher(std::make_unique<AIModelListFetcher>())
    , m_webTestManager(std::make_unique<WebChatManager>())
{
    setWindowTitle(QStringLiteral("设置"));
    setModal(true);
    setMinimumSize(640, 420);
    resize(760, 520);

    for (const QString &customId : orderedCustomAIProviderIds(m_configStore))
    {
        if (!m_configStore.providers.contains(customId))
        {
            m_configStore.providers.insert(customId, defaultAIConfigForProvider(customId));
        }
    }

    initializeProviderWebModes(m_webConfig, m_configStore);

    m_addCustomProviderButton->setToolTip(QStringLiteral("新增一个独立自定义服务商槽位（适合多中转站/Ollama 并存切换）"));
    m_renameCustomProviderButton->setToolTip(QStringLiteral("为当前选中的自定义服务商设置备注名称"));
    m_deleteCustomProviderButton->setToolTip(QStringLiteral("删除当前自定义服务商槽位（至少保留 1 个）"));

    m_modelComboBox->setObjectName(QStringLiteral("ModelComboBox"));
    m_modelComboBox->setEditable(true);
    m_modelComboBox->setInsertPolicy(QComboBox::NoInsert);
    m_modelComboBox->setMaxVisibleItems(12);
    m_modelComboBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_modelCompleter->setModel(m_modelCompleterModel);
    m_modelCompleter->setCaseSensitivity(Qt::CaseInsensitive);
    m_modelCompleter->setFilterMode(Qt::MatchContains);
    m_modelCompleter->setCompletionMode(QCompleter::PopupCompletion);
    m_modelComboBox->setCompleter(m_modelCompleter);
    if (QLineEdit *modelLineEdit = m_modelComboBox->lineEdit())
    {
        modelLineEdit->setPlaceholderText(QStringLiteral("可手动输入模型 ID；已收藏模型可点右侧箭头下拉快选"));
    }
    m_toggleFavoriteModelButton->setToolTip(QStringLiteral("将当前 Model 收藏为常用模型（同步显示在设置页下拉与桌宠右键菜单）"));
    m_fetchModelsButton->setToolTip(QStringLiteral("从当前服务商拉取可用模型列表，支持关键字检索与多选收藏"));
    m_favoriteModelsHintLabel->setObjectName(QStringLiteral("HintLabel"));
    m_favoriteModelsHintLabel->setWordWrap(true);

    m_protocolComboBox->addItem(QStringLiteral("OpenAI Compatible"), QStringLiteral("openai-compatible"));
    m_protocolComboBox->addItem(QStringLiteral("Anthropic Messages 原生"), QStringLiteral("anthropic-messages"));
    m_protocolComboBox->addItem(QStringLiteral("Google Gemini 原生"), QStringLiteral("google-generative-language"));

    QString activeProvider = normalizedProviderName(m_configStore.activeProvider);
    if (isCustomAIProviderId(activeProvider) && !m_configStore.providers.contains(activeProvider))
    {
        activeProvider = orderedCustomAIProviderIds(m_configStore).first();
    }
    rebuildProviderComboBoxes(activeProvider);

    m_apiKeyEdit->setEchoMode(QLineEdit::Password);

    m_timeoutSpinBox->setRange(1000, 300000);
    m_timeoutSpinBox->setSingleStep(1000);
    m_timeoutSpinBox->setSuffix(QStringLiteral(" ms"));

    m_temperatureSpinBox->setRange(0.0, 2.0);
    m_temperatureSpinBox->setSingleStep(0.1);
    m_temperatureSpinBox->setDecimals(2);

    m_maxTokensSpinBox->setRange(1, 200000);
    m_maxTokensSpinBox->setToolTip(QStringLiteral("单次回复最大输出 Token 数（包含推理模型的内部思考长度，默认 8192）。"));

    m_scaleSpinBox->setRange(50, 200);
    m_scaleSpinBox->setSingleStep(10);
    m_scaleSpinBox->setSuffix(QStringLiteral("%"));
    m_scaleSpinBox->setValue(qRound(qBound(0.5, m_appConfig.scale, 2.0) * 100.0));
    m_launchAtStartupCheckBox->setChecked(m_appConfig.launchAtStartup);

    m_performanceModeComboBox->addItem(QStringLiteral("标准"), QStringLiteral("standard"));
    m_performanceModeComboBox->addItem(QStringLiteral("低功耗"), QStringLiteral("low-power"));
    const int performanceModeIndex = m_performanceModeComboBox->findData(m_appConfig.performanceMode);
    m_performanceModeComboBox->setCurrentIndex(performanceModeIndex >= 0 ? performanceModeIndex : 0);

    m_pauseWhenHiddenCheckBox->setChecked(m_appConfig.pauseWhenHidden);
    m_enableLazyLoadCheckBox->setChecked(m_appConfig.enableLazyLoad);
    m_enableAnimationPrewarmCheckBox->setChecked(m_appConfig.enableAnimationPrewarm);
    m_animationCacheLimitSpinBox->setRange(64, 1024);
    m_animationCacheLimitSpinBox->setSingleStep(16);
    m_animationCacheLimitSpinBox->setSuffix(QStringLiteral(" MB"));
    m_animationCacheLimitSpinBox->setValue(qBound(64, m_appConfig.animationCacheLimitMb, 1024));
    m_unloadAnimationsWhenHiddenCheckBox->setChecked(m_appConfig.unloadAnimationsWhenHidden);

    m_enableAgentBridgeCheckBox->setChecked(m_appConfig.enableAgentBridge);
    m_showAgentStatusBarCheckBox->setChecked(m_appConfig.showAgentStatusBar);
    m_pinAgentStatusBarCheckBox->setChecked(m_appConfig.pinAgentStatusBar);
    m_agentBubbleNotifyLevelComboBox->addItem(QStringLiteral("仅待确认与异常（推荐）"), QStringLiteral("attention"));
    m_agentBubbleNotifyLevelComboBox->addItem(QStringLiteral("全部状态跃迁（含开始与完成）"), QStringLiteral("all"));
    m_agentBubbleNotifyLevelComboBox->addItem(QStringLiteral("静默（仅胶囊与动画）"), QStringLiteral("silent"));
    const int notifyLevelIndex = m_agentBubbleNotifyLevelComboBox->findData(m_appConfig.agentBubbleNotifyLevel.trimmed().toLower());
    m_agentBubbleNotifyLevelComboBox->setCurrentIndex(notifyLevelIndex >= 0 ? notifyLevelIndex : 0);
    m_agentAlertSoundEnabledCheckBox->setChecked(m_appConfig.agentAlertSoundEnabled);
    m_showAgentStatusBarCheckBox->setEnabled(m_appConfig.enableAgentBridge);
    m_pinAgentStatusBarCheckBox->setEnabled(m_appConfig.enableAgentBridge && m_appConfig.showAgentStatusBar);
    m_agentBubbleNotifyLevelComboBox->setEnabled(m_appConfig.enableAgentBridge);
    m_agentAlertSoundEnabledCheckBox->setEnabled(m_appConfig.enableAgentBridge);

    m_enableGlobalShortcutsCheckBox->setChecked(m_appConfig.enableGlobalShortcuts);
    m_toggleChatShortcutEdit->setKeySequence(
        QKeySequence::fromString(m_appConfig.toggleChatShortcut, QKeySequence::PortableText));
    m_captureScreenShortcutEdit->setKeySequence(
        QKeySequence::fromString(m_appConfig.captureScreenShortcut, QKeySequence::PortableText));
    m_toggleVisibilityShortcutEdit->setKeySequence(
        QKeySequence::fromString(m_appConfig.toggleVisibilityShortcut, QKeySequence::PortableText));
    m_shortcutStatusHintLabel->setObjectName(QStringLiteral("HintLabel"));
    m_shortcutStatusHintLabel->setWordWrap(true);

    const QString initialVisionMode = m_appConfig.visionProviderMode.trimmed().toLower();
    const QString normalizedVisionMode = (initialVisionMode.isEmpty() || initialVisionMode == QStringLiteral("follow"))
        ? QStringLiteral("follow")
        : normalizedProviderName(initialVisionMode);
    const int visionProviderIdx = m_visionProviderModeComboBox->findData(normalizedVisionMode);
    m_visionProviderModeComboBox->setCurrentIndex(visionProviderIdx >= 0 ? visionProviderIdx : 0);
    m_visionModelOverrideEdit->setText(m_appConfig.visionModelOverride.trimmed());
    m_visionModelOverrideEdit->setPlaceholderText(
        QStringLiteral("可选：留空则直接使用所选服务商在 AI 配置页已填的多模态模型"));
    m_chatInputPositionStatusLabel->setObjectName(QStringLiteral("HintLabel"));
    m_chatInputPositionStatusLabel->setWordWrap(true);
    m_resetChatInputPositionButton->setEnabled(m_appConfig.hasChatInputPosition);
    m_chatInputPositionStatusLabel->setText(m_appConfig.hasChatInputPosition
        ? QStringLiteral("已记忆上次呼出/拖拽位置（点击左侧按钮可恢复默认位置）")
        : QStringLiteral("当前使用屏幕居中偏下默认位置（拖拽输入框后自动记忆位置）"));

    m_requestContextMessageLimitSpinBox->setRange(0, 500);
    m_requestContextMessageLimitSpinBox->setValue(qBound(0, m_appConfig.requestContextMessageLimit, 500));
    m_requestContextMessageLimitSpinBox->setEnabled(!m_appConfig.requestContextUseMax);

    m_requestContextUseMaxCheckBox->setChecked(m_appConfig.requestContextUseMax);

    m_requestContextMaxCharsSpinBox->setRange(4000, 120000);
    m_requestContextMaxCharsSpinBox->setSingleStep(4000);
    m_requestContextMaxCharsSpinBox->setSuffix(QStringLiteral(" 字符"));
    m_requestContextMaxCharsSpinBox->setValue(qBound(4000, m_appConfig.requestContextMaxChars, 120000));

    m_memoryHistoryMessageLimitSpinBox->setRange(2, 5000);
    m_memoryHistoryMessageLimitSpinBox->setSingleStep(2);
    m_memoryHistoryMessageLimitSpinBox->setValue(qBound(2, m_appConfig.memoryHistoryMessageLimit, 5000));

    m_saveConversationHistoryCheckBox->setChecked(m_appConfig.saveConversationHistory);
    m_saveAllConversationHistoryCheckBox->setChecked(m_appConfig.saveAllConversationHistory);
    m_saveAllConversationHistoryCheckBox->setEnabled(m_saveConversationHistoryCheckBox->isChecked());

    m_savedHistoryMessageLimitSpinBox->setRange(2, 10000);
    m_savedHistoryMessageLimitSpinBox->setSingleStep(2);
    m_savedHistoryMessageLimitSpinBox->setValue(qBound(2, m_appConfig.savedHistoryMessageLimit, 10000));
    m_savedHistoryMessageLimitSpinBox->setEnabled(
        m_saveConversationHistoryCheckBox->isChecked() && !m_saveAllConversationHistoryCheckBox->isChecked());

    m_enableHistoryRecallCheckBox->setChecked(m_appConfig.enableHistoryRecall);

    m_clearConversationStatusLabel = new QLabel(this);
    m_clearConversationStatusLabel->setObjectName(QStringLiteral("HintLabel"));
    m_clearConversationStatusLabel->setWordWrap(true);

    m_allowPlainApiKeyCheckBox->setVisible(!SecretStore::isEncryptionAvailable());
    m_currentProvider = normalizedProviderName(m_providerComboBox->currentData().toString());
    loadProviderConfig(m_currentProvider);

    m_testStatusLabel = new QLabel(QStringLiteral("未测试"), this);
    m_testStatusLabel->setObjectName(QStringLiteral("TestStatusLabel"));
    m_testStatusLabel->setWordWrap(true);

    auto *aiTitleLabel = new QLabel(QStringLiteral("AI 配置"), this);
    aiTitleLabel->setObjectName(QStringLiteral("PageTitle"));
    auto *aiHintLabel = new QLabel(
        QStringLiteral("各服务商分组的配置与密钥相互独立保存；点击底部 OK / Save 时，当前选中的「服务商」即作为桌宠日常对话的主服务商。使用带思考/推理能力的模型时，建议 Max Tokens 保持 8192 或以上。"),
        this);
    aiHintLabel->setObjectName(QStringLiteral("HintLabel"));
    aiHintLabel->setWordWrap(true);

    auto *aiFormLayout = new QFormLayout();
    aiFormLayout->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    aiFormLayout->setLabelAlignment(Qt::AlignRight);
    aiFormLayout->setFormAlignment(Qt::AlignTop);
    aiFormLayout->setHorizontalSpacing(18);
    aiFormLayout->setVerticalSpacing(12);
    auto *providerRowLayout = new QHBoxLayout();
    providerRowLayout->setSpacing(6);
    providerRowLayout->addWidget(m_providerComboBox, 1);
    providerRowLayout->addWidget(m_addCustomProviderButton);
    providerRowLayout->addWidget(m_renameCustomProviderButton);
    providerRowLayout->addWidget(m_deleteCustomProviderButton);
    auto *modelRowLayout = new QHBoxLayout();
    modelRowLayout->setSpacing(6);
    modelRowLayout->addWidget(m_modelComboBox, 1);
    modelRowLayout->addWidget(m_toggleFavoriteModelButton);
    modelRowLayout->addWidget(m_fetchModelsButton);

    aiFormLayout->addRow(QStringLiteral("服务商"), providerRowLayout);
    aiFormLayout->addRow(m_protocolRowLabel, m_protocolComboBox);
    aiFormLayout->addRow(QStringLiteral("Base URL"), m_baseUrlEdit);
    aiFormLayout->addRow(QStringLiteral("API Key"), m_apiKeyEdit);
    aiFormLayout->addRow(QStringLiteral("Model"), modelRowLayout);
    aiFormLayout->addRow(QString(), m_favoriteModelsHintLabel);
    aiFormLayout->addRow(QStringLiteral("Path"), m_pathEdit);
    aiFormLayout->addRow(QStringLiteral("Timeout"), m_timeoutSpinBox);
    aiFormLayout->addRow(QStringLiteral("Temperature"), m_temperatureSpinBox);
    aiFormLayout->addRow(QStringLiteral("Max Tokens"), m_maxTokensSpinBox);
    aiFormLayout->addRow(QString(), m_allowPlainApiKeyCheckBox);

    auto *storageHintLabel = new QLabel(this);
    storageHintLabel->setObjectName(QStringLiteral("HintLabel"));
    storageHintLabel->setWordWrap(true);
    storageHintLabel->setText(SecretStore::isEncryptionAvailable()
        ? QStringLiteral("API Key 将使用 Windows DPAPI 加密后保存。")
        : QStringLiteral("当前平台不支持内置加密。只有勾选确认后才会明文保存 API Key。"));

    auto *aiActionLayout = new QHBoxLayout();
    aiActionLayout->addWidget(m_testConnectionButton);
    aiActionLayout->addWidget(m_resetProviderButton);
    aiActionLayout->addWidget(m_testStatusLabel, 1);

    auto *aiPageLayout = new QVBoxLayout();
    aiPageLayout->setContentsMargins(20, 18, 20, 18);
    aiPageLayout->setSpacing(12);
    aiPageLayout->addWidget(aiTitleLabel);
    aiPageLayout->addWidget(aiHintLabel);
    aiPageLayout->addLayout(aiFormLayout);
    aiPageLayout->addWidget(storageHintLabel);
    aiPageLayout->addLayout(aiActionLayout);
    aiPageLayout->addStretch();

    auto *aiPage = new QWidget(this);
    aiPage->setLayout(aiPageLayout);

    auto *appTitleLabel = new QLabel(QStringLiteral("应用设置"), this);
    appTitleLabel->setObjectName(QStringLiteral("PageTitle"));

    auto *appFormLayout = new QFormLayout();
    appFormLayout->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    appFormLayout->setLabelAlignment(Qt::AlignRight);
    appFormLayout->setFormAlignment(Qt::AlignTop);
    appFormLayout->setHorizontalSpacing(18);
    appFormLayout->setVerticalSpacing(10);
    appFormLayout->addRow(QStringLiteral("缩放"), m_scaleSpinBox);
    appFormLayout->addRow(QString(), m_launchAtStartupCheckBox);
    appFormLayout->addRow(QStringLiteral("性能模式"), m_performanceModeComboBox);
    appFormLayout->addRow(QString(), m_pauseWhenHiddenCheckBox);
    appFormLayout->addRow(QString(), m_enableLazyLoadCheckBox);
    appFormLayout->addRow(QString(), m_enableAnimationPrewarmCheckBox);
    appFormLayout->addRow(QStringLiteral("动画缓存上限"), m_animationCacheLimitSpinBox);
    appFormLayout->addRow(QString(), m_unloadAnimationsWhenHiddenCheckBox);

    auto *agentBridgeDivider = new QFrame(this);
    agentBridgeDivider->setFrameShape(QFrame::HLine);
    agentBridgeDivider->setFrameShadow(QFrame::Sunken);

    auto *agentBridgeTitleLabel = new QLabel(QStringLiteral("外部编程 Agent 状态联动"), this);
    agentBridgeTitleLabel->setStyleSheet(QStringLiteral("font-weight: 600;"));
    auto *agentBridgeHintLabel = new QLabel(
        QStringLiteral("仅接收 Codex / Antigravity / DSH 等通过 StellarPetBridge 上报的只读状态摘要，不发送系统托盘通知，也不向外部 Agent 下发任务或审批权限。"),
        this);
    agentBridgeHintLabel->setObjectName(QStringLiteral("HintLabel"));
    agentBridgeHintLabel->setWordWrap(true);

    auto *agentBridgeFormLayout = new QFormLayout();
    agentBridgeFormLayout->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    agentBridgeFormLayout->setLabelAlignment(Qt::AlignRight);
    agentBridgeFormLayout->setHorizontalSpacing(18);
    agentBridgeFormLayout->setVerticalSpacing(10);
    agentBridgeFormLayout->addRow(QString(), m_enableAgentBridgeCheckBox);
    agentBridgeFormLayout->addRow(QString(), m_showAgentStatusBarCheckBox);
    agentBridgeFormLayout->addRow(QString(), m_pinAgentStatusBarCheckBox);
    agentBridgeFormLayout->addRow(QStringLiteral("气泡播报策略"), m_agentBubbleNotifyLevelComboBox);
    agentBridgeFormLayout->addRow(QString(), m_agentAlertSoundEnabledCheckBox);

    m_reminderSoundStatusLabel->setObjectName(QStringLiteral("HintLabel"));
    m_reminderSoundStatusLabel->setWordWrap(true);
    m_reminderSoundEnabledCheckBox->setChecked(m_appConfig.reminderSoundEnabled);
    m_reminderSoundVolumeSpinBox->setRange(0, 100);
    m_reminderSoundVolumeSpinBox->setSingleStep(5);
    m_reminderSoundVolumeSpinBox->setSuffix(QStringLiteral("%"));
    m_reminderSoundVolumeSpinBox->setValue(qRound(qBound(0.0, m_appConfig.reminderSoundVolume, 1.0) * 100.0));
    reloadReminderSoundList(m_appConfig.reminderSoundId);

    auto *soundFormLayout = new QFormLayout();
    soundFormLayout->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    soundFormLayout->setLabelAlignment(Qt::AlignRight);
    soundFormLayout->setHorizontalSpacing(18);
    soundFormLayout->setVerticalSpacing(10);
    soundFormLayout->addRow(QString(), m_reminderSoundEnabledCheckBox);
    soundFormLayout->addRow(QStringLiteral("当前音效"), m_reminderSoundComboBox);
    soundFormLayout->addRow(QStringLiteral("提示音量"), m_reminderSoundVolumeSpinBox);

    auto *soundActionLayout = new QHBoxLayout();
    soundActionLayout->addWidget(m_importReminderSoundButton);
    soundActionLayout->addWidget(m_deleteReminderSoundButton);
    soundActionLayout->addWidget(m_testReminderSoundButton);
    soundActionLayout->addWidget(m_reminderSoundStatusLabel, 1);

    auto *agentHookCard = new QFrame(this);
    agentHookCard->setObjectName(QStringLiteral("AgentHookCard"));
    auto *agentHookCardLayout = new QVBoxLayout(agentHookCard);
    agentHookCardLayout->setContentsMargins(14, 12, 14, 12);
    agentHookCardLayout->setSpacing(8);

    auto *agentHookCardTitle = new QLabel(QStringLiteral("快速接入外部编程 Agent（写入前自动备份并保留现有配置）"), agentHookCard);
    agentHookCardTitle->setStyleSheet(QStringLiteral("font-weight: 600; color: #111827;"));

    auto *codexRowLayout = new QHBoxLayout();
    codexRowLayout->setSpacing(8);
    m_codexHookNameLabel->setWordWrap(true);
    codexRowLayout->addWidget(m_codexHookNameLabel, 1);
    codexRowLayout->addWidget(m_codexHookStatusLabel);
    codexRowLayout->addWidget(m_codexHookInstallButton);
    codexRowLayout->addWidget(m_codexHookUninstallButton);

    auto *agyRowLayout = new QHBoxLayout();
    agyRowLayout->setSpacing(8);
    auto *agyNameLabel = new QLabel(QStringLiteral("Antigravity (~/.gemini/config/hooks.json)"), agentHookCard);
    agyRowLayout->addWidget(agyNameLabel, 1);
    agyRowLayout->addWidget(m_antigravityHookStatusLabel);
    agyRowLayout->addWidget(m_antigravityHookInstallButton);
    agyRowLayout->addWidget(m_antigravityHookUninstallButton);

    auto *dshRowLayout = new QHBoxLayout();
    dshRowLayout->setSpacing(8);
    m_dshHookNameLabel->setWordWrap(true);
    dshRowLayout->addWidget(m_dshHookNameLabel, 1);
    dshRowLayout->addWidget(m_dshHookStatusLabel);
    dshRowLayout->addWidget(m_dshHookInstallButton);
    dshRowLayout->addWidget(m_dshHookUninstallButton);

    m_agentHookActionStatusLabel->setObjectName(QStringLiteral("TestStatusLabel"));
    m_agentHookActionStatusLabel->setWordWrap(true);
    auto *agentHookActionLayout = new QHBoxLayout();
    agentHookActionLayout->setSpacing(8);
    agentHookActionLayout->addWidget(m_refreshAgentHookButton);
    agentHookActionLayout->addWidget(m_testAgentBridgeButton);
    agentHookActionLayout->addWidget(m_openDshTemplatesButton);
    agentHookActionLayout->addWidget(m_agentHookActionStatusLabel, 1);

    m_cleanupExternalMountsButton->setToolTip(
        QStringLiteral("安全解除 Codex / Antigravity / DSH 外部挂载（保留 .bak 备份与既有配置）并关闭 Windows 开机自启，方便移动或清理便携目录"));

    auto *agentHookCleanupLayout = new QHBoxLayout();
    agentHookCleanupLayout->setSpacing(8);
    agentHookCleanupLayout->addWidget(m_cleanupExternalMountsButton);
    auto *agentHookCleanupHint = new QLabel(
        QStringLiteral("移动便携目录或直接删除前，可一键卸载已写入的外部 Hook 并移除开机自启。"),
        agentHookCard);
    agentHookCleanupHint->setObjectName(QStringLiteral("HintLabel"));
    agentHookCleanupHint->setWordWrap(true);
    agentHookCleanupLayout->addWidget(agentHookCleanupHint, 1);

    agentHookCardLayout->addWidget(agentHookCardTitle);
    agentHookCardLayout->addLayout(codexRowLayout);
    agentHookCardLayout->addLayout(agyRowLayout);
    agentHookCardLayout->addLayout(dshRowLayout);
    agentHookCardLayout->addLayout(agentHookActionLayout);
    agentHookCardLayout->addLayout(agentHookCleanupLayout);

    auto *visionDivider = new QFrame(this);
    visionDivider->setFrameShape(QFrame::HLine);
    visionDivider->setFrameShadow(QFrame::Sunken);

    auto *visionTitleLabel = new QLabel(QStringLiteral("全局快捷键与桌面识屏"), this);
    visionTitleLabel->setStyleSheet(QStringLiteral("font-weight: 600;"));
    auto *visionHintLabel = new QLabel(
        QStringLiteral("支持全局快捷键一键隐藏/显示桌宠、呼出输入框、框选识屏、粘贴剪贴板图片或直接拖图到桌宠身上提问。识屏默认跟随当前主 AI 配置；若主聊天模型不支持识图，可在下方选用已在「AI 配置」中配好密钥的服务商及其多模态（视觉）模型。"),
        this);
    visionHintLabel->setObjectName(QStringLiteral("HintLabel"));
    visionHintLabel->setWordWrap(true);

    auto *toggleShortcutRowLayout = new QHBoxLayout();
    toggleShortcutRowLayout->setSpacing(6);
    toggleShortcutRowLayout->addWidget(m_toggleChatShortcutEdit, 1);
    toggleShortcutRowLayout->addWidget(m_clearToggleChatShortcutButton);
    toggleShortcutRowLayout->addWidget(m_resetToggleChatShortcutButton);

    auto *captureShortcutRowLayout = new QHBoxLayout();
    captureShortcutRowLayout->setSpacing(6);
    captureShortcutRowLayout->addWidget(m_captureScreenShortcutEdit, 1);
    captureShortcutRowLayout->addWidget(m_clearCaptureShortcutButton);
    captureShortcutRowLayout->addWidget(m_resetCaptureShortcutButton);

    auto *visibilityShortcutRowLayout = new QHBoxLayout();
    visibilityShortcutRowLayout->setSpacing(6);
    visibilityShortcutRowLayout->addWidget(m_toggleVisibilityShortcutEdit, 1);
    visibilityShortcutRowLayout->addWidget(m_clearToggleVisibilityShortcutButton);
    visibilityShortcutRowLayout->addWidget(m_resetToggleVisibilityShortcutButton);

    auto *chatInputPositionRowLayout = new QHBoxLayout();
    chatInputPositionRowLayout->setSpacing(8);
    chatInputPositionRowLayout->addWidget(m_resetChatInputPositionButton);
    chatInputPositionRowLayout->addWidget(m_chatInputPositionStatusLabel, 1);

    auto *visionFormLayout = new QFormLayout();
    visionFormLayout->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    visionFormLayout->setLabelAlignment(Qt::AlignRight);
    visionFormLayout->setHorizontalSpacing(18);
    visionFormLayout->setVerticalSpacing(10);
    visionFormLayout->addRow(QString(), m_enableGlobalShortcutsCheckBox);
    visionFormLayout->addRow(QStringLiteral("呼出/收起对话"), toggleShortcutRowLayout);
    visionFormLayout->addRow(QStringLiteral("区域框选识屏"), captureShortcutRowLayout);
    visionFormLayout->addRow(QStringLiteral("隐藏/显示桌宠"), visibilityShortcutRowLayout);
    visionFormLayout->addRow(QString(), m_shortcutStatusHintLabel);
    visionFormLayout->addRow(QStringLiteral("识屏服务商"), m_visionProviderModeComboBox);
    visionFormLayout->addRow(QStringLiteral("识屏模型覆盖"), m_visionModelOverrideEdit);
    visionFormLayout->addRow(QStringLiteral("输入框位置"), chatInputPositionRowLayout);

    auto *appPageLayout = new QVBoxLayout();
    appPageLayout->setContentsMargins(20, 18, 20, 18);
    appPageLayout->setSpacing(12);
    appPageLayout->addWidget(appTitleLabel);
    appPageLayout->addLayout(appFormLayout);
    appPageLayout->addWidget(visionDivider);
    appPageLayout->addWidget(visionTitleLabel);
    appPageLayout->addWidget(visionHintLabel);
    appPageLayout->addLayout(visionFormLayout);
    appPageLayout->addWidget(agentBridgeDivider);
    appPageLayout->addWidget(agentBridgeTitleLabel);
    appPageLayout->addWidget(agentBridgeHintLabel);
    appPageLayout->addLayout(agentBridgeFormLayout);
    appPageLayout->addLayout(soundFormLayout);
    appPageLayout->addLayout(soundActionLayout);
    appPageLayout->addWidget(agentHookCard);
    appPageLayout->addStretch();

    auto *appPage = new QWidget(this);
    appPage->setLayout(appPageLayout);

    auto *chatTitleLabel = new QLabel(QStringLiteral("聊天记录"), this);
    chatTitleLabel->setObjectName(QStringLiteral("PageTitle"));
    auto *chatHintLabel = new QLabel(
        QStringLiteral("内存历史上限仅控制窗口内保留的热记录数量，确保面板流畅；开启本地保存与早期对话按需检索后，提问时会自动从本地存档召回相关上下文。识屏/上传的图片仅在内存中保留最近 5 轮（最多 4 张）供连续追问，不会写入本地聊天记录文件。"),
        this);
    chatHintLabel->setObjectName(QStringLiteral("HintLabel"));
    chatHintLabel->setWordWrap(true);

    auto *chatFormLayout = new QFormLayout();
    chatFormLayout->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    chatFormLayout->setLabelAlignment(Qt::AlignRight);
    chatFormLayout->setFormAlignment(Qt::AlignTop);
    chatFormLayout->setHorizontalSpacing(18);
    chatFormLayout->setVerticalSpacing(10);
    chatFormLayout->addRow(QStringLiteral("请求上下文上限"), m_requestContextMessageLimitSpinBox);
    chatFormLayout->addRow(QString(), m_requestContextUseMaxCheckBox);
    chatFormLayout->addRow(QStringLiteral("请求字数安全上限"), m_requestContextMaxCharsSpinBox);
    chatFormLayout->addRow(QStringLiteral("内存历史上限"), m_memoryHistoryMessageLimitSpinBox);
    chatFormLayout->addRow(QString(), m_saveConversationHistoryCheckBox);
    chatFormLayout->addRow(QString(), m_saveAllConversationHistoryCheckBox);
    chatFormLayout->addRow(QStringLiteral("本地保存上限"), m_savedHistoryMessageLimitSpinBox);
    chatFormLayout->addRow(QString(), m_enableHistoryRecallCheckBox);

    auto *clearHistoryLayout = new QHBoxLayout();
    clearHistoryLayout->addWidget(m_clearConversationHistoryButton);
    clearHistoryLayout->addWidget(m_clearConversationStatusLabel, 1);

    m_historySearchEdit->setPlaceholderText(QStringLiteral("搜索聊天内容"));
    m_historyProviderFilterComboBox->addItem(QStringLiteral("全部 Provider"), QStringLiteral("all"));
    m_historyModelFilterComboBox->addItem(QStringLiteral("全部模型"), QStringLiteral("all"));
    QSet<QString> historyProviders;
    QSet<QString> historyModels;
    for (const ChatMessage &message : m_conversationHistory)
    {
        if (!message.provider.trimmed().isEmpty())
        {
            historyProviders.insert(message.provider.trimmed());
        }
        if (!message.model.trimmed().isEmpty())
        {
            historyModels.insert(message.model.trimmed());
        }
    }
    QStringList sortedProviders = historyProviders.values();
    QStringList sortedModels = historyModels.values();
    sortedProviders.sort(Qt::CaseInsensitive);
    sortedModels.sort(Qt::CaseInsensitive);
    for (const QString &provider : sortedProviders)
    {
        m_historyProviderFilterComboBox->addItem(provider, provider);
    }
    for (const QString &model : sortedModels)
    {
        m_historyModelFilterComboBox->addItem(model, model);
    }
    m_historyListWidget->setFrameShape(QFrame::NoFrame);
    m_historyListWidget->setMinimumHeight(140);
    m_historyListWidget->setSelectionMode(QAbstractItemView::NoSelection);
    reloadConversationHistoryList();

    auto *historyFilterLayout = new QHBoxLayout();
    historyFilterLayout->addWidget(m_historySearchEdit, 2);
    historyFilterLayout->addWidget(m_historyProviderFilterComboBox);
    historyFilterLayout->addWidget(m_historyModelFilterComboBox);

    auto *historyExportLayout = new QHBoxLayout();
    historyExportLayout->addWidget(m_exportHistoryMarkdownButton);
    historyExportLayout->addWidget(m_exportHistoryJsonButton);
    historyExportLayout->addStretch();

    auto *chatPageLayout = new QVBoxLayout();
    chatPageLayout->setContentsMargins(20, 18, 20, 18);
    chatPageLayout->setSpacing(12);
    chatPageLayout->addWidget(chatTitleLabel);
    chatPageLayout->addWidget(chatHintLabel);
    chatPageLayout->addLayout(chatFormLayout);
    chatPageLayout->addLayout(clearHistoryLayout);
    chatPageLayout->addLayout(historyFilterLayout);
    chatPageLayout->addWidget(m_historyListWidget);
    chatPageLayout->addLayout(historyExportLayout);
    chatPageLayout->addStretch();

    auto *chatPage = new QWidget(this);
    chatPage->setLayout(chatPageLayout);

    m_enableLongTermMemoryCheckBox->setChecked(m_appConfig.enableLongTermMemory);
    m_autoExtractLongTermMemoryCheckBox->setChecked(m_appConfig.autoExtractLongTermMemory);
    m_autoExtractLongTermMemoryCheckBox->setEnabled(m_enableLongTermMemoryCheckBox->isChecked());
    m_memoryCategoryFilterComboBox->addItem(QStringLiteral("全部分类"), QStringLiteral("all"));
    m_memoryCategoryFilterComboBox->addItem(QStringLiteral("个人画像"), longTermMemoryCategoryToString(LongTermMemoryCategory::Profile));
    m_memoryCategoryFilterComboBox->addItem(QStringLiteral("偏好习惯"), longTermMemoryCategoryToString(LongTermMemoryCategory::Preference));
    m_memoryCategoryFilterComboBox->addItem(QStringLiteral("项目背景"), longTermMemoryCategoryToString(LongTermMemoryCategory::Project));
    m_memoryCategoryFilterComboBox->addItem(QStringLiteral("重要事实"), longTermMemoryCategoryToString(LongTermMemoryCategory::Fact));
    m_memorySearchEdit->setPlaceholderText(QStringLiteral("搜索长期记忆内容"));
    m_memoryListWidget->setObjectName(QStringLiteral("ReminderList"));
    m_memoryListWidget->setFrameShape(QFrame::NoFrame);
    m_memoryListWidget->setMinimumHeight(140);
    m_memoryListWidget->setSelectionMode(QAbstractItemView::SingleSelection);
    m_memoryStatusLabel->setObjectName(QStringLiteral("HintLabel"));
    m_memoryStatusLabel->setWordWrap(true);

    auto *memoryTitleLabel = new QLabel(QStringLiteral("长期记忆"), this);
    memoryTitleLabel->setObjectName(QStringLiteral("PageTitle"));
    auto *memoryHintLabel = new QLabel(
        QStringLiteral("长期记忆会在每轮对话中自动附带，适合存放你的偏好习惯、个人画像与长期项目背景（最多 %1 条，每条最多 %2 字）。严禁写入 API Key、Token 或密码；也可以直接在聊天框说“记住我喜欢…”、“把我们刚刚讨论的…记下来”或“忘掉关于…的记忆”。")
            .arg(LongTermMemoryStore::DefaultMaxItems)
            .arg(LongTermMemoryStore::MaxContentChars),
        this);
    memoryHintLabel->setObjectName(QStringLiteral("HintLabel"));
    memoryHintLabel->setWordWrap(true);

    auto *memoryToggleLayout = new QVBoxLayout();
    memoryToggleLayout->setSpacing(6);
    memoryToggleLayout->addWidget(m_enableLongTermMemoryCheckBox);
    memoryToggleLayout->addWidget(m_autoExtractLongTermMemoryCheckBox);

    auto *memoryFilterLayout = new QHBoxLayout();
    memoryFilterLayout->addWidget(m_memoryCategoryFilterComboBox);
    memoryFilterLayout->addWidget(m_memorySearchEdit, 1);

    auto *memoryActionLayout = new QHBoxLayout();
    memoryActionLayout->addWidget(m_addMemoryButton);
    memoryActionLayout->addWidget(m_editMemoryButton);
    memoryActionLayout->addWidget(m_removeMemoryButton);
    memoryActionLayout->addWidget(m_clearMemoriesButton);
    memoryActionLayout->addWidget(m_memoryStatusLabel, 1);

    auto *memoryPageLayout = new QVBoxLayout();
    memoryPageLayout->setContentsMargins(20, 18, 20, 18);
    memoryPageLayout->setSpacing(12);
    memoryPageLayout->addWidget(memoryTitleLabel);
    memoryPageLayout->addWidget(memoryHintLabel);
    memoryPageLayout->addLayout(memoryToggleLayout);
    memoryPageLayout->addLayout(memoryFilterLayout);
    memoryPageLayout->addWidget(m_memoryListWidget);
    memoryPageLayout->addLayout(memoryActionLayout);
    memoryPageLayout->addStretch();

    auto *memoryPage = new QWidget(this);
    memoryPage->setLayout(memoryPageLayout);
    reloadLongTermMemoryList();

    m_webCapabilityStatusLabel->setObjectName(QStringLiteral("HintLabel"));
    m_webCapabilityStatusLabel->setWordWrap(true);
    m_webStatusLabel->setObjectName(QStringLiteral("HintLabel"));
    m_webStatusLabel->setWordWrap(true);
    m_webStatusLabel->setText(QStringLiteral("点击“测试联网模式”验证当前配置是否连通并真正触发服务端联网；中转站配置建议先测试再使用。"));
    m_webEnabledCheckBox->setChecked(m_webConfig.enabled);
    m_webRememberToggleCheckBox->setChecked(m_webConfig.rememberLastToggle);
    m_webDefaultOnCheckBox->setChecked(m_webConfig.defaultToggleOn);
    m_webProviderModeComboBox->addItem(QStringLiteral("自动（官方及主流兼容接口自动识别）"), QStringLiteral("auto"));
    m_webProviderModeComboBox->addItem(QStringLiteral("Anthropic 原生联网（web_search）"), QStringLiteral("anthropic-web-search"));
    m_webProviderModeComboBox->addItem(QStringLiteral("OpenAI Responses（/v1/responses + web_search）"), QStringLiteral("openai-responses"));
    m_webProviderModeComboBox->addItem(QStringLiteral("OpenAI Chat 兼容（/chat/completions + web_search_options）"), QStringLiteral("openai-chat-search"));
    m_webProviderModeComboBox->addItem(QStringLiteral("Gemini 原生联网（google_search）"), QStringLiteral("gemini-grounding"));
    m_webProviderModeComboBox->addItem(QStringLiteral("DeepSeek 原生联网（deepseek_web_search）"), QStringLiteral("deepseek-web-tools"));
    syncWebModeControlsForProvider(m_currentProvider);
    m_webTimeoutSpinBox->setRange(3000, 120000);
    m_webTimeoutSpinBox->setSingleStep(1000);
    m_webTimeoutSpinBox->setSuffix(QStringLiteral(" ms"));
    m_webTimeoutSpinBox->setValue(qBound(3000, m_webConfig.timeoutMs, 120000));
    m_webShowCitationsCheckBox->setChecked(m_webConfig.showCitations);

    auto *webTitleLabel = new QLabel(QStringLiteral("联网模式"), this);
    webTitleLabel->setObjectName(QStringLiteral("PageTitle"));
    auto *webHintLabel = new QLabel(QStringLiteral("日常使用只需在聊天输入框勾选“联网”开关。每个 AI 服务商分组各自独立保存“Provider 模式”，切换服务商或跨服务商识屏时会自动切换对应联网配置。"), this);
    webHintLabel->setObjectName(QStringLiteral("HintLabel"));
    webHintLabel->setWordWrap(true);
    auto *webGlobalHintLabel = new QLabel(QStringLiteral("说明：官方接口（Anthropic Claude / OpenAI / DeepSeek / Google）及阿里百炼兼容地址保持“自动”即可直接使用原生联网；使用第三方中转站或 GLM / Grok 等自定义地址时，请在对应分组按实际透传协议手动选择并点击“测试联网模式”校验。"), this);
    webGlobalHintLabel->setObjectName(QStringLiteral("HintLabel"));
    webGlobalHintLabel->setWordWrap(true);

    auto *webFormLayout = new QFormLayout();
    webFormLayout->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    webFormLayout->setLabelAlignment(Qt::AlignRight);
    webFormLayout->setFormAlignment(Qt::AlignTop);
    webFormLayout->setHorizontalSpacing(18);
    webFormLayout->setVerticalSpacing(10);
    webFormLayout->addRow(QString(), m_webEnabledCheckBox);
    webFormLayout->addRow(QString(), m_webRememberToggleCheckBox);
    webFormLayout->addRow(QString(), m_webDefaultOnCheckBox);
    webFormLayout->addRow(m_webProviderModeRowLabel, m_webProviderModeComboBox);
    webFormLayout->addRow(QStringLiteral("超时"), m_webTimeoutSpinBox);
    webFormLayout->addRow(QString(), m_webShowCitationsCheckBox);

    auto *webActionLayout = new QHBoxLayout();
    webActionLayout->addWidget(m_testWebButton);
    webActionLayout->addWidget(m_webStatusLabel, 1);

    auto *webPageLayout = new QVBoxLayout();
    webPageLayout->setContentsMargins(20, 18, 20, 18);
    webPageLayout->setSpacing(12);
    webPageLayout->addWidget(webTitleLabel);
    webPageLayout->addWidget(webHintLabel);
    webPageLayout->addWidget(m_webCapabilityStatusLabel);
    webPageLayout->addLayout(webFormLayout);
    webPageLayout->addWidget(webGlobalHintLabel);
    webPageLayout->addLayout(webActionLayout);
    webPageLayout->addStretch();

    auto *webPage = new QWidget(this);
    webPage->setLayout(webPageLayout);

    m_characterStatusLabel->setObjectName(QStringLiteral("HintLabel"));
    m_characterStatusLabel->setWordWrap(true);
    {
        const QSignalBlocker blocker(m_characterComboBox);
        reloadCharacterList(m_appConfig.characterId);
    }

    auto *characterTitleLabel = new QLabel(QStringLiteral("角色"), this);
    characterTitleLabel->setObjectName(QStringLiteral("PageTitle"));
    auto *characterHintLabel = new QLabel(
        QStringLiteral("支持直接导入 .zip 角色压缩包或本地角色文件夹（自动剥离单层套壳外目录；也可直接将角色 .zip 拖到桌宠身上导入）。导入前会先安全校验，验证失败不会复制或覆盖任何文件。"),
        this);
    characterHintLabel->setObjectName(QStringLiteral("HintLabel"));
    characterHintLabel->setWordWrap(true);
    m_characterStatusLabel->setObjectName(QStringLiteral("HintLabel"));
    m_characterStatusLabel->setWordWrap(true);

    auto *characterFormLayout = new QFormLayout();
    characterFormLayout->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    characterFormLayout->setLabelAlignment(Qt::AlignRight);
    characterFormLayout->setHorizontalSpacing(18);
    characterFormLayout->setVerticalSpacing(10);
    characterFormLayout->addRow(QStringLiteral("当前角色"), m_characterComboBox);

    auto *characterActionLayout = new QHBoxLayout();
    characterActionLayout->addWidget(m_importCharacterZipButton);
    characterActionLayout->addWidget(m_importCharacterButton);
    characterActionLayout->addWidget(m_exportCharacterButton);
    characterActionLayout->addWidget(m_deleteCharacterButton);
    characterActionLayout->addStretch();

    auto *characterSecondaryActionLayout = new QHBoxLayout();
    characterSecondaryActionLayout->addWidget(m_openUserCharacterDirButton);
    characterSecondaryActionLayout->addWidget(m_characterStatusLabel, 1);

    auto *characterPersonaDivider = new QFrame(this);
    characterPersonaDivider->setFrameShape(QFrame::HLine);
    characterPersonaDivider->setFrameShadow(QFrame::Sunken);

    auto *characterPersonaTitleLabel = new QLabel(QStringLiteral("当前角色人设"), this);
    characterPersonaTitleLabel->setStyleSheet(QStringLiteral("font-weight: 600;"));

    m_characterPersonaSourceLabel->setObjectName(QStringLiteral("HintLabel"));
    m_characterPersonaSourceLabel->setWordWrap(true);

    auto *characterPersonaRuleHintLabel = new QLabel(
        QStringLiteral("人设仅用于定制当前角色的身份、说话语气与口头禅；程序固定的气泡排版、联网/识屏/长期记忆说明与能力安全边界会自动拼接在人设之后生效。"),
        this);
    characterPersonaRuleHintLabel->setObjectName(QStringLiteral("HintLabel"));
    characterPersonaRuleHintLabel->setWordWrap(true);

    m_characterPersonaEdit->setObjectName(QStringLiteral("CharacterPersonaEdit"));
    m_characterPersonaEdit->setMinimumHeight(120);
    m_characterPersonaEdit->setPlaceholderText(
        QStringLiteral("留空将自动使用程序内置默认人设。可在此描述角色身份、说话风格、自称、对用户称呼与口头禅（最多 1200 字）。"));

    m_characterPersonaCountLabel->setObjectName(QStringLiteral("HintLabel"));
    m_characterPersonaStatusLabel->setObjectName(QStringLiteral("HintLabel"));
    m_characterPersonaStatusLabel->setWordWrap(true);

    auto *characterPersonaActionLayout = new QHBoxLayout();
    characterPersonaActionLayout->addWidget(m_characterPersonaCountLabel);
    characterPersonaActionLayout->addStretch();
    characterPersonaActionLayout->addWidget(m_resetCharacterPersonaButton);
    characterPersonaActionLayout->addWidget(m_saveCharacterPersonaButton);

    auto *characterInteractionDivider = new QFrame(this);
    characterInteractionDivider->setFrameShape(QFrame::HLine);
    characterInteractionDivider->setFrameShadow(QFrame::Sunken);

    auto *characterInteractionTitleLabel = new QLabel(QStringLiteral("角色互动与轻关怀"), this);
    characterInteractionTitleLabel->setStyleSheet(QStringLiteral("font-weight: 600;"));

    m_enableCharacterEffectsCheckBox->setChecked(m_appConfig.enableCharacterEffects);
    m_enableTouchInteractionCheckBox->setChecked(m_appConfig.enableTouchInteraction);
    m_enableStartupGreetingCheckBox->setChecked(m_appConfig.enableStartupGreeting);
    m_enableProactiveCareCheckBox->setChecked(m_appConfig.enableProactiveCare);
    m_sedentaryReminderMinutesSpinBox->setRange(30, 180);
    m_sedentaryReminderMinutesSpinBox->setSingleStep(10);
    m_sedentaryReminderMinutesSpinBox->setSuffix(QStringLiteral(" 分钟"));
    m_sedentaryReminderMinutesSpinBox->setValue(qBound(30, m_appConfig.sedentaryReminderMinutes, 180));
    m_sedentaryReminderMinutesSpinBox->setEnabled(m_appConfig.enableProactiveCare);

    auto *characterInteractionFormLayout = new QFormLayout();
    characterInteractionFormLayout->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    characterInteractionFormLayout->setLabelAlignment(Qt::AlignRight);
    characterInteractionFormLayout->setHorizontalSpacing(18);
    characterInteractionFormLayout->setVerticalSpacing(10);
    characterInteractionFormLayout->addRow(QString(), m_enableCharacterEffectsCheckBox);
    characterInteractionFormLayout->addRow(QString(), m_enableTouchInteractionCheckBox);
    characterInteractionFormLayout->addRow(QString(), m_enableStartupGreetingCheckBox);
    characterInteractionFormLayout->addRow(QString(), m_enableProactiveCareCheckBox);
    characterInteractionFormLayout->addRow(QStringLiteral("久坐关怀间隔"), m_sedentaryReminderMinutesSpinBox);

    auto *characterPageLayout = new QVBoxLayout();
    characterPageLayout->setContentsMargins(20, 18, 20, 18);
    characterPageLayout->setSpacing(12);
    characterPageLayout->addWidget(characterTitleLabel);
    characterPageLayout->addLayout(characterFormLayout);
    characterPageLayout->addLayout(characterActionLayout);
    characterPageLayout->addLayout(characterSecondaryActionLayout);
    characterPageLayout->addWidget(characterHintLabel);
    characterPageLayout->addWidget(characterPersonaDivider);
    characterPageLayout->addWidget(characterPersonaTitleLabel);
    characterPageLayout->addWidget(m_characterPersonaSourceLabel);
    characterPageLayout->addWidget(characterPersonaRuleHintLabel);
    characterPageLayout->addWidget(m_characterPersonaEdit);
    characterPageLayout->addLayout(characterPersonaActionLayout);
    characterPageLayout->addWidget(m_characterPersonaStatusLabel);
    characterPageLayout->addWidget(characterInteractionDivider);
    characterPageLayout->addWidget(characterInteractionTitleLabel);
    characterPageLayout->addLayout(characterInteractionFormLayout);
    characterPageLayout->addStretch();

    auto *characterPage = new QWidget(this);
    characterPage->setLayout(characterPageLayout);

    m_navigationList = new QListWidget(this);
    m_navigationList->setObjectName(QStringLiteral("SettingsNavigation"));
    m_navigationList->setFixedWidth(150);
    m_navigationList->setFrameShape(QFrame::NoFrame);
    m_navigationList->setSpacing(4);
    m_navigationList->addItem(QStringLiteral("AI 配置"));
    m_navigationList->addItem(QStringLiteral("聊天"));
    m_navigationList->addItem(QStringLiteral("长期记忆"));
    m_navigationList->addItem(QStringLiteral("联网"));
    m_navigationList->addItem(QStringLiteral("应用"));
    m_navigationList->addItem(QStringLiteral("角色"));

    auto *pageStack = new QStackedWidget(this);
    pageStack->setObjectName(QStringLiteral("SettingsPages"));
    pageStack->addWidget(wrapInScrollArea(aiPage, pageStack));
    pageStack->addWidget(wrapInScrollArea(chatPage, pageStack));
    pageStack->addWidget(wrapInScrollArea(memoryPage, pageStack));
    pageStack->addWidget(wrapInScrollArea(webPage, pageStack));
    pageStack->addWidget(wrapInScrollArea(appPage, pageStack));
    pageStack->addWidget(wrapInScrollArea(characterPage, pageStack));

    auto *wheelGuard = new ScrollWheelGuard(this);
    for (QComboBox *comboBox : pageStack->findChildren<QComboBox *>())
    {
        comboBox->setFocusPolicy(Qt::StrongFocus);
        comboBox->installEventFilter(wheelGuard);
        if (QLineEdit *lineEdit = comboBox->lineEdit())
        {
            lineEdit->installEventFilter(wheelGuard);
        }
    }
    for (QSpinBox *spinBox : pageStack->findChildren<QSpinBox *>())
    {
        spinBox->setFocusPolicy(Qt::StrongFocus);
        spinBox->installEventFilter(wheelGuard);
    }
    for (QDoubleSpinBox *doubleSpinBox : pageStack->findChildren<QDoubleSpinBox *>())
    {
        doubleSpinBox->setFocusPolicy(Qt::StrongFocus);
        doubleSpinBox->installEventFilter(wheelGuard);
    }

    connect(m_navigationList, &QListWidget::currentRowChanged, pageStack, &QStackedWidget::setCurrentIndex);
    m_navigationList->setCurrentRow(0);

    auto *contentLayout = new QHBoxLayout();
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(12);
    contentLayout->addWidget(m_navigationList);
    contentLayout->addWidget(pageStack, 1);

    auto *buttonBox = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &SettingsDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(12);
    layout->addLayout(contentLayout, 1);
    layout->addWidget(buttonBox);

    setStyleSheet(QStringLiteral(
        "QDialog { background: #f8fafc; }"
        "QLabel#PageTitle { color: #111827; font-size: 18px; font-weight: 600; }"
        "QLabel#HintLabel { color: #667085; }"
        "QLabel#TestStatusLabel { color: #667085; padding-left: 8px; }"
        "QLabel#TestStatusLabel[status=\"error\"] { color: #b42318; }"
        "QLabel#TestStatusLabel[status=\"success\"] { color: #067647; }"
        "QLabel#TestStatusLabel[status=\"info\"] { color: #175cd3; }"
        "QLineEdit, QKeySequenceEdit, QComboBox, QSpinBox, QDoubleSpinBox {"
        "  min-height: 30px; border: 1px solid #d0d5dd; border-radius: 6px;"
        "  padding: 4px 8px; background: #ffffff;"
        "}"
        "QLineEdit:focus, QKeySequenceEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus {"
        "  border: 1px solid #2e90fa;"
        "}"
        "QComboBox QLineEdit {"
        "  min-height: 0px; border: none; border-radius: 0px; padding: 0px; background: transparent;"
        "}"
        "QComboBox QLineEdit:focus {"
        "  border: none;"
        "}"
        "QPlainTextEdit {"
        "  border: 1px solid #98a2b3; border-radius: 6px;"
        "  padding: 6px 8px; background: #ffffff; color: #111827;"
        "}"
        "QPlainTextEdit:hover {"
        "  border: 1px solid #667085;"
        "}"
        "QPlainTextEdit:focus {"
        "  border: 1.5px solid #2e90fa;"
        "}"
        "QPlainTextEdit:disabled {"
        "  background: #f2f4f7; color: #667085; border: 1px solid #d0d5dd;"
        "}"
        "QListWidget#SettingsNavigation {"
        "  background: transparent; border: none; padding: 4px;"
        "}"
        "QListWidget#SettingsNavigation::item {"
        "  min-height: 34px; padding: 6px 10px; border-radius: 6px; color: #475467;"
        "}"
        "QListWidget#SettingsNavigation::item:selected {"
        "  background: #eaf3ff; color: #175cd3; font-weight: 600;"
        "}"
        "QListWidget#ReminderList {"
        "  background: #ffffff; border: 1px solid #98a2b3; border-radius: 0px;"
        "  padding: 0px;"
        "}"
        "QListWidget#ReminderList::item {"
        "  min-height: 28px; padding: 5px 8px; color: #344054;"
        "}"
        "QListWidget#ReminderList::item:selected {"
        "  background: #eaf3ff; color: #175cd3;"
        "}"
        "QStackedWidget#SettingsPages {"
        "  background: #ffffff; border: 1px solid #eaecf0; border-radius: 8px;"
        "}"
        "QFrame#AgentHookCard {"
        "  background: #f8fafc; border: 1px solid #eaecf0; border-radius: 8px;"
        "}"
        "QScrollArea#SettingsPageScrollArea,"
        "QScrollArea#SettingsPageScrollArea QWidget#qt_scrollarea_viewport,"
        "QWidget#SettingsPageContent {"
        "  background: transparent; border: none;"
        "}"
        "QScrollBar:vertical {"
        "  background: transparent; width: 8px; margin: 4px 2px 4px 0px;"
        "}"
        "QScrollBar::handle:vertical {"
        "  background: #d0d5dd; border-radius: 4px; min-height: 28px;"
        "}"
        "QScrollBar::handle:vertical:hover { background: #98a2b3; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {"
        "  height: 0px; border: none; background: none;"
        "}"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {"
        "  background: transparent;"
        "}"
        "QScrollBar:horizontal {"
        "  background: transparent; height: 8px; margin: 0px 4px 2px 4px;"
        "}"
        "QScrollBar::handle:horizontal {"
        "  background: #d0d5dd; border-radius: 4px; min-width: 28px;"
        "}"
        "QScrollBar::handle:horizontal:hover { background: #98a2b3; }"
        "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {"
        "  width: 0px; border: none; background: none;"
        "}"
        "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {"
        "  background: transparent;"
        "}"
        "QPushButton {"
        "  min-height: 30px; border: 1px solid #d0d5dd; border-radius: 6px;"
        "  padding: 4px 14px; background: #ffffff; color: #344054;"
        "}"
        "QPushButton:disabled { color: #98a2b3; background: #f2f4f7; }"
        "QPushButton:hover:enabled { background: #f9fafb; }"));

    connect(m_providerComboBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this]() {
        switchProvider(m_providerComboBox->currentData().toString());
    });
    connect(m_addCustomProviderButton, &QPushButton::clicked, this, [this]() {
        addCustomProvider();
    });
    connect(m_renameCustomProviderButton, &QPushButton::clicked, this, [this]() {
        renameCurrentCustomProvider();
    });
    connect(m_deleteCustomProviderButton, &QPushButton::clicked, this, [this]() {
        deleteCurrentCustomProvider();
    });
    connect(m_protocolComboBox, &QComboBox::currentIndexChanged, this, [this]() {
        handleCustomProtocolChanged();
    });
    connect(m_baseUrlEdit, &QLineEdit::textChanged, this, [this]() {
        refreshWebCapabilityStatus();
    });
    connect(m_apiKeyEdit, &QLineEdit::textChanged, this, [this]() {
        refreshWebCapabilityStatus();
    });
    connect(m_modelComboBox, &QComboBox::editTextChanged, this, [this]() {
        refreshWebCapabilityStatus();
        refreshModelSuggestionsAndFavoritesUi(false);
    });
    connect(m_toggleFavoriteModelButton, &QPushButton::clicked, this, [this]() {
        toggleCurrentModelFavorite();
    });
    connect(m_fetchModelsButton, &QPushButton::clicked, this, [this]() {
        openModelPickerDialog();
    });
    connect(m_pathEdit, &QLineEdit::textChanged, this, [this]() {
        refreshWebCapabilityStatus();
    });
    connect(m_testConnectionButton, &QPushButton::clicked, this, [this]() {
        testConnection();
    });
    connect(m_resetProviderButton, &QPushButton::clicked, this, [this]() {
        resetCurrentProviderConfig();
    });
    const auto updateAnimationCacheControls = [this](bool enabled) {
        m_enableAnimationPrewarmCheckBox->setEnabled(enabled);
        m_animationCacheLimitSpinBox->setEnabled(enabled);
        m_unloadAnimationsWhenHiddenCheckBox->setEnabled(enabled);
    };
    updateAnimationCacheControls(m_enableLazyLoadCheckBox->isChecked());
    connect(m_enableLazyLoadCheckBox, &QCheckBox::toggled, this, updateAnimationCacheControls);
    connect(m_requestContextUseMaxCheckBox, &QCheckBox::toggled, this, [this](bool checked) {
        m_requestContextMessageLimitSpinBox->setEnabled(!checked);
    });
    const auto updateConversationSaveControls = [this]() {
        const bool saveEnabled = m_saveConversationHistoryCheckBox->isChecked();
        const bool saveAll = m_saveAllConversationHistoryCheckBox->isChecked();
        m_saveAllConversationHistoryCheckBox->setEnabled(saveEnabled);
        m_savedHistoryMessageLimitSpinBox->setEnabled(saveEnabled && !saveAll);
    };
    updateConversationSaveControls();
    connect(m_saveConversationHistoryCheckBox, &QCheckBox::toggled, this, updateConversationSaveControls);
    connect(m_saveAllConversationHistoryCheckBox, &QCheckBox::toggled, this, updateConversationSaveControls);
    connect(m_clearConversationHistoryButton, &QPushButton::clicked, this, [this]() {
        this->clearConversationHistory();
    });
    connect(m_historySearchEdit, &QLineEdit::textChanged, this, [this]() {
        reloadConversationHistoryList();
    });
    connect(m_historyProviderFilterComboBox, &QComboBox::currentIndexChanged, this, [this]() {
        reloadConversationHistoryList();
    });
    connect(m_historyModelFilterComboBox, &QComboBox::currentIndexChanged, this, [this]() {
        reloadConversationHistoryList();
    });
    connect(m_exportHistoryMarkdownButton, &QPushButton::clicked, this, [this]() {
        exportConversationHistoryMarkdown();
    });
    connect(m_exportHistoryJsonButton, &QPushButton::clicked, this, [this]() {
        exportConversationHistoryJson();
    });
    const auto updateLongTermMemoryControls = [this](bool enabled) {
        m_autoExtractLongTermMemoryCheckBox->setEnabled(enabled);
    };
    updateLongTermMemoryControls(m_enableLongTermMemoryCheckBox->isChecked());
    connect(m_enableLongTermMemoryCheckBox, &QCheckBox::toggled, this, updateLongTermMemoryControls);
    connect(m_memoryCategoryFilterComboBox, &QComboBox::currentIndexChanged, this, [this]() {
        reloadLongTermMemoryList();
    });
    connect(m_memorySearchEdit, &QLineEdit::textChanged, this, [this]() {
        reloadLongTermMemoryList();
    });
    connect(m_memoryListWidget, &QListWidget::currentItemChanged, this, [this]() {
        updateLongTermMemoryButtons();
    });
    connect(m_memoryListWidget, &QListWidget::itemDoubleClicked, this, [this]() {
        editSelectedLongTermMemory();
    });
    connect(m_addMemoryButton, &QPushButton::clicked, this, [this]() {
        addLongTermMemory();
    });
    connect(m_editMemoryButton, &QPushButton::clicked, this, [this]() {
        editSelectedLongTermMemory();
    });
    connect(m_removeMemoryButton, &QPushButton::clicked, this, [this]() {
        removeSelectedLongTermMemory();
    });
    connect(m_clearMemoriesButton, &QPushButton::clicked, this, [this]() {
        clearAllLongTermMemories();
    });
    connect(m_webEnabledCheckBox, &QCheckBox::toggled, this, [this]() {
        refreshWebCapabilityStatus();
    });
    connect(m_webProviderModeComboBox, &QComboBox::currentIndexChanged, this, [this]() {
        cacheCurrentProviderWebMode();
        refreshWebCapabilityStatus();
    });
    connect(m_testWebButton, &QPushButton::clicked, this, [this]() {
        testWebMode();
    });
    connect(m_importCharacterZipButton, &QPushButton::clicked, this, [this]() {
        importCharacterArchive();
    });
    connect(m_importCharacterButton, &QPushButton::clicked, this, [this]() {
        importCharacterFolder();
    });
    connect(m_deleteCharacterButton, &QPushButton::clicked, this, [this]() {
        deleteSelectedCharacter();
    });
    connect(m_exportCharacterButton, &QPushButton::clicked, this, [this]() {
        exportSelectedCharacter();
    });
    connect(m_openUserCharacterDirButton, &QPushButton::clicked, this, [this]() {
        openUserCharacterDirectory();
    });
    connect(m_characterComboBox, &QComboBox::currentIndexChanged, this, [this]() {
        handleCharacterSelectionChanged();
    });
    connect(m_characterPersonaEdit, &QPlainTextEdit::textChanged, this, [this]() {
        updateCharacterPersonaUiState();
    });
    connect(m_saveCharacterPersonaButton, &QPushButton::clicked, this, [this]() {
        saveSelectedCharacterPersona();
    });
    connect(m_resetCharacterPersonaButton, &QPushButton::clicked, this, [this]() {
        resetSelectedCharacterPersona();
    });
    connect(m_enableProactiveCareCheckBox, &QCheckBox::toggled, this, [this](bool checked) {
        m_sedentaryReminderMinutesSpinBox->setEnabled(checked);
    });
    connect(m_enableAgentBridgeCheckBox, &QCheckBox::toggled, this, [this](bool checked) {
        m_showAgentStatusBarCheckBox->setEnabled(checked);
        m_pinAgentStatusBarCheckBox->setEnabled(checked && m_showAgentStatusBarCheckBox->isChecked());
        m_agentBubbleNotifyLevelComboBox->setEnabled(checked);
        m_agentAlertSoundEnabledCheckBox->setEnabled(checked);
    });
    connect(m_showAgentStatusBarCheckBox, &QCheckBox::toggled, this, [this](bool checked) {
        m_pinAgentStatusBarCheckBox->setEnabled(m_enableAgentBridgeCheckBox->isChecked() && checked);
    });
    connect(m_enableGlobalShortcutsCheckBox, &QCheckBox::toggled, this, [this]() {
        updateShortcutAndVisionUiState();
    });
    const auto clampToSingleShortcut = [](QKeySequenceEdit *edit) {
        if (edit == nullptr)
        {
            return;
        }
        const QKeySequence seq = edit->keySequence();
        if (seq.count() > 1)
        {
            const QSignalBlocker blocker(edit);
            edit->setKeySequence(QKeySequence(seq[0]));
        }
    };
    connect(m_toggleChatShortcutEdit, &QKeySequenceEdit::keySequenceChanged, this, [this, clampToSingleShortcut]() {
        clampToSingleShortcut(m_toggleChatShortcutEdit);
        updateShortcutAndVisionUiState();
    });
    connect(m_captureScreenShortcutEdit, &QKeySequenceEdit::keySequenceChanged, this, [this, clampToSingleShortcut]() {
        clampToSingleShortcut(m_captureScreenShortcutEdit);
        updateShortcutAndVisionUiState();
    });
    connect(m_toggleVisibilityShortcutEdit, &QKeySequenceEdit::keySequenceChanged, this, [this, clampToSingleShortcut]() {
        clampToSingleShortcut(m_toggleVisibilityShortcutEdit);
        updateShortcutAndVisionUiState();
    });
    connect(m_clearToggleChatShortcutButton, &QPushButton::clicked, this, [this]() {
        m_toggleChatShortcutEdit->clear();
        updateShortcutAndVisionUiState();
    });
    connect(m_resetToggleChatShortcutButton, &QPushButton::clicked, this, [this]() {
        m_toggleChatShortcutEdit->setKeySequence(
            QKeySequence::fromString(DesktopShortcutController::defaultToggleChatShortcut(), QKeySequence::PortableText));
        updateShortcutAndVisionUiState();
    });
    connect(m_clearCaptureShortcutButton, &QPushButton::clicked, this, [this]() {
        m_captureScreenShortcutEdit->clear();
        updateShortcutAndVisionUiState();
    });
    connect(m_resetCaptureShortcutButton, &QPushButton::clicked, this, [this]() {
        m_captureScreenShortcutEdit->setKeySequence(
            QKeySequence::fromString(DesktopShortcutController::defaultCaptureScreenShortcut(), QKeySequence::PortableText));
        updateShortcutAndVisionUiState();
    });
    connect(m_clearToggleVisibilityShortcutButton, &QPushButton::clicked, this, [this]() {
        m_toggleVisibilityShortcutEdit->clear();
        updateShortcutAndVisionUiState();
    });
    connect(m_resetToggleVisibilityShortcutButton, &QPushButton::clicked, this, [this]() {
        m_toggleVisibilityShortcutEdit->setKeySequence(
            QKeySequence::fromString(DesktopShortcutController::defaultToggleVisibilityShortcut(), QKeySequence::PortableText));
        updateShortcutAndVisionUiState();
    });
    connect(m_visionProviderModeComboBox, &QComboBox::currentIndexChanged, this, [this]() {
        updateShortcutAndVisionUiState();
    });
    connect(m_resetChatInputPositionButton, &QPushButton::clicked, this, [this]() {
        m_chatInputPositionResetRequested = true;
        m_resetChatInputPositionButton->setEnabled(false);
        m_chatInputPositionStatusLabel->setText(QStringLiteral("已标记恢复默认位置（点击保存后生效）"));
    });
    connect(m_codexHookInstallButton, &QPushButton::clicked, this, [this]() {
        handleInstallOrFixAgentHook(AgentHookTarget::Codex);
    });
    connect(m_codexHookUninstallButton, &QPushButton::clicked, this, [this]() {
        handleUninstallAgentHook(AgentHookTarget::Codex);
    });
    connect(m_antigravityHookInstallButton, &QPushButton::clicked, this, [this]() {
        handleInstallOrFixAgentHook(AgentHookTarget::Antigravity);
    });
    connect(m_antigravityHookUninstallButton, &QPushButton::clicked, this, [this]() {
        handleUninstallAgentHook(AgentHookTarget::Antigravity);
    });
    connect(m_dshHookInstallButton, &QPushButton::clicked, this, [this]() {
        handleInstallOrFixAgentHook(AgentHookTarget::Dsh);
    });
    connect(m_dshHookUninstallButton, &QPushButton::clicked, this, [this]() {
        handleUninstallAgentHook(AgentHookTarget::Dsh);
    });
    connect(m_openDshTemplatesButton, &QPushButton::clicked, this, [this]() {
        openAgentTemplatesDirectory();
    });
    connect(m_refreshAgentHookButton, &QPushButton::clicked, this, [this]() {
        refreshAgentHookStatuses();
        setAgentHookActionStatus(QStringLiteral("已刷新本机外部 Agent Hook 状态。"), QStringLiteral("info"));
    });
    connect(m_testAgentBridgeButton, &QPushButton::clicked, this, [this]() {
        testAgentBridgeConnection();
    });
    connect(m_cleanupExternalMountsButton, &QPushButton::clicked, this, [this]() {
        cleanupAllExternalMountsAndStartup();
    });
    connect(m_reminderSoundComboBox, &QComboBox::currentIndexChanged, this, [this]() {
        updateReminderSoundButtons();
    });
    connect(m_importReminderSoundButton, &QPushButton::clicked, this, [this]() {
        importReminderSound();
    });
    connect(m_deleteReminderSoundButton, &QPushButton::clicked, this, [this]() {
        deleteSelectedReminderSound();
    });
    connect(m_testReminderSoundButton, &QPushButton::clicked, this, [this]() {
        testSelectedReminderSound();
    });
    updateReminderSoundButtons();
    refreshWebCapabilityStatus();
    refreshAgentHookStatuses();
    loadSelectedCharacterPersona();
    updateShortcutAndVisionUiState();
    captureInitialSettingsSnapshot();
}

SettingsDialog::~SettingsDialog()
{
    if (m_testProvider)
    {
        m_testProvider->cancel();
    }
    if (m_modelFetcher)
    {
        m_modelFetcher->cancel();
    }
    if (m_webTestManager)
    {
        m_webTestManager->cancel();
    }
    if (m_agentBridgeTestProcess != nullptr)
    {
        m_agentBridgeTestProcess->disconnect(this);
        if (m_agentBridgeTestProcess->state() != QProcess::NotRunning)
        {
            m_agentBridgeTestProcess->kill();
            m_agentBridgeTestProcess->waitForFinished(300);
        }
        m_agentBridgeTestProcess = nullptr;
    }
}

AIConfigStore SettingsDialog::aiConfigStore() const
{
    if (m_hasAcceptedConfigStore)
    {
        return m_acceptedConfigStore;
    }

    AIConfigStore store;
    QString errorMessage;
    if (buildAIConfigStore(&store, &errorMessage))
    {
        return store;
    }

    return m_configStore;
}

AppConfig SettingsDialog::appConfig() const
{
    AppConfig config = m_appConfig;
    config.scale = m_scaleSpinBox->value() / 100.0;
    config.launchAtStartup = m_launchAtStartupCheckBox->isChecked();
    config.performanceMode = m_performanceModeComboBox->currentData().toString();
    if (config.performanceMode.isEmpty())
    {
        config.performanceMode = QStringLiteral("standard");
    }
    config.pauseWhenHidden = m_pauseWhenHiddenCheckBox->isChecked();
    config.enableLazyLoad = m_enableLazyLoadCheckBox->isChecked();
    config.enableAnimationPrewarm = m_enableAnimationPrewarmCheckBox->isChecked();
    config.animationCacheLimitMb = m_animationCacheLimitSpinBox->value();
    config.unloadAnimationsWhenHidden = m_unloadAnimationsWhenHiddenCheckBox->isChecked();
    config.requestContextMessageLimit = m_requestContextMessageLimitSpinBox->value();
    config.requestContextUseMax = m_requestContextUseMaxCheckBox->isChecked();
    config.requestContextMaxChars = m_requestContextMaxCharsSpinBox->value();
    config.memoryHistoryMessageLimit = m_memoryHistoryMessageLimitSpinBox->value();
    config.saveConversationHistory = m_saveConversationHistoryCheckBox->isChecked();
    config.saveAllConversationHistory = m_saveAllConversationHistoryCheckBox->isChecked();
    config.savedHistoryMessageLimit = m_savedHistoryMessageLimitSpinBox->value();
    config.enableHistoryRecall = m_enableHistoryRecallCheckBox->isChecked();
    config.enableLongTermMemory = m_enableLongTermMemoryCheckBox->isChecked();
    config.autoExtractLongTermMemory = m_autoExtractLongTermMemoryCheckBox->isChecked();
    config.characterId = m_characterComboBox->currentData().toString().trimmed();
    if (config.characterId.isEmpty())
    {
        config.characterId = CharacterPackageRepository::defaultCharacterId();
    }
    config.reminderSoundId = selectedReminderSoundId();
    if (config.reminderSoundId.isEmpty())
    {
        config.reminderSoundId = ReminderSoundRepository::defaultSoundId();
    }
    config.reminderSoundEnabled = m_reminderSoundEnabledCheckBox->isChecked();
    config.reminderSoundVolume = qBound(0.0, m_reminderSoundVolumeSpinBox->value() / 100.0, 1.0);
    config.enableCharacterEffects = m_enableCharacterEffectsCheckBox->isChecked();
    config.enableTouchInteraction = m_enableTouchInteractionCheckBox->isChecked();
    config.enableStartupGreeting = m_enableStartupGreetingCheckBox->isChecked();
    config.enableProactiveCare = m_enableProactiveCareCheckBox->isChecked();
    config.sedentaryReminderMinutes = qBound(30, m_sedentaryReminderMinutesSpinBox->value(), 180);
    config.enableAgentBridge = m_enableAgentBridgeCheckBox->isChecked();
    config.showAgentStatusBar = m_showAgentStatusBarCheckBox->isChecked();
    config.pinAgentStatusBar = m_pinAgentStatusBarCheckBox->isChecked();
    config.agentBubbleNotifyLevel = m_agentBubbleNotifyLevelComboBox->currentData().toString().trimmed();
    if (config.agentBubbleNotifyLevel.isEmpty())
    {
        config.agentBubbleNotifyLevel = QStringLiteral("attention");
    }
    config.agentAlertSoundEnabled = m_agentAlertSoundEnabledCheckBox->isChecked();
    config.enableGlobalShortcuts = m_enableGlobalShortcutsCheckBox->isChecked();
    config.toggleChatShortcut = m_toggleChatShortcutEdit->keySequence().toString(QKeySequence::PortableText).trimmed();
    config.captureScreenShortcut = m_captureScreenShortcutEdit->keySequence().toString(QKeySequence::PortableText).trimmed();
    config.toggleVisibilityShortcut = m_toggleVisibilityShortcutEdit->keySequence().toString(QKeySequence::PortableText).trimmed();
    config.visionProviderMode = m_visionProviderModeComboBox->currentData().toString().trimmed();
    if (config.visionProviderMode.isEmpty())
    {
        config.visionProviderMode = QStringLiteral("follow");
    }
    config.visionModelOverride = m_visionModelOverrideEdit->text().trimmed();
    if (m_chatInputPositionResetRequested)
    {
        config.hasChatInputPosition = false;
        config.chatInputPosition = QPoint();
    }
    return config;
}

void SettingsDialog::setRuntimeShortcutStatusSummary(const QString &summary)
{
    m_runtimeShortcutStatusSummary = summary.trimmed();
    updateShortcutAndVisionUiState();
}

void SettingsDialog::setCurrentPageIndex(int index)
{
    if (m_navigationList != nullptr && index >= 0 && index < m_navigationList->count())
    {
        m_navigationList->setCurrentRow(index);
    }
}

void SettingsDialog::updateShortcutAndVisionUiState()
{
    const bool enabled = m_enableGlobalShortcutsCheckBox->isChecked();
    m_toggleChatShortcutEdit->setEnabled(enabled);
    m_clearToggleChatShortcutButton->setEnabled(enabled);
    m_resetToggleChatShortcutButton->setEnabled(enabled);
    m_captureScreenShortcutEdit->setEnabled(enabled);
    m_clearCaptureShortcutButton->setEnabled(enabled);
    m_resetCaptureShortcutButton->setEnabled(enabled);
    m_toggleVisibilityShortcutEdit->setEnabled(enabled);
    m_clearToggleVisibilityShortcutButton->setEnabled(enabled);
    m_resetToggleVisibilityShortcutButton->setEnabled(enabled);

    const QString visionMode = m_visionProviderModeComboBox->currentData().toString().trimmed();
    if (visionMode == QStringLiteral("follow"))
    {
        m_visionModelOverrideEdit->setPlaceholderText(
            QStringLiteral("可选：留空则直接使用当前主 AI 模型；也可填写当前服务商下的其他多模态模型"));
    }
    else
    {
        m_visionModelOverrideEdit->setPlaceholderText(
            QStringLiteral("可选：留空则使用「%1」分组在 AI 配置页已填的模型；也可指定该服务商下的其他多模态模型")
                .arg(providerDisplayLabel(visionMode)));
    }

    if (!enabled)
    {
        m_shortcutStatusHintLabel->setText(QStringLiteral("全局快捷键已关闭，仍可通过右键菜单与输入框按钮使用隐藏及识屏。"));
        m_shortcutStatusHintLabel->setStyleSheet(QStringLiteral("color: #667085;"));
        return;
    }

    const QString toggleRaw = m_toggleChatShortcutEdit->keySequence().toString(QKeySequence::PortableText).trimmed();
    const QString captureRaw = m_captureScreenShortcutEdit->keySequence().toString(QKeySequence::PortableText).trimmed();
    const QString visibilityRaw = m_toggleVisibilityShortcutEdit->keySequence().toString(QKeySequence::PortableText).trimmed();
    QString validationError;
    if (!DesktopShortcutController::validateShortcutText(toggleRaw, &validationError)
        || !DesktopShortcutController::validateShortcutText(captureRaw, &validationError)
        || !DesktopShortcutController::validateShortcutText(visibilityRaw, &validationError))
    {
        m_shortcutStatusHintLabel->setText(validationError);
        m_shortcutStatusHintLabel->setStyleSheet(QStringLiteral("color: #b42318;"));
        return;
    }

    const bool hasDuplicateShortcut =
        (!toggleRaw.isEmpty() && toggleRaw == captureRaw)
        || (!toggleRaw.isEmpty() && toggleRaw == visibilityRaw)
        || (!captureRaw.isEmpty() && captureRaw == visibilityRaw);
    if (hasDuplicateShortcut)
    {
        m_shortcutStatusHintLabel->setText(QStringLiteral("全局快捷键之间不能重复，请修改冲突项或留空。"));
        m_shortcutStatusHintLabel->setStyleSheet(QStringLiteral("color: #b42318;"));
        return;
    }

    if (!m_runtimeShortcutStatusSummary.isEmpty())
    {
        m_shortcutStatusHintLabel->setText(QStringLiteral("当前生效状态：%1（修改后点击保存立即应用）").arg(m_runtimeShortcutStatusSummary));
    }
    else
    {
        m_shortcutStatusHintLabel->setText(QStringLiteral("点击保存后立即注册全局快捷键。"));
    }
    m_shortcutStatusHintLabel->setStyleSheet(QStringLiteral("color: #667085;"));
}

WebConfig SettingsDialog::webConfig() const
{
    WebConfig config = m_webConfig;
    config.enabled = m_webEnabledCheckBox->isChecked();
    config.rememberLastToggle = m_webRememberToggleCheckBox->isChecked();
    config.defaultToggleOn = m_webDefaultOnCheckBox->isChecked();
    const QString activeProvider = normalizedProviderName(
        m_providerComboBox != nullptr ? m_providerComboBox->currentData().toString() : m_currentProvider);
    if (m_webProviderModeComboBox != nullptr)
    {
        const QString currentMode = WebCapabilityDetector::normalizedProviderMode(
            m_webProviderModeComboBox->currentData().toString());
        config.setModeForProvider(activeProvider, currentMode);
    }
    config.providerMode = config.modeForProvider(activeProvider);
    config.timeoutMs = qBound(3000, m_webTimeoutSpinBox->value(), 120000);
    config.showCitations = m_webShowCitationsCheckBox->isChecked();
    return config;
}

void SettingsDialog::refreshWebCapabilityStatus()
{
    if (!m_webCapabilityStatusLabel)
    {
        return;
    }

    const QString provider = normalizedProviderName(m_providerComboBox->currentData().toString());
    const AIConfig config = runtimeConfigFromForm(provider);
    const WebCapability capability = WebCapabilityDetector::detect(config, webConfig());
    m_webCapabilityStatusLabel->setText(webCapabilityDisplayText(providerDisplayLabel(provider), capability));
}

void SettingsDialog::syncWebModeControlsForProvider(const QString &provider)
{
    const QString normalizedProvider = normalizedProviderName(provider);
    if (m_webProviderModeRowLabel != nullptr)
    {
        m_webProviderModeRowLabel->setText(
            QStringLiteral("Provider 模式（%1）").arg(providerDisplayLabel(normalizedProvider)));
    }
    if (m_webProviderModeComboBox != nullptr)
    {
        const QSignalBlocker blocker(m_webProviderModeComboBox);
        const QString mode = WebCapabilityDetector::normalizedProviderMode(
            m_webConfig.modeForProvider(normalizedProvider));
        const int index = m_webProviderModeComboBox->findData(mode);
        m_webProviderModeComboBox->setCurrentIndex(index >= 0 ? index : 0);
    }
}

void SettingsDialog::cacheCurrentProviderWebMode()
{
    if (m_currentProvider.isEmpty() || m_webProviderModeComboBox == nullptr)
    {
        return;
    }

    const QString mode = WebCapabilityDetector::normalizedProviderMode(
        m_webProviderModeComboBox->currentData().toString());
    m_webConfig.setModeForProvider(m_currentProvider, mode);
}

void SettingsDialog::testWebMode()
{
    if (!m_webTestManager)
    {
        m_webStatusLabel->setText(QStringLiteral("联网模式测试初始化失败。"));
        return;
    }

    if (m_webTestManager->isBusy())
    {
        return;
    }

    WebConfig config = webConfig();
    config.enabled = true;

    const QString provider = normalizedProviderName(m_providerComboBox->currentData().toString());
    AIConfig aiConfig = runtimeConfigFromForm(provider);
    aiConfig.maxTokens = qBound(1024, aiConfig.maxTokens, 4096);

    const WebCapability capability = WebCapabilityDetector::detect(aiConfig, config);
    refreshWebCapabilityStatus();
    if (!capability.supported)
    {
        m_webStatusLabel->setText(capability.userMessage);
        return;
    }

    const QString todayText = QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"));
    ChatRequest request;
    request.messages.append(ChatMessage{
        QStringLiteral("system"),
        QStringLiteral("你是桌宠助手，今天日期是 %1。请用中文简短回答，如当前模型无法联网，请直接明确回复“无法联网”，不要编造链接。").arg(todayText)});
    request.messages.append(ChatMessage{
        QStringLiteral("user"),
        QStringLiteral("请通过联网查询截至 %1 近期的一条真实开源技术或编程语言动态（简要一句话 + 原文日期与来源链接）。").arg(todayText)});

    WebChatRequest webRequest;
    webRequest.chatRequest = request;
    webRequest.aiConfig = aiConfig;
    webRequest.webConfig = config;

    m_testWebButton->setEnabled(false);
    m_webStatusLabel->setText(QStringLiteral("正在测试联网模式..."));

    QPointer<SettingsDialog> dialog(this);
    m_webTestManager->sendWebChat(webRequest, [dialog](const WebChatResponse &response) {
        if (dialog.isNull())
        {
            return;
        }

        dialog->m_testWebButton->setEnabled(true);
        if (!response.success)
        {
            dialog->m_webStatusLabel->setText(response.errorMessage.isEmpty()
                ? QStringLiteral("联网模式测试失败。")
                : response.errorMessage);
            return;
        }

        QString preview = response.content;
        preview.replace(QLatin1Char('\r'), QLatin1Char(' '));
        preview.replace(QLatin1Char('\n'), QLatin1Char(' '));
        preview = preview.simplified();
        if (preview.size() > 120)
        {
            preview = preview.left(120) + QStringLiteral("...");
        }

        if (response.usedWeb)
        {
            dialog->m_webStatusLabel->setText(response.citations.isEmpty()
                ? QStringLiteral("联网模式测试成功：已检测到服务端原生联网调用（来源数：0）。\n回复预览：%1").arg(preview)
                : QStringLiteral("联网模式测试成功：已触发服务端原生联网（来源数：%1）。\n回复预览：%2")
                    .arg(response.citations.size())
                    .arg(preview));
            return;
        }

        if (response.inferredFromContent)
        {
            dialog->m_webStatusLabel->setText(
                QStringLiteral("联网模式测试通过（中转正文合并模式，已从正文识别 %1 条来源链接）：\n回复预览：%2")
                    .arg(response.citations.size())
                    .arg(preview));
            return;
        }

        if (WebProtocolCodec::hasExplicitOfflineDisclaimer(response.content))
        {
            dialog->m_webStatusLabel->setText(
                QStringLiteral("警告：接口返回成功，但模型回复表明当前未联网（实际联网：否）。\n回复预览：%1").arg(preview));
            return;
        }

        dialog->m_webStatusLabel->setText(
            QStringLiteral("接口返回成功，但未检测到结构化联网元数据或外部链接，请核对下方回复是否具备实时性：\n回复预览：%1")
                .arg(preview));
    });
}


void SettingsDialog::accept()
{
    if (!SecretStore::isEncryptionAvailable()
        && !m_allowPlainApiKeyCheckBox->isChecked()
        && !m_apiKeyEdit->text().isEmpty())
    {
        QMessageBox::information(
            this,
            QStringLiteral("API Key 未保存"),
            QStringLiteral("当前平台不支持内置加密，且未允许明文保存。API Key 不会写入配置文件。"));
    }

    if (m_enableGlobalShortcutsCheckBox->isChecked())
    {
        const QString toggleRaw = m_toggleChatShortcutEdit->keySequence().toString(QKeySequence::PortableText).trimmed();
        const QString captureRaw = m_captureScreenShortcutEdit->keySequence().toString(QKeySequence::PortableText).trimmed();
        const QString visibilityRaw = m_toggleVisibilityShortcutEdit->keySequence().toString(QKeySequence::PortableText).trimmed();
        QString shortcutError;
        if (!DesktopShortcutController::validateShortcutText(toggleRaw, &shortcutError)
            || !DesktopShortcutController::validateShortcutText(captureRaw, &shortcutError)
            || !DesktopShortcutController::validateShortcutText(visibilityRaw, &shortcutError))
        {
            QMessageBox::warning(this, QStringLiteral("快捷键格式无效"), shortcutError);
            return;
        }
        const bool hasDuplicateShortcut =
            (!toggleRaw.isEmpty() && toggleRaw == captureRaw)
            || (!toggleRaw.isEmpty() && toggleRaw == visibilityRaw)
            || (!captureRaw.isEmpty() && captureRaw == visibilityRaw);
        if (hasDuplicateShortcut)
        {
            QMessageBox::warning(
                this,
                QStringLiteral("快捷键重复"),
                QStringLiteral("“呼出/收起对话”、“区域框选识屏”与“隐藏/显示桌宠”的快捷键两两之间不能相同。"));
            return;
        }
    }

    AIConfigStore store;
    QString errorMessage;
    if (!buildAIConfigStore(&store, &errorMessage))
    {
        QMessageBox::warning(this, QStringLiteral("设置未保存"), errorMessage);
        setTestStatus(errorMessage, QStringLiteral("error"));
        return;
    }

    if (hasUnsavedCharacterPersonaDraft())
    {
        QMessageBox box(
            QMessageBox::Question,
            QStringLiteral("未保存的角色人设草稿"),
            QStringLiteral("角色 \"%1\" 的人设已修改但尚未点击“保存人设”。是否先保存人设草稿再关闭设置？")
                .arg(m_loadedPersonaCharacterId),
            QMessageBox::NoButton,
            this);
        QPushButton *savePersonaButton = box.addButton(QStringLiteral("保存人设并继续"), QMessageBox::AcceptRole);
        QPushButton *discardPersonaButton = box.addButton(QStringLiteral("忽略草稿并继续"), QMessageBox::DestructiveRole);
        QPushButton *backButton = box.addButton(QStringLiteral("返回编辑"), QMessageBox::RejectRole);
        box.setDefaultButton(savePersonaButton);
        box.setEscapeButton(backButton);
        box.exec();

        QAbstractButton *clicked = box.clickedButton();
        if (clicked == backButton)
        {
            return;
        }

        if (clicked == savePersonaButton)
        {
            if (!saveSelectedCharacterPersona(false))
            {
                return;
            }
        }
        else if (clicked != discardPersonaButton)
        {
            return;
        }
    }

    m_acceptedConfigStore = store;
    m_hasAcceptedConfigStore = true;
    QDialog::accept();
}

void SettingsDialog::reject()
{
    if (!hasUnsavedChanges())
    {
        QDialog::reject();
        return;
    }

    QMessageBox box(
        QMessageBox::Question,
        QStringLiteral("未保存的设置"),
        QStringLiteral("当前有尚未保存的设置修改，是否在关闭前保存？"),
        QMessageBox::NoButton,
        this);
    QPushButton *saveButton = box.addButton(QStringLiteral("保存并关闭"), QMessageBox::AcceptRole);
    QPushButton *discardButton = box.addButton(QStringLiteral("不保存"), QMessageBox::DestructiveRole);
    QPushButton *cancelButton = box.addButton(QStringLiteral("继续编辑"), QMessageBox::RejectRole);
    box.setDefaultButton(saveButton);
    box.setEscapeButton(cancelButton);
    box.exec();

    QAbstractButton *clicked = box.clickedButton();
    if (clicked == saveButton)
    {
        accept();
        return;
    }

    if (clicked == discardButton)
    {
        QDialog::reject();
    }
}

void SettingsDialog::closeEvent(QCloseEvent *event)
{
    reject();
    if (isVisible())
    {
        event->ignore();
        return;
    }

    event->accept();
}

SettingsDialog::ProviderSnapshot SettingsDialog::providerSnapshotFromConfig(
    const QString &provider,
    const AIConfig &config) const
{
    const QString normalizedProvider = normalizedProviderName(provider);
    ProviderSnapshot snapshot;
    snapshot.displayName = isCustomAIProviderId(normalizedProvider)
        ? config.displayName.trimmed()
        : QString();
    const QString protocol = config.protocol.trimmed();
    if (protocol == QStringLiteral("google-generative-language")
        || protocol == QStringLiteral("anthropic-messages")
        || protocol == QStringLiteral("openai-compatible"))
    {
        snapshot.protocol = protocol;
    }
    else
    {
        snapshot.protocol = defaultAIConfigForProvider(normalizedProvider).protocol;
    }

    snapshot.baseUrl = config.baseUrl.trimmed();
    snapshot.apiKey = decryptedApiKey(config);
    snapshot.model = config.model.trimmed();
    snapshot.path = config.path.trimmed();
    snapshot.timeoutMs = qBound(1000, config.timeoutMs, 300000);
    snapshot.temperatureHundredths = qBound(0, qRound(config.temperature * 100.0), 200);
    snapshot.maxTokens = qBound(1, config.maxTokens, 200000);
    snapshot.allowPlainApiKey = config.allowPlainApiKey;
    snapshot.favoriteModels = sanitizeAIModelList(config.favoriteModels, MaxFavoriteAIModels);
    return snapshot;
}

QMap<QString, SettingsDialog::ProviderSnapshot> SettingsDialog::currentProviderSnapshots() const
{
    QMap<QString, ProviderSnapshot> snapshots;
    const QString activeFormProvider = normalizedProviderName(m_providerComboBox->currentData().toString());
    QStringList allProviders = builtInAIProviderIds();
    allProviders.append(orderedCustomAIProviderIds(m_configStore));

    for (const QString &provider : allProviders)
    {
        if (provider == activeFormProvider)
        {
            ProviderSnapshot snapshot;
            const AIConfig storedConfig = m_configStore.providers.value(provider, defaultAIConfigForProvider(provider));
            if (isCustomAIProviderId(provider))
            {
                snapshot.displayName = storedConfig.displayName.trimmed();
            }
            snapshot.protocol = activeFormProtocol(provider);
            snapshot.baseUrl = m_baseUrlEdit->text().trimmed();
            snapshot.apiKey = m_apiKeyEdit->text();
            snapshot.model = currentFormModelText();
            snapshot.path = m_pathEdit->text().trimmed();
            snapshot.timeoutMs = m_timeoutSpinBox->value();
            snapshot.temperatureHundredths = qRound(m_temperatureSpinBox->value() * 100.0);
            snapshot.maxTokens = m_maxTokensSpinBox->value();
            snapshot.allowPlainApiKey = m_allowPlainApiKeyCheckBox->isChecked();
            snapshot.favoriteModels = sanitizeAIModelList(storedConfig.favoriteModels, MaxFavoriteAIModels);
            snapshots.insert(provider, snapshot);
            continue;
        }

        const AIConfig config = m_configStore.providers.value(provider, defaultAIConfigForProvider(provider));
        snapshots.insert(provider, providerSnapshotFromConfig(provider, config));
    }

    return snapshots;
}

void SettingsDialog::captureInitialSettingsSnapshot()
{
    m_initialActiveProvider = normalizedProviderName(m_providerComboBox->currentData().toString());
    m_initialProviderSnapshots = currentProviderSnapshots();
    m_initialAppConfig = appConfig();
    m_initialWebConfig = webConfig();
}

bool SettingsDialog::hasUnsavedChanges() const
{
    const QString currentActiveProvider = normalizedProviderName(m_providerComboBox->currentData().toString());
    if (currentActiveProvider != m_initialActiveProvider)
    {
        return true;
    }

    const QMap<QString, ProviderSnapshot> currentSnapshots = currentProviderSnapshots();
    if (currentSnapshots.size() != m_initialProviderSnapshots.size())
    {
        return true;
    }

    for (auto it = m_initialProviderSnapshots.constBegin(); it != m_initialProviderSnapshots.constEnd(); ++it)
    {
        const auto currentIt = currentSnapshots.constFind(it.key());
        if (currentIt == currentSnapshots.constEnd())
        {
            return true;
        }

        const ProviderSnapshot &initial = it.value();
        const ProviderSnapshot &current = currentIt.value();
        if (initial.displayName != current.displayName
            || initial.protocol != current.protocol
            || initial.baseUrl != current.baseUrl
            || initial.apiKey != current.apiKey
            || initial.model != current.model
            || initial.path != current.path
            || initial.timeoutMs != current.timeoutMs
            || initial.temperatureHundredths != current.temperatureHundredths
            || initial.maxTokens != current.maxTokens
            || initial.allowPlainApiKey != current.allowPlainApiKey
            || initial.favoriteModels != current.favoriteModels)
        {
            return true;
        }
    }

    if (!sameAppConfigForSettings(appConfig(), m_initialAppConfig)
        || !sameWebConfigForSettings(webConfig(), m_initialWebConfig)
        || hasUnsavedCharacterPersonaDraft())
    {
        return true;
    }

    return false;
}

bool SettingsDialog::buildAIConfigStore(AIConfigStore *store, QString *errorMessage) const
{
    if (store == nullptr)
    {
        return false;
    }

    AIConfigStore result = m_configStore;
    result.providers.remove(QStringLiteral("calude"));

    const QString provider = normalizedProviderName(m_providerComboBox->currentData().toString());
    QString configError;
    const AIConfig currentConfig = configFromForm(provider, &configError);
    if (!configError.isEmpty())
    {
        if (errorMessage != nullptr)
        {
            *errorMessage = configError;
        }
        return false;
    }

    result.activeProvider = provider;
    result.providers.insert(provider, currentConfig);
    *store = result;
    return true;
}

void SettingsDialog::cacheCurrentProvider()
{
    if (m_currentProvider.isEmpty())
    {
        return;
    }

    QString errorMessage;
    const AIConfig config = configFromForm(m_currentProvider, &errorMessage);
    if (!errorMessage.isEmpty())
    {
        setTestStatus(errorMessage, QStringLiteral("error"));
        return;
    }

    m_configStore.providers.insert(m_currentProvider, config);
}

QString SettingsDialog::providerDisplayLabel(const QString &provider) const
{
    const QString normalized = normalizedProviderName(provider);
    if (isCustomAIProviderId(normalized))
    {
        return aiProviderDisplayName(normalized, m_configStore.providers.value(normalized).displayName);
    }

    return aiProviderDisplayName(normalized);
}

void SettingsDialog::rebuildProviderComboBoxes(const QString &selectedProviderId)
{
    QStringList allProviders = builtInAIProviderIds();
    const QStringList customIds = orderedCustomAIProviderIds(m_configStore);
    allProviders.append(customIds);

    const QString targetProvider = allProviders.contains(normalizedProviderName(selectedProviderId))
        ? normalizedProviderName(selectedProviderId)
        : customIds.first();

    {
        const QSignalBlocker blocker(m_providerComboBox);
        m_providerComboBox->clear();
        for (const QString &id : allProviders)
        {
            m_providerComboBox->addItem(providerDisplayLabel(id), id);
        }
        const int targetIndex = m_providerComboBox->findData(targetProvider);
        m_providerComboBox->setCurrentIndex(targetIndex >= 0 ? targetIndex : 0);
    }

    if (m_visionProviderModeComboBox != nullptr)
    {
        const QString currentVision = m_visionProviderModeComboBox->currentData().toString().trimmed();
        const QSignalBlocker visionBlocker(m_visionProviderModeComboBox);
        m_visionProviderModeComboBox->clear();
        m_visionProviderModeComboBox->addItem(
            QStringLiteral("跟随当前主 AI 配置（默认，需当前模型支持多模态）"),
            QStringLiteral("follow"));
        for (const QString &id : allProviders)
        {
            m_visionProviderModeComboBox->addItem(
                QStringLiteral("使用已配置的 %1 分组").arg(providerDisplayLabel(id)),
                id);
        }
        int visionIndex = m_visionProviderModeComboBox->findData(currentVision);
        if (visionIndex < 0)
        {
            visionIndex = 0;
        }
        m_visionProviderModeComboBox->setCurrentIndex(visionIndex);
    }

    updateCustomProviderActionButtons(targetProvider);
}

void SettingsDialog::updateCustomProviderActionButtons(const QString &provider)
{
    const QString normalized = normalizedProviderName(provider);
    const bool isCustom = isCustomAIProviderId(normalized);
    if (m_renameCustomProviderButton != nullptr)
    {
        m_renameCustomProviderButton->setEnabled(isCustom);
    }
    if (m_deleteCustomProviderButton != nullptr)
    {
        const int customCount = orderedCustomAIProviderIds(m_configStore).size();
        m_deleteCustomProviderButton->setEnabled(isCustom && customCount > 1);
    }
}

void SettingsDialog::addCustomProvider()
{
    const QStringList existingCustomIds = orderedCustomAIProviderIds(m_configStore);
    const QString defaultLabel = QStringLiteral("自定义 %1").arg(existingCustomIds.size());
    bool ok = false;
    const QString rawName = QInputDialog::getText(
        this,
        QStringLiteral("新增自定义服务商"),
        QStringLiteral("请输入备注名称（例如“硅基流动”、“OpenRouter”或“本地 Ollama”）："),
        QLineEdit::Normal,
        defaultLabel,
        &ok);
    if (!ok)
    {
        return;
    }

    cacheCurrentProvider();
    cacheCurrentProviderWebMode();

    const QString newId = nextCustomAIProviderId(m_configStore);
    AIConfig newConfig = defaultAIConfigForProvider(newId);
    newConfig.displayName = rawName.trimmed().left(40);
    m_configStore.providers.insert(newId, newConfig);
    m_webConfig.setModeForProvider(newId, QStringLiteral("auto"));

    if (m_testProvider && m_testProvider->isBusy())
    {
        m_testProvider->cancel();
        m_testConnectionButton->setEnabled(true);
    }
    if (m_modelFetcher && m_modelFetcher->isBusy())
    {
        m_modelFetcher->cancel();
    }

    m_currentProvider = newId;
    rebuildProviderComboBoxes(newId);
    loadProviderConfig(newId);
    syncWebModeControlsForProvider(newId);
    refreshWebCapabilityStatus();
    updateShortcutAndVisionUiState();
    setTestStatus(QStringLiteral("已新增自定义服务商，填写参数后点击底部 OK / Save 生效。"), QStringLiteral("info"));
}

void SettingsDialog::renameCurrentCustomProvider()
{
    const QString normalized = normalizedProviderName(m_currentProvider);
    if (!isCustomAIProviderId(normalized))
    {
        return;
    }

    cacheCurrentProvider();
    AIConfig config = m_configStore.providers.value(normalized, defaultAIConfigForProvider(normalized));
    bool ok = false;
    const QString rawName = QInputDialog::getText(
        this,
        QStringLiteral("重命名自定义服务商"),
        QStringLiteral("请输入新的备注名称（留空则显示默认名称）："),
        QLineEdit::Normal,
        config.displayName,
        &ok);
    if (!ok)
    {
        return;
    }

    config.displayName = rawName.trimmed().left(40);
    m_configStore.providers.insert(normalized, config);
    rebuildProviderComboBoxes(normalized);
    syncWebModeControlsForProvider(normalized);
    refreshWebCapabilityStatus();
    updateShortcutAndVisionUiState();
    setTestStatus(QStringLiteral("已更新显示名称，点击底部 OK / Save 生效。"), QStringLiteral("info"));
}

void SettingsDialog::deleteCurrentCustomProvider()
{
    const QString normalized = normalizedProviderName(m_currentProvider);
    if (!isCustomAIProviderId(normalized))
    {
        return;
    }

    const QStringList customIds = orderedCustomAIProviderIds(m_configStore);
    if (customIds.size() <= 1)
    {
        QMessageBox::information(
            this,
            QStringLiteral("无法删除最后一个自定义服务商"),
            QStringLiteral("至少会保留一个自定义服务商槽位；如需重置参数，请点击下方的「清空当前配置」。"));
        return;
    }

    const QMessageBox::StandardButton result = QMessageBox::question(
        this,
        QStringLiteral("删除自定义服务商"),
        QStringLiteral("确定要删除自定义服务商 \"%1\" 吗？\n\n点击底部 OK / Save 后才会正式移除本地配置与密钥。")
            .arg(providerDisplayLabel(normalized)),
        QMessageBox::Yes | QMessageBox::Cancel,
        QMessageBox::Cancel);
    if (result != QMessageBox::Yes)
    {
        return;
    }

    if (m_testProvider && m_testProvider->isBusy())
    {
        m_testProvider->cancel();
        m_testConnectionButton->setEnabled(true);
    }
    if (m_modelFetcher && m_modelFetcher->isBusy())
    {
        m_modelFetcher->cancel();
    }
    if (m_webTestManager && m_webTestManager->isBusy())
    {
        m_webTestManager->cancel();
        m_testWebButton->setEnabled(true);
        m_webStatusLabel->setText(QStringLiteral("联网测试已取消。"));
    }

    const int currentIdx = customIds.indexOf(normalized);
    QString fallbackId = (currentIdx > 0) ? customIds.at(currentIdx - 1) : customIds.at(1);

    m_configStore.providers.remove(normalized);
    m_webConfig.providerModes.remove(normalized);
    if (m_configStore.providers.isEmpty() || !m_configStore.providers.contains(fallbackId))
    {
        fallbackId = orderedCustomAIProviderIds(m_configStore).first();
        if (!m_configStore.providers.contains(fallbackId))
        {
            m_configStore.providers.insert(fallbackId, defaultAIConfigForProvider(fallbackId));
        }
    }

    m_currentProvider = fallbackId;
    rebuildProviderComboBoxes(fallbackId);
    loadProviderConfig(fallbackId);
    syncWebModeControlsForProvider(fallbackId);
    refreshWebCapabilityStatus();
    updateShortcutAndVisionUiState();
    setTestStatus(QStringLiteral("已移除该自定义服务商，点击底部 OK / Save 后生效。"), QStringLiteral("info"));
}

void SettingsDialog::loadProviderConfig(const QString &provider)
{
    const QString normalizedProvider = normalizedProviderName(provider);
    const AIConfig config = m_configStore.providers.value(normalizedProvider, defaultAIConfigForProvider(normalizedProvider));

    updateCustomProtocolUi(normalizedProvider, config.protocol);
    updateResetProviderButtonText(normalizedProvider);
    updateCustomProviderActionButtons(normalizedProvider);
    m_baseUrlEdit->setText(config.baseUrl);
    const QString apiKeyText = decryptedApiKey(config);
    m_apiKeyEdit->setText(apiKeyText);
    if (apiKeyText.isEmpty()
        && config.apiKeyStorage == QStringLiteral("windows-dpapi")
        && !config.apiKeyEncrypted.trimmed().isEmpty())
    {
        setTestStatus(
            QStringLiteral("原设备加密的 API Key 无法在当前环境解密，请重新输入并保存。"),
            QStringLiteral("warning"));
    }
    {
        const QSignalBlocker blocker(m_modelComboBox);
        m_modelComboBox->setEditText(config.model);
    }
    m_pathEdit->setText(config.path);
    m_timeoutSpinBox->setValue(config.timeoutMs);
    m_temperatureSpinBox->setValue(config.temperature);
    m_maxTokensSpinBox->setValue(config.maxTokens);
    m_allowPlainApiKeyCheckBox->setChecked(config.allowPlainApiKey);
    refreshModelSuggestionsAndFavoritesUi(true);
}

QString SettingsDialog::activeFormProtocol(const QString &provider) const
{
    const QString selectedProtocol = m_protocolComboBox != nullptr
        ? m_protocolComboBox->currentData().toString().trimmed()
        : QString();
    if (selectedProtocol == QStringLiteral("google-generative-language")
        || selectedProtocol == QStringLiteral("anthropic-messages")
        || selectedProtocol == QStringLiteral("openai-compatible"))
    {
        return selectedProtocol;
    }

    return defaultAIConfigForProvider(normalizedProviderName(provider)).protocol;
}

void SettingsDialog::updateCustomProtocolUi(const QString &provider, const QString &protocol)
{
    if (m_protocolRowLabel != nullptr)
    {
        m_protocolRowLabel->setVisible(true);
    }
    if (m_protocolComboBox == nullptr)
    {
        return;
    }

    const QSignalBlocker blocker(m_protocolComboBox);
    m_protocolComboBox->setVisible(true);
    const QString targetProtocol = protocol.trimmed().isEmpty()
        ? defaultAIConfigForProvider(provider).protocol
        : protocol.trimmed();
    int index = m_protocolComboBox->findData(targetProtocol);
    if (index < 0)
    {
        index = m_protocolComboBox->findData(defaultAIConfigForProvider(provider).protocol);
    }
    if (index < 0)
    {
        index = m_protocolComboBox->findData(QStringLiteral("openai-compatible"));
    }
    m_protocolComboBox->setCurrentIndex(index >= 0 ? index : 0);
}

void SettingsDialog::handleCustomProtocolChanged()
{
    const QString protocol = activeFormProtocol(m_currentProvider);
    const QString currentPath = m_pathEdit->text().trimmed();
    const QString openAIDefaultPath = QStringLiteral("/chat/completions");
    const QString anthropicDefaultPath = QStringLiteral("/v1/messages");
    const QString geminiDefaultPath = QStringLiteral("/v1beta/models/{model}:generateContent");
    const bool isAnyDefaultPath = currentPath.isEmpty()
        || currentPath == openAIDefaultPath
        || currentPath == anthropicDefaultPath
        || currentPath == geminiDefaultPath;

    if (isAnyDefaultPath)
    {
        QString nextPath = openAIDefaultPath;
        if (protocol == QStringLiteral("google-generative-language"))
        {
            nextPath = geminiDefaultPath;
        }
        else if (protocol == QStringLiteral("anthropic-messages"))
        {
            nextPath = anthropicDefaultPath;
        }
        if (currentPath != nextPath)
        {
            const QSignalBlocker pathBlocker(m_pathEdit);
            m_pathEdit->setText(nextPath);
        }
    }

    const QString currentMode = WebCapabilityDetector::normalizedProviderMode(
        m_webConfig.modeForProvider(m_currentProvider));
    const bool incompatibleGemini = (protocol == QStringLiteral("google-generative-language"))
        && currentMode != QStringLiteral("auto")
        && currentMode != QStringLiteral("gemini-grounding");
    const bool incompatibleAnthropic = (protocol == QStringLiteral("anthropic-messages"))
        && currentMode != QStringLiteral("auto")
        && currentMode != QStringLiteral("anthropic-web-search");
    const bool incompatibleOpenAI = (protocol == QStringLiteral("openai-compatible"))
        && (currentMode == QStringLiteral("gemini-grounding")
            || currentMode == QStringLiteral("anthropic-web-search"));
    if (incompatibleGemini || incompatibleAnthropic || incompatibleOpenAI)
    {
        m_webConfig.setModeForProvider(m_currentProvider, QStringLiteral("auto"));
        syncWebModeControlsForProvider(m_currentProvider);
    }

    refreshWebCapabilityStatus();
}

void SettingsDialog::updateResetProviderButtonText(const QString &provider)
{
    if (m_resetProviderButton == nullptr)
    {
        return;
    }

    const bool isCustom = isCustomAIProviderId(provider);
    m_resetProviderButton->setText(isCustom
        ? QStringLiteral("清空当前配置")
        : QStringLiteral("恢复官方默认"));
}

void SettingsDialog::resetCurrentProviderConfig()
{
    const QString provider = normalizedProviderName(m_providerComboBox->currentData().toString());
    const bool isCustom = isCustomAIProviderId(provider);
    const QString title = isCustom ? QStringLiteral("清空当前配置") : QStringLiteral("恢复官方默认");
    const QString prompt = isCustom
        ? QStringLiteral("确定要清空 %1 的 Base URL、API Key、Model 和 Path，并将接口协议与数值参数恢复默认吗？\n\n点击 Save 后才会正式保存。")
              .arg(providerDisplayLabel(provider))
        : QStringLiteral("确定要清空当前服务商的 API Key 和 Model，并将 Base URL、Path 与数值参数恢复为官方默认值吗？\n\n点击 Save 后才会正式保存。");

    const QMessageBox::StandardButton result = QMessageBox::question(
        this,
        title,
        prompt,
        QMessageBox::Yes | QMessageBox::Cancel,
        QMessageBox::Cancel);
    if (result != QMessageBox::Yes)
    {
        return;
    }

    if (m_testProvider && m_testProvider->isBusy())
    {
        m_testProvider->cancel();
        m_testConnectionButton->setEnabled(true);
    }
    if (m_modelFetcher && m_modelFetcher->isBusy())
    {
        m_modelFetcher->cancel();
    }
    if (m_webTestManager && m_webTestManager->isBusy())
    {
        m_webTestManager->cancel();
        m_testWebButton->setEnabled(true);
        m_webStatusLabel->setText(QStringLiteral("联网测试已取消。"));
    }

    const QString preservedDisplayName = isCustom
        ? m_configStore.providers.value(provider).displayName
        : QString();
    AIConfig resetConfig = defaultAIConfigForProvider(provider);
    if (isCustom)
    {
        resetConfig.displayName = preservedDisplayName;
        resetConfig.path.clear();
    }

    m_configStore.providers.insert(provider, resetConfig);
    m_webConfig.setModeForProvider(provider, QStringLiteral("auto"));
    m_currentProvider = provider;
    loadProviderConfig(provider);
    syncWebModeControlsForProvider(provider);
    refreshWebCapabilityStatus();
    setTestStatus(
        isCustom
            ? QStringLiteral("已清空当前 Custom 配置，点击 Save 后生效。")
            : QStringLiteral("已恢复官方默认配置，点击 Save 后生效。"),
        QStringLiteral("info"));
}

void SettingsDialog::switchProvider(const QString &provider)
{
    const QString normalizedProvider = normalizedProviderName(provider);
    if (normalizedProvider == m_currentProvider)
    {
        return;
    }

    if (m_testProvider && m_testProvider->isBusy())
    {
        m_testProvider->cancel();
        m_testConnectionButton->setEnabled(true);
        setTestStatus(QStringLiteral("测试已取消。"), QStringLiteral("info"));
    }
    if (m_modelFetcher && m_modelFetcher->isBusy())
    {
        m_modelFetcher->cancel();
    }

    cacheCurrentProvider();
    cacheCurrentProviderWebMode();
    m_currentProvider = normalizedProvider;
    loadProviderConfig(normalizedProvider);
    syncWebModeControlsForProvider(normalizedProvider);
    refreshWebCapabilityStatus();
}

AIConfig SettingsDialog::configFromForm(const QString &provider, QString *errorMessage) const
{
    const QString normalizedProvider = normalizedProviderName(provider);
    AIConfig config = m_configStore.providers.value(normalizedProvider, defaultAIConfigForProvider(normalizedProvider));
    const QString previousApiKeyStorage = config.apiKeyStorage;
    const QString previousApiKeyEncrypted = config.apiKeyEncrypted;
    const QString previousApiKey = config.apiKey;
    config.provider = normalizedProvider;
    config.protocol = activeFormProtocol(normalizedProvider);
    config.baseUrl = m_baseUrlEdit->text().trimmed();
    config.model = currentFormModelText();
    config.path = m_pathEdit->text().trimmed();
    config.timeoutMs = m_timeoutSpinBox->value();
    config.temperature = m_temperatureSpinBox->value();
    config.maxTokens = m_maxTokensSpinBox->value();

    const QString apiKey = m_apiKeyEdit->text();
    config.apiKey.clear();
    config.apiKeyEncrypted.clear();
    config.allowPlainApiKey = m_allowPlainApiKeyCheckBox->isChecked();

    if (apiKey.isEmpty())
    {
        config.apiKeyStorage = QStringLiteral("none");
    }
    else if (SecretStore::isEncryptionAvailable())
    {
        const SecretStore::Result result = SecretStore::protectText(apiKey);
        if (result.success)
        {
            config.apiKeyStorage = SecretStore::preferredStorageName();
            config.apiKeyEncrypted = result.value;
        }
        else
        {
            config.apiKeyStorage = previousApiKeyStorage;
            config.apiKeyEncrypted = previousApiKeyEncrypted;
            config.apiKey = previousApiKey;
            if (errorMessage != nullptr)
            {
                *errorMessage = QStringLiteral("API Key 加密失败：") + result.errorMessage;
            }
        }
    }
    else if (config.allowPlainApiKey)
    {
        config.apiKeyStorage = QStringLiteral("plain-json");
        config.apiKey = apiKey;
    }
    else
    {
        config.apiKeyStorage = QStringLiteral("none");
    }

    return config;
}

AIConfig SettingsDialog::runtimeConfigFromForm(const QString &provider) const
{
    const QString normalizedProvider = normalizedProviderName(provider);
    AIConfig config = m_configStore.providers.value(normalizedProvider, defaultAIConfigForProvider(normalizedProvider));
    config.provider = normalizedProvider;
    config.protocol = activeFormProtocol(normalizedProvider);
    config.baseUrl = m_baseUrlEdit->text().trimmed();
    config.model = currentFormModelText();
    config.path = m_pathEdit->text().trimmed();
    config.timeoutMs = m_timeoutSpinBox->value();
    config.maxTokens = m_maxTokensSpinBox->value();
    config.allowPlainApiKey = m_allowPlainApiKeyCheckBox->isChecked();

    const QString apiKey = m_apiKeyEdit->text();
    config.apiKey.clear();
    config.apiKeyEncrypted.clear();
    if (!apiKey.isEmpty())
    {
        config.apiKey = apiKey;
        config.apiKeyStorage = QStringLiteral("runtime");
    }
    else
    {
        config.apiKeyStorage = QStringLiteral("none");
    }

    config.stream = false;
    config.temperature = m_temperatureSpinBox->value();
    return config;
}

QString SettingsDialog::decryptedApiKey(const AIConfig &config) const
{
    if (config.apiKeyStorage == QStringLiteral("windows-dpapi") && !config.apiKeyEncrypted.isEmpty())
    {
        const SecretStore::Result result = SecretStore::unprotectText(config.apiKeyEncrypted);
        if (result.success)
        {
            return result.value;
        }

        return {};
    }

    return config.apiKey;
}

void SettingsDialog::testConnection()
{
    if (m_aiTestBlocked && m_aiTestBlocked())
    {
        QMessageBox::information(
            this,
            QStringLiteral("测试连接"),
            QStringLiteral("当前 AI 对话正在进行，请等待对话结束后再测试连接。"));
        return;
    }

    if (m_testProvider && m_testProvider->isBusy())
    {
        return;
    }

    const QString provider = normalizedProviderName(m_providerComboBox->currentData().toString());
    AIConfig config = runtimeConfigFromForm(provider);
    QString errorMessage;
    if (!AIProviderFactory::prepareRuntimeConfig(config, &errorMessage))
    {
        setTestStatus(errorMessage, QStringLiteral("error"));
        return;
    }

    std::unique_ptr<LLMProvider> providerInstance = AIProviderFactory::createProvider(config);
    if (!providerInstance)
    {
        setTestStatus(QStringLiteral("当前 Provider 协议暂未接入。"), QStringLiteral("error"));
        return;
    }

    m_testProvider = std::move(providerInstance);
    m_testConnectionButton->setEnabled(false);
    setTestStatus(QStringLiteral("正在测试连接..."), QStringLiteral("info"));

    ChatRequest request;
    request.messages.append(ChatMessage{
        QStringLiteral("user"),
        QStringLiteral("请只回复 OK，用于连接测试。")
    });

    QPointer<SettingsDialog> dialog(this);
    m_testProvider->sendChatRequest(request, [dialog](const ChatResponse &response) {
        if (dialog.isNull())
        {
            return;
        }

        dialog->m_testConnectionButton->setEnabled(true);
        if (response.success)
        {
            const QString status = response.httpStatus > 0
                ? QStringLiteral("连接成功，HTTP ") + QString::number(response.httpStatus)
                : QStringLiteral("连接成功。");
            dialog->setTestStatus(status, QStringLiteral("success"));
            return;
        }

        dialog->setTestStatus(QStringLiteral("连接失败：") + userVisibleErrorMessage(response), QStringLiteral("error"));
    });
}

void SettingsDialog::setTestStatus(const QString &message, const QString &state)
{
    m_testStatusLabel->setText(message);
    m_testStatusLabel->setToolTip(message);
    m_testStatusLabel->setProperty("status", state);
    m_testStatusLabel->style()->unpolish(m_testStatusLabel);
    m_testStatusLabel->style()->polish(m_testStatusLabel);
}

QString SettingsDialog::currentFormModelText() const
{
    return m_modelComboBox != nullptr ? m_modelComboBox->currentText().trimmed() : QString();
}

void SettingsDialog::refreshModelSuggestionsAndFavoritesUi(bool rebuildComboItems)
{
    const QString provider = m_currentProvider.trimmed().isEmpty()
        ? normalizedProviderName(m_providerComboBox->currentData().toString())
        : m_currentProvider;
    const AIConfig config = m_configStore.providers.value(provider, defaultAIConfigForProvider(provider));
    const QStringList favorites = sanitizeAIModelList(config.favoriteModels, MaxFavoriteAIModels);

    if (m_modelCompleterModel != nullptr)
    {
        m_modelCompleterModel->setStringList(favorites);
    }

    if (rebuildComboItems && m_modelComboBox != nullptr)
    {
        const QString rawText = m_modelComboBox->currentText();
        const QString trimmedText = rawText.trimmed();
        {
            const QSignalBlocker blocker(m_modelComboBox);
            m_modelComboBox->clear();
            m_modelComboBox->addItems(favorites);
            const int favoriteIndex = trimmedText.isEmpty() ? -1 : favorites.indexOf(trimmedText);
            if (favoriteIndex >= 0)
            {
                m_modelComboBox->setCurrentIndex(favoriteIndex);
            }
            else
            {
                m_modelComboBox->setCurrentIndex(-1);
                m_modelComboBox->setEditText(rawText);
            }
            m_modelComboBox->setCompleter(m_modelCompleter);
        }
    }

    if (m_modelComboBox != nullptr)
    {
        m_modelComboBox->setToolTip(favorites.isEmpty()
            ? QStringLiteral("可直接手动输入模型 ID；收藏常用模型后可在此直接下拉切换（不包含未收藏缓存模型）。")
            : QStringLiteral("已收藏 %1 个常用模型，点右侧箭头可直接切换，也可继续手动输入任意模型 ID。").arg(favorites.size()));
    }

    const QString currentModel = currentFormModelText();
    const bool isFavorited = !currentModel.isEmpty() && favorites.contains(currentModel);
    m_toggleFavoriteModelButton->setText(isFavorited ? QStringLiteral("★ 已收藏") : QStringLiteral("☆ 收藏"));

    QString hint;
    if (favorites.isEmpty())
    {
        hint = QStringLiteral("常用模型：暂未收藏（可点上方「☆ 收藏」或「获取 / 选择模型...」勾选常用模型；收藏后可在 Model 下拉框及桌宠右键菜单快切，未收藏模型不会混入下拉）。");
    }
    else
    {
        QStringList preview = favorites.mid(0, 4);
        QString joined = preview.join(QStringLiteral("、"));
        if (favorites.size() > 4)
        {
            joined += QStringLiteral(" 等共 %1 个").arg(favorites.size());
        }
        hint = QStringLiteral("已收藏常用模型（%1/%2，可在 Model 下拉框及桌宠右键二级菜单快切）：%3")
            .arg(favorites.size())
            .arg(MaxFavoriteAIModels)
            .arg(joined);
    }
    if (!config.cachedModels.isEmpty())
    {
        hint += QStringLiteral("（上游已缓存 %1 个模型，未收藏项仅在「获取 / 选择模型...」中检索）").arg(config.cachedModels.size());
    }
    m_favoriteModelsHintLabel->setText(hint);
}

void SettingsDialog::toggleCurrentModelFavorite()
{
    const QString model = currentFormModelText();
    if (model.isEmpty())
    {
        QMessageBox::information(
            this,
            QStringLiteral("收藏常用模型"),
            QStringLiteral("请先在 Model 输入框中填写或选择一个模型名称。"));
        return;
    }

    AIConfig config = m_configStore.providers.value(m_currentProvider, defaultAIConfigForProvider(m_currentProvider));
    QStringList favorites = sanitizeAIModelList(config.favoriteModels, MaxFavoriteAIModels);
    if (favorites.contains(model))
    {
        favorites.removeAll(model);
    }
    else
    {
        if (favorites.size() >= MaxFavoriteAIModels)
        {
            QMessageBox::information(
                this,
                QStringLiteral("收藏数量已达上限"),
                QStringLiteral("每个服务商最多收藏 %1 个常用模型，请先在模型列表中取消不常用的模型。")
                    .arg(MaxFavoriteAIModels));
            return;
        }
        favorites.append(model);
    }

    config.favoriteModels = sanitizeAIModelList(favorites, MaxFavoriteAIModels);
    m_configStore.providers.insert(m_currentProvider, config);
    refreshModelSuggestionsAndFavoritesUi(true);
}

void SettingsDialog::openModelPickerDialog()
{
    if (!m_modelFetcher)
    {
        return;
    }

    if (m_modelFetcher->isBusy())
    {
        m_modelFetcher->cancel();
    }

    const QString provider = m_currentProvider.trimmed().isEmpty()
        ? normalizedProviderName(m_providerComboBox->currentData().toString())
        : m_currentProvider;
    AIConfig storedConfig = m_configStore.providers.value(provider, defaultAIConfigForProvider(provider));
    QStringList workingCached = sanitizeAIModelList(storedConfig.cachedModels, MaxCachedAIModels);
    QStringList workingFavorites = sanitizeAIModelList(storedConfig.favoriteModels, MaxFavoriteAIModels);
    const QString currentFormModel = currentFormModelText();

    QDialog picker(this);
    picker.setWindowTitle(QStringLiteral("获取与选择模型 - %1").arg(providerDisplayLabel(provider)));
    picker.setModal(true);
    picker.resize(540, 480);

    auto *searchEdit = new QLineEdit(&picker);
    searchEdit->setPlaceholderText(QStringLiteral("输入关键字实时筛选模型（如 claude / gemini / gpt / deepseek）"));

    auto *refreshButton = new QPushButton(QStringLiteral("↻ 从上游刷新"), &picker);
    auto *statusLabel = new QLabel(&picker);
    statusLabel->setObjectName(QStringLiteral("HintLabel"));
    statusLabel->setWordWrap(true);

    auto *modelListWidget = new QListWidget(&picker);
    modelListWidget->setSelectionMode(QAbstractItemView::SingleSelection);

    auto *applyBothButton = new QPushButton(QStringLiteral("设为当前模型并应用收藏"), &picker);
    applyBothButton->setDefault(true);
    auto *applyFavoritesOnlyButton = new QPushButton(QStringLiteral("仅更新收藏列表"), &picker);
    auto *cancelButton = new QPushButton(QStringLiteral("取消"), &picker);

    auto *topLayout = new QHBoxLayout();
    topLayout->setSpacing(8);
    topLayout->addWidget(searchEdit, 1);
    topLayout->addWidget(refreshButton);

    auto *bottomLayout = new QHBoxLayout();
    bottomLayout->setSpacing(8);
    bottomLayout->addStretch();
    bottomLayout->addWidget(applyFavoritesOnlyButton);
    bottomLayout->addWidget(applyBothButton);
    bottomLayout->addWidget(cancelButton);

    auto *rootLayout = new QVBoxLayout(&picker);
    rootLayout->setContentsMargins(16, 14, 16, 14);
    rootLayout->setSpacing(10);
    rootLayout->addLayout(topLayout);
    rootLayout->addWidget(statusLabel);
    rootLayout->addWidget(modelListWidget, 1);
    rootLayout->addLayout(bottomLayout);

    bool suppressItemChanged = false;
    QString selectedModel = currentFormModel;

    const auto updateStatusText = [&](const QString &overrideMsg = QString()) {
        if (!overrideMsg.isEmpty())
        {
            statusLabel->setText(overrideMsg);
            return;
        }
        const int totalCount = sanitizeAIModelList(
            QStringList(workingFavorites) + workingCached,
            MaxCachedAIModels + MaxFavoriteAIModels).size();
        statusLabel->setText(QStringLiteral("共 %1 个已知模型（当前显示 %2 个）· 已勾选常用模型 %3 / %4 个（勾选框控制桌面右键快切列表）。")
            .arg(totalCount)
            .arg(modelListWidget->count())
            .arg(workingFavorites.size())
            .arg(MaxFavoriteAIModels));
    };

    const auto rebuildList = [&]() {
        const QString filter = searchEdit->text().trimmed();
        QStringList mergedRaw;
        mergedRaw.append(workingFavorites);
        if (!currentFormModel.isEmpty())
        {
            mergedRaw.append(currentFormModel);
        }
        mergedRaw.append(workingCached);
        const QStringList allModels = sanitizeAIModelList(mergedRaw, MaxCachedAIModels + MaxFavoriteAIModels + 1);

        if (QListWidgetItem *cur = modelListWidget->currentItem())
        {
            selectedModel = cur->data(Qt::UserRole).toString();
        }

        suppressItemChanged = true;
        modelListWidget->clear();
        QListWidgetItem *selectedItem = nullptr;
        for (const QString &modelId : allModels)
        {
            if (!filter.isEmpty() && !modelId.contains(filter, Qt::CaseInsensitive))
            {
                continue;
            }
            auto *item = new QListWidgetItem(modelId, modelListWidget);
            item->setData(Qt::UserRole, modelId);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            item->setCheckState(workingFavorites.contains(modelId) ? Qt::Checked : Qt::Unchecked);
            if (modelId == selectedModel)
            {
                selectedItem = item;
            }
        }
        if (selectedItem != nullptr)
        {
            modelListWidget->setCurrentItem(selectedItem);
        }
        else if (modelListWidget->count() > 0)
        {
            modelListWidget->setCurrentRow(0);
        }
        suppressItemChanged = false;
        updateStatusText();
    };

    enum class PickerAction
    {
        Cancel,
        ApplyFavoritesOnly,
        ApplyModelAndFavorites
    };
    PickerAction pickerAction = PickerAction::Cancel;

    QObject::connect(searchEdit, &QLineEdit::textChanged, &picker, [&]() {
        rebuildList();
    });
    QObject::connect(modelListWidget, &QListWidget::itemChanged, &picker, [&](QListWidgetItem *item) {
        if (suppressItemChanged || item == nullptr)
        {
            return;
        }
        const QString modelId = item->data(Qt::UserRole).toString().trimmed();
        if (modelId.isEmpty())
        {
            return;
        }
        const bool checked = (item->checkState() == Qt::Checked);
        if (checked)
        {
            if (!workingFavorites.contains(modelId))
            {
                if (workingFavorites.size() >= MaxFavoriteAIModels)
                {
                    suppressItemChanged = true;
                    item->setCheckState(Qt::Unchecked);
                    suppressItemChanged = false;
                    QMessageBox::information(
                        &picker,
                        QStringLiteral("常用模型收藏已满"),
                        QStringLiteral("每个服务商最多收藏 %1 个常用模型，请先取消其他勾选项。").arg(MaxFavoriteAIModels));
                    return;
                }
                workingFavorites.append(modelId);
            }
        }
        else
        {
            workingFavorites.removeAll(modelId);
        }
        updateStatusText();
    });

    QObject::connect(modelListWidget, &QListWidget::itemDoubleClicked, &picker, [&](QListWidgetItem *item) {
        if (item == nullptr)
        {
            return;
        }
        selectedModel = item->data(Qt::UserRole).toString().trimmed();
        pickerAction = PickerAction::ApplyModelAndFavorites;
        picker.accept();
    });

    QObject::connect(applyBothButton, &QPushButton::clicked, &picker, [&]() {
        if (QListWidgetItem *cur = modelListWidget->currentItem())
        {
            selectedModel = cur->data(Qt::UserRole).toString().trimmed();
        }
        pickerAction = PickerAction::ApplyModelAndFavorites;
        picker.accept();
    });
    QObject::connect(applyFavoritesOnlyButton, &QPushButton::clicked, &picker, [&]() {
        pickerAction = PickerAction::ApplyFavoritesOnly;
        picker.accept();
    });
    QObject::connect(cancelButton, &QPushButton::clicked, &picker, &QDialog::reject);

    const auto startFetch = [&]() {
        if (!m_modelFetcher)
        {
            return;
        }
        refreshButton->setEnabled(false);
        statusLabel->setText(QStringLiteral("正在从上游拉取模型列表..."));
        const AIConfig runtimeCfg = runtimeConfigFromForm(provider);
        QPointer<QDialog> pickerGuard(&picker);
        QPointer<SettingsDialog> selfGuard(this);
        m_modelFetcher->fetchModels(runtimeCfg, [&, pickerGuard, selfGuard, provider](const AIModelFetchResult &result) {
            if (pickerGuard.isNull() || selfGuard.isNull())
            {
                return;
            }
            refreshButton->setEnabled(true);
            if (!result.success)
            {
                const QString errPrefix = result.httpStatus > 0
                    ? QStringLiteral("拉取失败（HTTP %1）：").arg(result.httpStatus)
                    : QStringLiteral("拉取失败：");
                updateStatusText(errPrefix + result.errorMessage);
                return;
            }

            workingCached = sanitizeAIModelList(result.models, MaxCachedAIModels);
            AIConfig updated = m_configStore.providers.value(provider, defaultAIConfigForProvider(provider));
            updated.cachedModels = workingCached;
            m_configStore.providers.insert(provider, updated);

            rebuildList();
            const QString filterHint = result.filteredOutCount > 0
                ? QStringLiteral("（已自动过滤 %1 个嵌入/语音/绘图等非对话模型）").arg(result.filteredOutCount)
                : QString();
            updateStatusText(QStringLiteral("已获取 %1 个可用模型%2 · 已勾选常用模型 %3 / %4 个。")
                .arg(workingCached.size())
                .arg(filterHint)
                .arg(workingFavorites.size())
                .arg(MaxFavoriteAIModels));
        });
    };

    QObject::connect(refreshButton, &QPushButton::clicked, &picker, startFetch);
    rebuildList();

    if (workingCached.isEmpty()
        && !m_baseUrlEdit->text().trimmed().isEmpty()
        && !m_apiKeyEdit->text().trimmed().isEmpty())
    {
        QTimer::singleShot(0, &picker, startFetch);
    }

    const int execResult = picker.exec();
    if (m_modelFetcher && m_modelFetcher->isBusy())
    {
        m_modelFetcher->cancel();
    }

    if (execResult == QDialog::Accepted && pickerAction != PickerAction::Cancel)
    {
        AIConfig updated = m_configStore.providers.value(provider, defaultAIConfigForProvider(provider));
        updated.cachedModels = sanitizeAIModelList(workingCached, MaxCachedAIModels);
        updated.favoriteModels = sanitizeAIModelList(workingFavorites, MaxFavoriteAIModels);
        m_configStore.providers.insert(provider, updated);

        if (pickerAction == PickerAction::ApplyModelAndFavorites && !selectedModel.isEmpty())
        {
            const QSignalBlocker blocker(m_modelComboBox);
            m_modelComboBox->setEditText(selectedModel);
        }
    }

    refreshModelSuggestionsAndFavoritesUi(true);
    refreshWebCapabilityStatus();
}

void SettingsDialog::clearConversationHistory()
{
    const QMessageBox::StandardButton result = QMessageBox::question(
        this,
        QStringLiteral("清空聊天记录"),
        QStringLiteral("确定要清空当前内存和本地保存的聊天记录吗？"));
    if (result != QMessageBox::Yes)
    {
        return;
    }

    if (m_clearConversationHistory)
    {
        m_clearConversationHistory();
    }

    m_conversationHistory.clear();
    reloadConversationHistoryList();
    m_clearConversationStatusLabel->setText(QStringLiteral("聊天记录已清空。"));
}

QVector<ChatMessage> SettingsDialog::filteredConversationHistory() const
{
    QVector<ChatMessage> filtered;
    const QString keyword = m_historySearchEdit->text().trimmed();
    const QString provider = m_historyProviderFilterComboBox->currentData().toString();
    const QString model = m_historyModelFilterComboBox->currentData().toString();

    for (const ChatMessage &message : m_conversationHistory)
    {
        if (!keyword.isEmpty() && !message.content.contains(keyword, Qt::CaseInsensitive))
        {
            continue;
        }
        if (provider != QStringLiteral("all") && message.provider.trimmed() != provider)
        {
            continue;
        }
        if (model != QStringLiteral("all") && message.model.trimmed() != model)
        {
            continue;
        }

        filtered.append(message);
    }
    return filtered;
}

void SettingsDialog::reloadConversationHistoryList()
{
    constexpr int MaxVisibleHistoryItems = 200;
    m_historyListWidget->clear();
    const QVector<ChatMessage> messages = filteredConversationHistory();
    const int totalCount = static_cast<int>(messages.size());
    const int startIndex = qMax(0, totalCount - MaxVisibleHistoryItems);
    if (startIndex > 0)
    {
        auto *noticeItem = new QListWidgetItem(
            QStringLiteral("共匹配 %1 条记录，为保持界面流畅仅展示最近 %2 条；导出功能包含全部匹配记录。")
                .arg(totalCount)
                .arg(MaxVisibleHistoryItems),
            m_historyListWidget);
        noticeItem->setFlags(noticeItem->flags() & ~Qt::ItemIsSelectable);
    }

    for (int index = startIndex; index < totalCount; ++index)
    {
        const ChatMessage &message = messages.at(index);
        QString title = QStringLiteral("%1  %2").arg(chatRoleDisplayText(message.role), compactChatContent(message.content));
        const QString meta = chatMetaText(message);
        if (!meta.isEmpty())
        {
            title.prepend(meta + QStringLiteral("  "));
        }

        auto *item = new QListWidgetItem(title, m_historyListWidget);
        item->setToolTip(message.content);
    }

    const bool hasMessages = !messages.isEmpty();
    m_exportHistoryMarkdownButton->setEnabled(hasMessages);
    m_exportHistoryJsonButton->setEnabled(hasMessages);
    if (!hasMessages)
    {
        auto *emptyItem = new QListWidgetItem(QStringLiteral("当前筛选条件下没有聊天记录。"), m_historyListWidget);
        emptyItem->setFlags(emptyItem->flags() & ~Qt::ItemIsSelectable);
    }
}

void SettingsDialog::exportConversationHistoryMarkdown()
{
    const QVector<ChatMessage> messages = filteredConversationHistory();
    if (messages.isEmpty())
    {
        m_clearConversationStatusLabel->setText(QStringLiteral("没有可导出的聊天记录。"));
        return;
    }

    const QString filePath = QFileDialog::getSaveFileName(
        this,
        QStringLiteral("导出聊天记录 Markdown"),
        QStringLiteral("conversation_history.md"),
        QStringLiteral("Markdown (*.md)"));
    if (filePath.isEmpty())
    {
        return;
    }

    QString markdown;
    QTextStream stream(&markdown);
    stream << "# StellarPet 聊天记录\n\n";
    for (const ChatMessage &message : messages)
    {
        stream << "## " << chatRoleDisplayText(message.role);
        const QString meta = chatMetaText(message);
        if (!meta.isEmpty())
        {
            stream << " - " << meta;
        }
        stream << "\n\n";
        stream << markdownEscaped(message.content).trimmed() << "\n\n";
    }

    QString errorMessage;
    if (!writeBytesAtomically(filePath, markdown.toUtf8(), &errorMessage))
    {
        m_clearConversationStatusLabel->setText(errorMessage.isEmpty() ? QStringLiteral("导出 Markdown 失败。") : errorMessage);
        return;
    }

    m_clearConversationStatusLabel->setText(QStringLiteral("已导出 Markdown：%1").arg(filePath));
}

void SettingsDialog::exportConversationHistoryJson()
{
    const QVector<ChatMessage> messages = filteredConversationHistory();
    if (messages.isEmpty())
    {
        m_clearConversationStatusLabel->setText(QStringLiteral("没有可导出的聊天记录。"));
        return;
    }

    const QString filePath = QFileDialog::getSaveFileName(
        this,
        QStringLiteral("导出聊天记录 JSON"),
        QStringLiteral("conversation_history.json"),
        QStringLiteral("JSON (*.json)"));
    if (filePath.isEmpty())
    {
        return;
    }

    QJsonArray messageArray;
    for (const ChatMessage &message : messages)
    {
        messageArray.append(jsonFromChatMessage(message));
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("exportedAt"), QDateTime::currentDateTime().toString(Qt::ISODate));
    root.insert(QStringLiteral("messages"), messageArray);

    QString errorMessage;
    if (!writeBytesAtomically(filePath, QJsonDocument(root).toJson(QJsonDocument::Indented), &errorMessage))
    {
        m_clearConversationStatusLabel->setText(errorMessage.isEmpty() ? QStringLiteral("导出 JSON 失败。") : errorMessage);
        return;
    }

    m_clearConversationStatusLabel->setText(QStringLiteral("已导出 JSON：%1").arg(filePath));
}

void SettingsDialog::reloadLongTermMemoryList()
{
    m_memoryListWidget->clear();
    const QString categoryFilter = m_memoryCategoryFilterComboBox->currentData().toString();
    const QString keyword = m_memorySearchEdit->text().trimmed();

    QVector<LongTermMemoryItem> ordered = m_longTermMemories;
    std::stable_sort(ordered.begin(), ordered.end(), [](const LongTermMemoryItem &left, const LongTermMemoryItem &right) {
        const qint64 leftTs = left.updatedAt.isValid() ? left.updatedAt.toMSecsSinceEpoch() : -1;
        const qint64 rightTs = right.updatedAt.isValid() ? right.updatedAt.toMSecsSinceEpoch() : -1;
        return leftTs > rightTs;
    });

    int visibleCount = 0;
    for (const LongTermMemoryItem &item : ordered)
    {
        if (categoryFilter != QStringLiteral("all")
            && longTermMemoryCategoryToString(item.category) != categoryFilter)
        {
            continue;
        }
        if (!keyword.isEmpty() && !item.content.contains(keyword, Qt::CaseInsensitive))
        {
            continue;
        }

        const QString title = QStringLiteral("[%1] (%2)  %3  %4")
                                  .arg(longTermMemoryCategoryDisplayName(item.category),
                                       longTermMemorySourceDisplayName(item.source),
                                       longTermMemoryTimeText(item.updatedAt),
                                       item.content);
        auto *listItem = new QListWidgetItem(title, m_memoryListWidget);
        listItem->setData(Qt::UserRole, item.id);
        listItem->setToolTip(title);
        ++visibleCount;
    }

    if (m_longTermMemories.isEmpty())
    {
        m_memoryStatusLabel->setText(
            QStringLiteral("当前共 0 / %1 条长期记忆。").arg(LongTermMemoryStore::DefaultMaxItems));
    }
    else
    {
        m_memoryStatusLabel->setText(
            QStringLiteral("当前共 %1 / %2 条长期记忆（显示 %3 条）。")
                .arg(m_longTermMemories.size())
                .arg(LongTermMemoryStore::DefaultMaxItems)
                .arg(visibleCount));
    }
    updateLongTermMemoryButtons();
}

void SettingsDialog::updateLongTermMemoryButtons()
{
    const bool hasSelection = m_memoryListWidget->currentItem() != nullptr;
    m_editMemoryButton->setEnabled(hasSelection);
    m_removeMemoryButton->setEnabled(hasSelection);
    m_clearMemoriesButton->setEnabled(!m_longTermMemories.isEmpty());
}

void SettingsDialog::addLongTermMemory()
{
    LongTermMemoryEditDialog dialog(nullptr, this);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    LongTermMemoryItem savedItem;
    QString errorMessage;
    if (!m_longTermMemoryCallbacks.addItem
        || !m_longTermMemoryCallbacks.addItem(dialog.content(), dialog.category(), &savedItem, &errorMessage))
    {
        QMessageBox::warning(
            this,
            QStringLiteral("新增长期记忆失败"),
            errorMessage.isEmpty() ? QStringLiteral("保存长期记忆失败。") : errorMessage);
        return;
    }

    bool replaced = false;
    for (LongTermMemoryItem &existing : m_longTermMemories)
    {
        if (existing.id == savedItem.id)
        {
            existing = savedItem;
            replaced = true;
            break;
        }
    }
    if (!replaced)
    {
        if (m_longTermMemories.size() >= LongTermMemoryStore::DefaultMaxItems)
        {
            int oldestAutoIndex = -1;
            qint64 oldestAutoTs = std::numeric_limits<qint64>::max();
            for (int index = 0; index < m_longTermMemories.size(); ++index)
            {
                if (m_longTermMemories.at(index).source != LongTermMemorySource::Auto)
                {
                    continue;
                }
                const qint64 ts = m_longTermMemories.at(index).updatedAt.isValid()
                    ? m_longTermMemories.at(index).updatedAt.toMSecsSinceEpoch()
                    : 0;
                if (oldestAutoIndex < 0 || ts < oldestAutoTs)
                {
                    oldestAutoIndex = index;
                    oldestAutoTs = ts;
                }
            }
            if (oldestAutoIndex >= 0)
            {
                m_longTermMemories.removeAt(oldestAutoIndex);
            }
        }
        m_longTermMemories.prepend(savedItem);
    }

    reloadLongTermMemoryList();
    m_memoryStatusLabel->setText(
        replaced
            ? QStringLiteral("已更新内容相同的长期记忆（当前 %1 / %2 条）。")
                  .arg(m_longTermMemories.size())
                  .arg(LongTermMemoryStore::DefaultMaxItems)
            : QStringLiteral("已新增长期记忆（当前 %1 / %2 条）。")
                  .arg(m_longTermMemories.size())
                  .arg(LongTermMemoryStore::DefaultMaxItems));
}

void SettingsDialog::editSelectedLongTermMemory()
{
    QListWidgetItem *listItem = m_memoryListWidget->currentItem();
    if (listItem == nullptr)
    {
        return;
    }

    const QString memoryId = listItem->data(Qt::UserRole).toString();
    const LongTermMemoryItem *targetItem = findLongTermMemoryById(m_longTermMemories, memoryId);
    if (targetItem == nullptr)
    {
        return;
    }

    LongTermMemoryEditDialog dialog(targetItem, this);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    LongTermMemoryItem updatedItem;
    QString errorMessage;
    if (!m_longTermMemoryCallbacks.updateItem
        || !m_longTermMemoryCallbacks.updateItem(memoryId, dialog.content(), dialog.category(), &updatedItem, &errorMessage))
    {
        QMessageBox::warning(
            this,
            QStringLiteral("编辑长期记忆失败"),
            errorMessage.isEmpty() ? QStringLiteral("更新长期记忆失败。") : errorMessage);
        return;
    }

    for (LongTermMemoryItem &existing : m_longTermMemories)
    {
        if (existing.id == memoryId)
        {
            existing = updatedItem;
            break;
        }
    }

    reloadLongTermMemoryList();
    m_memoryStatusLabel->setText(QStringLiteral("已更新选中长期记忆。"));
}

void SettingsDialog::removeSelectedLongTermMemory()
{
    QListWidgetItem *listItem = m_memoryListWidget->currentItem();
    if (listItem == nullptr)
    {
        return;
    }

    const QString memoryId = listItem->data(Qt::UserRole).toString();
    const LongTermMemoryItem *targetItem = findLongTermMemoryById(m_longTermMemories, memoryId);
    const QString preview = targetItem != nullptr ? targetItem->content : QString();
    const QMessageBox::StandardButton result = QMessageBox::question(
        this,
        QStringLiteral("删除长期记忆"),
        preview.isEmpty()
            ? QStringLiteral("确定要删除选中的长期记忆吗？")
            : QStringLiteral("确定要删除这条长期记忆吗？\n\n%1").arg(preview));
    if (result != QMessageBox::Yes)
    {
        return;
    }

    QString errorMessage;
    if (!m_longTermMemoryCallbacks.removeItem || !m_longTermMemoryCallbacks.removeItem(memoryId, &errorMessage))
    {
        QMessageBox::warning(
            this,
            QStringLiteral("删除长期记忆失败"),
            errorMessage.isEmpty() ? QStringLiteral("删除长期记忆失败。") : errorMessage);
        return;
    }

    for (int index = m_longTermMemories.size() - 1; index >= 0; --index)
    {
        if (m_longTermMemories.at(index).id == memoryId)
        {
            m_longTermMemories.removeAt(index);
        }
    }

    reloadLongTermMemoryList();
    m_memoryStatusLabel->setText(QStringLiteral("已删除选中长期记忆。"));
}

void SettingsDialog::clearAllLongTermMemories()
{
    if (m_longTermMemories.isEmpty())
    {
        return;
    }

    const QMessageBox::StandardButton result = QMessageBox::warning(
        this,
        QStringLiteral("清空长期记忆"),
        QStringLiteral("确定要清空全部 %1 条长期记忆吗？\n\n清空后将删除本地长期记忆本，此操作不可恢复。")
            .arg(m_longTermMemories.size()),
        QMessageBox::Yes | QMessageBox::Cancel,
        QMessageBox::Cancel);
    if (result != QMessageBox::Yes)
    {
        return;
    }

    QString errorMessage;
    if (!m_longTermMemoryCallbacks.clearAll || !m_longTermMemoryCallbacks.clearAll(&errorMessage))
    {
        QMessageBox::warning(
            this,
            QStringLiteral("清空长期记忆失败"),
            errorMessage.isEmpty() ? QStringLiteral("清空长期记忆失败。") : errorMessage);
        return;
    }

    m_longTermMemories.clear();
    reloadLongTermMemoryList();
    m_memoryStatusLabel->setText(QStringLiteral("已清空全部长期记忆。"));
}

void SettingsDialog::reloadReminderSoundList(const QString &selectedSoundId)
{
    const QString preferredSoundId = selectedSoundId.trimmed().isEmpty()
        ? ReminderSoundRepository::defaultSoundId()
        : selectedSoundId.trimmed();

    {
        const QSignalBlocker blocker(m_reminderSoundComboBox);
        m_reminderSoundComboBox->clear();
        const QVector<ReminderSoundInfo> sounds = ReminderSoundRepository::availableSounds();
        for (const ReminderSoundInfo &sound : sounds)
        {
            QString label = sound.displayName.trimmed().isEmpty() ? sound.id : sound.displayName.trimmed();
            if (label != sound.id)
            {
                label += QStringLiteral(" (") + sound.id + QStringLiteral(")");
            }
            label += sound.builtIn ? QStringLiteral(" - 内置") : QStringLiteral(" - 用户");
            m_reminderSoundComboBox->addItem(label, sound.id);
        }

        if (m_reminderSoundComboBox->count() == 0)
        {
            m_reminderSoundComboBox->addItem(ReminderSoundRepository::defaultSoundId(), ReminderSoundRepository::defaultSoundId());
        }

        int selectedIndex = m_reminderSoundComboBox->findData(preferredSoundId);
        if (selectedIndex < 0)
        {
            selectedIndex = m_reminderSoundComboBox->findData(ReminderSoundRepository::defaultSoundId());
        }
        m_reminderSoundComboBox->setCurrentIndex(selectedIndex >= 0 ? selectedIndex : 0);
    }

    updateReminderSoundButtons();
}

QString SettingsDialog::selectedReminderSoundId() const
{
    return m_reminderSoundComboBox->currentData().toString().trimmed();
}

void SettingsDialog::updateReminderSoundButtons()
{
    const QString soundId = selectedReminderSoundId();
    const bool hasSound = !soundId.isEmpty();
    m_deleteReminderSoundButton->setEnabled(hasSound && !ReminderSoundRepository::isBuiltInSound(soundId));
    m_testReminderSoundButton->setEnabled(hasSound);
}

void SettingsDialog::importReminderSound()
{
    const QString filePath = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("导入通知音效"),
        QString(),
        QStringLiteral("Wave 音频 (*.wav)"));
    if (filePath.isEmpty())
    {
        return;
    }

    QString importedSoundId;
    QString errorMessage;
    if (!ReminderSoundRepository::importSoundFile(filePath, &importedSoundId, &errorMessage))
    {
        QMessageBox::warning(
            this,
            QStringLiteral("导入音效失败"),
            errorMessage.isEmpty() ? QStringLiteral("导入音效失败。") : errorMessage);
        return;
    }

    reloadReminderSoundList(importedSoundId);
    m_reminderSoundStatusLabel->setText(QStringLiteral("已导入音效：%1").arg(importedSoundId));
}

void SettingsDialog::deleteSelectedReminderSound()
{
    const QString soundId = selectedReminderSoundId();
    if (soundId.isEmpty())
    {
        return;
    }

    if (ReminderSoundRepository::isBuiltInSound(soundId))
    {
        QMessageBox::information(
            this,
            QStringLiteral("不能删除内置音效"),
            QStringLiteral("内置通知音效作为默认资源保留，不能在设置页删除。"));
        return;
    }

    const QMessageBox::StandardButton result = QMessageBox::warning(
        this,
        QStringLiteral("删除通知音效"),
        QStringLiteral("确定要删除用户音效 \"%1\" 吗？\n\n这会删除用户音效文件，操作不可恢复。").arg(soundId),
        QMessageBox::Yes | QMessageBox::Cancel,
        QMessageBox::Cancel);
    if (result != QMessageBox::Yes)
    {
        return;
    }

    QString errorMessage;
    if (!ReminderSoundRepository::deleteUserSound(soundId, &errorMessage))
    {
        QMessageBox::warning(
            this,
            QStringLiteral("删除音效失败"),
            errorMessage.isEmpty() ? QStringLiteral("删除用户音效失败。") : errorMessage);
        return;
    }

    reloadReminderSoundList(ReminderSoundRepository::defaultSoundId());
    m_reminderSoundStatusLabel->setText(QStringLiteral("已删除音效：%1，当前已回退到默认音效。").arg(soundId));
}

void SettingsDialog::testSelectedReminderSound()
{
    const QString soundId = selectedReminderSoundId();
    if (soundId.isEmpty() || !m_playReminderSound)
    {
        return;
    }

    m_playReminderSound(soundId, qBound(0.0, m_reminderSoundVolumeSpinBox->value() / 100.0, 1.0));
    m_reminderSoundStatusLabel->setText(QStringLiteral("正在试听：%1").arg(soundId));
}

void SettingsDialog::reloadCharacterList(const QString &selectedCharacterId)
{
    const QString currentSelection = selectedCharacterId.trimmed().isEmpty()
        ? m_characterComboBox->currentData().toString()
        : selectedCharacterId.trimmed();

    m_suppressCharacterSelectionPrompt = true;
    {
        const QSignalBlocker blocker(m_characterComboBox);
        m_characterComboBox->clear();
        const QVector<CharacterPackageInfo> packages = CharacterPackageRepository::availablePackages();
        for (const CharacterPackageInfo &package : packages)
        {
            QString label = package.displayName.trimmed().isEmpty() ? package.id : package.displayName.trimmed();
            if (label != package.id)
            {
                label += QStringLiteral(" (") + package.id + QStringLiteral(")");
            }
            label += package.userPackage ? QStringLiteral(" - 用户") : QStringLiteral(" - 内置");
            m_characterComboBox->addItem(label, package.id);
        }

        if (m_characterComboBox->count() == 0)
        {
            m_characterComboBox->addItem(CharacterPackageRepository::defaultCharacterId(), CharacterPackageRepository::defaultCharacterId());
        }

        int selectedIndex = m_characterComboBox->findData(currentSelection);
        if (selectedIndex < 0)
        {
            selectedIndex = m_characterComboBox->findData(CharacterPackageRepository::defaultCharacterId());
        }
        m_characterComboBox->setCurrentIndex(selectedIndex >= 0 ? selectedIndex : 0);
    }
    m_suppressCharacterSelectionPrompt = false;
}

void SettingsDialog::deleteSelectedCharacter()
{
    const QString characterId = m_characterComboBox->currentData().toString().trimmed();
    if (characterId.isEmpty())
    {
        return;
    }

    if (CharacterPackageRepository::hasBuiltInPackage(characterId))
    {
        QMessageBox::information(
            this,
            QStringLiteral("不能删除内置角色"),
            QStringLiteral("当前选择的是内置角色，不能删除。"));
        return;
    }

    if (!CharacterPackageRepository::hasUserPackage(characterId))
    {
        QMessageBox::warning(
            this,
            QStringLiteral("删除角色失败"),
            QStringLiteral("没有找到可删除的用户角色目录。"));
        return;
    }

    const QMessageBox::StandardButton result = QMessageBox::warning(
        this,
        QStringLiteral("删除角色"),
        QStringLiteral("确定要删除用户角色 \"%1\" 吗？\n\n这会删除该角色的用户角色目录，操作不可恢复。").arg(characterId),
        QMessageBox::Yes | QMessageBox::Cancel,
        QMessageBox::Cancel);
    if (result != QMessageBox::Yes)
    {
        return;
    }

    if (!confirmLeaveUnsavedCharacterPersonaDraft(QStringLiteral("删除用户角色")))
    {
        return;
    }

    QString errorMessage;
    if (!CharacterPackageRepository::deleteUserPackage(characterId, &errorMessage))
    {
        QMessageBox::warning(
            this,
            QStringLiteral("删除角色失败"),
            errorMessage.isEmpty() ? QStringLiteral("删除用户角色目录失败。") : errorMessage);
        return;
    }

    if (m_appConfig.characterId == characterId)
    {
        m_appConfig.characterId = CharacterPackageRepository::defaultCharacterId();
    }

    reloadCharacterList(CharacterPackageRepository::defaultCharacterId());
    loadSelectedCharacterPersona();
    m_characterStatusLabel->setText(QStringLiteral("已删除角色：%1").arg(characterId));
}

bool SettingsDialog::importValidatedCharacterDirectory(
    const QString &resolvedSourceDir,
    const CharacterPackageValidationResult &validation)
{
    if (!validation.valid)
    {
        QMessageBox::warning(
            this,
            QStringLiteral("角色导入失败"),
            QStringLiteral("角色包验证未通过：\n") + validation.errorMessage);
        return false;
    }

    const QString characterId = validation.characterId;
    const QString displayName = validation.displayName;
    if (CharacterPackageRepository::hasBuiltInPackage(characterId))
    {
        QMessageBox::warning(
            this,
            QStringLiteral("角色导入失败"),
            QStringLiteral("角色 id 与内置角色重复，不能覆盖内置角色。\n请修改角色包 id 或文件夹名后再导入。"));
        return false;
    }

    bool overwrite = false;
    const bool sourceIsExistingUserPackage =
        QDir::cleanPath(resolvedSourceDir) == QDir::cleanPath(CharacterPackageRepository::userPackagePath(characterId));
    if (CharacterPackageRepository::hasUserPackage(characterId) && !sourceIsExistingUserPackage)
    {
        const QMessageBox::StandardButton result = QMessageBox::question(
            this,
            QStringLiteral("覆盖已有角色"),
            QStringLiteral("已存在同名用户角色：%1\n是否覆盖？").arg(characterId),
            QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Cancel);
        if (result != QMessageBox::Yes)
        {
            return false;
        }

        overwrite = true;
    }

    if (!validation.warningMessage.isEmpty())
    {
        const QMessageBox::StandardButton result = QMessageBox::warning(
            this,
            QStringLiteral("角色导入提示"),
            validation.warningMessage + QStringLiteral("\n\n仍然继续导入吗？"),
            QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Cancel);
        if (result != QMessageBox::Yes)
        {
            return false;
        }
    }

    if (!confirmLeaveUnsavedCharacterPersonaDraft(QStringLiteral("导入角色")))
    {
        return false;
    }

    QString errorMessage;
    QString importedCharacterId;
    if (!CharacterPackageRepository::importPackageDirectory(resolvedSourceDir, overwrite, &importedCharacterId, &errorMessage))
    {
        QMessageBox::warning(
            this,
            QStringLiteral("角色导入失败"),
            errorMessage.isEmpty() ? QStringLiteral("导入角色包失败。") : errorMessage);
        return false;
    }

    reloadCharacterList(importedCharacterId);
    loadSelectedCharacterPersona();
    m_characterStatusLabel->setText(QStringLiteral("已导入角色：%1").arg(displayName.isEmpty() ? importedCharacterId : displayName));
    return true;
}

void SettingsDialog::importCharacterArchive()
{
    const QString archivePath = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("选择角色包压缩文件"),
        QString(),
        QStringLiteral("角色包压缩文件 (*.zip)"));
    if (archivePath.isEmpty())
    {
        return;
    }

    const PreparedCharacterArchive prepared = CharacterPackageRepository::preparePackageArchive(archivePath);
    if (!prepared.validation.valid)
    {
        QMessageBox::warning(
            this,
            QStringLiteral("角色压缩包导入失败"),
            QStringLiteral("角色包验证未通过：\n")
                + (prepared.validation.errorMessage.isEmpty()
                    ? QStringLiteral("压缩包无效。")
                    : prepared.validation.errorMessage));
        return;
    }

    importValidatedCharacterDirectory(prepared.resolvedPackagePath, prepared.validation);
}

void SettingsDialog::importCharacterFolder()
{
    const QString directoryPath = QFileDialog::getExistingDirectory(
        this,
        QStringLiteral("选择角色文件夹"),
        QString(),
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (directoryPath.isEmpty())
    {
        return;
    }

    QString resolvedDirectoryPath;
    QString resolveError;
    if (!CharacterPackageRepository::resolvePackageDirectory(directoryPath, &resolvedDirectoryPath, &resolveError))
    {
        QMessageBox::warning(
            this,
            QStringLiteral("角色导入失败"),
            QStringLiteral("角色包验证未通过：\n") + resolveError);
        return;
    }

    const CharacterPackageValidationResult validation =
        CharacterPackageRepository::validatePackageDirectoryWithDetails(resolvedDirectoryPath);
    importValidatedCharacterDirectory(resolvedDirectoryPath, validation);
}

void SettingsDialog::exportSelectedCharacter()
{
    const QString characterId = m_characterComboBox->currentData().toString().trimmed();
    if (characterId.isEmpty())
    {
        return;
    }

    const QString targetParentDirectoryPath = QFileDialog::getExistingDirectory(
        this,
        QStringLiteral("选择角色导出目录"),
        QString(),
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (targetParentDirectoryPath.isEmpty())
    {
        return;
    }

    const QString targetPath = QDir(targetParentDirectoryPath).filePath(characterId);
    bool overwrite = false;
    if (QFileInfo::exists(targetPath))
    {
        const QMessageBox::StandardButton result = QMessageBox::warning(
            this,
            QStringLiteral("覆盖导出目标"),
            QStringLiteral("目标目录已存在：\n%1\n\n继续会替换该导出目录。是否继续？").arg(targetPath),
            QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Cancel);
        if (result != QMessageBox::Yes)
        {
            return;
        }
        overwrite = true;
    }

    QString exportedPath;
    QString errorMessage;
    if (!CharacterPackageRepository::exportPackageDirectory(characterId, targetParentDirectoryPath, overwrite, &exportedPath, &errorMessage))
    {
        QMessageBox::warning(
            this,
            QStringLiteral("角色导出失败"),
            errorMessage.isEmpty() ? QStringLiteral("导出角色失败。") : errorMessage);
        return;
    }

    m_characterStatusLabel->setText(QStringLiteral("已导出角色到：%1").arg(exportedPath));
}

void SettingsDialog::openUserCharacterDirectory()
{
    const QString directoryPath = CharacterPackageRepository::userCharactersRootPath();
    QDir directory(directoryPath);
    if (!directory.exists() && !directory.mkpath(QStringLiteral(".")))
    {
        QMessageBox::warning(
            this,
            QStringLiteral("打开用户角色目录失败"),
            QStringLiteral("无法创建用户角色目录。"));
        return;
    }

    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(directory.absolutePath())))
    {
        QMessageBox::warning(
            this,
            QStringLiteral("打开用户角色目录失败"),
            QStringLiteral("系统文件管理器无法打开该目录。"));
        return;
    }

    m_characterStatusLabel->setText(QStringLiteral("已打开用户角色目录。"));
}

void SettingsDialog::loadSelectedCharacterPersona()
{
    const QString characterId = m_characterComboBox->currentData().toString().trimmed();
    m_loadedPersonaCharacterId = characterId;
    m_loadedPersonaIsUserPackage = !characterId.isEmpty() && CharacterPackageRepository::hasUserPackage(characterId);

    const ResolvedCharacterPersona resolved = characterId.isEmpty()
        ? ResolvedCharacterPersona{}
        : CharacterPackageRepository::resolveCharacterPersona(characterId);
    m_savedCharacterPersona = resolved.persona;
    m_savedPackagePersona = resolved.packagePersona;
    m_loadedPersonaSource = resolved.source;
    m_loadedPersonaHasUserOverride = resolved.hasUserOverride;

    {
        const QSignalBlocker blocker(m_characterPersonaEdit);
        m_characterPersonaEdit->setPlainText(m_savedCharacterPersona);
    }

    m_characterPersonaStatusLabel->clear();
    updateCharacterPersonaUiState();
}

void SettingsDialog::updateCharacterPersonaUiState()
{
    QString sourceText;
    switch (m_loadedPersonaSource)
    {
    case CharacterPersonaSource::UserOverride:
        sourceText = QStringLiteral("当前人设来源：用户自定义覆盖（保存于用户配置目录，不影响内置角色包）");
        break;
    case CharacterPersonaSource::PackageBuiltIn:
        sourceText = m_loadedPersonaIsUserPackage
            ? QStringLiteral("当前人设来源：用户角色包自带（character.json）")
            : QStringLiteral("当前人设来源：角色包自带（character.json）");
        break;
    case CharacterPersonaSource::ProgramDefault:
        sourceText = QStringLiteral("当前人设来源：程序默认兜底（角色包未内置人设）");
        break;
    }
    m_characterPersonaSourceLabel->setText(sourceText);

    const QString draftText = CharacterPersonaStore::normalizeDraftText(m_characterPersonaEdit->toPlainText());
    const int charCount = draftText.size();
    const bool overLimit = charCount > CharacterPersonaMaxChars;
    const bool dirty = hasUnsavedCharacterPersonaDraft();
    QString countText = QStringLiteral("当前字数：%1 / %2 字").arg(charCount).arg(CharacterPersonaMaxChars);
    if (overLimit)
    {
        countText += QStringLiteral("（已超出上限）");
        m_characterPersonaCountLabel->setStyleSheet(QStringLiteral("color: #c62828; font-weight: 600;"));
    }
    else if (dirty)
    {
        countText += QStringLiteral("（有未保存草稿）");
        m_characterPersonaCountLabel->setStyleSheet(QString());
    }
    else
    {
        m_characterPersonaCountLabel->setStyleSheet(QString());
    }
    m_characterPersonaCountLabel->setText(countText);

    const bool hasValidCharacter = !m_loadedPersonaCharacterId.isEmpty();
    m_characterPersonaEdit->setEnabled(hasValidCharacter);
    m_saveCharacterPersonaButton->setEnabled(hasValidCharacter && !overLimit && dirty);

    if (m_loadedPersonaIsUserPackage)
    {
        m_resetCharacterPersonaButton->setText(QStringLiteral("恢复程序默认"));
        m_resetCharacterPersonaButton->setEnabled(
            hasValidCharacter && (!m_savedCharacterPersona.isEmpty() || m_loadedPersonaHasUserOverride));
    }
    else
    {
        m_resetCharacterPersonaButton->setText(QStringLiteral("恢复角色包默认"));
        m_resetCharacterPersonaButton->setEnabled(hasValidCharacter && m_loadedPersonaHasUserOverride);
    }
}

bool SettingsDialog::hasUnsavedCharacterPersonaDraft() const
{
    if (m_loadedPersonaCharacterId.isEmpty())
    {
        return false;
    }

    const QString draftNormalized = CharacterPersonaStore::normalizeDraftText(m_characterPersonaEdit->toPlainText());
    const QString savedNormalized = CharacterPersonaStore::normalizeDraftText(m_savedCharacterPersona);
    return draftNormalized != savedNormalized;
}

bool SettingsDialog::saveSelectedCharacterPersona(bool showSuccessStatus)
{
    const QString characterId = m_loadedPersonaCharacterId.trimmed();
    if (characterId.isEmpty())
    {
        return false;
    }

    const QString draftText = CharacterPersonaStore::normalizeDraftText(m_characterPersonaEdit->toPlainText());
    if (draftText.size() > CharacterPersonaMaxChars)
    {
        QMessageBox::warning(
            this,
            QStringLiteral("人设字数超限"),
            QStringLiteral("当前人设共 %1 字，超过 %2 字上限，请精简后再保存。")
                .arg(draftText.size())
                .arg(CharacterPersonaMaxChars));
        return false;
    }

    const QString storageDescription = m_loadedPersonaIsUserPackage
        ? QStringLiteral("将原子更新用户角色包 %1 的 character.json 中的 persona 字段（保留其余配置字段），并清理同 ID 覆盖层条目。").arg(characterId)
        : QStringLiteral("内置角色包目录保持只读；自定义人设将保存在主配置文件 app_config.json 的 characterPersonas 覆盖层中。");
    const QString emptyActionHint = draftText.isEmpty()
        ? QStringLiteral("\n\n当前编辑框为空，保存后将清除自定义人设并回退默认人设。")
        : QString();

    const QMessageBox::StandardButton confirm = QMessageBox::question(
        this,
        QStringLiteral("确认保存角色人设"),
        QStringLiteral("确定要保存角色 \"%1\" 的人设吗？\n\n%2\n程序固定能力提示词与安全边界会自动拼接在人设之后生效。%3")
            .arg(characterId, storageDescription, emptyActionHint),
        QMessageBox::Yes | QMessageBox::Cancel,
        QMessageBox::Yes);
    if (confirm != QMessageBox::Yes)
    {
        return false;
    }

    QString errorMessage;
    if (!CharacterPackageRepository::saveCharacterPersona(characterId, draftText, &errorMessage))
    {
        QMessageBox::warning(
            this,
            QStringLiteral("保存人设失败"),
            errorMessage.isEmpty() ? QStringLiteral("写入角色人设失败。") : errorMessage);
        return false;
    }

    loadSelectedCharacterPersona();
    if (showSuccessStatus)
    {
        m_characterPersonaStatusLabel->setText(
            draftText.isEmpty()
                ? QStringLiteral("已清除 \"%1\" 的自定义人设并回退默认设置。").arg(characterId)
                : QStringLiteral("已保存 \"%1\" 的角色人设。").arg(characterId));
    }

    if (m_characterPersonaChanged)
    {
        m_characterPersonaChanged(characterId);
    }
    return true;
}

void SettingsDialog::resetSelectedCharacterPersona()
{
    const QString characterId = m_loadedPersonaCharacterId.trimmed();
    if (characterId.isEmpty())
    {
        return;
    }

    const QString promptText = m_loadedPersonaIsUserPackage
        ? QStringLiteral("确定要清除用户角色 \"%1\" 的人设并恢复为程序默认兜底吗？\n\n这会移除该用户角色包 character.json 中的 persona 字段。")
              .arg(characterId)
        : QStringLiteral("确定要清除内置角色 \"%1\" 的用户自定义覆盖并恢复角色包默认吗？")
              .arg(characterId);

    const QMessageBox::StandardButton confirm = QMessageBox::question(
        this,
        QStringLiteral("恢复默认人设"),
        promptText,
        QMessageBox::Yes | QMessageBox::Cancel,
        QMessageBox::Cancel);
    if (confirm != QMessageBox::Yes)
    {
        return;
    }

    QString errorMessage;
    if (!CharacterPackageRepository::resetCharacterPersonaToDefault(characterId, &errorMessage))
    {
        QMessageBox::warning(
            this,
            QStringLiteral("恢复默认失败"),
            errorMessage.isEmpty() ? QStringLiteral("恢复默认人设失败。") : errorMessage);
        return;
    }

    loadSelectedCharacterPersona();
    m_characterPersonaStatusLabel->setText(
        m_loadedPersonaIsUserPackage
            ? QStringLiteral("已恢复 \"%1\" 为程序默认人设。").arg(characterId)
            : QStringLiteral("已恢复 \"%1\" 的角色包默认人设。").arg(characterId));

    if (m_characterPersonaChanged)
    {
        m_characterPersonaChanged(characterId);
    }
}

bool SettingsDialog::handleCharacterSelectionChanged()
{
    if (m_suppressCharacterSelectionPrompt)
    {
        return true;
    }

    const QString targetCharacterId = m_characterComboBox->currentData().toString().trimmed();
    if (targetCharacterId == m_loadedPersonaCharacterId)
    {
        return true;
    }

    if (hasUnsavedCharacterPersonaDraft())
    {
        QMessageBox box(
            QMessageBox::Question,
            QStringLiteral("未保存的角色人设草稿"),
            QStringLiteral("角色 \"%1\" 的人设尚未保存，切换角色前要如何处理？")
                .arg(m_loadedPersonaCharacterId),
            QMessageBox::NoButton,
            this);
        QPushButton *saveButton = box.addButton(QStringLiteral("保存人设并切换"), QMessageBox::AcceptRole);
        QPushButton *discardButton = box.addButton(QStringLiteral("放弃草稿并切换"), QMessageBox::DestructiveRole);
        QPushButton *cancelButton = box.addButton(QStringLiteral("取消切换"), QMessageBox::RejectRole);
        box.setDefaultButton(saveButton);
        box.setEscapeButton(cancelButton);
        box.exec();

        QAbstractButton *clicked = box.clickedButton();
        bool allowSwitch = false;
        if (clicked == saveButton)
        {
            allowSwitch = saveSelectedCharacterPersona(false);
        }
        else if (clicked == discardButton)
        {
            allowSwitch = true;
        }

        if (!allowSwitch)
        {
            m_suppressCharacterSelectionPrompt = true;
            {
                const QSignalBlocker blocker(m_characterComboBox);
                const int previousIndex = m_characterComboBox->findData(m_loadedPersonaCharacterId);
                if (previousIndex >= 0)
                {
                    m_characterComboBox->setCurrentIndex(previousIndex);
                }
            }
            m_suppressCharacterSelectionPrompt = false;
            return false;
        }
    }

    loadSelectedCharacterPersona();
    return true;
}

bool SettingsDialog::confirmLeaveUnsavedCharacterPersonaDraft(const QString &actionDescription)
{
    if (!hasUnsavedCharacterPersonaDraft())
    {
        return true;
    }

    QMessageBox box(
        QMessageBox::Question,
        QStringLiteral("未保存的角色人设草稿"),
        QStringLiteral("角色 \"%1\" 存在未保存的人设草稿，在%2前要如何处理？")
            .arg(m_loadedPersonaCharacterId, actionDescription),
        QMessageBox::NoButton,
        this);
    QPushButton *saveButton = box.addButton(QStringLiteral("保存人设并继续"), QMessageBox::AcceptRole);
    QPushButton *discardButton = box.addButton(QStringLiteral("放弃草稿并继续"), QMessageBox::DestructiveRole);
    QPushButton *cancelButton = box.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
    box.setDefaultButton(saveButton);
    box.setEscapeButton(cancelButton);
    box.exec();

    QAbstractButton *clicked = box.clickedButton();
    if (clicked == saveButton)
    {
        return saveSelectedCharacterPersona(false);
    }

    return clicked == discardButton;
}

void SettingsDialog::refreshAgentHookStatuses()
{
    const QString expectedBridge = AgentHookManager::defaultBridgeExecutablePath();
    const AgentHookStatus codexStatus = AgentHookManager::inspect(AgentHookTarget::Codex, expectedBridge);
    m_codexHookNameLabel->setText(QStringLiteral("Codex (%1)").arg(codexStatus.configPath));
    m_codexHookNameLabel->setToolTip(codexStatus.configPath);
    applyAgentHookStatusToRow(
        codexStatus,
        m_codexHookStatusLabel,
        m_codexHookInstallButton,
        m_codexHookUninstallButton);
    applyAgentHookStatusToRow(
        AgentHookManager::inspect(AgentHookTarget::Antigravity, expectedBridge),
        m_antigravityHookStatusLabel,
        m_antigravityHookInstallButton,
        m_antigravityHookUninstallButton);

    const AgentHookStatus dshStatus = AgentHookManager::inspect(AgentHookTarget::Dsh, expectedBridge);
    if (dshStatus.detectedProfiles.size() >= 2)
    {
        m_dshHookNameLabel->setText(
            QStringLiteral("DSH (%1 个 Profile：%2)")
                .arg(dshStatus.detectedProfiles.size())
                .arg(dshStatus.detectedProfiles.join(QStringLiteral(", "))));
        m_dshHookNameLabel->setToolTip(dshStatus.targetConfigPaths.join(QLatin1Char('\n')));
    }
    else
    {
        m_dshHookNameLabel->setText(QStringLiteral("DSH (%1)").arg(dshStatus.configPath));
        m_dshHookNameLabel->setToolTip(dshStatus.configPath);
    }
    applyAgentHookStatusToRow(
        dshStatus,
        m_dshHookStatusLabel,
        m_dshHookInstallButton,
        m_dshHookUninstallButton);
}

void SettingsDialog::handleInstallOrFixAgentHook(AgentHookTarget target)
{
    const QString bridgeExe = AgentHookManager::defaultBridgeExecutablePath();
    if (!QFileInfo::exists(bridgeExe))
    {
        const QString msg = QStringLiteral("当前目录未找到 StellarPetBridge.exe（%1）。请先同时构建 StellarPetBridge 目标或使用完整发布包。")
            .arg(QDir::toNativeSeparators(bridgeExe));
        setAgentHookActionStatus(msg, QStringLiteral("error"));
        QMessageBox::warning(this, QStringLiteral("缺少桥接程序"), msg);
        return;
    }

    QString dshPluginScript;
    if (target == AgentHookTarget::Dsh)
    {
        dshPluginScript = AgentHookManager::defaultDshPluginScriptPath(bridgeExe);
        if (dshPluginScript.isEmpty() || !QFileInfo::exists(dshPluginScript))
        {
            const QString msg = QStringLiteral(
                "当前目录缺少 DSH Cordis 插件模板（%1）。请先完整构建项目（使 CMake 同步示例目录）或使用完整发布包。")
                .arg(QDir::toNativeSeparators(dshPluginScript));
            setAgentHookActionStatus(msg, QStringLiteral("error"));
            QMessageBox::warning(this, QStringLiteral("缺少 DSH 插件模板"), msg);
            return;
        }
    }

    const AgentHookStatus current = AgentHookManager::inspect(target, bridgeExe);
    if (current.state == AgentHookInstallState::ConfigInvalid)
    {
        const QString msg = (target == AgentHookTarget::Dsh)
            ? QStringLiteral("DSH 配置文件格式或语法受限，为保护你的既有配置已拒绝自动修改：\n%1\n\n%2")
                .arg(current.configPath, current.detail)
            : QStringLiteral("%1 配置文件当前不是合法 JSON，为保护你的既有配置已拒绝覆盖：\n%2")
                .arg(AgentHookManager::targetDisplayName(target), current.configPath);
        setAgentHookActionStatus(
            QStringLiteral("%1 配置格式异常，已中止修改。").arg(AgentHookManager::targetDisplayName(target)),
            QStringLiteral("error"));
        QMessageBox::warning(this, QStringLiteral("配置文件格式异常"), msg);
        return;
    }

    AgentHookOperationResult op;
    if (target == AgentHookTarget::Dsh)
    {
        QStringList selectedProfiles;
        if (current.detectedProfiles.size() >= 2)
        {
            QStringList options;
            options.append(QStringLiteral("全部已有 Profile (%1)")
                .arg(current.detectedProfiles.join(QStringLiteral(", "))));
            for (const QString &profile : current.detectedProfiles)
            {
                options.append(QStringLiteral("仅 %1 (%2)")
                    .arg(profile, QDir::toNativeSeparators(AgentHookManager::resolveDshConfigPathForProfile(profile))));
            }
            bool ok = false;
            const QString chosen = QInputDialog::getItem(
                this,
                QStringLiteral("选择 DSH Profile"),
                QStringLiteral("检测到多个 DSH Profile，请选择要写入或修复的目标："),
                options,
                0,
                false,
                &ok);
            if (!ok || chosen.isEmpty())
            {
                return;
            }
            const int chosenIdx = options.indexOf(chosen);
            if (chosenIdx <= 0)
            {
                selectedProfiles = current.detectedProfiles;
            }
            else
            {
                selectedProfiles = QStringList{current.detectedProfiles.at(chosenIdx - 1)};
            }
        }

        QStringList previewPaths;
        if (selectedProfiles.isEmpty())
        {
            previewPaths.append(current.configPath);
        }
        else
        {
            for (const QString &profile : selectedProfiles)
            {
                previewPaths.append(QDir::toNativeSeparators(AgentHookManager::resolveDshConfigPathForProfile(profile)));
            }
        }

        const QString pluginUrl = AgentHookManager::buildDshPluginFileUrl(dshPluginScript);
        const QString confirmText = QStringLiteral(
            "确定要写入 DSH Cordis 插件补丁吗？\n\n"
            "目标文件：\n  - %1\n"
            "插件 URL：%2\n"
            "桥接程序：%3\n\n"
            "安全保护：若目标文件已存在，会先创建 .bak 备份并原样保留其他补丁与注释（同时自动升级或清除旧版 qt-desktop-pet-status）。\n"
            "注意：写入后请完全退出并重启 DSH 生效；若后续移动桌宠目录请点击修复路径，卸载前请先点击解除接入。")
            .arg(previewPaths.join(QStringLiteral("\n  - ")), pluginUrl, QDir::toNativeSeparators(bridgeExe));

        if (QMessageBox::question(this, QStringLiteral("确认接入 DSH"), confirmText) != QMessageBox::Yes)
        {
            return;
        }

        op = AgentHookManager::installOrUpdateDsh(bridgeExe, selectedProfiles, dshPluginScript);
    }
    else
    {
        const QString safetyNote = (target == AgentHookTarget::Codex)
            ? QStringLiteral("仅在 hooks 中合并 StellarPetBridge 条目（并自动清除旧版 QtDesktopPetBridge 残留），绝不修改 config.toml。")
            : QStringLiteral("仅写入独立键 stellar-pet-status（并自动移除旧键 qt-desktop-pet-status），绝不挂载 PreToolUse。");
        const QString confirmText = QStringLiteral(
            "确定要写入 %1 Hook 配置吗？\n\n"
            "目标文件：%2\n"
            "桥接程序：%3\n"
            "安全保护：若目标文件已存在，会先创建 .bak 备份并保留其他 Hook；%4")
            .arg(AgentHookManager::targetDisplayName(target), current.configPath, QDir::toNativeSeparators(bridgeExe), safetyNote);

        if (QMessageBox::question(this, QStringLiteral("确认接入外部 Agent"), confirmText) != QMessageBox::Yes)
        {
            return;
        }

        op = AgentHookManager::installOrUpdate(target, bridgeExe);
    }

    refreshAgentHookStatuses();
    if (!op.success)
    {
        setAgentHookActionStatus(op.message, QStringLiteral("error"));
        QMessageBox::warning(this, QStringLiteral("接入失败"), op.message);
        return;
    }

    QString okMsg = op.message;
    if (!op.backupPath.isEmpty())
    {
        okMsg += QStringLiteral("（已备份旧文件：%1）").arg(QFileInfo(op.backupPath).fileName());
    }
    setAgentHookActionStatus(okMsg, QStringLiteral("success"));
}

void SettingsDialog::handleUninstallAgentHook(AgentHookTarget target)
{
    const QString bridgeExe = AgentHookManager::defaultBridgeExecutablePath();
    const AgentHookStatus current = AgentHookManager::inspect(target, bridgeExe);
    if (current.state == AgentHookInstallState::ConfigInvalid)
    {
        const QString msg = (target == AgentHookTarget::Dsh)
            ? QStringLiteral("DSH 配置文件格式或语法受限，无法自动修改：\n%1\n\n%2")
                .arg(current.configPath, current.detail)
            : QStringLiteral("%1 配置文件当前不是合法 JSON，无法自动修改：\n%2")
                .arg(AgentHookManager::targetDisplayName(target), current.configPath);
        setAgentHookActionStatus(
            QStringLiteral("%1 配置格式异常，已中止卸载。").arg(AgentHookManager::targetDisplayName(target)),
            QStringLiteral("error"));
        QMessageBox::warning(this, QStringLiteral("配置文件格式异常"), msg);
        return;
    }

    const QString targetPathDisplay = (target == AgentHookTarget::Dsh && !current.targetConfigPaths.isEmpty())
        ? current.targetConfigPaths.join(QStringLiteral("\n  - "))
        : current.configPath;
    const QString confirmText = (target == AgentHookTarget::Dsh)
        ? QStringLiteral(
            "确定要解除 DSH 的外部状态接入吗？\n\n"
            "目标文件：\n  - %1\n"
            "将先创建 .bak 备份并仅移除 stellar-pet-status / qt-desktop-pet-status 条目，其余补丁与注释保持不变；重启 DSH 后生效。")
            .arg(targetPathDisplay)
        : QStringLiteral(
            "确定要解除 %1 的外部状态接入吗？\n\n"
            "目标文件：%2\n"
            "将先创建 .bak 备份并仅移除 StellarPetBridge 相关条目（含历史 QtDesktopPetBridge 残留），其余用户 Hook 保持不变。")
            .arg(AgentHookManager::targetDisplayName(target), targetPathDisplay);
    if (QMessageBox::question(this, QStringLiteral("确认解除接入"), confirmText) != QMessageBox::Yes)
    {
        return;
    }

    const AgentHookOperationResult op = AgentHookManager::uninstall(target);
    refreshAgentHookStatuses();
    if (!op.success)
    {
        setAgentHookActionStatus(op.message, QStringLiteral("error"));
        QMessageBox::warning(this, QStringLiteral("解除接入失败"), op.message);
        return;
    }

    QString okMsg = op.message;
    if (!op.backupPath.isEmpty())
    {
        okMsg += QStringLiteral("（已备份：%1）").arg(QFileInfo(op.backupPath).fileName());
    }
    setAgentHookActionStatus(okMsg, QStringLiteral("success"));
}

void SettingsDialog::cleanupAllExternalMountsAndStartup()
{
    const QString expectedBridge = AgentHookManager::defaultBridgeExecutablePath();
    const AgentHookTarget targets[] = {
        AgentHookTarget::Codex,
        AgentHookTarget::Antigravity,
        AgentHookTarget::Dsh,
    };

    QVector<AgentHookTarget> mountedTargets;
    QStringList mountedLines;
    QStringList invalidLines;

    for (const AgentHookTarget target : targets)
    {
        const AgentHookStatus status = AgentHookManager::inspect(target, expectedBridge);
        const QString name = AgentHookManager::targetDisplayName(target);
        if (status.state == AgentHookInstallState::Installed
            || status.state == AgentHookInstallState::PathMismatch)
        {
            mountedTargets.append(target);
            const QString pathsText = (target == AgentHookTarget::Dsh && !status.targetConfigPaths.isEmpty())
                ? status.targetConfigPaths.join(QStringLiteral("；"))
                : status.configPath;
            mountedLines.append(QStringLiteral("%1（%2）").arg(name, pathsText));
        }
        else if (status.state == AgentHookInstallState::ConfigInvalid)
        {
            invalidLines.append(QStringLiteral("%1（%2）").arg(name, status.configPath));
        }
    }

    const bool startupRegistryEnabled = StartupManager::isLaunchAtStartupEnabled();
    const bool startupUiChecked = m_launchAtStartupCheckBox->isChecked();
    if (mountedTargets.isEmpty() && !startupRegistryEnabled && !startupUiChecked)
    {
        if (!invalidLines.isEmpty())
        {
            const QString skipMsg = QStringLiteral("未检测到可自动清理的挂载与开机自启；以下配置格式异常已按安全策略跳过：\n  - %1")
                .arg(invalidLines.join(QStringLiteral("\n  - ")));
            setAgentHookActionStatus(QStringLiteral("存在格式异常配置，已安全跳过自动修改。"), QStringLiteral("error"));
            QMessageBox::warning(this, QStringLiteral("无需清理"), skipMsg);
            return;
        }

        setAgentHookActionStatus(QStringLiteral("当前未检测到外部 Agent 挂载或开机自启，无需清理。"), QStringLiteral("info"));
        QMessageBox::information(
            this,
            QStringLiteral("无需清理"),
            QStringLiteral("当前未检测到任何已挂载的外部 Agent 配置，且开机自启动处于关闭状态。"));
        return;
    }

    QStringList itemLines;
    for (const QString &line : mountedLines)
    {
        itemLines.append(QStringLiteral("解除外部联动挂载：") + line);
    }
    if (startupRegistryEnabled || startupUiChecked)
    {
        itemLines.append(QStringLiteral("移除 Windows 开机自启动项（HKCU\\...\\Run\\%1）")
            .arg(StartupManager::startupEntryName()));
    }

    QString confirmText = QStringLiteral(
        "确定要一键清理以下外部残留项吗？\n\n  - %1\n\n"
        "安全说明：解除外部挂载前会先创建 .bak 备份并保留其他非本桌宠配置；完成后可直接移动或删除便携版文件夹。")
        .arg(itemLines.join(QStringLiteral("\n  - ")));
    if (!invalidLines.isEmpty())
    {
        confirmText += QStringLiteral("\n\n注意：以下配置当前不是合法格式，为避免破坏你的既有配置将跳过修改：\n  - %1")
            .arg(invalidLines.join(QStringLiteral("\n  - ")));
    }

    if (QMessageBox::question(
            this,
            QStringLiteral("确认一键清理外部挂载与自启"),
            confirmText,
            QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Cancel) != QMessageBox::Yes)
    {
        return;
    }

    int cleanedHookCount = 0;
    QStringList backups;
    QStringList failures;

    for (const AgentHookTarget target : mountedTargets)
    {
        const AgentHookOperationResult op = AgentHookManager::uninstall(target);
        if (op.success)
        {
            ++cleanedHookCount;
            if (!op.backupPath.isEmpty())
            {
                backups.append(QFileInfo(op.backupPath).fileName());
            }
        }
        else
        {
            failures.append(QStringLiteral("%1：%2")
                .arg(AgentHookManager::targetDisplayName(target), op.message));
        }
    }

    bool startupCleaned = false;
    if (startupRegistryEnabled || startupUiChecked)
    {
        QString startupError;
        if (StartupManager::setLaunchAtStartupEnabled(false, &startupError))
        {
            startupCleaned = true;
            {
                const QSignalBlocker blocker(m_launchAtStartupCheckBox);
                m_launchAtStartupCheckBox->setChecked(false);
            }
            // 同步更新初始快照，防止后续点击 Save 回写或点 Cancel 误提示未保存修改
            m_appConfig.launchAtStartup = false;
            m_initialAppConfig.launchAtStartup = false;
        }
        else
        {
            failures.append(QStringLiteral("关闭开机自启动：%1")
                .arg(startupError.isEmpty() ? QStringLiteral("注册表写入失败") : startupError));
        }
    }

    refreshAgentHookStatuses();

    if (!failures.isEmpty())
    {
        const QString errMsg = QStringLiteral("部分清理操作未完成：\n  - %1")
            .arg(failures.join(QStringLiteral("\n  - ")));
        setAgentHookActionStatus(QStringLiteral("一键清理部分失败，请检查详情。"), QStringLiteral("error"));
        QMessageBox::warning(this, QStringLiteral("清理部分完成"), errMsg);
        return;
    }

    QStringList summaryParts;
    if (cleanedHookCount > 0)
    {
        summaryParts.append(QStringLiteral("已解除 %1 项外部 Agent 挂载").arg(cleanedHookCount));
    }
    if (startupCleaned)
    {
        summaryParts.append(QStringLiteral("已关闭开机自启"));
    }
    QString summary = summaryParts.join(QStringLiteral("，")) + QStringLiteral("。");
    if (!backups.isEmpty())
    {
        summary += QStringLiteral("（已备份：%1）").arg(backups.join(QStringLiteral("、")));
    }

    setAgentHookActionStatus(summary, QStringLiteral("success"));
    QMessageBox::information(this, QStringLiteral("清理完成"), summary);
}

void SettingsDialog::openAgentTemplatesDirectory()
{
    const QString templatesDir = locateAgentTemplatesDirectory();
    if (!templatesDir.isEmpty())
    {
        QDesktopServices::openUrl(QUrl::fromLocalFile(templatesDir));
        setAgentHookActionStatus(
            QStringLiteral("已打开外部 Agent 配置模板与自检脚本目录：%1")
                .arg(QDir::toNativeSeparators(templatesDir)),
            QStringLiteral("info"));
        return;
    }

    const QString appDir = QDir::toNativeSeparators(QCoreApplication::applicationDirPath());
    QMessageBox::information(
        this,
        QStringLiteral("DSH 手动接入说明"),
        QStringLiteral(
            "当前运行目录未随附仓库 examples/agent_bridge 示例目录。\n\n"
            "你可以在 DeepSeek Harness (DSH) 的 Cordis 插件或自定义脚本中直接调用当前目录的桥接程序：\n"
            "%1\\StellarPetBridge.exe --source dsh --state working --summary \"DSH running\"")
            .arg(appDir));
}

void SettingsDialog::testAgentBridgeConnection()
{
    if (m_agentBridgeTestProcess != nullptr && m_agentBridgeTestProcess->state() != QProcess::NotRunning)
    {
        return;
    }

    const QString bridgeExe = AgentHookManager::defaultBridgeExecutablePath();
    if (!QFileInfo::exists(bridgeExe))
    {
        setAgentHookActionStatus(
            QStringLiteral("未找到 StellarPetBridge.exe，无法执行联动测试：%1").arg(QDir::toNativeSeparators(bridgeExe)),
            QStringLiteral("error"));
        return;
    }

    m_testAgentBridgeButton->setEnabled(false);
    setAgentHookActionStatus(QStringLiteral("正在向桌宠通道发送测试状态..."), QStringLiteral("info"));

    auto *process = new QProcess(this);
    m_agentBridgeTestProcess = process;
    QPointer<QProcess> procGuard(process);

    connect(process, &QProcess::finished, this, [this, procGuard](int exitCode, QProcess::ExitStatus exitStatus) {
        if (!procGuard || procGuard.data() != m_agentBridgeTestProcess)
        {
            return;
        }
        m_agentBridgeTestProcess = nullptr;
        procGuard->deleteLater();
        m_testAgentBridgeButton->setEnabled(true);

        if (exitStatus == QProcess::NormalExit && exitCode == 0)
        {
            QString ok = QStringLiteral("联动测试成功！若主窗口处于运行且未关闭联动总开关，桌宠脚底应已显示状态胶囊。");
            if (!m_enableAgentBridgeCheckBox->isChecked())
            {
                ok += QStringLiteral("（提示：当前界面未勾选“启用外部编程 Agent 本地状态联动”）");
            }
            setAgentHookActionStatus(ok, QStringLiteral("success"));
        }
        else
        {
            setAgentHookActionStatus(
                QStringLiteral("测试未能连上桌宠 IPC（退出码 %1）。请先开启外部 Agent 状态联动并保存设置，再重试。")
                    .arg(exitCode),
                QStringLiteral("error"));
        }
    });

    connect(process, &QProcess::errorOccurred, this, [this, procGuard](QProcess::ProcessError) {
        if (!procGuard || procGuard.data() != m_agentBridgeTestProcess)
        {
            return;
        }
        const QString errText = procGuard->errorString();
        m_agentBridgeTestProcess = nullptr;
        procGuard->deleteLater();
        m_testAgentBridgeButton->setEnabled(true);
        setAgentHookActionStatus(QStringLiteral("启动 StellarPetBridge.exe 失败：%1").arg(errText), QStringLiteral("error"));
    });

    QTimer::singleShot(3000, this, [this, procGuard]() {
        if (procGuard && procGuard.data() == m_agentBridgeTestProcess && procGuard->state() != QProcess::NotRunning)
        {
            procGuard->kill();
        }
    });

    const QStringList args = {
        QStringLiteral("--source"), QStringLiteral("custom"),
        QStringLiteral("--session"), QStringLiteral("ui-selftest"),
        QStringLiteral("--workspace"), QStringLiteral("SettingsTest"),
        QStringLiteral("--state"), QStringLiteral("needs_input"),
        QStringLiteral("--summary"), QStringLiteral("设置页联动测试"),
        QStringLiteral("--timeout-ms"), QStringLiteral("1000"),
        QStringLiteral("--strict"),
    };
    process->start(bridgeExe, args);
}

void SettingsDialog::setAgentHookActionStatus(const QString &message, const QString &state)
{
    m_agentHookActionStatusLabel->setText(message);
    m_agentHookActionStatusLabel->setToolTip(message);
    m_agentHookActionStatusLabel->setProperty("status", state);
    m_agentHookActionStatusLabel->style()->unpolish(m_agentHookActionStatusLabel);
    m_agentHookActionStatusLabel->style()->polish(m_agentHookActionStatusLabel);
}
