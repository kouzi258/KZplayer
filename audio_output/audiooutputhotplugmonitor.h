#ifndef AUDIOOUTPUTHOTPLUGMONITOR_H
#define AUDIOOUTPUTHOTPLUGMONITOR_H

#include <QObject>

#ifdef HAVE_QT_MULTIMEDIA
class QMediaDevices;
#endif

class AudioOutputHotplugMonitor final : public QObject
{
    Q_OBJECT

public:
    explicit AudioOutputHotplugMonitor(QObject* parent = nullptr);

    bool isNativeNotificationAvailable() const;

signals:
    void refreshRequested();

#ifdef HAVE_QT_MULTIMEDIA
private:
    QMediaDevices* m_mediaDevices;
#endif
};

#endif // AUDIOOUTPUTHOTPLUGMONITOR_H
