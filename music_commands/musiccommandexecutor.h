#pragma once
#include "interface/MusicCommandTypes.h"
#include <QObject>
#include <functional>

// Host-owned executor. Destroying operation cancels outstanding observation or
// network work, but never rolls back an already submitted playback/write.
class MusicCommandExecutor : public QObject
{
    Q_OBJECT
  public:
    using Completion = std::function<void(QString outcome, QString code, QJsonObject data)>;
    using QObject::QObject;
    virtual QString contextKey() const = 0;
    virtual qint64 controlRevision() const = 0;
    virtual void execute(QObject *owner, QObject *operation, const MusicCommandRequest &,
                         Completion) = 0;
    virtual void releaseOwner(QObject *)
    {
    }
  signals:
    void contextInvalidated();
};
