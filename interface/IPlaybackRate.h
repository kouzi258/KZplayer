#pragma once
#include <QtPlugin>
class IPlaybackRate {
public:
    virtual ~IPlaybackRate() = default;
    virtual double playbackRate() const = 0;
    virtual bool setPlaybackRate(double rate) = 0;
};
Q_DECLARE_INTERFACE(IPlaybackRate, "com.qtmusic.IPlaybackRate/1.0")
