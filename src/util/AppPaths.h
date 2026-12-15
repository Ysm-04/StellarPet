#pragma once

#include <QString>

class AppPaths
{
public:
    static bool isPortableMode();
    static QString portableFlagPath();
    static QString configDir();
    static QString dataDir();
    static QString logDir();
    static bool ensureWritableDirectory(const QString &dirPath, QString *errorMessage = nullptr);

    static void setTestOverrideRoot(const QString &rootPath, bool portable);
    static void clearTestOverride();
};
