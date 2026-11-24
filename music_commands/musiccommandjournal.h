#pragma once
#include "interface/MusicCommandTypes.h"
class MusicCommandJournal {
public:
    void append(MusicCommandEvent event);
    MusicCommandFeedbackPage read(quint64 afterSequence, int limit) const;
    void clear();
private:
    QList<MusicCommandEvent> m_events;
    quint64 m_next = 1;
};
