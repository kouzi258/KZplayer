#pragma once

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

// Themes and cache settings are loaded before the database runtime is installed.
// Keep their choice of storage in sync with UserDataBootstrap.
namespace QtMusicPaths
{
inline bool isPortable(const QString& applicationDirectory, const QStringList& arguments)
{
    return arguments.contains(QStringLiteral("--portable"))
        || QFileInfo(QDir(applicationDirectory).filePath(QStringLiteral("portable.flag"))).isFile();
}

inline QString portableRoot()
{
    if (!QCoreApplication::instance())
        return {};
    static const QString root = [] {
        const QString dir = QCoreApplication::applicationDirPath();
        return isPortable(dir, QCoreApplication::arguments())
            ? QDir(dir).filePath(QStringLiteral("data")) : QString();
    }();
    return root;
}

inline QString writableLocation(QStandardPaths::StandardLocation location)
{
    const auto root = portableRoot();
    if (!root.isEmpty())
    {
        if (location == QStandardPaths::AppLocalDataLocation)
            return root;
        if (location == QStandardPaths::AppConfigLocation)
            return QDir(root).filePath(QStringLiteral("config"));
        if (location == QStandardPaths::CacheLocation)
            return QDir(root).filePath(QStringLiteral("cache"));
    }
    return QStandardPaths::writableLocation(location);
}

inline QStringList packageCandidates(const QString& name)
{
    const QDir app(QCoreApplication::applicationDirPath());
    const auto bundled = app.filePath(name);
    if (!portableRoot().isEmpty())
        return {bundled};
    return {QDir::current().filePath(name), bundled, app.filePath(QStringLiteral("../") + name)};
}

// The first folder is managed. Recovery lists the same folders without creating any.
inline QStringList musicDirectories(const QString& appDir, bool portable)
{
    const QDir app(appDir);
    QStringList folders{app.filePath(QStringLiteral("musics")), app.filePath(QStringLiteral("MUSIC"))};
    if (!portable)
        folders << app.filePath(QStringLiteral("../MUSIC")) << app.filePath(QStringLiteral("../musics"));
    return folders;
}
}
