#include "mvlibrarybridge.h"
#include "librarycore.h"
#include "librarymvstore.h"
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QPointer>
#include <QThread>

MvLibraryBridge::MvLibraryBridge(LibraryCore* library, const QString& applicationDirectory, QObject* parent)
    : QObject(parent), m_library(library), m_directory(QDir(applicationDirectory).filePath("MV_Video"))
{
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
    if (m_worker) { m_worker->wait(); delete m_worker; }
}
bool MvLibraryBridge::writable() const { return m_library && m_library->isReady() && !m_library->isReadOnly(); }
QList<MvVideo> MvLibraryBridge::videos(QString* error) const { if (error) *error = m_error; return m_videos; }
QList<MvAudio> MvLibraryBridge::audioChoices(QString* error) const {
    return m_library ? LibraryMvStore(m_library->databasePath(), true).audioChoices(error) : QList<MvAudio>{};
}
bool MvLibraryBridge::saveBinding(const MvVideo& video, QString* error) {
    if (!writable()) { if (error) *error = QStringLiteral("资料库未就绪或为只读，无法保存绑定。"); return false; }
    if (!LibraryMvStore(m_library->databasePath()).saveBinding(video, error)) return false;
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
    if (m_library && m_library->isReady()) m_videos = LibraryMvStore(m_library->databasePath(), true).videos(&m_error);
}
void MvLibraryBridge::requestScan() { m_debounce.start(); }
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
