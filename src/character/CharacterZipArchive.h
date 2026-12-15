#pragma once

#include <QtGlobal>
#include <QString>

class CharacterZipArchive
{
public:
    static constexpr qint64 MaxArchiveFileBytes = 256LL * 1024 * 1024;
    static constexpr int MaxEntryCount = 4096;
    static constexpr qint64 MaxSingleEntryBytes = 128LL * 1024 * 1024;
    static constexpr qint64 MaxTotalUncompressedBytes = 512LL * 1024 * 1024;
    static constexpr int MaxPathDepth = 16;

    static bool isSystemMetadataPath(const QString &normalizedRelativePath);
    static bool containsCharacterManifest(const QString &zipFilePath, QString *errorMessage = nullptr);
    static bool extractToDirectory(
        const QString &zipFilePath,
        const QString &destinationRootPath,
        QString *errorMessage = nullptr);
};
