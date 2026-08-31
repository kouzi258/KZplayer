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

void appendRequirementWarning(PluginMetadata* metadata,
                              qsizetype index,
                              bool required,
                              const QString& detail)
{
    metadata->warnings.append(
        QStringLiteral("%1 requirement at index %2 is invalid and was skipped: %3")
            .arg(required ? QStringLiteral("Required") : QStringLiteral("Optional"))
            .arg(index)
            .arg(detail));
    if (required)
    {
        metadata->valid = false;
    }
}

void parseRequirements(const QJsonObject& source, PluginMetadata* metadata)
{
    const QJsonValue value = source.value(QStringLiteral("requires"));
    if (value.isUndefined())
    {
        return;
    }
    if (!value.isArray())
    {
        metadata->warnings.append(
            QStringLiteral("Required metadata field 'requires' must be an array"));
        metadata->valid = false;
        return;
    }

    const QJsonArray entries = value.toArray();
    QSet<QString> acceptedCapabilityIds;
    for (qsizetype index = 0; index < entries.size(); ++index)
    {
        if (!entries.at(index).isObject())
        {
            appendRequirementWarning(
                metadata,
                index,
                true,
                QStringLiteral("entry must be an object with capability, version, and required fields"));
            continue;
        }

        const QJsonObject entry = entries.at(index).toObject();
        bool required = true;
        const QJsonValue requiredValue = entry.value(QStringLiteral("required"));
        if (!requiredValue.isUndefined())
        {
            if (!requiredValue.isBool())
            {
                appendRequirementWarning(
                    metadata,
                    index,
                    true,
                    QStringLiteral("'required' must be a boolean"));
                continue;
            }
            required = requiredValue.toBool();
        }

        const QString capabilityId = entry.value(QStringLiteral("capability"))
                                         .toString()
                                         .trimmed();
        if (capabilityId.isEmpty())
        {
            appendRequirementWarning(
                metadata,
                index,
                required,
                QStringLiteral("'capability' must be a non-empty string"));
            continue;
        }
        if (acceptedCapabilityIds.contains(capabilityId))
        {
            appendRequirementWarning(
                metadata,
                index,
                required,
                QStringLiteral("duplicate capability '%1'; the first accepted declaration remains active")
                    .arg(capabilityId));
            continue;
        }

        PluginVersionRange versionRange;
        QString rangeError;
        const QString expression = entry.value(QStringLiteral("version"))
                                       .toString()
                                       .trimmed();
        if (!PluginVersionRange::parse(expression, &versionRange, &rangeError))
        {
            appendRequirementWarning(metadata, index, required, rangeError);
            continue;
        }

        metadata->requirements.append({
            capabilityId,
            versionRange.normalizedExpression(),
            required
        });
        acceptedCapabilityIds.insert(capabilityId);
    }
}

void appendProvisionWarning(PluginMetadata* metadata,
                            qsizetype index,
                            const QString& detail)
{
    metadata->warnings.append(
        QStringLiteral("Provided capability at index %1 is invalid and was skipped: %2")
            .arg(index)
            .arg(detail));
    metadata->valid = false;
}

void parseProvidedCapabilities(const QJsonObject& source, PluginMetadata* metadata)
{
    const QJsonValue value = source.value(QStringLiteral("provides"));
    if (value.isUndefined())
    {
        return;
    }
    if (!value.isArray())
    {
        metadata->warnings.append(
            QStringLiteral("Provided capability metadata field 'provides' must be an array"));
        metadata->valid = false;
        return;
    }

    const QJsonArray entries = value.toArray();
    QSet<QString> acceptedCapabilityIds;
    for (qsizetype index = 0; index < entries.size(); ++index)
    {
        if (!entries.at(index).isObject())
        {
            appendProvisionWarning(
                metadata,
                index,
                QStringLiteral("entry must be an object with capability and version fields"));
            continue;
        }

        const QJsonObject entry = entries.at(index).toObject();
        const QString capabilityId = entry.value(QStringLiteral("capability"))
                                         .toString()
                                         .trimmed();
        if (capabilityId.isEmpty())
        {
            appendProvisionWarning(
                metadata,
                index,
                QStringLiteral("'capability' must be a non-empty string"));
            continue;
        }
        if (acceptedCapabilityIds.contains(capabilityId))
        {
            appendProvisionWarning(
                metadata,
                index,
                QStringLiteral("duplicate capability '%1'; the first accepted declaration remains active")
                    .arg(capabilityId));
            continue;
        }

        QVersionNumber version;
        QString versionError;
        const QString versionText = entry.value(QStringLiteral("version"))
                                        .toString()
                                        .trimmed();
        if (!parseStrictStableVersion(versionText, &version, &versionError))
        {
            appendProvisionWarning(metadata, index, versionError);
            continue;
        }

        metadata->providedCapabilities.append({capabilityId, version});
        acceptedCapabilityIds.insert(capabilityId);
        if (!metadata->capabilities.contains(capabilityId))
        {
            metadata->capabilities.append(capabilityId);
        }
    }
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
    if (!metadata.dependencies.isEmpty())
    {
        metadata.warnings.append(
            QStringLiteral("Legacy 'dependencies' metadata is deprecated; migrate to structured 'requires' entries"));
    }

    parseRequirements(source, &metadata);
    parseProvidedCapabilities(source, &metadata);

    const QStringList legacyCapabilities = stringListFromJson(source, {
        QStringLiteral("capabilities"),
        QStringLiteral("Capabilities")
    });
    if (!legacyCapabilities.isEmpty())
    {
        metadata.warnings.append(
            QStringLiteral("Legacy 'capabilities' metadata is deprecated; each entry is exposed as version 0.0.0 until migrated to 'provides'"));
    }
    for (const QString& capabilityId : legacyCapabilities)
    {
        if (!metadata.capabilities.contains(capabilityId))
        {
            metadata.capabilities.append(capabilityId);
        }

        bool alreadyProvided = false;
        for (const PluginCapabilityProvision& provision : metadata.providedCapabilities)
        {
            if (provision.capabilityId == capabilityId)
            {
                alreadyProvided = true;
                break;
            }
        }
        if (!alreadyProvided)
        {
            metadata.providedCapabilities.append({
                capabilityId,
                QVersionNumber(0, 0, 0)
            });
        }
    }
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
