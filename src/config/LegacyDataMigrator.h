#pragma once

#include <QString>

struct LegacyMigrationResult
{
    bool attempted = false;
    bool migrated = false;
    int copiedConfigFiles = 0;
    int copiedAssetFiles = 0;
    QString errorMessage;
};

namespace LegacyDataMigrator
{
LegacyMigrationResult migrateDirectoryPair(
    const QString &legacyConfigDir,
    const QString &newConfigDir,
    const QString &legacyDataDir,
    const QString &newDataDir);

LegacyMigrationResult migrateFromQtDesktopPetIfNeeded();
}
