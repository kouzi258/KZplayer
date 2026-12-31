#include "widgets/pageinsets.h"
#include "widgets/recordsleeve.h"
#include "onlinemusicpage.h"
#include "accountpanel.h"
#include "widgets/remotecatalog.h"
#include "widgets/catalogscene.h"
#include "widgets/elidedlabel.h"

#include <QFrame>
#include "widgets/pagetransitioncontroller.h"

#include <QAbstractItemView>
#include <QHeaderView>
#include <QMenu>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableView>
#include <QToolButton>
#include <QVBoxLayout>
#include <QResizeEvent>
#include <QScrollBar>
#include <algorithm>

OnlineMusicPage::OnlineMusicPage(
    QWidget* parent)
    : QWidget(parent)
    , m_title(new ElidedLabel(this))
    , m_status(new ElidedLabel(this))
    , m_search(new QLineEdit(this))
    , m_searchButton(new QPushButton(tr("搜索"), this))
    , m_refreshButton(new QPushButton(tr("刷新"), this))
    , m_playAllButton(new QPushButton(tr("播放全部"), this))
    , m_table(new QTableView(this))
    , m_catalog(new RemoteCatalog(m_table,RemoteCatalog::Source::Hall))
    , m_rootLayout(new QVBoxLayout(this))
{
    setObjectName(QStringLiteral("onlineMusicPage"));
    setProperty("pluginPage", true);
    setProperty("surfaceRole", QStringLiteral("page"));

    m_rootLayout->setContentsMargins(30, 26, 30, 24);
    m_rootLayout->setSpacing(14);
    PageInsets::apply(this);

    m_title->setTextFormat(Qt::PlainText);
    setPageTitle(tr("音乐馆"));
    m_status->setTextFormat(Qt::PlainText);
    m_status->setObjectName(QStringLiteral("musicHallSummary"));
    m_search->setObjectName(QStringLiteral("musicHallSearch"));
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

    auto* header = new QFrame(this);
    header->setObjectName(QStringLiteral("musicHallHeader"));
    m_scene = new CatalogScene(CatalogScene::Kind::Records, header);
    auto* row = new QHBoxLayout(header);
    row->setContentsMargins(22, 12, 20, 12);
    auto* headline = new QVBoxLayout;
    headline->setSpacing(9);
    headline->addStretch();
    headline->addWidget(m_title);
    auto* controls = new QHBoxLayout;
    controls->setSpacing(10);
    controls->addWidget(m_playAllButton);
    controls->addWidget(m_refreshButton);
    m_status->setProperty("textRole", QStringLiteral("secondary"));
    controls->addWidget(m_status,1);
    headline->addLayout(controls);
    headline->addStretch();
    row->addLayout(headline, 6);
    row->addStretch(4);
    m_rootLayout->addWidget(header);
    auto* searchRow = new QHBoxLayout;
    searchRow->setSpacing(10);
    searchRow->addWidget(m_search, 1);
    searchRow->addWidget(m_searchButton);
    m_rootLayout->addLayout(searchRow);


    m_emptyPanel = new QWidget(this);
    m_emptyPanel->setObjectName(QStringLiteral("onlineMusicEmpty"));
    auto* empty = new QVBoxLayout(m_emptyPanel);
    empty->setContentsMargins(0, 0, 0, 0);
    empty->setSpacing(18);
    auto* sleeve = RecordSleeve::createPlaceholder(m_emptyPanel);
    m_emptyMessage = new QLabel(m_emptyPanel);
    m_emptyMessage->setObjectName(QStringLiteral("onlineMusicEmptyMessage"));
    m_emptyMessage->setProperty("textRole", "secondary");
    m_emptyMessage->setAlignment(Qt::AlignCenter);
    m_emptyMessage->setWordWrap(true);
    m_emptyMessage->setTextFormat(Qt::PlainText);
    empty->addStretch();
    empty->addWidget(sleeve, 0, Qt::AlignHCenter);
    empty->addWidget(m_emptyMessage);
    empty->addStretch();
    m_rootLayout->addWidget(m_emptyPanel, 1);

    m_table->setObjectName(QStringLiteral("onlineMusicTable"));
    m_rootLayout->addWidget(m_table, 1);
    m_catalog->onAction = [this](RemoteCatalog::Action action, int row) {
        const auto track = m_catalog->songs().at(row);
        switch (action) {
        case RemoteCatalog::Action::Favorite: emit favoriteRequested(track,!m_catalog->liked(row)); break;
        case RemoteCatalog::Action::Add: emit addToPlaylistRequested(track); break;
        case RemoteCatalog::Action::Download: emit downloadRequested(track); break;
        case RemoteCatalog::Action::Play: playRow(row); break;
        case RemoteCatalog::Action::Video: emit mvRequested(track.mediaId); break;
        default: break;
        }
    };
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_table, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const QPersistentModelIndex item(m_table->indexAt(pos));
        if (!item.isValid() || !m_catalog->liked(item.row())) return;
        auto* menu = new QMenu(m_table);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        const auto choose = [this,item](bool keep) {
            if (!item.isValid() || !m_catalog->liked(item.row())) return;
            const auto track = m_catalog->songs().at(item.row());
            if (keep) emit keepFavoriteOnDeviceRequested(track);
            else emit hideFavoriteOnDeviceRequested(track);
        };
        menu->addAction(tr("仅保留在此设备"),this,[choose] { choose(true); });
        menu->addAction(tr("在此设备隐藏"),this,[choose] { choose(false); });
        menu->popup(m_table->viewport()->mapToGlobal(pos));
    });

    connect(m_search, &QLineEdit::returnPressed, m_searchButton, &QPushButton::click);
    connect(m_searchButton, &QPushButton::clicked, this, [this] { emit searchRequested(searchText()); });
    connect(m_search, &QLineEdit::textEdited, this, [this](const QString& value) {
        if (value.isEmpty()) emit searchRequested({});
    });
    connect(
        m_refreshButton,
        &QPushButton::clicked,
        this,
        &OnlineMusicPage::refreshRequested);
    connect(m_playAllButton,&QPushButton::clicked,this,[this] { playRow(0); });
    setLoading(tr("正在加载在线音乐…"));
    PageTransitionController::watch(this);
}

void OnlineMusicPage::setTracks(const QList<HostMediaTrack>& tracks)
{
    const bool changed = m_catalog->setSongs(tracks);
    m_table->setEnabled(true);
    updateResultsView(!tracks.isEmpty() ? tr("共 %1 首").arg(tracks.size())
        : searchText().isEmpty() ? tr("音乐馆里还没有歌曲\n可以稍后刷新，或换个音乐服务器")
                                 : tr("没有找到歌曲\n换个歌名、歌手或专辑试试"));
    if (changed && isVisible() && !tracks.isEmpty()) PageTransitionController::install(m_table)->reveal();
}

void OnlineMusicPage::updateResultsView(const QString& message)
{
    const bool empty = m_catalog->songs().isEmpty();
    m_table->setVisible(!empty);
    m_scene->setBusy(false);
    m_status->setText(empty ? tr("从音乐服务器发现好歌") : message);
    m_status->setToolTip(message);
    m_emptyPanel->setVisible(empty);
    m_playAllButton->setVisible(!empty);
    m_playAllButton->setEnabled(!empty);
    if (empty) m_emptyMessage->setText(message);
}

void OnlineMusicPage::setFavoriteIds(
    const QSet<QString>& favoriteIds)
{
    m_catalog->setFavorites(favoriteIds);
}

void OnlineMusicPage::setLoading(
    const QString& message)
{
    updateResultsView(message);
    m_scene->setBusy(true);
    m_table->setEnabled(false);
    m_playAllButton->setEnabled(false);
}

void OnlineMusicPage::setError(
    const QString& message)
{
    updateResultsView(tr("加载失败：%1").arg(message));
    m_table->setEnabled(true);
}

void OnlineMusicPage::setPageTitle(
    const QString& title)
{
    m_title->setText(title);
    m_title->setToolTip(title);
}

void OnlineMusicPage::setSearchText(const QString& value)
{
    m_search->setText(value);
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
    m_catalog->setPending(mediaIds,syncFailed);
}

void OnlineMusicPage::setTrackIndicators(
    const QSet<QString>& localSourceIds,
    const QSet<QString>& downloadedIds,
    const QHash<QString, QString>& syncStates)
{
    m_catalog->setSources(localSourceIds,downloadedIds,syncStates);
}

void OnlineMusicPage::setMvAssets(const QSet<QString>& assets)
{
    m_catalog->setVideos(assets);
}

void OnlineMusicPage::playRow(int row)
{
    const auto songs=m_catalog->songs();
    if (m_table->isEnabled() && row>=0 && row<songs.size()) emit playRequested(songs,row);
}
