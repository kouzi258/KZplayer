#include "media_cache/mediacachekey.h"

#include <QCryptographicHash>

namespace
{
void appendLength(QByteArray& output, quint64 length)
{
    for (int shift = 56; shift >= 0; shift -= 8)
    {
        output.append(
            static_cast<char>((length >> shift) & 0xff));
    }
}

void appendField(QByteArray& output,
                 const QString& value)
{
    const QByteArray bytes = value.toUtf8();
    appendLength(output, static_cast<quint64>(bytes.size()));
    output.append(bytes);
}
}

namespace MediaCacheKey
{
QString fromIdentity(const MediaCacheIdentity& identity)
{
    if (!identity.isValid())
    {
        return {};
    }

    QByteArray serialized;
    serialized.reserve(
        identity.mediaId.size()
        + identity.versionTag.size()
        + identity.qualityProfile.size()
        + 64);
    serialized.append("QtMusicMediaCacheKey");
    serialized.append('\0');
    serialized.append('\1');
    appendField(serialized, identity.mediaId.trimmed());
    appendField(serialized, identity.versionTag.trimmed());
    appendField(serialized,
                identity.qualityProfile.trimmed());

    return QString::fromLatin1(
        QCryptographicHash::hash(
            serialized,
            QCryptographicHash::Sha256)
            .toHex());
}
}
