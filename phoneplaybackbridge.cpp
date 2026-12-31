#include "phoneplaybackbridge.h"
#include "musiclist.h"
#include "library_core/audioformats.h"
#include "playbackcoordinator.h"
#include "playbackqueuemapper.h"
#include <QCryptographicHash>
#include <QFileInfo>
#include <QJsonArray>
#include <utility>

namespace {
QString handle(const QUrl& url)
{
    if (!url.isLocalFile() || !url.host().isEmpty()) return {};
    return QString::fromLatin1(QCryptographicHash::hash(url.toEncoded(),QCryptographicHash::Sha256).toHex());
}
}

// All calls are made on the host thread. Cache only identities and positions,
// never open files, authorization decisions or file metadata.
void PhonePlaybackBridge::ensureCatalog(qsizetype required, const QString& stopAtId)
{
    const auto revision = m_songs.catalogRevision();
    if (revision != m_indexedRevision) {
        m_position.clear();
        m_local.clear();
        m_nextSourceRow = 0;
        m_indexedRevision = revision;
    }
    if (!stopAtId.isEmpty() && m_position.contains(stopAtId)) return;
    // Extend the prefix once. Opening the phone's first page does not have
    // to hash a whole library, and a saved handle may arrive before any page.
    while (m_nextSourceRow < m_songs.size() && m_local.size() < required) {
        const auto row = m_nextSourceRow++;
        const auto id = handle(m_songs.at(row).getMusicUrl());
        if (id.isEmpty()) continue;
        // Preserve the original queue order and last-match selection for duplicate URLs.
        m_position.insert(id, int(m_local.size()));
        m_local.append({row, id});
        if (id == stopAtId) break;
    }
}

QString PhonePlaybackBridge::localAudioPath(const QString& id)
{
    if (id.size() != 64) return {};
    ensureCatalog(m_songs.size(), id);
    const int position = m_position.value(id, -1);
    if (position < 0) return {};
    const auto& song = m_songs.at(m_local.at(position).sourceRow);
    const QFileInfo file(song.getMusicUrl().toLocalFile());
    if (!file.isFile() || !file.isReadable() || file.isSymLink()
        || !AudioFormats::supports(file)) return {};
    return file.absoluteFilePath();
}

QJsonObject PhonePlaybackBridge::dispatch(const QJsonObject& request)
{
    const QString op = request.value("op").toString();
    const QString id = request.value("id").toString();
    const int value = request.value("value").toInt(-1);
    const auto error = [](const QString& reason) { return QJsonObject{{"error",reason}}; };
    if (op == "list") {
        constexpr int pageSize = 80;
        const auto requested = qBound(0, request.value("offset").toInt(), int(m_songs.size()));
        // One extra local song answers "more" even across remote-only gaps.
        ensureCatalog(qsizetype(requested) + pageSize + 1);
        const int offset = qMin(requested, int(m_local.size()));
        const int end = offset + qMin(pageSize, int(m_local.size()) - offset);
        QJsonArray rows;
        for (int i = offset; i < end; ++i) {
            const auto& entry = m_local.at(i);
            const auto& song = m_songs.at(entry.sourceRow);
            rows.append(QJsonObject{{"id",entry.handle},{"title",song.getMusicName().left(200)},
                {"artist",song.getMusicSinger().left(140)},{"album",song.getMusicAlbum().left(140)},
                {"duration",song.getMusicDuration()}});
        }
        return {{"tracks",rows},{"more",end < m_local.size()}};
    }
    if (!m_player) return error("not_ready");
    if (op == "select" || op == "transfer") {
        ensureCatalog(m_songs.size());
        const int index = m_position.value(id, -1);
        if (index < 0) return error("missing");
        if (op == "transfer" && value < 0) return error("invalid");
        QVector<PlaybackQueueItem> queue;
        queue.reserve(m_local.size());
        for (const auto& entry : std::as_const(m_local))
            queue.append(PlaybackQueueMapper::fromMusic(m_songs.at(entry.sourceRow)));
        if (op == "transfer") {
            m_player->restoreQueue(queue,index,value);
            m_player->play();
        } else m_player->replaceQueue(queue,index);
    } else if (op == "take") {
        if (id.isEmpty() || handle(m_player->snapshot().currentItem.url) != id) return error("changed");
        m_player->pause();
    } else if (op == "play") m_player->play();
    else if (op == "pause") m_player->pause();
    else if (op == "next") m_player->next();
    else if (op == "prev") m_player->previous();
    else if (op == "mode") m_player->cyclePlaybackMode();
    else if (op == "mute" && (value == 0 || value == 1)) m_player->setMuted(value == 1);
    else if (op == "volume" && value >= 0 && value <= 100) {
        m_player->setVolume(value);
        if (value) m_player->setMuted(false);
    } else if (op == "seek" && value >= 0 && value <= m_player->snapshot().durationMs) m_player->seekTo(value);
    else if (op != "state") return error("invalid");
    const auto s = m_player->snapshot();
    return {{"id",handle(s.currentItem.url)},{"title",s.currentItem.title.left(200)},
        {"artist",s.currentItem.artist.left(140)},{"playing",m_player->isPlaybackRequested()},
        {"position",s.positionMs},{"duration",s.durationMs},{"volume",s.muted ? 0 : s.volume},{"muted",s.muted},
        {"mode",s.mode == PlaybackMode::Random ? "shuffle" : s.mode == PlaybackMode::RepeatOne ? "repeat" : "loop"}};
}
