#ifndef REMOTECATALOGTYPES_H
#define REMOTECATALOGTYPES_H

#include <QList>
#include <QMetaType>
#include <QString>
#include <QUrl>

struct RemoteCatalogEntry
{
    QString mediaId;
    QString versionTag;
    QString contentHash;
    QString title;
    QString artist;
    QString album;
    QUrl streamUrl;
    QUrl downloadUrl;
    QString coverUrl;
    QString lyricUrl;
    QString quality;
    qint64 durationMs = 0;
    qint64 fileSize = -1;
    QString contentType;
    QString etag;
    QString lastModified;
    bool acceptsRanges = true;

    bool isValid() const
    {
        if (!contentHash.isEmpty())
        {
            if (contentHash.size() != 64)
            {
                return false;
            }
            for (const QChar character : contentHash)
            {
                const QChar lower = character.toLower();
                if (!character.isDigit()
                    && (lower < QLatin1Char('a') || lower > QLatin1Char('f')))
                {
                    return false;
                }
            }
        }
        return !mediaId.trimmed().isEmpty()
               && !versionTag.trimmed().isEmpty()
               && !title.trimmed().isEmpty()
               && streamUrl.isValid()
               && streamUrl.scheme() == QStringLiteral("https")
               && (!downloadUrl.isValid()
                   || downloadUrl.scheme() == QStringLiteral("https"));
    }
};

enum class RemoteCatalogChangeKind
{
    Upsert,
    Remove
};

struct RemoteCatalogChange
{
    RemoteCatalogChangeKind kind = RemoteCatalogChangeKind::Upsert;
    QString mediaId;
    QString versionTag;
    RemoteCatalogEntry entry;

    bool isValid() const
    {
        if (mediaId.trimmed().isEmpty()
            || versionTag.trimmed().isEmpty())
        {
            return false;
        }
        return kind == RemoteCatalogChangeKind::Remove
               || (entry.isValid()
                   && entry.mediaId == mediaId
                   && entry.versionTag == versionTag);
    }
};

struct RemoteCatalogSnapshot
{
    QString serverId;
    QString displayName;
    int protocolVersion = 0;
    qint64 revision = 0;
    QList<RemoteCatalogEntry> entries;
};

struct RemoteCatalogRevision
{
    QString serverId;
    QString displayName;
    int protocolVersion = 0;
    qint64 baseRevision = 0;
    qint64 targetRevision = 0;
    QList<RemoteCatalogChange> changes;
};

Q_DECLARE_METATYPE(RemoteCatalogEntry)
Q_DECLARE_METATYPE(RemoteCatalogChange)
Q_DECLARE_METATYPE(RemoteCatalogSnapshot)
Q_DECLARE_METATYPE(RemoteCatalogRevision)

#endif // REMOTECATALOGTYPES_H
