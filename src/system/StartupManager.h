#pragma once

#include <QString>

namespace StartupManager
{
QString startupEntryName();
QString startupCommandForCurrentExecutable();
bool shouldAutoMigrateLegacyStartupEntry();
bool commandMatchesExecutablePath(const QString &registryCommand, const QString &executablePath);
bool isLaunchAtStartupEnabled();
bool setLaunchAtStartupEnabled(bool enabled, QString *errorMessage = nullptr);
void migrateLegacyStartupEntryIfNeeded();
}
