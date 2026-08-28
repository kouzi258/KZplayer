#include "onlinemusicpage.h"

#include <QAbstractItemView>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QToolButton>
#include <QVBoxLayout>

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
{
    setObjectName(QStringLiteral("onlineMusicPage"));
    setProperty("pluginPage", true);
    setProperty("surfaceRole", QStringLiteral("page"));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(30, 26, 30, 24);
    root->setSpacing(14);

    m_title->setObjectName(
        QStringLiteral("onlineMusicTitle"));
    m_title->setProperty(
        "textRole",
        QStringLiteral("title"));
    m_search->setPlaceholderText(
        tr("搜索在线歌曲、歌手或专辑"));
    m_search->setClearButtonEnabled(true);
    m_search->setMinimumWidth(280);
    m_searchButton->setProperty("primary", true);
    m_playAllButton->setProperty("primary", true);

    auto* header = new QHBoxLayout;
    header->setSpacing(10);
    header->addWidget(m_title);
    header->addStretch();
    header->addWidget(m_search);
    header->addWidget(m_searchButton);
    header->addWidget(m_refreshButton);
    header->addWidget(m_playAllButton);
    root->addLayout(header);

    m_status->setProperty(
        "textRole",
        QStringLiteral("secondary"));
    root->addWidget(m_status);

    m_table->setColumnCount(7);
    m_table->setHorizontalHeaderLabels({
        tr("歌曲"),
        tr("歌手"),
        tr("专辑"),
        tr("音质"),
        QString(),
        QString(),
        QString()});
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
            QHeaderView::Fixed);
    m_table->horizontalHeader()
        ->setSectionResizeMode(
            5,
            QHeaderView::Fixed);
    m_table->horizontalHeader()
        ->setSectionResizeMode(
            6,
            QHeaderView::Fixed);
    m_table->setColumnWidth(4, 48);
    m_table->setColumnWidth(5, 48);
    m_table->setColumnWidth(6, 48);
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(
        QAbstractItemView::SelectRows);
    m_table->setSelectionMode(
        QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(
        QAbstractItemView::NoEditTriggers);
    m_table->setShowGrid(false);
    root->addWidget(m_table, 1);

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
}

void OnlineMusicPage::setTracks(
    const QList<HostMediaTrack>& tracks)
{
    m_tracks = tracks;
    rebuildRows();
    m_status->setText(
        tracks.isEmpty()
            ? tr("没有找到歌曲")
            : tr("共 %1 首").arg(tracks.size()));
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

void OnlineMusicPage::rebuildRows()
{
    m_table->setRowCount(0);
    m_table->setEnabled(true);
    for (int row = 0; row < m_tracks.size(); ++row)
    {
        const HostMediaTrack& track = m_tracks.at(row);
        m_table->insertRow(row);
        m_table->setRowHeight(row, 48);
        m_table->setItem(
            row,
            0,
            new QTableWidgetItem(track.title));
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

        auto* favorite = new QToolButton(m_table);
        const bool liked =
            m_favoriteIds.contains(track.mediaId);
        favorite->setText(
            liked
                ? QStringLiteral("♥")
                : QStringLiteral("♡"));
        favorite->setToolTip(
            liked ? tr("取消收藏") : tr("收藏"));
        favorite->setProperty(
            "iconOnlyAction",
            true);
        connect(
            favorite,
            &QToolButton::clicked,
            this,
            [this, track, liked]() {
            emit favoriteRequested(
                track,
                !liked);
        });
        m_table->setCellWidget(
            row,
            4,
            favorite);

        auto* addToPlaylist =
            new QToolButton(m_table);
        addToPlaylist->setIcon(
            QIcon(QStringLiteral(":/images/add.png")));
        addToPlaylist->setToolTip(
            tr("加入歌单"));
        addToPlaylist->setProperty(
            "iconOnlyAction",
            true);
        connect(
            addToPlaylist,
            &QToolButton::clicked,
            this,
            [this, track]() {
            emit addToPlaylistRequested(track);
        });
        m_table->setCellWidget(
            row,
            5,
            addToPlaylist);

        auto* download = new QToolButton(m_table);
        download->setText(QStringLiteral("↓"));
        download->setToolTip(tr("下载"));
        download->setProperty(
            "iconOnlyAction",
            true);
        connect(
            download,
            &QToolButton::clicked,
            this,
            [this, track]() {
            emit downloadRequested(track);
        });
        m_table->setCellWidget(
            row,
            6,
            download);
    }
}

void OnlineMusicPage::playRow(int row)
{
    if (row < 0 || row >= m_tracks.size())
    {
        return;
    }
    emit playRequested(m_tracks, row);
}
