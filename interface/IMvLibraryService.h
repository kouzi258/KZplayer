#pragma once
#include <QList>
#include <QMetaObject>
#include <QString>
#include <QUrl>
#include <QtPlugin>
#include <functional>
class QObject;

struct MvVideo {
    QString mvId, audioAssetId, title;
    QUrl localUrl, webUrl;
    bool localAvailable = false;
    bool manualBinding = false;
    QUrl preferredUrl() const { return localAvailable ? localUrl : webUrl; }
};
struct MvAudio { QString assetId, title, artist; };

// GUI-thread host service. Disconnect observations and destroy callbacks before
// unloading a plugin that subscribes. Returned identities bind to LibraryCore assets.
class IMvLibraryService {
public:
    virtual ~IMvLibraryService() = default;
    virtual QList<MvVideo> videos(QString* error = nullptr) const = 0;
    virtual QList<MvAudio> audioChoices(QString* error = nullptr) const = 0;
    virtual bool saveBinding(const MvVideo&, QString* error = nullptr) = 0;
    virtual void requestScan() = 0;
    virtual QString videoDirectory() const = 0;
    virtual bool writable() const = 0;
    virtual QMetaObject::Connection observe(QObject*, std::function<void()>) = 0;
};
#define IMVLIBRARYSERVICE_IID "org.qtmusic.IMvLibraryService/1.0"
Q_DECLARE_INTERFACE(IMvLibraryService, IMVLIBRARYSERVICE_IID)
