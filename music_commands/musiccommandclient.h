#pragma once
#include "interface/IHostMusicCommands.h"
#include <QObject>
#include <QPointer>
#include <QSet>

class MusicCommandClient final : public QObject {
    Q_OBJECT
public:
    explicit MusicCommandClient(QObject* capabilityObject, QObject* parent = nullptr);
    ~MusicCommandClient() override;
    bool available() const;
    bool submitText(const QString& text);
    int pendingOperationCount() const { return m_pending.size(); }
    void cancel();
    void close();
signals:
    void feedback(const MusicCommandEvent& event);
    void inputRejected(const QString& message);
private:
    void drain();
    IHostMusicCommands* service() const;
    QPointer<QObject> m_capability;
    QMetaObject::Connection m_observation;
    quint64 m_cursor = 0;
    bool m_closed = false;
    bool m_draining = false;
    QSet<QString> m_pending;
};
