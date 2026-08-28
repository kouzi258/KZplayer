#ifndef HTTPBYTERANGE_H
#define HTTPBYTERANGE_H

#include "media_cache/mediacachetypes.h"

#include <QByteArray>
#include <QtGlobal>

enum class HttpByteRangeKind
{
    Absent,
    Single,
    Multipart,
    Invalid,
    Unsatisfiable
};

struct HttpByteRangeResult
{
    HttpByteRangeKind kind = HttpByteRangeKind::Absent;
    ByteSpan range;
};

enum class HttpContentRangeKind
{
    Range,
    Unsatisfied,
    Invalid
};

struct HttpContentRangeResult
{
    HttpContentRangeKind kind =
        HttpContentRangeKind::Invalid;
    ByteSpan range;
    qint64 totalSize = -1;
};

namespace HttpByteRange
{
HttpByteRangeResult parseRequest(
    const QByteArray& header,
    qint64 resourceSize,
    bool headerPresent = true);

HttpContentRangeResult parseContentRange(
    const QByteArray& header);
}

#endif // HTTPBYTERANGE_H
