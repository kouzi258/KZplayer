#pragma once
#include <QtPlugin>

class QObject;

// One-shot end-of-track action. The host clears it on a manual track change,
// queue replacement or destruction of the owning plugin.
class IPlaybackBoundary {
public:
    virtual ~IPlaybackBoundary() = default;
    virtual bool armEndStop(QObject *owner) = 0;
    virtual bool endStopArmed(const QObject *owner) const = 0;
    virtual void cancelEndStop(QObject *owner) = 0;
};
Q_DECLARE_INTERFACE(IPlaybackBoundary, "com.qtmusic.IPlaybackBoundary/1.0")
