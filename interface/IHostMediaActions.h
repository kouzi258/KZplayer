#ifndef IHOSTMEDIAACTIONS_H
#define IHOSTMEDIAACTIONS_H

#include "HostMediaTrack.h"

#include <QList>
#include <QString>

class IHostMediaActions
{
public:
    virtual ~IHostMediaActions() = default;

    virtual bool playQueue(const QList<HostMediaTrack>& tracks,
                           int startIndex,
                           QString* errorString = nullptr) = 0;
    virtual bool download(const HostMediaTrack& track,
                          QString* errorString = nullptr) = 0;
    virtual bool setFavoriteProjection(const HostMediaTrack& track,
                                       bool liked,
                                       QString* errorString = nullptr) = 0;
};

#endif // IHOSTMEDIAACTIONS_H
