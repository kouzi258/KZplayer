#include "mediametadatareader.h"

#include "vlcruntime.h"

#include <QThread>

MediaMetadata MediaMetadataReader::read(
    const QUrl& url,
    int timeoutMs)
{
    MediaMetadata metadata;
    libvlc_instance_t* instance = qtMusicVlcInstance();
    if (!instance)
    {
        return metadata;
    }

    libvlc_media_t* media =
        qtMusicCreateVlcMedia(instance, url);
    if (!media)
    {
        return metadata;
    }

    libvlc_media_parse(media);
    int waitedMs = 0;
    while (libvlc_media_get_parsed_status(media)
               != libvlc_media_parsed_status_done
           && waitedMs < timeoutMs)
    {
        QThread::msleep(50);
        waitedMs += 50;
    }

    metadata.title = qtMusicDecodeVlcText(
        libvlc_media_get_meta(media, libvlc_meta_Title));
    metadata.artist = qtMusicDecodeVlcText(
        libvlc_media_get_meta(media, libvlc_meta_Artist));
    metadata.album = qtMusicDecodeVlcText(
        libvlc_media_get_meta(media, libvlc_meta_Album));
    metadata.durationMs = libvlc_media_get_duration(media);

    libvlc_media_release(media);
    return metadata;
}
