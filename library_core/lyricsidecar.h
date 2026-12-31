#pragma once
#include <QFileInfo>

// Replace only the last suffix. A directory or a song title can itself contain ".mp3".
namespace LyricSidecar
{
inline QString path(const QFileInfo& media, const QString& extension = QStringLiteral(".lrc"))
{
    if (media.fileName().isEmpty())
        return {};
    // Preserve relative input paths used by older callers.
    return media.filePath().chopped(media.fileName().size()) + media.completeBaseName() + extension;
}
} // namespace LyricSidecar
