#pragma once

#include <QFileInfo>
#include <QStringList>

// Shared by the desktop library, import dialog, phone inbox and board exporter.
// This list controls discovery only. Decoding still belongs to the playback backend.
namespace AudioFormats
{
inline const QStringList& extensions()
{
    static const QStringList values{
        QStringLiteral("mp3"), QStringLiteral("flac"), QStringLiteral("wav"),
        QStringLiteral("m4a"), QStringLiteral("ogg"), QStringLiteral("aac"),
        QStringLiteral("wma"), QStringLiteral("mpga"), QStringLiteral("opus")
    };
    return values;
}

inline bool supports(const QFileInfo& file)
{
    return extensions().contains(file.suffix(), Qt::CaseInsensitive);
}

inline const QStringList& nameFilters()
{
    static const auto filters = [] {
        QStringList result;
        for (const auto& extension : extensions())
            result.append(QStringLiteral("*.") + extension);
        return result;
    }();
    return filters;
}
}
