#include "audiooutputhotplugmonitor.h"

#ifdef HAVE_QT_MULTIMEDIA
#include <QMediaDevices>
#endif

AudioOutputHotplugMonitor::AudioOutputHotplugMonitor(
    QObject* parent)
    : QObject(parent)
#ifdef HAVE_QT_MULTIMEDIA
    , m_mediaDevices(new QMediaDevices(this))
#endif
{
#ifdef HAVE_QT_MULTIMEDIA
    connect(m_mediaDevices,
            &QMediaDevices::audioOutputsChanged,
            this,
            &AudioOutputHotplugMonitor::refreshRequested);
#endif
}

bool AudioOutputHotplugMonitor::isNativeNotificationAvailable() const
{
#ifdef HAVE_QT_MULTIMEDIA
    return true;
#else
    return false;
#endif
}
