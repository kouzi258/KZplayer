#include "media_cache/httpbyterange.h"

#include <QList>

#include <limits>

namespace
{
bool parseUnsigned(const QByteArray& text,
                   qint64& value)
{
    if (text.isEmpty())
    {
        return false;
    }

    qint64 parsed = 0;
    for (const char character : text)
    {
        if (character < '0' || character > '9')
        {
            return false;
        }
        const int digit = character - '0';
        if (parsed
            > (std::numeric_limits<qint64>::max()
               - digit)
                  / 10)
        {
            return false;
        }
        parsed = parsed * 10 + digit;
    }
    value = parsed;
    return true;
}

bool validRangeToken(const QByteArray& token)
{
    const QByteArray trimmed = token.trimmed();
    if (trimmed.count('-') != 1)
    {
        return false;
    }

    const int separator = trimmed.indexOf('-');
    const QByteArray start =
        trimmed.left(separator);
    const QByteArray end =
        trimmed.mid(separator + 1);
    if (start.isEmpty() && end.isEmpty())
    {
        return false;
    }

    qint64 ignored = 0;
    return (start.isEmpty()
            || parseUnsigned(start, ignored))
           && (end.isEmpty()
               || parseUnsigned(end, ignored));
}
}

namespace HttpByteRange
{
HttpByteRangeResult parseRequest(
    const QByteArray& header,
    qint64 resourceSize,
    bool headerPresent)
{
    if (!headerPresent)
    {
        return {HttpByteRangeKind::Absent, {}};
    }
    if (resourceSize < 0)
    {
        return {HttpByteRangeKind::Invalid, {}};
    }

    const QByteArray trimmed = header.trimmed();
    const int separator = trimmed.indexOf('=');
    if (separator <= 0
        || trimmed.indexOf('=', separator + 1) >= 0)
    {
        return {HttpByteRangeKind::Invalid, {}};
    }

    const QByteArray unit =
        trimmed.left(separator).trimmed().toLower();
    const QByteArray value =
        trimmed.mid(separator + 1).trimmed();
    if (unit != "bytes" || value.isEmpty())
    {
        return {HttpByteRangeKind::Invalid, {}};
    }

    const QList<QByteArray> tokens = value.split(',');
    if (tokens.size() > 1)
    {
        for (const QByteArray& token : tokens)
        {
            if (!validRangeToken(token))
            {
                return {HttpByteRangeKind::Invalid, {}};
            }
        }
        return {HttpByteRangeKind::Multipart, {}};
    }

    const QByteArray token = tokens.constFirst().trimmed();
    if (!validRangeToken(token))
    {
        return {HttpByteRangeKind::Invalid, {}};
    }

    const int dash = token.indexOf('-');
    const QByteArray startText = token.left(dash);
    const QByteArray endText = token.mid(dash + 1);
    if (resourceSize == 0)
    {
        return {HttpByteRangeKind::Unsatisfiable, {}};
    }

    if (startText.isEmpty())
    {
        qint64 suffixLength = 0;
        if (!parseUnsigned(endText, suffixLength)
            || suffixLength <= 0)
        {
            return {HttpByteRangeKind::Invalid, {}};
        }
        const qint64 length =
            qMin(suffixLength, resourceSize);
        return {
            HttpByteRangeKind::Single,
            ByteSpan{resourceSize - length,
                     resourceSize - 1}};
    }

    qint64 start = 0;
    if (!parseUnsigned(startText, start))
    {
        return {HttpByteRangeKind::Invalid, {}};
    }
    if (start >= resourceSize)
    {
        return {HttpByteRangeKind::Unsatisfiable, {}};
    }

    if (endText.isEmpty())
    {
        return {
            HttpByteRangeKind::Single,
            ByteSpan{start, resourceSize - 1}};
    }

    qint64 requestedEnd = 0;
    if (!parseUnsigned(endText, requestedEnd)
        || requestedEnd < start)
    {
        return {HttpByteRangeKind::Invalid, {}};
    }
    return {
        HttpByteRangeKind::Single,
        ByteSpan{start,
                 qMin(requestedEnd, resourceSize - 1)}};
}

HttpContentRangeResult parseContentRange(
    const QByteArray& header)
{
    const QByteArray trimmed = header.trimmed();
    const int space = trimmed.indexOf(' ');
    if (space <= 0
        || trimmed.left(space).trimmed().toLower()
               != "bytes")
    {
        return {};
    }

    const QByteArray value =
        trimmed.mid(space + 1).trimmed();
    const int slash = value.indexOf('/');
    if (slash <= 0
        || value.indexOf('/', slash + 1) >= 0)
    {
        return {};
    }

    const QByteArray rangeText =
        value.left(slash).trimmed();
    const QByteArray totalText =
        value.mid(slash + 1).trimmed();
    qint64 totalSize = 0;
    if (!parseUnsigned(totalText, totalSize))
    {
        return {};
    }

    if (rangeText == "*")
    {
        return {
            HttpContentRangeKind::Unsatisfied,
            {},
            totalSize};
    }

    if (rangeText.count('-') != 1)
    {
        return {};
    }
    const int dash = rangeText.indexOf('-');
    qint64 start = 0;
    qint64 end = 0;
    if (!parseUnsigned(rangeText.left(dash), start)
        || !parseUnsigned(rangeText.mid(dash + 1), end)
        || totalSize <= 0
        || end < start
        || end >= totalSize)
    {
        return {};
    }

    return {
        HttpContentRangeKind::Range,
        ByteSpan{start, end},
        totalSize};
}
}
