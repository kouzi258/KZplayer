#pragma once
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QMetaType>

struct MusicCommandRequest {
    int protocolVersion = 1;
    QString requestId;
    QString turnId;
    QString command;
    QJsonObject arguments;
    qint64 expectedControlRevision = -1;
};
struct MusicCommandEvent {
    quint64 sequence = 0;
    QString requestId;
    QString turnId;
    QString phase;
    QString outcome;
    QString code;
    QJsonObject data;
};
struct MusicCommandFeedbackPage {
    QList<MusicCommandEvent> events;
    quint64 nextSequence = 0;
    bool gap = false;
};
Q_DECLARE_METATYPE(MusicCommandEvent)
