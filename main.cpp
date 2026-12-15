#include <QApplication>
#include <QByteArray>
#include <QCoreApplication>
#include <QIcon>
#include <QIODevice>
#include <QLocalServer>
#include <QLocalSocket>
#include <QObject>
#include <QString>
#include <QDir>
#include <QEventLoop>
#include <QMessageBox>
#include <QTextStream>
#include <QTimer>
#include "src/agent_bridge/AgentHookManager.h"
#include "src/character/WebpAnimationBackend.h"
#include "src/character/AlphaVideoBackend.h"

#include "src/config/ConfigManager.h"
#include "src/config/LegacyDataMigrator.h"
#include "src/system/StartupManager.h"
#include "src/tray/TrayController.h"
#include "src/ui/PetWindow.h"
#include "src/util/AppPaths.h"
#include "src/util/Logger.h"
#include "src/util/ResourcePaths.h"

namespace
{
const QString SingleInstanceServerName = QStringLiteral("Make.StellarPet.SingleInstance");
const QString LegacySingleInstanceServerName = QStringLiteral("Make.QtDesktopPet.SingleInstance");
const QByteArray ActivateMessage("activate\n");
constexpr int SingleInstanceConnectTimeoutMs = 500;
constexpr int LegacySingleInstanceConnectTimeoutMs = 200;
constexpr int SingleInstanceWriteTimeoutMs = 500;

bool notifyServerInstance(const QString &serverName, int connectTimeoutMs)
{
    QLocalSocket socket;
    socket.connectToServer(serverName, QIODevice::WriteOnly);
    if (!socket.waitForConnected(connectTimeoutMs))
    {
        return false;
    }

    socket.write(ActivateMessage);
    socket.flush();
    socket.waitForBytesWritten(SingleInstanceWriteTimeoutMs);
    socket.disconnectFromServer();
    return true;
}

bool notifyRunningInstance()
{
    return notifyServerInstance(SingleInstanceServerName, SingleInstanceConnectTimeoutMs);
}

bool notifyLegacyRunningInstance()
{
    return notifyServerInstance(LegacySingleInstanceServerName, LegacySingleInstanceConnectTimeoutMs);
}

int runCleanupAgentHooksCli()
{
    const AgentHookTarget targets[] = {
        AgentHookTarget::Codex,
        AgentHookTarget::Antigravity,
        AgentHookTarget::Dsh,
    };
    const QString expectedBridge = AgentHookManager::defaultBridgeExecutablePath(QCoreApplication::applicationDirPath());
    for (const AgentHookTarget target : targets)
    {
        const AgentHookStatus status = AgentHookManager::inspect(target, expectedBridge);
        if (status.state != AgentHookInstallState::NotDetected && status.state != AgentHookInstallState::NotInstalled)
        {
            AgentHookManager::uninstall(target);
        }
    }
    return 0;
}

int runUpgradeLegacyHooksCli()
{
    const QString appDir = QCoreApplication::applicationDirPath();
    const QString expectedBridge = AgentHookManager::defaultBridgeExecutablePath(appDir);
    const QString legacyBridge = QDir::cleanPath(QDir::fromNativeSeparators(
        QDir(appDir).filePath(QStringLiteral("QtDesktopPetBridge.exe"))));

    const AgentHookTarget targets[] = {
        AgentHookTarget::Codex,
        AgentHookTarget::Antigravity,
        AgentHookTarget::Dsh,
    };
    for (const AgentHookTarget target : targets)
    {
        const AgentHookStatus status = AgentHookManager::inspect(target, expectedBridge);
        const QString configuredBridge = QDir::cleanPath(QDir::fromNativeSeparators(status.configuredBridgePath));
        if (configuredBridge.isEmpty() || configuredBridge.compare(legacyBridge, Qt::CaseInsensitive) != 0)
        {
            continue;
        }
        if (target == AgentHookTarget::Dsh)
        {
            AgentHookManager::installOrUpdateDsh(expectedBridge, status.detectedProfiles);
        }
        else
        {
            AgentHookManager::installOrUpdate(target, expectedBridge);
        }
    }
    return 0;
}
}

int main(int argc, char *argv[])
{
    AlphaVideoSpec::configureRuntime();
    QApplication app(argc, argv);
    app.setApplicationVersion(QStringLiteral(PET_VERSION));
    if (app.arguments().contains(QStringLiteral("--version")))
    {
        QTextStream(stdout) << "StellarPet " << app.applicationVersion() << Qt::endl;
        return 0;
    }
    // Read-only release self-check, before single-instance activation or personal configuration.
    if (app.arguments().contains(QStringLiteral("--check-video-runtime")))
    {
        const QString path = QDir(QCoreApplication::applicationDirPath())
            .filePath(QStringLiteral("examples/character_alpha_video/runtime-probe.mp4"));
        AlphaVideoBackend probe(path, QStringLiteral("left-right"), {});
        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        bool finished = false, pixels = false;
        int frames = 0;
        QString error;
        IPetMediaBackend::PlaybackCallbacks callbacks;
        callbacks.frame = [&](const QPixmap &frame) {
            ++frames;
            const auto image = frame.toImage();
            pixels = image.size() == QSize(64, 64) && qAlpha(image.pixel(4, 32)) <= 5
                && qAbs(qAlpha(image.pixel(24, 32)) - 128) <= 8 && qAlpha(image.pixel(36, 32)) >= 247;
        };
        callbacks.finished = [&] { finished = true; loop.quit(); };
        callbacks.error = [&](const QString &message) { error = message; loop.quit(); };
        QObject::connect(&timeout, &QTimer::timeout, &loop, [&] { error = QStringLiteral("视频自检超时。"); loop.quit(); });
        if (probe.startPlayback(false, std::move(callbacks)))
        {
            timeout.start(8000);
            loop.exec();
        }
        else error = probe.errorString();
        probe.stopPlayback();
        const bool valid = finished && pixels && frames >= 8 && error.isEmpty();
        QTextStream(stdout) << (valid ? QStringLiteral("VIDEO_RUNTIME_PASS") : error) << Qt::endl;
        return valid ? 0 : 2;
    }
    if (app.arguments().contains(QStringLiteral("--check-webp-runtime")))
    {
        const QString path = QDir(QCoreApplication::applicationDirPath())
            .filePath(QStringLiteral("examples/character_webp/runtime-probe.webp"));
        QString error;
        WebpAnimationBackend probe(path, {});
        const bool valid = probe.ensureLoaded() && probe.frameCount() == 4
            && WebpAnimationBackend::validateFile(path, &error);
        if (!valid && error.isEmpty()) error = probe.errorString();
        QTextStream(stdout) << (valid ? QStringLiteral("WEBP_RUNTIME_PASS") : error) << Qt::endl;
        return valid ? 0 : 2;
    }
    QApplication::setApplicationName(QStringLiteral("StellarPet"));
    QApplication::setOrganizationName(QStringLiteral("StellarPet"));
    QApplication::setApplicationDisplayName(QStringLiteral("StellarPet"));

    if (app.arguments().contains(QStringLiteral("--cleanup-agent-hooks")))
    {
        return runCleanupAgentHooksCli();
    }
    if (app.arguments().contains(QStringLiteral("--upgrade-legacy-hooks")))
    {
        return runUpgradeLegacyHooksCli();
    }

    if (notifyRunningInstance())
    {
        return 0;
    }
    if (notifyLegacyRunningInstance())
    {
        QMessageBox::warning(
            nullptr,
            QStringLiteral("StellarPet 单实例提示"),
            QStringLiteral("检测到旧版 QtDesktopPet 正在运行。\n\n请先从托盘退出旧版 QtDesktopPet，再启动 StellarPet，或重新运行安装器完成覆盖升级。"));
        return 0;
    }

    const LegacyMigrationResult legacyMigration = LegacyDataMigrator::migrateFromQtDesktopPetIfNeeded();
    StartupManager::migrateLegacyStartupEntryIfNeeded();

    if (AppPaths::isPortableMode())
    {
        QString writeError;
        if (!AppPaths::ensureWritableDirectory(AppPaths::dataDir(), &writeError))
        {
            QMessageBox::warning(
                nullptr,
                QStringLiteral("StellarPet 便携模式提示"),
                QStringLiteral("当前便携版所在目录没有写入权限（例如受系统保护的 Program Files 目录）。\n"
                               "本次运行的设置、密钥与聊天记录将无法保存。\n\n"
                               "建议将整个 StellarPet 文件夹移动到普通目录（如 D:\\Tools\\StellarPet）后再运行。\n\n"
                               "详细信息：%1")
                    .arg(writeError));
        }
    }

    const QIcon appIcon(ResourcePaths::appIconPath());
    if (!appIcon.isNull())
    {
        QApplication::setWindowIcon(appIcon);
    }

    Logger::info(QStringLiteral("Application started."));
    if (legacyMigration.migrated)
    {
        Logger::info(QStringLiteral("Migrated legacy QtDesktopPet user data: configs=%1, assets=%2.")
            .arg(legacyMigration.copiedConfigFiles)
            .arg(legacyMigration.copiedAssetFiles));
    }
    if (!legacyMigration.errorMessage.isEmpty())
    {
        Logger::warning(QStringLiteral("Legacy data migration warning: ") + legacyMigration.errorMessage);
    }

    QLocalServer singleInstanceServer;
    QLocalServer::removeServer(SingleInstanceServerName);
    if (!singleInstanceServer.listen(SingleInstanceServerName))
    {
        if (notifyRunningInstance())
        {
            return 0;
        }

        Logger::warning(QStringLiteral("Unable to start single instance server: ")
            + singleInstanceServer.errorString());
    }

    ConfigManager configManager;
    PetWindow window;
    window.applyAppConfig(configManager.loadAppConfig());

    TrayController trayController(&window);
    window.setSettingsFallbackInContextMenuEnabled(!trayController.isAvailable());
    window.setTrayNotificationCallback([&trayController](const QString &title, const QString &message) {
        return trayController.showNotification(title, message);
    });
    trayController.show();

    QObject::connect(&singleInstanceServer, &QLocalServer::newConnection, [&singleInstanceServer, &window]() {
        while (singleInstanceServer.hasPendingConnections())
        {
            QLocalSocket *socket = singleInstanceServer.nextPendingConnection();
            if (socket == nullptr)
            {
                continue;
            }

            const auto handleActivationMessage = [socket, &window]() {
                const QByteArray message = socket->readAll().trimmed();
                if (message == ActivateMessage.trimmed())
                {
                    window.activateFromExternalInstance();
                }
            };
            QObject::connect(socket, &QLocalSocket::readyRead, handleActivationMessage);
            QObject::connect(socket, &QLocalSocket::disconnected, [socket, handleActivationMessage]() {
                if (socket->bytesAvailable() > 0)
                {
                    handleActivationMessage();
                }
                socket->deleteLater();
            });
            if (socket->bytesAvailable() > 0)
            {
                handleActivationMessage();
            }
        }
    });

    QObject::connect(&app, &QCoreApplication::aboutToQuit, [&configManager, &window]() {
        if (!configManager.saveAppConfig(window.currentAppConfig()))
        {
            Logger::warning(QStringLiteral("Failed to save app config."));
        }

        Logger::info(QStringLiteral("Application is exiting."));
    });

    window.show();

    return app.exec();
}
