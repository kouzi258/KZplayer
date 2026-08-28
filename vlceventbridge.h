#ifndef VLCEVENTBRIDGE_H
#define VLCEVENTBRIDGE_H

#include "vlceventmailbox.h"

#include <QObject>
#include <QVector>

typedef struct libvlc_event_t libvlc_event_t;
typedef struct libvlc_event_manager_t libvlc_event_manager_t;
typedef struct libvlc_media_player_t libvlc_media_player_t;

class VlcEventBridge final : public QObject
{
    Q_OBJECT

public:
    VlcEventBridge(libvlc_media_player_t* player,
                   quint64 sessionId,
                   quint64 generation,
                   QObject* parent = nullptr);
    ~VlcEventBridge() override;

    bool attach();
    void detach();
    bool isAttached() const;

signals:
    void snapshotReady(const VlcEventSnapshot& snapshot);

private slots:
    void drain();

private:
    static void eventCallback(const libvlc_event_t* event,
                              void* opaque);
    void recordEvent(const libvlc_event_t* event);
    void scheduleDrain();

    libvlc_media_player_t* m_player;
    libvlc_event_manager_t* m_eventManager = nullptr;
    quint64 m_sessionId;
    quint64 m_generation;
    VlcEventMailbox m_mailbox;
    QVector<int> m_attachedEvents;
};

#endif // VLCEVENTBRIDGE_H
