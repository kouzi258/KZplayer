#ifndef MEDIACACHEKEY_H
#define MEDIACACHEKEY_H

#include "media_cache/mediacachetypes.h"

#include <QString>

namespace MediaCacheKey
{
QString fromIdentity(const MediaCacheIdentity& identity);
}

#endif // MEDIACACHEKEY_H
