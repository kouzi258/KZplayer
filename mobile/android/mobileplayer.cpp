#include "mobileplayer.h"
#include <QCoreApplication>
#include <QGuiApplication>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QUrl>
#include <utility>
#ifdef Q_OS_ANDROID
#include <QJniObject>
#include <QJniEnvironment>
#endif

namespace {
constexpr auto Bridge = "com/qtmusic/mobile/PlaybackBridge";
}
MobilePlayer::MobilePlayer(QString dataRoot, QObject* parent) : QObject(parent), m_dataRoot(std::move(dataRoot))
{
#ifdef Q_OS_ANDROID
    const auto context = QNativeInterface::QAndroidApplication::context();
    QJniObject::callStaticMethod<void>(Bridge, "attach", "(Landroid/content/Context;)V", context.object());
    QJniEnvironment env;
    if (env.checkAndClearExceptions(QJniEnvironment::OutputMode::Silent)) m_error = QStringLiteral("无法连接安卓播放服务");
#endif
    m_poll.setInterval(750);
    connect(&m_poll, &QTimer::timeout, this, &MobilePlayer::poll);
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (!supported()) return;
        if (state == Qt::ApplicationActive) { poll(); m_poll.start(); }
        else m_poll.stop();
    });
    if (supported()) m_poll.start();
}
MobilePlayer::~MobilePlayer()
{
    m_poll.stop();
#ifdef Q_OS_ANDROID
    QJniObject::callStaticMethod<void>(Bridge, "detach", "()V");
    QJniEnvironment env;
    env.checkAndClearExceptions(QJniEnvironment::OutputMode::Silent);
#endif
}
bool MobilePlayer::supported() const
{
#ifdef Q_OS_ANDROID
    return true;
#else
    return false;
#endif
}
QVariantMap MobilePlayer::state() const
{
    QVariantMap result{{"ready", false}, {"playing", false}, {"wantsPlay", false}, {"buffering", false},
        {"ended", false}, {"position", 0}, {"duration", 0}, {"buffered", 0}, {"volume", 20}, {"index", -1},
        {"mode", "sequence"}, {"quality", "auto"}, {"emergency", false}, {"current", QVariantMap{}},
        {"preferences", QVariantMap{{"rememberVolume", true}, {"startupVolume", 20}, {"restoreQueue", true}, {"restorePosition", true}, {"quality", "auto"}}},
        {"error", supported() ? QString() : QStringLiteral("桌面预览不包含安卓播放服务")}};
    for (auto it = m_state.cbegin(); it != m_state.cend(); ++it) result.insert(it.key(), it.value());
    if (!m_error.isEmpty()) result.insert("error", m_error);
    return result;
}
void MobilePlayer::setContext(const QString& serverId, const QString& userId)
{
    const QString scope = serverId.isEmpty() ? QString() : QString::fromLatin1(QCryptographicHash::hash(
        QJsonDocument(QJsonArray{serverId, userId}).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
    // An explicit empty context must also reach a service retained from an earlier Activity.
    if (!scope.isEmpty() && scope == m_scope) return;
    m_scope = scope;
    m_serverId = serverId;
    m_state.clear();
    m_queue.replace({});
    emit scopeChanged();
    send({{"action", "context"}, {"serverId", serverId}, {"dataRoot", m_dataRoot}});
    emit changed();
}
void MobilePlayer::playTracks(const QList<LibraryTrack>& tracks, bool append)
{
    if (!supported() || m_scope.isEmpty()) return;
    QJsonArray items;
    for (const auto& track : tracks) {
        if (items.size() >= 500) break;
        // Current migration handles trusted remote audio only; SAF/local paths are a later adapter.
        if (track.requestContextId != m_serverId || track.sourceUrl.scheme() != QStringLiteral("https")
            || !track.sourceUrl.path().startsWith(QStringLiteral("/media/stream/")) || !track.available) continue;
        const QString remote = track.sourceUrl.fileName();
        if (remote.isEmpty()) continue;
        items.append(QJsonObject{{"id", track.assetId}, {"remoteId", remote}, {"title", track.title.left(128)},
            {"artist", track.artist.left(128)}, {"album", track.album.left(128)}, {"duration", track.durationMs}});
        if (QJsonDocument(items).toJson(QJsonDocument::Compact).size() > 220 * 1024) { items.removeLast(); break; }
    }
    if (items.isEmpty()) {
        m_error = QStringLiteral("没有可播放的服务器音频，请先连接并刷新曲库"); emit changed(); return;
    }
    send({{"action", append ? "append" : "replace"}, {"items", items}, {"index", 0}});
}
void MobilePlayer::send(QJsonObject command)
{
    if (!supported()) return;
    command.insert("scope", m_scope);
    m_error.clear();
#ifdef Q_OS_ANDROID
    const auto json = QJniObject::fromString(QString::fromUtf8(QJsonDocument(command).toJson(QJsonDocument::Compact)));
    QJniObject::callStaticMethod<void>(Bridge, "command", "(Ljava/lang/String;)V", json.object<jstring>());
    QJniEnvironment env;
    if (env.checkAndClearExceptions(QJniEnvironment::OutputMode::Silent)) m_error = QStringLiteral("安卓播放指令未能发送，请重试");
#endif
    emit changed();
}
void MobilePlayer::poll()
{
#ifdef Q_OS_ANDROID
    const auto value = QJniObject::callStaticObjectMethod(Bridge, "snapshot", "()Ljava/lang/String;");
    QJniEnvironment env;
    if (env.checkAndClearExceptions(QJniEnvironment::OutputMode::Silent) || !value.isValid()) return;
    const auto document = QJsonDocument::fromJson(value.toString().toUtf8());
    if (!document.isObject()) return;
    const auto object = document.object();
    if (!object.contains("scope") && !object.value("error").toString().isEmpty()) {
        if (m_error == object.value("error").toString()) return;
        m_error = object.value("error").toString();
        emit changed();
        return;
    }
    if (object.value("scope").toString() != m_scope) return;
    const auto projection = object.toVariantMap();
    if (m_state == projection) return;
    m_error.clear();
    m_state = projection;
    QList<QVariantMap> rows;
    for (const auto& row : object.value("queue").toArray()) rows.append(row.toObject().toVariantMap());
    m_queue.replace(std::move(rows));
    emit changed();
#endif
}
void MobilePlayer::toggle() { send({{"action", "toggle"}}); }
void MobilePlayer::pause() { send({{"action", "pause"}}); }
void MobilePlayer::next() { send({{"action", "next"}}); }
void MobilePlayer::previous() { send({{"action", "previous"}}); }
void MobilePlayer::seek(qint64 position) { send({{"action", "seek"}, {"position", qMax<qint64>(0, position)}}); }
void MobilePlayer::setVolume(int volume) { send({{"action", "volume"}, {"volume", qBound(0, volume, 100)}}); }
void MobilePlayer::setMode(const QString& mode) { send({{"action", "mode"}, {"mode", mode}}); }
void MobilePlayer::select(int index, const QString& id) { send({{"action", "select"}, {"index", index}, {"id", id}}); }
void MobilePlayer::remove(int index, const QString& id) { send({{"action", "remove"}, {"index", index}, {"id", id}}); }
void MobilePlayer::clear() { send({{"action", "clear"}}); }
void MobilePlayer::background()
{
#ifdef Q_OS_ANDROID
    QJniObject::callStaticMethod<void>(Bridge, "background", "()V");
    QJniEnvironment env;
    env.checkAndClearExceptions(QJniEnvironment::OutputMode::Silent);
#endif
}
void MobilePlayer::savePreferences(const QVariantMap& preferences)
{
    send({{"action", "preferences"}, {"preferences", QJsonObject::fromVariantMap(preferences)}});
}
