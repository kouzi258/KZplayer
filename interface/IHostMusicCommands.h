#pragma once
#include "MusicCommandTypes.h"
#include <QJsonArray>
#include <QMetaObject>
#include <QtPlugin>
#include <functional>

class QObject;
// GUI-thread interface. owner is a live caller QObject, never model input.
// Close an owner before unloading its plugin. A closed owner cannot reopen.
class IHostMusicCommands {
public:
    virtual ~IHostMusicCommands() = default;
    virtual QJsonArray commandCatalog() const = 0;
    virtual bool submit(QObject* owner, const MusicCommandRequest& request,
                        QString* admissionError = nullptr) = 0;
    virtual MusicCommandFeedbackPage readFeedback(QObject* owner,
        quint64 afterSequence, int limit = 100) const = 0;
    virtual QMetaObject::Connection observeFeedback(QObject* owner,
        std::function<void()> ready) = 0;
    virtual void cancelOwner(QObject* owner) = 0;
    virtual void closeOwner(QObject* owner) = 0;
};
#define IHOSTMUSICCOMMANDS_IID "com.qtmusic.IHostMusicCommands/1.0"
Q_DECLARE_INTERFACE(IHostMusicCommands, IHOSTMUSICCOMMANDS_IID)
