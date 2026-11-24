#pragma once
#include "mobilelistmodel.h"
#include "library_core/librarytypes.h"
#include <QObject>
#include <QJsonObject>
#include <QTimer>

// A controller/projection only. PlaybackService is the sole queue and persistence owner.
class MobilePlayer final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool supported READ supported CONSTANT)
    Q_PROPERTY(QVariantMap state READ state NOTIFY changed)
    Q_PROPERTY(QAbstractItemModel* queue READ queue CONSTANT)
public:
    explicit MobilePlayer(QString dataRoot, QObject* parent = nullptr);
    ~MobilePlayer() override;
    bool supported() const;
    QVariantMap state() const;
    QAbstractItemModel* queue() { return &m_queue; }
    void setContext(const QString& serverId, const QString& userId);
    void playTracks(const QList<LibraryTrack>& tracks, bool append);
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void seek(qint64 position);
    Q_INVOKABLE void setVolume(int volume);
    Q_INVOKABLE void setMode(const QString& mode);
    Q_INVOKABLE void select(int index, const QString& id);
    Q_INVOKABLE void remove(int index, const QString& id);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void background();
    Q_INVOKABLE void savePreferences(const QVariantMap& preferences);
signals:
    void changed();
    void scopeChanged();
private:
    void send(QJsonObject command);
    void poll();
    QString m_dataRoot, m_scope, m_serverId, m_error;
    QVariantMap m_state;
    MobileListModel m_queue;
    QTimer m_poll;
};
