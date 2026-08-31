#ifndef HOSTMEDIATRACK_H
#define HOSTMEDIATRACK_H

#include <QMetaType>
#include <QString>
#include <QUrl>

struct HostMediaTrack
{
    QString mediaId;
    QString title;
    QString artist;
    QString album;
    QUrl streamUrl;
    QUrl downloadUrl;
    QString coverUrl;
    QString lyricUrl;
    QString quality;
    QString requestedQualityProfile;
    qint64 durationMs = 0;
    qint64 fileSize = -1;
    QString contentType;
    bool acceptsRanges = false;
    QString etag;
    QString lastModified;
    QString versionTag;
    QString requestContextId;

    bool isPlayable() const
    {
        return !mediaId.trimmed().isEmpty()
            && streamUrl.isValid()
            && !streamUrl.isEmpty();
    }
};

Q_DECLARE_METATYPE(HostMediaTrack)

#endif // HOSTMEDIATRACK_H
