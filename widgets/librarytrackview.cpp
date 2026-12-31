#include "librarytrackview.h"

#include "listitembox.h"
#include <QAbstractListModel>
#include <QPainter>
#include <QScrollBar>
#include <QStyledItemDelegate>

namespace {
constexpr int rowHeight = ListItemBox::RowHeight;

// The playback projection is replaced even if only non-visual metadata changed.
bool samePresentation(const Music& a, const Music& b)
{
    return a.getMusicName() == b.getMusicName()
        && a.getMusicSinger() == b.getMusicSinger()
        && a.getMusicAlbum() == b.getMusicAlbum()
        && a.getMusicDuration() == b.getMusicDuration()
        && a.getIsLike() == b.getIsLike()
        && a.getMusicUrl().isLocalFile() == b.getMusicUrl().isLocalFile()
        && a.getDownloadUrl() == b.getDownloadUrl()
        && a.hasLocalSource() == b.hasLocalSource()
        && a.hasServerSource() == b.hasServerSource()
        && a.isDownloadComplete() == b.isDownloadComplete()
        && a.getFavoriteSyncState() == b.getFavoriteSyncState();
}
}

class LibraryTrackModel final : public QAbstractListModel
{
public:
    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex& parent = {}) const override
    {
        return parent.isValid() ? 0 : int(m_tracks.size());
    }

    QVariant data(const QModelIndex& index, int role) const override
    {
        if (!index.isValid() || index.row() >= rowCount()) return {};
        const auto& track = at(index.row());
        switch (role) {
        case Qt::UserRole: return track.getMusicId();
        case Qt::DisplayRole: return track.getMusicName();
        case Qt::AccessibleTextRole:
            return track.getMusicName() + QStringLiteral(" · ") + track.getMusicSinger();
        default: return {};
        }
    }

    const Music& at(int row) const { return m_tracks.at(row); }
    int position(const QString& id) const { return m_byId.value(id, -1); }
    PageType type() const { return m_type; }
    bool hasMv(const QString& id) const { return m_mvAssets.contains(id); }
    bool favoritePending(const QString& id) const { return m_pending.contains(id); }

    void setFavoritePending(const QString& id, bool pending)
    {
        if (pending == m_pending.contains(id)) return;
        if (pending) m_pending.insert(id);
        else m_pending.remove(id);
        const int row = position(id);
        if (row >= 0) emit dataChanged(index(row), index(row));
    }

    void updateFavorite(const QString& id, bool liked)
    {
        const int row = position(id);
        if (row < 0 || at(row).getIsLike() == liked) return;
        if (m_type == LIKE_PAGE && !liked) {
            beginRemoveRows({}, row, row);
            m_tracks.removeAt(row);
            m_byId.remove(id);
            indexRowsFrom(row);
            endRemoveRows();
            // The following editors show their 1-based position in the list.
            const bool resized = ListItemBox::numberColumnWidth(rowCount())
                != ListItemBox::numberColumnWidth(rowCount() + 1);
            const int first = resized ? 0 : row;
            if (first < rowCount()) emit dataChanged(index(first), index(rowCount() - 1));
            return;
        }
        m_tracks[row].setIsLike(liked);
        emit dataChanged(index(row), index(row));
    }

    void replace(QVector<Music> tracks, PageType type, const QSet<QString>& mvAssets)
    {
        bool sameOrder = tracks.size() == m_tracks.size();
        int first = rowCount();
        int last = -1;
        for (int i = 0; sameOrder && i < rowCount(); ++i) {
            const auto& next = tracks.at(i);
            const auto id = next.getMusicId();
            sameOrder = id == at(i).getMusicId();
            if (type != m_type || hasMv(id) != mvAssets.contains(id)
                || !samePresentation(at(i), next)) {
                first = qMin(first, i);
                last = i;
            }
        }
        if (!sameOrder) beginResetModel();
        m_type = type;
        m_mvAssets = mvAssets;
        m_tracks = std::move(tracks);
        if (!sameOrder) {
            m_byId.clear();
            m_byId.reserve(rowCount());
            indexRowsFrom(0);
            endResetModel();
        } else if (last >= first) {
            emit dataChanged(index(first), index(last));
        }
    }

private:
    void indexRowsFrom(int first)
    {
        // Walk backwards so the first occurrence wins, just as in MusicList.
        for (int i = rowCount() - 1; i >= first; --i) {
            const auto id = at(i).getMusicId();
            if (m_byId.value(id, first) >= first) m_byId.insert(id, i);
        }
    }

    QVector<Music> m_tracks;
    QHash<QString, int> m_byId;
    PageType m_type = LOCAL_PAGE;
    QSet<QString> m_mvAssets;
    QSet<QString> m_pending;
};

namespace {
class TrackDelegate final : public QStyledItemDelegate
{
public:
    TrackDelegate(CommonPage* page, QObject* parent) : QStyledItemDelegate(parent), m_page(page) {}

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override
    {
        return {0, rowHeight};
    }

    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        // Qt paints the selection and focus. ListItemBox presents the columns.
        option->text.clear();
    }

    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem&, const QModelIndex&) const override
    {
        if (!m_spare.isEmpty()) return m_spare.takeLast();

        auto* box = new ListItemBox(parent);
        auto* page = m_page;
        connect(box, &ListItemBox::setIsLike, page, [page, box](bool liked) {
            emit page->updataLikeMusic(liked, box->musicId());
        });
        connect(box, &ListItemBox::mvRequested, page, [page, box] {
            emit page->mvRequested(box->musicId());
        });
        connect(box, &ListItemBox::downloadRequested, page, [page, box](const QUrl& url) {
            emit page->downloadRequested(url, box->musicId());
        });
        connect(box, &ListItemBox::addToPlaylistRequested, page, [page, box] {
            emit page->addToPlaylistRequested(box->musicId());
        });
        connect(box, &ListItemBox::keepFavoriteOnDeviceRequested, page, [page, box] {
            emit page->keepFavoriteOnDeviceRequested(box->musicId());
        });
        connect(box, &ListItemBox::hideFavoriteOnDeviceRequested, page, [page, box] {
            emit page->hideFavoriteOnDeviceRequested(box->musicId());
        });
        return box;
    }

    void destroyEditor(QWidget* editor, const QModelIndex&) const override
    {
        editor->hide();
        m_spare.append(editor);
    }

    void setEditorData(QWidget* editor, const QModelIndex& index) const override
    {
        if (!index.isValid()) return;
        const auto* model = static_cast<const LibraryTrackModel*>(index.model());
        const auto& music = model->at(index.row());
        auto* box = static_cast<ListItemBox*>(editor);
        box->setMusicId(music.getMusicId());
        box->setTrackDetails(index.row() + 1, music.getMusicDuration(), model->rowCount());
        box->setMusicName(music.getMusicName());
        box->setMusicSinger(music.getMusicSinger());
        box->setMusicAlbum(music.getMusicAlbum());
        box->setLikeMusic(music.getIsLike());
        box->setFavoritePending(model->favoritePending(music.getMusicId()));
        box->setShowMvButton(model->hasMv(music.getMusicId()));
        const PageType type = model->type();
        box->setShowDownloadBtn(type == ONLINE_PAGE);
        box->setDownloadUrl(type == ONLINE_PAGE ? QUrl(music.getDownloadUrl()) : QUrl());
        if (type == LIKE_PAGE) {
            box->setFavoritePresentation(music.getIsLike(), music.hasLocalSource(), music.hasServerSource(),
                                         music.isDownloadComplete(), music.getFavoriteSyncState());
        } else {
            box->setShowLogoLabel(type == HISTORY_PAGE);
            if (type == HISTORY_PAGE) box->setSourceTag(!music.getMusicUrl().isLocalFile());
        }
    }

    void setModelData(QWidget*, QAbstractItemModel*, const QModelIndex&) const override {}
    void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option,
                              const QModelIndex&) const override
    {
        editor->setGeometry(option.rect);
    }

private:
    CommonPage* m_page;
    mutable QList<QWidget*> m_spare;
};
}

LibraryTrackView::LibraryTrackView(CommonPage* page)
    : QListView(page), m_tracks(new LibraryTrackModel(this))
{
    setObjectName(QStringLiteral("libraryMusicList"));
    setModel(m_tracks);
    setItemDelegate(new TrackDelegate(page, this));
    setUniformItemSizes(true);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFrameShape(QFrame::NoFrame);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setResizeMode(QListView::Adjust);
}

int LibraryTrackView::count() const { return m_tracks->rowCount(); }

void LibraryTrackView::updateFavorite(const QString& id, bool liked)
{
    m_tracks->updateFavorite(id, liked);
}

void LibraryTrackView::setFavoritePending(const QString& id, bool pending)
{
    m_tracks->setFavoritePending(id, pending);
}

QString LibraryTrackView::musicIdAt(int row) const
{
    return row < 0 || row >= count() ? QString() : m_tracks->at(row).getMusicId();
}

MusicList LibraryTrackView::visibleTracks() const
{
    MusicList tracks;
    for (int i = 0; i < count(); ++i) tracks.append(m_tracks->at(i));
    return tracks;
}

void LibraryTrackView::setTracks(QVector<Music> tracks, PageType type,
                                 const QSet<QString>& mvAssets)
{
    const auto current = currentIndex();
    const int top = verticalScrollBar()->value();
    const auto anchor = musicIdAt(top / rowHeight);
    const auto selected = musicIdAt(current.row());
    m_tracks->replace(std::move(tracks), type, mvAssets);
    if (current.isValid() && !currentIndex().isValid()) {
        const int row = m_tracks->position(selected);
        if (row >= 0) setCurrentIndex(m_tracks->index(row));
    }
    if (top > 0 && count()) {
        const int row = m_tracks->position(anchor);
        verticalScrollBar()->setValue(row < 0 ? top : row * rowHeight + top % rowHeight);
    }
}

void LibraryTrackView::paintEvent(QPaintEvent* event)
{
    const int offset = verticalScrollBar()->value();
    const int first = offset / rowHeight;
    const int end = qMin(count(), (offset + viewport()->height() + rowHeight - 1) / rowHeight);
    for (auto it = m_open.begin(); it != m_open.end();) {
        if (!it->isValid() || it->row() < first || it->row() >= end) {
            if (it->isValid()) closePersistentEditor(*it);
            it = m_open.erase(it);
        } else {
            ++it;
        }
    }
    for (int row = first; row < end; ++row) {
        const auto index = m_tracks->index(row);
        if (!isPersistentEditorOpen(index)) {
            openPersistentEditor(index);
            m_open.append(index);
        }
    }
    QListView::paintEvent(event);
}
