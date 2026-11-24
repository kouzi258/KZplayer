#include "mvlibrarybridge.h"
#include "librarycore.h"
#include "librarymvstore.h"
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QPointer>
#include <QThread>
#include <algorithm>

MvLibraryBridge::MvLibraryBridge(LibraryCore* library, const QString& applicationDirectory, QObject* parent)
    : QObject(parent), m_library(library), m_directory(QDir(applicationDirectory).filePath("MV_Video")), m_remote(new LanMvClient(this))
{
    connect(m_remote, &LanMvClient::changed, this, &MvLibraryBridge::refreshRemoteBindings);
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(400);
    m_periodic.setInterval(60000);
    connect(&m_debounce, &QTimer::timeout, this, &MvLibraryBridge::scan);
    connect(&m_periodic, &QTimer::timeout, this, &MvLibraryBridge::requestScan);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &MvLibraryBridge::requestScan);
    if (writable()) QDir().mkpath(m_directory);
    if (QFileInfo::exists(applicationDirectory)) m_watcher.addPath(applicationDirectory);
    reload();
    requestScan();
    m_periodic.start();
}
MvLibraryBridge::~MvLibraryBridge() {
    m_remote->cancel();
    if (m_worker) { m_worker->wait(); delete m_worker; }
}
bool MvLibraryBridge::writable() const { return m_library && m_library->isReady() && !m_library->isReadOnly(); }
QList<MvVideo> MvLibraryBridge::videos(QString* error) const { if (error) *error = m_error; return m_videos; }
QList<MvAudio> MvLibraryBridge::audioChoices(QString* error) const {
    return m_library ? LibraryMvStore(m_library->databasePath(), true).audioChoices(error) : QList<MvAudio>{};
}
bool MvLibraryBridge::saveBinding(const MvVideo& video, QString* error) {
    if (!writable()) { if (error) *error = QStringLiteral("资料库未就绪或为只读，无法保存绑定。"); return false; }
    auto local = video;
    if (m_remoteSources.contains(video.mvId)) {
        if (local.webUrl == m_remoteSources.value(video.mvId).streamUrl) local.webUrl.clear();
        if (local.mvId.startsWith(QStringLiteral("server:"))) local.mvId.clear();
    }
    if (!LibraryMvStore(m_library->databasePath()).saveBinding(local, error)) return false;
    reload();
    emit changed();
    return true;
}
QMetaObject::Connection MvLibraryBridge::observe(QObject* context, std::function<void()> callback) {
    if (!context || !callback || context->thread() != thread() || QThread::currentThread() != thread()) return {};
    return connect(this, &MvLibraryBridge::changed, context, std::move(callback), Qt::DirectConnection);
}
void MvLibraryBridge::reload() {
    m_error.clear();
    m_videos.clear(); m_remoteSources.clear();
    if (!m_library || !m_library->isReady()) return;
    LibraryMvStore store(m_library->databasePath(), true);
    m_videos = store.videos(&m_error);
    QHash<QString, QHash<QString, QString>> assets;
    for (const auto& source : m_remote->videos()) {
        if (!assets.contains(source.serverId)) assets.insert(source.serverId, store.remoteAudioAssetIds(source.serverId));
        const QString asset = assets.value(source.serverId).value(source.musicId);
        if (asset.isEmpty()) continue;
        auto found = std::find_if(m_videos.begin(), m_videos.end(), [&](const auto& video) { return video.audioAssetId == asset; });
        if (found == m_videos.end()) {
            MvVideo video; video.mvId = QStringLiteral("server:%1:%2").arg(source.serverId, source.mvId);
            video.audioAssetId = asset; video.title = source.title; video.webUrl = source.streamUrl;
            m_videos.append(video); m_remoteSources.insert(video.mvId, source);
        } else if (!m_remoteSources.contains(found->mvId)) {
            if (found->webUrl.isEmpty()) found->webUrl = source.streamUrl;
            if (found->webUrl == source.streamUrl) m_remoteSources.insert(found->mvId, source);
        }
    }
}
void MvLibraryBridge::setLanConnectionService(ILanConnectionService* service) { m_remote->setConnections(service); }
void MvLibraryBridge::refreshRemoteBindings() { reload(); emit changed(); }
bool MvLibraryBridge::serverVideo(const QString& mvId) const { return m_remoteSources.contains(mvId); }
void MvLibraryBridge::cancelVideoResolution(QObject* context) { m_remote->cancelPending(context); }
void MvLibraryBridge::resolveVideo(const QString& mvId, QObject* context, ResolveCallback callback) {
    if (!context || !callback) return;
    const auto found = std::find_if(m_videos.cbegin(), m_videos.cend(), [&](const auto& video) { return video.mvId == mvId; });
    if (found == m_videos.cend()) { callback({}, QStringLiteral("这首歌没有可用 MV。")); return; }
    m_remote->cancel();
    if (found->localUrl.isLocalFile() && QFileInfo(found->localUrl.toLocalFile()).isFile()) {
        callback(found->localUrl, {}); return;
    }
    if (m_remoteSources.contains(mvId)) { m_remote->resolve(m_remoteSources.value(mvId), context, std::move(callback)); return; }
    if (!found->webUrl.isEmpty()) { callback(found->webUrl, {}); return; }
    callback({}, QStringLiteral("本地 MV 已缺失，服务器也没有可用 MV。"));
}
void MvLibraryBridge::requestScan() { m_debounce.start(); m_remote->refresh(); }
void MvLibraryBridge::scan() {
    if (!writable()) { reload(); emit changed(); return; }
    if (m_worker) { m_rescan = true; return; }
    if (!QFileInfo::exists(m_directory) && !QDir().mkpath(m_directory)) {
        m_error = QStringLiteral("无法创建 MV_Video 目录，请检查软件目录写入权限。"); emit changed(); return;
    }
    const QString path = m_library->databasePath(), directory = m_directory;
    QPointer<MvLibraryBridge> guard(this);
    m_worker = QThread::create([path, directory, guard] {
        QString error;
        LibraryMvStore(path).scanDirectory(directory, &error);
        QStringList directories{QFileInfo(directory).absolutePath(), directory};
        QDirIterator iterator(directory, QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (iterator.hasNext()) directories.append(iterator.next());
        if (guard) QMetaObject::invokeMethod(guard, [guard, error, directories] {
            if (!guard) return;
            const auto old = guard->m_watcher.directories();
            if (!old.isEmpty()) guard->m_watcher.removePaths(old);
            guard->m_watcher.addPaths(directories);
            guard->reload();
            if (!error.isEmpty()) guard->m_error = error;
            emit guard->changed();
        }, Qt::QueuedConnection);
    });
    connect(m_worker, &QThread::finished, this, [this] {
        m_worker->deleteLater(); m_worker = nullptr;
        if (m_rescan) { m_rescan = false; requestScan(); }
    });
    m_worker->start();
}
