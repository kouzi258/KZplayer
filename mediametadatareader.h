#ifndef MEDIAMETADATAREADER_H
#define MEDIAMETADATAREADER_H

#include <QString>
#include <QUrl>
#include <QtGlobal>

struct MediaMetadata
{
    QString title;
    QString artist;
    QString album;
    qint64 durationMs = 0;
};

class MediaMetadataReader
{
public:
    static MediaMetadata read(const QUrl& url,
                              int timeoutMs = 5000);
};

#endif // MEDIAMETADATAREADER_H
