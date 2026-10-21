#include "lancatalogclient.h"

#include "interface/ILanConnectionService.h"
#include "pinnedrequestpolicy.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QUrlQuery>

namespace
{
bool decodeEnvelope(
    const QByteArray& body,
    QJsonObject* payload,
    QString* errorMessage)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("目录响应不是有效 JSON: %1")
                .arg(parseError.errorString());
        }
        return false;
    }
    const QJsonObject envelope = document.object();
    if (!envelope.value(QStringLiteral("code")).isDouble()
        || envelope.value(QStringLiteral("code")).toInt(-1) != 0
        || !envelope.value(QStringLiteral("payload")).isObject())
    {
        if (errorMessage)
        {
            *errorMessage = envelope.value(QStringLiteral("message"))
                .toString(QStringLiteral("目录响应 envelope 无效"));
        }
        return false;
    }
    *payload = envelope.value(QStringLiteral("payload")).toObject();
    return true;
}

bool integerValue(
    const QJsonObject& object,
    const QString& key,
    qint64 minimum,
    qint64* value,
    QString* errorMessage)
{
    const QJsonValue raw = object.value(key);
    if (!raw.isDouble())
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("目录字段 %1 缺失或类型错误").arg(key);
        }
        return false;
    }
    const double number = raw.toDouble();
    const qint64 integer = static_cast<qint64>(number);
    if (number != static_cast<double>(integer) || integer < minimum)
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("目录字段 %1 不是有效整数").arg(key);
        }
        return false;
    }
    *value = integer;
    return true;
}

bool decodeEntry(
    const QJsonObject& object,
    RemoteCatalogEntry* entry,
    QString* errorMessage)
{
    entry->mediaId = object.value(QStringLiteral("music_id")).toString().trimmed();
    entry->versionTag = object.value(QStringLiteral("version_tag")).toString().trimmed();
    entry->contentHash = object.value(QStringLiteral("content_hash"))
                             .toString().trimmed().toLower();
    entry->title = object.value(QStringLiteral("title")).toString().trimmed();
    entry->artist = object.value(QStringLiteral("artist")).toString();
    entry->album = object.value(QStringLiteral("album")).toString();
    const QString stream = object.value(QStringLiteral("stream_url")).toString(
        object.value(QStringLiteral("music_url")).toString());
    entry->streamUrl = QUrl(stream);
    entry->downloadUrl = QUrl(object.value(QStringLiteral("download_url")).toString());
    entry->coverUrl = object.value(QStringLiteral("cover_url")).toString();
    entry->lyricUrl = object.value(QStringLiteral("lyric_url")).toString();
    entry->quality = object.value(QStringLiteral("quality")).toString();
    entry->durationMs = static_cast<qint64>(
        object.value(QStringLiteral("duration_ms")).toDouble(
            object.value(QStringLiteral("duration")).toDouble()));
    entry->fileSize = static_cast<qint64>(
        object.value(QStringLiteral("file_size")).toDouble(-1));
    entry->contentType = object.value(QStringLiteral("content_type")).toString();
    entry->etag = object.value(QStringLiteral("etag")).toString();
    entry->lastModified = object.value(QStringLiteral("last_modified")).toString();
    entry->acceptsRanges = object.value(QStringLiteral("accepts_ranges")).toBool(true);
    if (!entry->isValid())
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("目录包含无效媒体条目");
        }
        return false;
    }
    return true;
}

QUrl endpoint(const QUrl& base, const QString& path)
{
    QUrl result(base);
    QString prefix = result.path();
    if (prefix.endsWith(QLatin1Char('/')))
    {
        prefix.chop(1);
    }
    result.setPath(prefix + path);
    result.setQuery(QString());
    result.setFragment({});
    return result;
}

int effectivePort(const QUrl& url)
{
    return url.port(url.scheme() == QStringLiteral("https") ? 443 : -1);
}

bool sameAuthority(const QUrl& mediaUrl, const QUrl& serverBase)
{
    return mediaUrl.scheme() == QStringLiteral("https")
           && mediaUrl.host().compare(serverBase.host(), Qt::CaseInsensitive) == 0
           && effectivePort(mediaUrl) == effectivePort(serverBase);
}

bool entriesStayOnServer(
    const QList<RemoteCatalogEntry>& entries,
    const QUrl& serverBase)
{
    for (const RemoteCatalogEntry& entry : entries)
    {
        if (!sameAuthority(entry.streamUrl, serverBase)
            || (entry.downloadUrl.isValid()
                && !sameAuthority(entry.downloadUrl, serverBase)))
        {
            return false;
        }
    }
    return true;
}
}

struct LanCatalogClient::SnapshotOperation
{
    QString serverId;
    QString displayName;
    QUrl baseUrl;
    LanRequestContext context;
    int pageSize = 500;
    qint64 offset = 0;
    qint64 revision = -1;
    qint64 total = -1;
    QList<RemoteCatalogEntry> entries;
};

struct LanCatalogClient::ChangesOperation
{
    QString serverId;
    QString displayName;
    QUrl baseUrl;
    LanRequestContext context;
    int pageSize = 500;
    qint64 baseRevision = 0;
    qint64 cursor = 0;
    QList<RemoteCatalogChange> changes;
};

LanCatalogClient::LanCatalogClient(
    ILanConnectionService* connectionService,
    int protocolVersion,
    QObject* parent)
    : QObject(parent)
    , m_connectionService(connectionService)
    , m_network(new QNetworkAccessManager(this))
    , m_protocolVersion(qMax(1, protocolVersion))
{
    qRegisterMetaType<RemoteCatalogSnapshot>();
    qRegisterMetaType<RemoteCatalogRevision>();
}

bool LanCatalogClient::resolveServer(
    const QString& serverId,
    QUrl* baseUrl,
    QString* displayName,
    QString* errorMessage) const
{
    if (!m_connectionService)
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("LAN 连接服务不可用");
        }
        return false;
    }
    for (const LanServerCandidate& candidate : m_connectionService->candidates())
    {
        if (candidate.serverId != serverId)
        {
            continue;
        }
        if (candidate.protocolVersion != m_protocolVersion)
        {
            if (errorMessage)
            {
                *errorMessage = QStringLiteral("LAN 目录协议版本不兼容");
            }
            return false;
        }
        for (const QUrl& address : candidate.addresses)
        {
            if (address.isValid() && address.scheme() == QStringLiteral("https"))
            {
                *baseUrl = address;
                *displayName = candidate.displayName;
                return true;
            }
        }
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("LAN 服务器没有可信 HTTPS 地址");
        }
        return false;
    }
    if (errorMessage)
    {
        *errorMessage = QStringLiteral("LAN 服务器未发现");
    }
    return false;
}

int LanCatalogClient::pendingOperationCount() const
{
    return m_replies.size();
}

void LanCatalogClient::cancelPendingOperations()
{
    if (m_cancelling) return;
    m_cancelling = true;
    QList<QPointer<QNetworkReply>> replies;
    for (auto* reply : m_replies) {
        reply->setProperty("qtmusicCatalogCancelled", true);
        replies.append(reply);
    }
    for (const auto& reply : replies) {
        if (reply && m_replies.contains(reply.data())) reply->abort();
    }
    m_cancelling = false;
}

void LanCatalogClient::fetchSnapshot(const QString& serverId, int pageSize)
{
    if (m_cancelling) return;
    auto operation = QSharedPointer<SnapshotOperation>::create();
    operation->serverId = serverId.trimmed();
    operation->pageSize = qBound(1, pageSize, 5000);
    QString error;
    if (!resolveServer(operation->serverId, &operation->baseUrl,
                       &operation->displayName, &error))
    {
        emit failed(operation->serverId, error);
        return;
    }
    operation->context = m_connectionService->requestContext(operation->serverId);
    if (!operation->context.isValid()
        || operation->context.serverId != operation->serverId)
    {
        emit failed(operation->serverId, QStringLiteral("LAN 服务器尚未可信上线"));
        return;
    }
    requestSnapshotPage(operation);
}

void LanCatalogClient::requestSnapshotPage(
    const QSharedPointer<SnapshotOperation>& operation)
{
    QUrl url = endpoint(operation->baseUrl, QStringLiteral("/catalog/snapshot"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("limit"), QString::number(operation->pageSize));
    query.addQueryItem(QStringLiteral("offset"), QString::number(operation->offset));
    url.setQuery(query);
    QNetworkRequest request(url);
    PinnedRequestPolicy::applyHeaders(request, operation->context);
    QNetworkReply* reply = m_network->get(request);
    m_replies.insert(reply);
    PinnedRequestPolicy::attachTlsGuard(
        reply, operation->context, this,
        [reply](const QString& message) {
            reply->setProperty("qtmusicTlsFailure", message);
        });
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, operation]() {
        m_replies.remove(reply);
        if (reply->property("qtmusicCatalogCancelled").toBool()) {
            reply->deleteLater();
            emit failed(operation->serverId, tr("Catalog request cancelled."));
            return;
        }
        const QString tlsFailure = reply->property("qtmusicTlsFailure").toString();
        if (!tlsFailure.isEmpty()
            || reply->error() != QNetworkReply::NoError)
        {
            emit failed(operation->serverId,
                        tlsFailure.isEmpty() ? reply->errorString() : tlsFailure);
            reply->deleteLater();
            return;
        }
        LanCatalogSnapshotPage page;
        QString error;
        if (!decodeSnapshotPage(reply->readAll(), &page, &error))
        {
            emit failed(operation->serverId, error);
            reply->deleteLater();
            return;
        }
        reply->deleteLater();
        if (!entriesStayOnServer(page.entries, operation->baseUrl))
        {
            emit failed(operation->serverId,
                        QStringLiteral("远端目录包含跨服务器媒体地址"));
            return;
        }
        if (operation->revision < 0)
        {
            operation->revision = page.revision;
            operation->total = page.total;
        }
        if (page.revision != operation->revision
            || page.total != operation->total
            || operation->entries.size() + page.entries.size() > operation->total)
        {
            emit failed(operation->serverId,
                        QStringLiteral("远端快照分页在读取期间发生变化"));
            return;
        }
        operation->entries.append(page.entries);
        operation->offset = operation->entries.size();
        if (operation->offset < operation->total)
        {
            if (page.entries.isEmpty())
            {
                emit failed(operation->serverId,
                            QStringLiteral("远端快照分页没有取得进展"));
                return;
            }
            requestSnapshotPage(operation);
            return;
        }
        RemoteCatalogSnapshot snapshot;
        snapshot.serverId = operation->serverId;
        snapshot.displayName = operation->displayName;
        snapshot.protocolVersion = m_protocolVersion;
        snapshot.revision = operation->revision;
        snapshot.entries = operation->entries;
        emit snapshotReady(snapshot);
    });
}

void LanCatalogClient::fetchChanges(
    const QString& serverId,
    qint64 sinceRevision,
    int pageSize)
{
    if (m_cancelling) return;
    if (sinceRevision < 0)
    {
        emit failed(serverId, QStringLiteral("增量起始 revision 无效"));
        return;
    }
    auto operation = QSharedPointer<ChangesOperation>::create();
    operation->serverId = serverId.trimmed();
    operation->pageSize = qBound(1, pageSize, 5000);
    operation->baseRevision = sinceRevision;
    operation->cursor = sinceRevision;
    QString error;
    if (!resolveServer(operation->serverId, &operation->baseUrl,
                       &operation->displayName, &error))
    {
        emit failed(operation->serverId, error);
        return;
    }
    operation->context = m_connectionService->requestContext(operation->serverId);
    if (!operation->context.isValid()
        || operation->context.serverId != operation->serverId)
    {
        emit failed(operation->serverId, QStringLiteral("LAN 服务器尚未可信上线"));
        return;
    }
    requestChangesPage(operation);
}

void LanCatalogClient::requestChangesPage(
    const QSharedPointer<ChangesOperation>& operation)
{
    QUrl url = endpoint(operation->baseUrl, QStringLiteral("/catalog/changes"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("since"), QString::number(operation->cursor));
    query.addQueryItem(QStringLiteral("limit"), QString::number(operation->pageSize));
    url.setQuery(query);
    QNetworkRequest request(url);
    PinnedRequestPolicy::applyHeaders(request, operation->context);
    QNetworkReply* reply = m_network->get(request);
    m_replies.insert(reply);
    PinnedRequestPolicy::attachTlsGuard(
        reply, operation->context, this,
        [reply](const QString& message) {
            reply->setProperty("qtmusicTlsFailure", message);
        });
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, operation]() {
        m_replies.remove(reply);
        if (reply->property("qtmusicCatalogCancelled").toBool()) {
            reply->deleteLater();
            emit failed(operation->serverId, tr("Catalog request cancelled."));
            return;
        }
        const QString tlsFailure = reply->property("qtmusicTlsFailure").toString();
        if (!tlsFailure.isEmpty()
            || reply->error() != QNetworkReply::NoError)
        {
            emit failed(operation->serverId,
                        tlsFailure.isEmpty() ? reply->errorString() : tlsFailure);
            reply->deleteLater();
            return;
        }
        LanCatalogChangesPage page;
        QString error;
        if (!decodeChangesPage(reply->readAll(), &page, &error))
        {
            emit failed(operation->serverId, error);
            reply->deleteLater();
            return;
        }
        reply->deleteLater();
        if (page.fromRevision != operation->cursor
            || page.toRevision < page.fromRevision
            || page.currentRevision < page.toRevision
            || (page.hasMore && page.toRevision >= page.currentRevision)
            || (!page.hasMore && page.toRevision != page.currentRevision))
        {
            emit failed(operation->serverId,
                        QStringLiteral("远端增量 revision 边界无效"));
            return;
        }
        for (const RemoteCatalogChange& change : page.changes)
        {
            if (change.kind == RemoteCatalogChangeKind::Upsert
                && !entriesStayOnServer({change.entry}, operation->baseUrl))
            {
                emit failed(operation->serverId,
                            QStringLiteral("远端增量包含跨服务器媒体地址"));
                return;
            }
        }
        operation->changes.append(page.changes);
        if (page.hasMore)
        {
            if (page.toRevision <= operation->cursor)
            {
                emit failed(operation->serverId,
                            QStringLiteral("远端增量分页没有取得进展"));
                return;
            }
            operation->cursor = page.toRevision;
            requestChangesPage(operation);
            return;
        }
        operation->cursor = page.toRevision;
        RemoteCatalogRevision revision;
        revision.serverId = operation->serverId;
        revision.displayName = operation->displayName;
        revision.protocolVersion = m_protocolVersion;
        revision.baseRevision = operation->baseRevision;
        revision.targetRevision = operation->cursor;
        revision.changes = operation->changes;
        emit revisionReady(revision);
    });
}

bool LanCatalogClient::decodeSnapshotPage(
    const QByteArray& body,
    LanCatalogSnapshotPage* page,
    QString* errorMessage)
{
    if (!page)
    {
        return false;
    }
    QJsonObject payload;
    if (!decodeEnvelope(body, &payload, errorMessage)
        || !integerValue(payload, QStringLiteral("revision"), 0,
                         &page->revision, errorMessage)
        || !integerValue(payload, QStringLiteral("total"), 0,
                         &page->total, errorMessage)
        || !payload.value(QStringLiteral("list")).isArray())
    {
        if (errorMessage && errorMessage->isEmpty())
        {
            *errorMessage = QStringLiteral("远端快照列表无效");
        }
        return false;
    }
    page->entries.clear();
    for (const QJsonValue& value : payload.value(QStringLiteral("list")).toArray())
    {
        RemoteCatalogEntry entry;
        if (!value.isObject() || !decodeEntry(value.toObject(), &entry, errorMessage))
        {
            return false;
        }
        page->entries.append(entry);
    }
    return true;
}

bool LanCatalogClient::decodeChangesPage(
    const QByteArray& body,
    LanCatalogChangesPage* page,
    QString* errorMessage)
{
    if (!page)
    {
        return false;
    }
    QJsonObject payload;
    if (!decodeEnvelope(body, &payload, errorMessage)
        || !integerValue(payload, QStringLiteral("from_revision"), 0,
                         &page->fromRevision, errorMessage)
        || !integerValue(payload, QStringLiteral("to_revision"), 0,
                         &page->toRevision, errorMessage)
        || !integerValue(payload, QStringLiteral("current_revision"), 0,
                         &page->currentRevision, errorMessage)
        || !payload.value(QStringLiteral("has_more")).isBool()
        || !payload.value(QStringLiteral("changes")).isArray())
    {
        if (errorMessage && errorMessage->isEmpty())
        {
            *errorMessage = QStringLiteral("远端增量页面无效");
        }
        return false;
    }
    page->hasMore = payload.value(QStringLiteral("has_more")).toBool();
    page->changes.clear();
    qint64 previousRevision = page->fromRevision;
    qint64 previousSequence = -1;
    for (const QJsonValue& value : payload.value(QStringLiteral("changes")).toArray())
    {
        if (!value.isObject())
        {
            if (errorMessage)
            {
                *errorMessage = QStringLiteral("远端增量条目类型无效");
            }
            return false;
        }
        const QJsonObject object = value.toObject();
        qint64 changeRevision = 0;
        qint64 sequence = 0;
        if (!integerValue(object, QStringLiteral("revision"), 1,
                          &changeRevision, errorMessage)
            || !integerValue(object, QStringLiteral("sequence"), 0,
                             &sequence, errorMessage)
            || changeRevision <= page->fromRevision
            || changeRevision > page->toRevision
            || changeRevision < previousRevision
            || (changeRevision == previousRevision
                && sequence != previousSequence + 1)
            || (changeRevision != previousRevision
                && (changeRevision != previousRevision + 1 || sequence != 0)))
        {
            if (errorMessage && errorMessage->isEmpty())
            {
                *errorMessage = QStringLiteral("远端增量顺序无效");
            }
            return false;
        }
        previousSequence = sequence;
        previousRevision = changeRevision;

        RemoteCatalogChange change;
        change.mediaId = object.value(QStringLiteral("music_id")).toString().trimmed();
        change.versionTag = object.value(QStringLiteral("version_tag")).toString().trimmed();
        const QString kind = object.value(QStringLiteral("kind")).toString();
        if (kind == QStringLiteral("remove"))
        {
            change.kind = RemoteCatalogChangeKind::Remove;
        }
        else if (kind == QStringLiteral("upsert")
                 && object.value(QStringLiteral("music")).isObject())
        {
            change.kind = RemoteCatalogChangeKind::Upsert;
            if (!decodeEntry(object.value(QStringLiteral("music")).toObject(),
                             &change.entry, errorMessage))
            {
                return false;
            }
        }
        else
        {
            if (errorMessage)
            {
                *errorMessage = QStringLiteral("远端增量类型无效");
            }
            return false;
        }
        if (!change.isValid())
        {
            if (errorMessage)
            {
                *errorMessage = QStringLiteral("远端增量媒体身份不一致");
            }
            return false;
        }
        page->changes.append(change);
    }
    if (!page->changes.isEmpty()
        && previousRevision != page->toRevision)
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("远端增量页面未覆盖声明的末尾 revision");
        }
        return false;
    }
    if (page->changes.isEmpty()
        && page->toRevision != page->fromRevision)
    {
        if (errorMessage)
        {
            *errorMessage = QStringLiteral("空增量页面不能推进 revision");
        }
        return false;
    }
    return true;
}
