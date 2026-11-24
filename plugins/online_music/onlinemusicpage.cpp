#include "widgets/pageinsets.h"
#include "onlinemusicpage.h"
#include "accountpanel.h"
#include "themediconbutton.h"
#include "widgets/pagetransitioncontroller.h"

#include <QAbstractItemView>
#include <QHeaderView>
#include <QMenu>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QToolButton>
#include <QVBoxLayout>
#include <QResizeEvent>
#include <QScrollBar>
#include <algorithm>

OnlineMusicPage::OnlineMusicPage(
    QWidget* parent)
    : QWidget(parent)
    , m_title(new QLabel(tr("音乐馆"), this))
    , m_status(new QLabel(this))
    , m_search(new QLineEdit(this))
    , m_searchButton(new QPushButton(tr("搜索"), this))
    , m_refreshButton(new QPushButton(tr("刷新"), this))
    , m_playAllButton(new QPushButton(tr("播放全部"), this))
    , m_table(new QTableWidget(this))
    , m_rootLayout(new QVBoxLayout(this))
{
    setObjectName(QStringLiteral("onlineMusicPage"));
    setProperty("pluginPage", true);
    setProperty("surfaceRole", QStringLiteral("page"));

    m_rootLayout->setContentsMargins(30, 26, 30, 24);
    m_rootLayout->setSpacing(14);
    PageInsets::apply(this);

    m_title->setObjectName(
        QStringLiteral("onlineMusicTitle"));
    m_title->setProperty(
        "textRole",
        QStringLiteral("title"));
    m_search->setPlaceholderText(
        tr("搜索在线歌曲、歌手或专辑"));
    m_search->setClearButtonEnabled(true);
    m_search->setMinimumWidth(0);
    m_searchButton->setProperty("quietAction", true);
    m_playAllButton->setProperty("primary", true);

    auto* header = new QHBoxLayout;
    header->setSpacing(10);
    header->addWidget(m_title);
    header->addStretch();
    header->addWidget(m_refreshButton);
    header->addWidget(m_playAllButton);
    m_rootLayout->addLayout(header);
    auto* searchRow = new QHBoxLayout;
    searchRow->setSpacing(10);
    searchRow->addWidget(m_search, 1);
    searchRow->addWidget(m_searchButton);
    m_rootLayout->addLayout(searchRow);

    m_status->setProperty(
        "textRole",
        QStringLiteral("secondary"));
    m_rootLayout->addWidget(m_status);

    m_table->setColumnCount(10);
    m_table->setObjectName(QStringLiteral("onlineMusicTable"));
    m_table->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_table->setTextElideMode(Qt::ElideRight);
    m_table->setHorizontalHeaderLabels({
        tr("歌曲"),
        tr("歌手"),
        tr("专辑"),
        tr("音质"),
        tr("来源"),
        tr("同步"),
        QString(),
        QString(),
        QString(), tr("MV")});
    m_table->horizontalHeader()
        ->setSectionResizeMode(
            0,
            QHeaderView::Stretch);
    m_table->horizontalHeader()
        ->setSectionResizeMode(
            1,
            QHeaderView::ResizeToContents);
    m_table->horizontalHeader()
        ->setSectionResizeMode(
            2,
            QHeaderView::ResizeToContents);
    m_table->horizontalHeader()
        ->setSectionResizeMode(
            3,
            QHeaderView::ResizeToContents);
    m_table->horizontalHeader()
        ->setSectionResizeMode(
            4,
            QHeaderView::ResizeToContents);
    m_table->horizontalHeader()
        ->setSectionResizeMode(
            5,
            QHeaderView::ResizeToContents);
    m_table->horizontalHeader()
        ->setSectionResizeMode(
            6,
            QHeaderView::Fixed);
    m_table->horizontalHeader()
        ->setSectionResizeMode(
            7,
            QHeaderView::Fixed);
    m_table->horizontalHeader()
        ->setSectionResizeMode(
            8,
            QHeaderView::Fixed);
    m_table->setColumnWidth(6, 48);
    m_table->setColumnWidth(7, 48);
    m_table->setColumnWidth(8, 48);
    m_table->horizontalHeader()->setSectionResizeMode(9, QHeaderView::Fixed);
    m_table->setColumnWidth(9, 48); m_table->setColumnHidden(9, true);
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(
        QAbstractItemView::SelectRows);
    m_table->setSelectionMode(
        QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(
        QAbstractItemView::NoEditTriggers);
    m_table->setShowGrid(false);
    m_table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_table->verticalHeader()->setDefaultSectionSize(54);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    m_rootLayout->addWidget(m_table, 1);

    connect(m_table, &QWidget::customContextMenuRequested,
            this, [this](const QPoint& position) {
        const int row = m_table->rowAt(position.y());
        if (row < 0 || row >= m_tracks.size()
            || !m_favoriteIds.contains(m_tracks.at(row).mediaId)) return;
        QMenu menu(m_table);
        QAction* keep = menu.addAction(tr("仅保留在此设备"));
        QAction* hide = menu.addAction(tr("在此设备隐藏"));
        QAction* selected = menu.exec(m_table->viewport()->mapToGlobal(position));
        if (selected == keep) emit keepFavoriteOnDeviceRequested(m_tracks.at(row));
        else if (selected == hide) emit hideFavoriteOnDeviceRequested(m_tracks.at(row));
    });

    connect(
        m_search,
        &QLineEdit::returnPressed,
        this,
        [this]() {
        emit searchRequested(
            m_search->text().trimmed());
    });
    connect(
        m_searchButton,
        &QPushButton::clicked,
        this,
        [this]() {
        emit searchRequested(
            m_search->text().trimmed());
    });
    connect(
        m_refreshButton,
        &QPushButton::clicked,
        this,
        &OnlineMusicPage::refreshRequested);
    connect(
        m_playAllButton,
        &QPushButton::clicked,
        this,
        [this]() {
        if (!m_tracks.isEmpty())
        {
            emit playRequested(m_tracks, 0);
        }
    });
    connect(
        m_table,
        &QTableWidget::cellDoubleClicked,
        this,
        [this](int row, int) {
        playRow(row);
    });

    setLoading(tr("正在加载在线音乐…"));
    PageTransitionController::watch(this);
}

void OnlineMusicPage::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    updateColumns();
}

void OnlineMusicPage::updateColumns()
{
    const int available = width() - 60;
    auto* header = m_table->horizontalHeader();
    header->setSectionResizeMode(1, QHeaderView::Fixed);
    header->setSectionResizeMode(2, QHeaderView::Fixed);
    m_table->setColumnWidth(1, available < 850 ? 130 : 170);
    m_table->setColumnWidth(2, 160);
    m_table->setColumnHidden(2, available < 850);
    m_table->setColumnHidden(3, available < 950);
    m_table->setColumnHidden(4, available < 780);
    m_table->setColumnHidden(5, available < 1050);
}

void OnlineMusicPage::setTracks(
    const QList<HostMediaTrack>& tracks)
{
    const bool sameRows = m_tracks.size()==tracks.size() && std::equal(m_tracks.cbegin(),m_tracks.cend(),tracks.cbegin(),
        [](const HostMediaTrack& a,const HostMediaTrack& b) { return a.mediaId==b.mediaId; });
    if (!sameRows) {
        m_table->clearSelection();
        m_table->setCurrentCell(-1,-1);
        m_table->verticalScrollBar()->setValue(0);
    }
    const bool changed = m_tracks.size() != tracks.size() || !std::equal(m_tracks.cbegin(),m_tracks.cend(),tracks.cbegin(),
        [](const HostMediaTrack& a,const HostMediaTrack& b) {
            return a.mediaId==b.mediaId && a.title==b.title && a.artist==b.artist && a.album==b.album && a.quality==b.quality;
        });
    m_tracks = tracks;
    rebuildRows();
    m_status->setText(
        tracks.isEmpty()
            ? tr("没有找到歌曲")
            : tr("共 %1 首").arg(tracks.size()));
    m_playAllButton->setEnabled(!tracks.isEmpty());
    updateColumns();
    if (changed && isVisible()) PageTransitionController::install(m_table)->reveal();
}

void OnlineMusicPage::setFavoriteIds(
    const QSet<QString>& favoriteIds)
{
    m_favoriteIds = favoriteIds;
    rebuildRows();
}

void OnlineMusicPage::setLoading(
    const QString& message)
{
    m_status->setText(message);
    m_table->setEnabled(false);
}

void OnlineMusicPage::setError(
    const QString& message)
{
    m_status->setText(
        tr("加载失败：%1").arg(message));
    m_table->setEnabled(true);
}

void OnlineMusicPage::setPageTitle(
    const QString& title)
{
    m_title->setText(title);
}

QString OnlineMusicPage::searchText() const
{
    return m_search->text().trimmed();
}

void OnlineMusicPage::setAccountPanel(AccountPanel* panel)
{
    if (!panel || m_accountPanel == panel) return;
    m_accountPanel = panel;
    panel->setParent(this);
    m_rootLayout->insertWidget(1, panel);
}

void OnlineMusicPage::setPendingFavoriteIds(
    const QSet<QString>& mediaIds,
    bool syncFailed)
{
    m_pendingFavoriteIds = mediaIds;
    m_syncFailed = syncFailed;
    rebuildRows();
}

void OnlineMusicPage::setTrackIndicators(
    const QSet<QString>& localSourceIds,
    const QSet<QString>& downloadedIds,
    const QHash<QString, QString>& syncStates)
{
    m_localSourceIds = localSourceIds;
    m_downloadedIds = downloadedIds;
    m_syncStates = syncStates;
    rebuildRows();
}

void OnlineMusicPage::rebuildRows()
{
    const auto* selected = m_table->item(m_table->currentRow(),0);
    const QString selectedId = selected ? selected->data(Qt::UserRole).toString() : QString();
    const int scrollPosition = m_table->verticalScrollBar()->value();
    m_table->setUpdatesEnabled(false);
    bool hasMv = false;
    for (const auto& track : m_tracks) if (m_mvAssets.contains(track.mediaId)) { hasMv = true; break; }
    m_table->setColumnHidden(9, !hasMv);
    m_table->setRowCount(0);
    m_table->setEnabled(true);
    for (int row = 0; row < m_tracks.size(); ++row)
    {
        const HostMediaTrack& track = m_tracks.at(row);
        m_table->insertRow(row);
        m_table->setRowHeight(row, 54);
        m_table->setItem(
            row,
            0,
            new QTableWidgetItem(track.title));
        m_table->item(row,0)->setToolTip(tr("%1\n歌手：%2\n专辑：%3\n音质：%4")
            .arg(track.title,track.artist,track.album,track.quality));
        m_table->item(row,0)->setData(Qt::UserRole,track.mediaId);
        if (track.mediaId==selectedId) m_table->selectRow(row);
        m_table->setItem(
            row,
            1,
            new QTableWidgetItem(track.artist));
        m_table->setItem(
            row,
            2,
            new QTableWidgetItem(track.album));
        m_table->setItem(
            row,
            3,
            new QTableWidgetItem(track.quality));
        QStringList sources{tr("云端")};
        if (m_localSourceIds.contains(track.mediaId)) sources.prepend(tr("本地"));
        if (m_downloadedIds.contains(track.mediaId)
            && !m_localSourceIds.contains(track.mediaId)) sources.append(tr("已下载"));
        m_table->setItem(row, 4, new QTableWidgetItem(sources.join(QStringLiteral(" · "))));
        QString syncText;
        const QString syncState = m_syncStates.value(track.mediaId);
        if (m_pendingFavoriteIds.contains(track.mediaId))
            syncText = m_syncFailed ? tr("同步失败") : tr("待同步");
        else if (syncState == QStringLiteral("synced")) syncText = tr("已同步");
        else if (m_favoriteIds.contains(track.mediaId)) syncText = tr("仅本机");
        m_table->setItem(row, 5, new QTableWidgetItem(syncText));

        auto* favorite = new ThemedIconButton(m_table);
        const bool liked =
            m_favoriteIds.contains(track.mediaId);
        favorite->setIconStem(liked ? QStringLiteral("like_2") : QStringLiteral("like_3"));
        favorite->setToolTip(
            liked ? tr("取消收藏") : tr("收藏"));
        if (m_pendingFavoriteIds.contains(track.mediaId))
        {
            favorite->setToolTip(m_syncFailed
                ? tr("收藏同步失败，点击账户栏重试")
                : tr("收藏等待同步"));
        }
        favorite->setProperty(
            "iconOnlyAction",
            true);
        connect(
            favorite,
            &QPushButton::clicked,
            this,
            [this, track, liked]() {
            emit favoriteRequested(
                track,
                !liked);
        });
        m_table->setCellWidget(
            row,
            6,
            favorite);

        auto* addToPlaylist =
            new ThemedIconButton(m_table);
        addToPlaylist->setIconStem(QStringLiteral("add"));
        addToPlaylist->setToolTip(
            tr("加入歌单"));
        addToPlaylist->setProperty(
            "iconOnlyAction",
            true);
        connect(
            addToPlaylist,
            &QPushButton::clicked,
            this,
            [this, track]() {
            emit addToPlaylistRequested(track);
        });
        m_table->setCellWidget(
            row,
            7,
            addToPlaylist);

        auto* download = new ThemedIconButton(m_table);
        download->setIconStem(QStringLiteral("download"));
        download->setToolTip(tr("下载"));
        download->setProperty(
            "iconOnlyAction",
            true);
        connect(
            download,
            &QPushButton::clicked,
            this,
            [this, track]() {
            emit downloadRequested(track);
        });
        m_table->setCellWidget(
            row,
            8,
            download);
        if (m_mvAssets.contains(track.mediaId)) {
            auto* mv = new ThemedIconButton(m_table);
            mv->setObjectName(QStringLiteral("onlineMvButton")); mv->setIconStem(QStringLiteral("mv"));
            mv->setToolTip(tr("播放 MV（本地优先）")); mv->setAccessibleName(tr("播放 MV"));
            connect(mv, &QPushButton::clicked, this, [this, track] { emit mvRequested(track.mediaId); });
            m_table->setCellWidget(row, 9, mv);
        }
    }
    m_table->doItemsLayout();
    m_table->verticalScrollBar()->setValue(scrollPosition);
    m_table->setUpdatesEnabled(true);
}

void OnlineMusicPage::setMvAssets(const QSet<QString>& assets) { if (m_mvAssets == assets) return; m_mvAssets = assets; rebuildRows(); }

void OnlineMusicPage::playRow(int row)
{
    if (row < 0 || row >= m_tracks.size())
    {
        return;
    }
    emit playRequested(m_tracks, row);
}
