#include "playbackqueue.h"

void PlaybackQueue::clear()
{
    m_items.clear();
    m_currentIndex = -1;
}

void PlaybackQueue::setItems(const QVector<PlaybackQueueItem>& items, int currentIndex)
{
    m_items.clear();
    int adjustedIndex = -1;
    for (int i = 0; i < items.size(); ++i)
    {
        if (items.at(i).url.isEmpty())
        {
            continue;
        }
        if (i == currentIndex)
        {
            adjustedIndex = m_items.size();
        }
        m_items.append(items.at(i));
    }
    if (adjustedIndex < 0 && !m_items.isEmpty())
    {
        adjustedIndex = 0;
    }
    setCurrentIndex(adjustedIndex);
}

void PlaybackQueue::setCurrentIndex(int index)
{
    m_currentIndex = (index >= 0 && index < m_items.size()) ? index : -1;
}

int PlaybackQueue::currentIndex() const
{
    return m_currentIndex;
}

int PlaybackQueue::size() const
{
    return m_items.size();
}

bool PlaybackQueue::isEmpty() const
{
    return m_items.isEmpty();
}

bool PlaybackQueue::hasCurrent() const
{
    return currentItem() != nullptr;
}

QVector<PlaybackQueueItem> PlaybackQueue::items() const
{
    return m_items;
}

const PlaybackQueueItem* PlaybackQueue::currentItem() const
{
    return itemAt(m_currentIndex);
}

const PlaybackQueueItem* PlaybackQueue::itemAt(int index) const
{
    if (index < 0 || index >= m_items.size())
    {
        return nullptr;
    }
    return &m_items.at(index);
}
