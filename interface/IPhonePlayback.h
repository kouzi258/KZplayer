#pragma once
#include <QtPlugin>
#include <QJsonObject>
class IPhonePlayback
{
public:
    virtual ~IPhonePlayback() = default;
    virtual QJsonObject dispatch(const QJsonObject& request) = 0;
    // Always resolve an opaque track ID against the host's current local catalog.
    virtual QString localAudioPath(const QString& id) = 0;
};
Q_DECLARE_INTERFACE(IPhonePlayback, "com.qtmusic.IPhonePlayback/1.0")
