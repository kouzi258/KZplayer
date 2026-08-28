#include "pluginmetadatareader.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QPluginLoader>
#include <QSet>

namespace
{
QString stringFromJson(const QJsonObject& object, const QStringList& keys)
{
    for (const QString& key : keys)
    {
        const QString value = object.value(key).toString().trimmed();
        if (!value.isEmpty())
        {
            return value;
        }
    }
    return {};
}

QStringList stringListFromJson(const QJsonObject& object, const QStringList& keys)
{
    for (const QString& key : keys)
    {
        const QJsonValue value = object.value(key);
        QStringList result;
        if (value.isArray())
        {
            const QJsonArray array = value.toArray();
            for (const QJsonValue& item : array)
            {
                const QString text = item.toString().trimmed();
                if (!text.isEmpty())
                {
                    result.append(text);
                }
            }
        }
        else if (value.isString())
        {
            const QStringList parts = value.toString().split(',', Qt::SkipEmptyParts);
            for (const QString& part : parts)
            {
                result.append(part.trimmed());
            }
        }

        if (!result.isEmpty())
        {
            return result;
        }
    }
    return {};
}

bool boolFromJson(const QJsonObject& object, const QStringList& keys, bool fallback)
{
    for (const QString& key : keys)
    {
        const QJsonValue value = object.value(key);
        if (value.isBool())
        {
            return value.toBool();
        }
        if (value.isDouble())
        {
            return value.toInt() != 0;
        }
        if (value.isString())
        {
            const QString text = value.toString().trimmed().toLower();
            if (text == QStringLiteral("true") || text == QStringLiteral("yes") || text == QStringLiteral("1"))
            {
                return true;
            }
            if (text == QStringLiteral("false") || text == QStringLiteral("no") || text == QStringLiteral("0"))
            {
                return false;
            }
        }
    }
    return fallback;
}

PluginNavigationPlacement navigationPlacementFromJson(const QJsonObject& object,
                                                       QStringList* warnings)
{
    const QString value = stringFromJson(object, {
        QStringLiteral("navigationPlacement"),
        QStringLiteral("NavigationPlacement")
    }).toLower();
    if (value.isEmpty() || value == QStringLiteral("hidden"))
    {
        return PluginNavigationPlacement::Hidden;
    }
    if (value == QStringLiteral("my_music"))
    {
        return PluginNavigationPlacement::MyMusic;
    }
    if (value == QStringLiteral("online_music"))
    {
        return PluginNavigationPlacement::OnlineMusic;
    }
    if (warnings)
    {
        warnings->append(QStringLiteral("Unknown navigationPlacement '%1'; using hidden").arg(value));
    }
    return PluginNavigationPlacement::Hidden;
}
}

QStringList PluginMetadataReader::fileNameFilters() const
{
#if defined(Q_OS_WIN)
    return {QStringLiteral("*.dll")};
#elif defined(Q_OS_MACOS)
    return {QStringLiteral("*.dylib"), QStringLiteral("*.so")};
#else
    return {QStringLiteral("*.so")};
#endif
}

QList<PluginMetadata> PluginMetadataReader::discover(const QStringList& directories) const
{
    QList<PluginMetadata> result;
    QSet<QString> seenPaths;
    for (const QString& directory : directories)
    {
        const QStringList files = findPluginFiles(directory);
        for (const QString& file : files)
        {
            const QString path = normalizePath(file);
            if (seenPaths.contains(path))
            {
                continue;
            }
            seenPaths.insert(path);
            result.append(read(path));
        }
    }
    return result;
}

PluginMetadata PluginMetadataReader::read(const QString& filePath) const
{
    PluginMetadata metadata;
    metadata.filePath = normalizePath(filePath);
    metadata.id = defaultPluginIdForPath(metadata.filePath);
    metadata.name = metadata.id;
    metadata.valid = QFileInfo::exists(metadata.filePath) && isLibraryFile(metadata.filePath);

    if (!metadata.valid)
    {
        return metadata;
    }

    const QJsonObject root = QPluginLoader(metadata.filePath).metaData();
    const QJsonObject meta = root.value(QStringLiteral("MetaData")).toObject();
    const QJsonObject source = meta.isEmpty() ? root : meta;

    const QString id = stringFromJson(source, {
        QStringLiteral("id"),
        QStringLiteral("Id"),
        QStringLiteral("pluginId"),
        QStringLiteral("PluginId")
    });
    const QString name = stringFromJson(source, {QStringLiteral("name"), QStringLiteral("Name")});
    metadata.id = id.isEmpty() ? metadata.id : id;
    metadata.name = name.isEmpty() ? metadata.name : name;
    metadata.version = stringFromJson(source, {QStringLiteral("version"), QStringLiteral("Version")});
    metadata.description = stringFromJson(source, {QStringLiteral("description"), QStringLiteral("Description")});
    metadata.author = stringFromJson(source, {QStringLiteral("author"), QStringLiteral("Author")});
    metadata.dependencies = stringListFromJson(source, {
        QStringLiteral("dependencies"),
        QStringLiteral("Dependencies"),
        QStringLiteral("depends"),
        QStringLiteral("Depends")
    });
    metadata.capabilities = stringListFromJson(source, {
        QStringLiteral("capabilities"),
        QStringLiteral("Capabilities")
    });
    metadata.defaultEnabled = boolFromJson(source, {
        QStringLiteral("defaultEnabled"),
        QStringLiteral("DefaultEnabled")
    }, true);
    metadata.requiresSession = boolFromJson(source, {
        QStringLiteral("requiresSession"),
        QStringLiteral("RequiresSession")
    }, false);
    metadata.navigationPlacement = navigationPlacementFromJson(source, &metadata.warnings);
    return metadata;
}

QString PluginMetadataReader::normalizePath(const QString& path) const
{
    if (path.trimmed().isEmpty())
    {
        return {};
    }
    return QFileInfo(path).absoluteFilePath();
}

QString PluginMetadataReader::defaultPluginIdForPath(const QString& path) const
{
    return QFileInfo(path).completeBaseName();
}

QStringList PluginMetadataReader::findPluginFiles(const QString& directory) const
{
    QDir dir(directory);
    if (!dir.exists())
    {
        return {};
    }

    QStringList result;
    const QFileInfoList files = dir.entryInfoList(fileNameFilters(), QDir::Files, QDir::Name);
    for (const QFileInfo& file : files)
    {
        result.append(file.absoluteFilePath());
    }
    return result;
}

bool PluginMetadataReader::isLibraryFile(const QString& filePath) const
{
    const QString suffix = QFileInfo(filePath).suffix().toLower();
#if defined(Q_OS_WIN)
    return suffix == QStringLiteral("dll");
#elif defined(Q_OS_MACOS)
    return suffix == QStringLiteral("dylib") || suffix == QStringLiteral("so");
#else
    return suffix == QStringLiteral("so");
#endif
}
