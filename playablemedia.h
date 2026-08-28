#ifndef PLAYABLEMEDIA_H
#define PLAYABLEMEDIA_H

#include "lan_connection/lanconnectiontypes.h"

#include <QMetaType>
#include <QString>
#include <QUrl>

enum class MediaSourceKind
{
    Local,
    Http
};

struct PlayableMedia
{
    QString mediaId;
    MediaSourceKind sourceKind = MediaSourceKind::Local;
    QUrl playbackUrl;
    QString title;
    QString artist;
    QString album;
    qint64 durationMs = 0;
    QString container;
    QString codec;
    int bitrate = 0;
    int sampleRate = 0;
    int bitDepth = 0;
    int channels = 0;
    qint64 fileSize = -1;
    QString contentType;
    bool acceptsRanges = false;
    QString etag;
    QString lastModified;
    QString coverUrl;
    QString lyricUrl;
    QString qualityProfile;
    QString versionTag;
    LanRequestContext requestContext;

    bool isValid() const
    {
        return !mediaId.isEmpty()
               && playbackUrl.isValid()
               && !playbackUrl.isEmpty();
    }
};

Q_DECLARE_METATYPE(PlayableMedia)

#endif // PLAYABLEMEDIA_H
