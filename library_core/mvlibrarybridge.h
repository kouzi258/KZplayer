#pragma once
#include "interface/IMvLibraryService.h"
#include "lan_connection/lanmvclient.h"
#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>
class LibraryCore;
class QThread;

class MvLibraryBridge final : public QObject, public IMvLibraryService {
    Q_OBJECT
    Q_INTERFACES(IMvLibraryService)
public:
    MvLibraryBridge(LibraryCore*, const QString& applicationDirectory, QObject* parent = nullptr);
    ~MvLibraryBridge() override;
    QList<MvVideo> videos(QString* error = nullptr) const override;
    QList<MvAudio> audioChoices(QString* error = nullptr) const override;
    bool saveBinding(const MvVideo&, QString* error = nullptr) override;
    void requestScan() override;
    QString videoDirectory() const override { return m_directory; }
    bool writable() const override;
    QMetaObject::Connection observe(QObject*, std::function<void()>) override;
    void resolveVideo(const QString&, QObject*, ResolveCallback) override;
    void cancelVideoResolution(QObject* context) override;
    bool serverVideo(const QString& mvId) const override;
    void setLanConnectionService(ILanConnectionService* service);
    void refreshRemoteBindings();
signals:
    void changed();
private:
    void scan();
    void reload();
    LibraryCore* m_library;
    QString m_directory, m_error;
    QList<MvVideo> m_videos;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce, m_periodic;
    QThread* m_worker = nullptr;
    bool m_rescan = false;
    LanMvClient* m_remote;
    QHash<QString, ServerMvVideo> m_remoteSources;
};
