#include "vlcruntime.h"

#include <QDir>
#include <QtGlobal>

#include <iterator>

libvlc_instance_t* qtMusicVlcInstance()
{
    static libvlc_instance_t* instance = []() {
        if (qEnvironmentVariableIsSet("QtMusic_DISABLE_VLC")
            || qEnvironmentVariableIsSet("QT_MUSIC_DISABLE_VLC"))
        {
            return static_cast<libvlc_instance_t*>(nullptr);
        }

        const char* arguments[] = {
            "--quiet",
            "--verbose=0",
            "--no-video-title-show"
        };
        return libvlc_new(static_cast<int>(std::size(arguments)),
                          arguments);
    }();
    return instance;
}

libvlc_media_t* qtMusicCreateVlcMedia(
    libvlc_instance_t* instance,
    const QUrl& url)
{
    if (!instance || !url.isValid() || url.isEmpty())
    {
        return nullptr;
    }

    if (url.isLocalFile())
    {
        const QByteArray path =
            QDir::toNativeSeparators(url.toLocalFile()).toUtf8();
        return libvlc_media_new_path(instance, path.constData());
    }

    const QByteArray location =
        url.toString(QUrl::FullyEncoded).toUtf8();
    return libvlc_media_new_location(instance,
                                     location.constData());
}

QString qtMusicDecodeVlcText(const char* raw)
{
    if (!raw)
    {
        return {};
    }

    const QString utf8Text = QString::fromUtf8(raw);
    if (!utf8Text.isEmpty()
        && !utf8Text.contains(QChar(0xFFFD)))
    {
        return utf8Text;
    }

    const QString localText = QString::fromLocal8Bit(raw);
    if (utf8Text.isEmpty()
        || localText.count(QChar(0xFFFD))
               < utf8Text.count(QChar(0xFFFD)))
    {
        return localText;
    }
    return utf8Text;
}
