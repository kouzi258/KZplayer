#include "musiccommandjournal.h"
void MusicCommandJournal::append(MusicCommandEvent event)
{
    event.sequence = m_next++;
    m_events.append(std::move(event));
    while (m_events.size() > 1000) m_events.removeFirst();
}
MusicCommandFeedbackPage MusicCommandJournal::read(quint64 after, int limit) const
{
    MusicCommandFeedbackPage page;
    page.nextSequence = after;
    if (m_events.isEmpty()) return page;
    page.gap = after < m_events.first().sequence - 1 || after >= m_next;
    if (after >= m_next) after = 0;
    for (const auto& event : m_events) {
        if (event.sequence <= after) continue;
        page.events.append(event);
        page.nextSequence = event.sequence;
        if (page.events.size() >= qBound(1, limit, 100)) break;
    }
    return page;
}
void MusicCommandJournal::clear() { m_events.clear(); }
