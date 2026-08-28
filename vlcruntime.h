#ifndef VLCRUNTIME_H
#define VLCRUNTIME_H

#include <QString>
#include <QUrl>

#include <vlc/vlc.h>

libvlc_instance_t* qtMusicVlcInstance();
libvlc_media_t* qtMusicCreateVlcMedia(
    libvlc_instance_t* instance,
    const QUrl& url);
QString qtMusicDecodeVlcText(const char* raw);

#endif // VLCRUNTIME_H
