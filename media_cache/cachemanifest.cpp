#include "media_cache/cachemanifest.h"

#include "media_cache/chunklayout.h"
#include "media_cache/mediacachekey.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>

#include <limits>
#include <utility>

namespace
{
constexpr qint64 kMaxManifestChunks = 1024 * 1024;

bool fail(QString* error, const QString& message)
{
    if (error)
    {
        *error = message;
    }
    return false;
}

bool validCacheKey(const QString& cacheKey)
{
    static const QRegularExpression expression(
        QStringLiteral("^[0-9a-f]{64}$"));
    return expression.match(cacheKey).hasMatch();
}

bool parseInt64(const QJsonObject& object,
                const QString& name,
                qint64* value,
                QString* error)
{
    const QJsonValue field = object.value(name);
    if (!field.isString())
    {
        return fail(
            error,
            QStringLiteral("%1 must be a decimal string")
                .arg(name));
    }

    bool ok = false;
    const qint64 parsed = field.toString().toLongLong(&ok);
    if (!ok)
    {
        return fail(
            error,
            QStringLiteral("%1 is not a valid integer")
                .arg(name));
    }
    *value = parsed;
    return true;
}

bool bitIsSet(const QByteArray& bitmap, qint64 index)
{
    const auto byteIndex =
        static_cast<qsizetype>(index / 8);
    const int bitIndex = static_cast<int>(index % 8);
    const uchar value =
        static_cast<uchar>(bitmap.at(byteIndex));
    return (value & (1U << bitIndex)) != 0;
}

void setBit(QByteArray& bitmap, qint64 index)
{
    const auto byteIndex =
        static_cast<qsizetype>(index / 8);
    const int bitIndex = static_cast<int>(index % 8);
    uchar value =
        static_cast<uchar>(bitmap.at(byteIndex));
    value |= static_cast<uchar>(1U << bitIndex);
    bitmap[byteIndex] = static_cast<char>(value);
}

QByteArray decodeSha256(const QString& text)
{
    const QByteArray encoded = text.toLatin1();
    const QByteArray decoded = QByteArray::fromHex(encoded);
    if (decoded.size() != 32
        || decoded.toHex() != encoded)
    {
        return {};
    }
    return decoded;
}
}

CacheManifest CacheManifest::create(
    const QString& cacheKey,
    const MediaCacheIdentity& identity,
    qint64 fileSize,
    const QString& contentType,
    qint64 chunkSize,
    qint64 lastAccessUtcMs)
{
    CacheManifest manifest;
    manifest.m_cacheKey = cacheKey.trimmed();
    manifest.m_identity = MediaCacheIdentity{
        identity.mediaId.trimmed(),
        identity.versionTag.trimmed(),
        identity.qualityProfile.trimmed()};
    manifest.m_fileSize = fileSize;
    manifest.m_contentType = contentType.trimmed();
    manifest.m_chunkSize = chunkSize;
    manifest.m_lastAccessUtcMs =
        lastAccessUtcMs >= 0
            ? lastAccessUtcMs
            : QDateTime::currentMSecsSinceEpoch();

    const ChunkLayout layout(fileSize, chunkSize);
    if (layout.isValid()
        && layout.chunkCount() <= kMaxManifestChunks)
    {
        manifest.m_chunks.reserve(
            static_cast<qsizetype>(layout.chunkCount()));
        for (qint64 index = 0;
             index < layout.chunkCount();
             ++index)
        {
            manifest.m_chunks.append(
                ChunkDescriptor{
                    index,
                    layout.chunkSpan(index),
                    {},
                    false});
        }
    }
    manifest.refreshTotals();
    return manifest;
}

bool CacheManifest::fromJson(
    const QByteArray& json,
    CacheManifest* manifest,
    QString* error)
{
    if (!manifest)
    {
        return fail(error,
                    QStringLiteral("manifest output is null"));
    }

    QJsonParseError parseError;
    const QJsonDocument document =
        QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError
        || !document.isObject())
    {
        return fail(
            error,
            QStringLiteral("invalid manifest JSON: %1")
                .arg(parseError.errorString()));
    }

    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("schemaVersion")).toInt(-1)
        != SchemaVersion)
    {
        return fail(error,
                    QStringLiteral("unsupported schema version"));
    }

    CacheManifest parsed;
    parsed.m_cacheKey =
        root.value(QStringLiteral("cacheKey")).toString();
    const QJsonObject identity =
        root.value(QStringLiteral("identity")).toObject();
    parsed.m_identity = MediaCacheIdentity{
        identity.value(QStringLiteral("mediaId")).toString(),
        identity.value(QStringLiteral("versionTag")).toString(),
        identity.value(QStringLiteral("qualityProfile")).toString()};
    parsed.m_contentType =
        root.value(QStringLiteral("contentType")).toString();

    qint64 chunkCount = 0;
    qint64 storedBytes = 0;
    if (!parseInt64(root,
                    QStringLiteral("fileSize"),
                    &parsed.m_fileSize,
                    error)
        || !parseInt64(root,
                       QStringLiteral("chunkSize"),
                       &parsed.m_chunkSize,
                       error)
        || !parseInt64(root,
                       QStringLiteral("chunkCount"),
                       &chunkCount,
                       error)
        || !parseInt64(root,
                       QStringLiteral("storedBytes"),
                       &storedBytes,
                       error)
        || !parseInt64(root,
                       QStringLiteral("lastAccessUtc"),
                       &parsed.m_lastAccessUtcMs,
                       error))
    {
        return false;
    }
    if (chunkCount <= 0
        || chunkCount > kMaxManifestChunks
        || chunkCount
               > std::numeric_limits<qsizetype>::max())
    {
        return fail(error,
                    QStringLiteral("chunkCount is out of bounds"));
    }

    const QByteArray encodedBitmap =
        root.value(QStringLiteral("completedChunkBitmap"))
            .toString()
            .toLatin1();
    const QByteArray bitmap =
        QByteArray::fromBase64(encodedBitmap);
    const qint64 expectedBitmapSize =
        (chunkCount + 7) / 8;
    if (bitmap.toBase64() != encodedBitmap
        || bitmap.size() != expectedBitmapSize)
    {
        return fail(error,
                    QStringLiteral("invalid chunk bitmap"));
    }
    for (qint64 index = chunkCount;
         index < expectedBitmapSize * 8;
         ++index)
    {
        if (bitIsSet(bitmap, index))
        {
            return fail(
                error,
                QStringLiteral("chunk bitmap has trailing bits"));
        }
    }

    const QJsonArray lengths =
        root.value(QStringLiteral("chunkLengths")).toArray();
    const QJsonArray hashes =
        root.value(QStringLiteral("chunkSha256")).toArray();
    if (lengths.size() != chunkCount
        || hashes.size() != chunkCount)
    {
        return fail(
            error,
            QStringLiteral("chunk metadata count mismatch"));
    }

    const ChunkLayout layout(
        parsed.m_fileSize,
        parsed.m_chunkSize);
    if (!layout.isValid()
        || layout.chunkCount() != chunkCount)
    {
        return fail(error,
                    QStringLiteral("invalid chunk layout"));
    }

    parsed.m_chunks.reserve(
        static_cast<qsizetype>(chunkCount));
    for (qint64 index = 0; index < chunkCount; ++index)
    {
        bool lengthOk = false;
        const qint64 length =
            lengths.at(static_cast<int>(index))
                .toString()
                .toLongLong(&lengthOk);
        const ByteSpan span = layout.chunkSpan(index);
        if (!lengthOk || length != span.length())
        {
            return fail(
                error,
                QStringLiteral("invalid chunk length at %1")
                    .arg(index));
        }

        const bool complete = bitIsSet(bitmap, index);
        const QString hashText =
            hashes.at(static_cast<int>(index))
                .toString();
        QByteArray hash;
        if (complete)
        {
            hash = decodeSha256(hashText);
            if (hash.isEmpty())
            {
                return fail(
                    error,
                    QStringLiteral("invalid chunk hash at %1")
                        .arg(index));
            }
        }
        else if (!hashText.isEmpty())
        {
            return fail(
                error,
                QStringLiteral(
                    "incomplete chunk has a hash at %1")
                    .arg(index));
        }

        parsed.m_chunks.append(
            ChunkDescriptor{
                index,
                span,
                hash,
                complete});
    }

    parsed.refreshTotals();
    if (!root.value(QStringLiteral("complete")).isBool())
    {
        return fail(error,
                    QStringLiteral("complete must be boolean"));
    }
    if (parsed.m_storedBytes != storedBytes
        || parsed.m_complete
               != root.value(QStringLiteral("complete"))
                      .toBool(false))
    {
        return fail(
            error,
            QStringLiteral("manifest totals are inconsistent"));
    }
    if (!parsed.isValid(error))
    {
        return false;
    }

    *manifest = std::move(parsed);
    return true;
}

QByteArray CacheManifest::toJson(QString* error) const
{
    if (!isValid(error))
    {
        return {};
    }

    QByteArray bitmap(
        static_cast<qsizetype>((chunkCount() + 7) / 8),
        '\0');
    QJsonArray lengths;
    QJsonArray hashes;
    for (const ChunkDescriptor& descriptor : m_chunks)
    {
        lengths.append(
            QString::number(descriptor.span.length()));
        hashes.append(
            descriptor.complete
                ? QString::fromLatin1(
                      descriptor.sha256.toHex())
                : QString());
        if (descriptor.complete)
        {
            setBit(bitmap, descriptor.chunkIndex);
        }
    }

    QJsonObject identity;
    identity.insert(QStringLiteral("mediaId"),
                    m_identity.mediaId);
    identity.insert(QStringLiteral("versionTag"),
                    m_identity.versionTag);
    identity.insert(QStringLiteral("qualityProfile"),
                    m_identity.qualityProfile);

    QJsonObject root;
    root.insert(QStringLiteral("schemaVersion"),
                SchemaVersion);
    root.insert(QStringLiteral("cacheKey"), m_cacheKey);
    root.insert(QStringLiteral("identity"), identity);
    root.insert(QStringLiteral("fileSize"),
                QString::number(m_fileSize));
    root.insert(QStringLiteral("contentType"),
                m_contentType);
    root.insert(QStringLiteral("chunkSize"),
                QString::number(m_chunkSize));
    root.insert(QStringLiteral("chunkCount"),
                QString::number(chunkCount()));
    root.insert(QStringLiteral("completedChunkBitmap"),
                QString::fromLatin1(bitmap.toBase64()));
    root.insert(QStringLiteral("chunkLengths"), lengths);
    root.insert(QStringLiteral("chunkSha256"), hashes);
    root.insert(QStringLiteral("storedBytes"),
                QString::number(m_storedBytes));
    root.insert(QStringLiteral("lastAccessUtc"),
                QString::number(m_lastAccessUtcMs));
    root.insert(QStringLiteral("complete"), m_complete);
    return QJsonDocument(root).toJson(
        QJsonDocument::Compact);
}

bool CacheManifest::isValid(QString* error) const
{
    if (!validCacheKey(m_cacheKey))
    {
        return fail(error, QStringLiteral("invalid cache key"));
    }
    if (!m_identity.isValid()
        || MediaCacheKey::fromIdentity(m_identity)
               != m_cacheKey)
    {
        return fail(error,
                    QStringLiteral("cache identity mismatch"));
    }
    if (m_fileSize <= 0
        || m_chunkSize <= 0
        || m_lastAccessUtcMs < 0
        || m_chunks.isEmpty())
    {
        return fail(error,
                    QStringLiteral("invalid manifest dimensions"));
    }

    const ChunkLayout layout(m_fileSize, m_chunkSize);
    if (!layout.isValid()
        || layout.chunkCount() != m_chunks.size())
    {
        return fail(error,
                    QStringLiteral("chunk layout mismatch"));
    }

    qint64 storedBytes = 0;
    bool complete = true;
    for (qint64 index = 0;
         index < layout.chunkCount();
         ++index)
    {
        const ChunkDescriptor& descriptor =
            m_chunks.at(static_cast<qsizetype>(index));
        const ByteSpan expected = layout.chunkSpan(index);
        if (descriptor.chunkIndex != index
            || descriptor.span.start != expected.start
            || descriptor.span.end != expected.end)
        {
            return fail(
                error,
                QStringLiteral("chunk span mismatch at %1")
                    .arg(index));
        }
        if (descriptor.complete)
        {
            if (descriptor.sha256.size() != 32)
            {
                return fail(
                    error,
                    QStringLiteral("chunk hash mismatch at %1")
                        .arg(index));
            }
            storedBytes += descriptor.span.length();
        }
        else
        {
            complete = false;
            if (!descriptor.sha256.isEmpty())
            {
                return fail(
                    error,
                    QStringLiteral(
                        "incomplete chunk metadata at %1")
                        .arg(index));
            }
        }
    }
    if (storedBytes != m_storedBytes
        || complete != m_complete)
    {
        return fail(error,
                    QStringLiteral("cached totals mismatch"));
    }
    return true;
}

QString CacheManifest::cacheKey() const
{
    return m_cacheKey;
}

MediaCacheIdentity CacheManifest::identity() const
{
    return m_identity;
}

qint64 CacheManifest::fileSize() const
{
    return m_fileSize;
}

QString CacheManifest::contentType() const
{
    return m_contentType;
}

qint64 CacheManifest::chunkSize() const
{
    return m_chunkSize;
}

qint64 CacheManifest::chunkCount() const
{
    return m_chunks.size();
}

qint64 CacheManifest::storedBytes() const
{
    return m_storedBytes;
}

qint64 CacheManifest::lastAccessUtcMs() const
{
    return m_lastAccessUtcMs;
}

bool CacheManifest::isComplete() const
{
    return m_complete;
}

bool CacheManifest::hasChunk(qint64 chunkIndex) const
{
    return chunkIndex >= 0
           && chunkIndex < m_chunks.size()
           && m_chunks.at(
                  static_cast<qsizetype>(chunkIndex))
                  .complete;
}

ChunkDescriptor CacheManifest::chunk(
    qint64 chunkIndex) const
{
    if (chunkIndex < 0 || chunkIndex >= m_chunks.size())
    {
        return {};
    }
    return m_chunks.at(
        static_cast<qsizetype>(chunkIndex));
}

bool CacheManifest::recordChunk(
    qint64 chunkIndex,
    qint64 byteLength,
    const QByteArray& sha256)
{
    if (chunkIndex < 0
        || chunkIndex >= m_chunks.size()
        || sha256.size() != 32)
    {
        return false;
    }

    ChunkDescriptor& descriptor =
        m_chunks[static_cast<qsizetype>(chunkIndex)];
    if (byteLength != descriptor.span.length())
    {
        return false;
    }
    descriptor.sha256 = sha256;
    descriptor.complete = true;
    refreshTotals();
    return true;
}

bool CacheManifest::clearChunk(qint64 chunkIndex)
{
    if (chunkIndex < 0 || chunkIndex >= m_chunks.size())
    {
        return false;
    }

    ChunkDescriptor& descriptor =
        m_chunks[static_cast<qsizetype>(chunkIndex)];
    const bool changed =
        descriptor.complete || !descriptor.sha256.isEmpty();
    descriptor.sha256.clear();
    descriptor.complete = false;
    refreshTotals();
    return changed;
}

void CacheManifest::setLastAccessUtcMs(qint64 utcMs)
{
    if (utcMs >= 0)
    {
        m_lastAccessUtcMs = utcMs;
    }
}

CacheEntrySummary CacheManifest::summary(
    const QString& manifestRelativePath) const
{
    return CacheEntrySummary{
        m_cacheKey,
        m_identity,
        m_fileSize,
        m_chunkSize,
        chunkCount(),
        m_storedBytes,
        m_lastAccessUtcMs,
        m_contentType,
        manifestRelativePath,
        m_complete};
}

void CacheManifest::refreshTotals()
{
    m_storedBytes = 0;
    m_complete = !m_chunks.isEmpty();
    for (const ChunkDescriptor& descriptor : m_chunks)
    {
        if (!descriptor.complete)
        {
            m_complete = false;
            continue;
        }
        m_storedBytes += descriptor.span.length();
    }
}
