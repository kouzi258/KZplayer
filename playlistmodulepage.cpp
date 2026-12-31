#include "widgets/pageinsets.h"
#include "playlistmodulepage.h"
#include "widgets/pagetransitioncontroller.h"
#include "widgets/elidedlabel.h"
#include "widgets/uimotion.h"
#include "widgets/vinyldisc.h"

#include "themediconbutton.h"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QColor>
#include <QEvent>
#include <QFocusEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include "widgets/musicfeedback.h"
#include <QLabel>
#include <QListWidget>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QFrame>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSize>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QVariantAnimation>

#include "listitembox.h"
#include "music.h"
#include "user_data/userdataruntimecontext.h"

namespace
{
// Keep the original push button and its full hit area. Only the two pieces of
// artwork move. A large playlist grid only allocates motion for visited cards.
class PlaylistCoverButton final : public QPushButton
{
public:
    using QPushButton::QPushButton;

protected:
    void enterEvent(QEnterEvent* event) override
    {
        QPushButton::enterEvent(event);
        m_pointerInside = true;
        reveal(true);
    }
    void leaveEvent(QEvent* event) override
    {
        QPushButton::leaveEvent(event);
        m_pointerInside = false;
        reveal(m_keyboardFocus);
    }
    void focusInEvent(QFocusEvent* event) override
    {
        QPushButton::focusInEvent(event);
        m_keyboardFocus = event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason;
        if (m_keyboardFocus) reveal(true);
    }
    void focusOutEvent(QFocusEvent* event) override
    {
        QPushButton::focusOutEvent(event);
        m_keyboardFocus = false;
        if (!m_pointerInside) reveal(false);
    }
    void hideEvent(QHideEvent* event) override
    {
        reset();
        QPushButton::hideEvent(event);
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const auto cover = icon().pixmap(iconSize(), devicePixelRatioF());
        const auto accent = palette().color(QPalette::Highlight);
        const qreal side = width() * (1.0 - 0.23 * m_open);
        if (m_open > 0) {
            painter.save();
            painter.translate(width() - side / 2, height() / 2.0);
            painter.scale(side / 100, side / 100);
            drawVinylDisc(painter, {}, accent, palette().color(QPalette::HighlightedText), true, m_angle);
            painter.restore();
        }
        const QRectF jacket(0, (height() - side) / 2, side, side);
        painter.drawPixmap(jacket, cover, cover.rect());
        if (hasFocus()) {
            painter.setPen(QPen(accent, 1.5, Qt::DashLine));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 12, 12);
        }
    }

private:
    void reset()
    {
        if (m_motion) m_motion->stop();
        m_opening = false;
        m_pointerInside = false;
        m_keyboardFocus = false;
        m_open = m_angle = 0;
        update();
    }
    void reveal(bool open)
    {
        if (!UiMotion::enabled(this)) { reset(); return; }
        if (!open && !m_motion) return;
        if (!m_motion) {
            m_motion = new QVariantAnimation(this);
            m_motion->setObjectName(QStringLiteral("playlistSleeve"));
            m_motion->setStartValue(0.0);
            m_motion->setEndValue(1.0);
            connect(m_motion, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
                if (!UiMotion::enabled(this)) { reset(); return; }
                // Only the disc loops. Drive the sleeve from total elapsed
                // time so it cannot close for one frame at each revolution.
                const int elapsed = m_motion->currentTime();
                const qreal t = m_opening ? qMin(1.0, elapsed / 300.0) : value.toReal();
                const auto slide = QEasingCurve(QEasingCurve::InOutCubic).valueForProgress(t);
                m_open = m_from + ((m_opening ? 1.0 : 0.0) - m_from) * slide;
                if (m_opening) m_angle = m_origin + 360.0 * (elapsed % kTurnMs) / kTurnMs;
                update();
            });
        }
        const int loops = open && m_pointerInside ? -1 : 1;
        if (m_opening == open && loops == m_motion->loopCount()) return;
        m_motion->stop();
        m_opening = open;
        m_from = m_open;
        m_origin = m_angle >= 360 ? m_angle - 360 : m_angle;
        {
            const QSignalBlocker block(m_motion);
            m_motion->setLoopCount(loops);
            m_motion->setDuration(open ? (m_pointerInside ? kTurnMs : 740) : 190);
            m_motion->setCurrentTime(0);
        }
        m_motion->start();
    }
    static constexpr int kTurnMs = 1800;
    QVariantAnimation* m_motion = nullptr;
    bool m_opening = false;
    bool m_pointerInside = false;
    bool m_keyboardFocus = false;
    qreal m_open = 0, m_from = 0, m_angle = 0, m_origin = 0;
};

QString playlistDbPath()
{
    const UserDataPaths paths = UserDataRuntimeContext::paths();
    const QString migrated = QDir(paths.databaseDirectory)
        .filePath(QStringLiteral("playlist_module.db"));
    return QFileInfo::exists(migrated)
        ? migrated
        : QDir(qApp->applicationDirPath()).filePath(QStringLiteral("playlist_module.db"));
}

QString playlistCoverDir()
{
    const QString root = UserDataRuntimeContext::paths().root;
    return QDir(root.isEmpty() ? qApp->applicationDirPath() : root)
        .filePath(QStringLiteral("playlist_covers"));
}

QPixmap roundedPixmap(const QString& imagePath, const QSize& size, const QString& title)
{
    const qreal ratio = qApp ? qApp->devicePixelRatio() : 1.0;
    const QSize pixelSize(qRound(size.width() * ratio), qRound(size.height() * ratio));
    QPixmap source;
    if (!imagePath.isEmpty())
    {
        source.load(imagePath);
    }
    if (source.isNull())
    {
        // Give each untitled cover a stable screen-print palette, in both grid and detail views.
        struct PrintColors { QRgb sky, sun, ridge, water; };
        static constexpr PrintColors prints[] = {
            {0xfff7c288, 0xffffebba, 0xffc45636, 0xff344d50},
            {0xff285166, 0xffffdc92, 0xff458585, 0xff122e44},
            {0xffd3d8b6, 0xfffff3ce, 0xff719889, 0xff204741},
            {0xffccb8c5, 0xffffdfa8, 0xff987891, 0xff3e3a59}
        };
        const auto colors = prints[qHash(title, 0) % 4];
        source = QPixmap(pixelSize);
        source.fill(QColor::fromRgb(colors.sky));
        QPainter art(&source);
        art.setRenderHint(QPainter::Antialiasing);
        art.scale(pixelSize.width() / 160.0, pixelSize.height() / 160.0);
        art.setPen(Qt::NoPen);
        art.setBrush(QColor::fromRgb(colors.sun));
        art.drawEllipse(QPointF(98, 62), 33, 33);
        art.setBrush(QColor::fromRgb(colors.ridge));
        art.drawPolygon(QPolygonF{{0,79},{32,59},{67,84},{85,76},{130,93},{160,65},{160,160},{0,160}});
        art.setBrush(QColor::fromRgb(colors.water));
        QPainterPath shoreline;
        shoreline.moveTo(0, 76);
        shoreline.cubicTo(76, 82, 72, 126, 160, 89);
        shoreline.lineTo(160, 160);
        shoreline.lineTo(0, 160);
        art.drawPath(shoreline);
        art.setPen(QPen(QColor::fromRgb(colors.sun), 1.2));
        art.setBrush(Qt::NoBrush);
        for (int y = 115; y < 162; y += 6) {
            QPainterPath ripple;
            ripple.moveTo(0, y - 20);
            ripple.cubicTo(76, y - 14, 72, y + 30, 160, y - 7);
            art.drawPath(ripple);
        }
    }

    QPixmap scaled = source.scaled(pixelSize, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    const QRect crop((scaled.width() - pixelSize.width()) / 2,
                     (scaled.height() - pixelSize.height()) / 2,
                     pixelSize.width(),
                     pixelSize.height());
    scaled = scaled.copy(crop);

    QPixmap rounded(pixelSize);
    rounded.fill(Qt::transparent);

    QPainter painter(&rounded);
    painter.setRenderHint(QPainter::Antialiasing);
    QPainterPath path;
    path.addRoundedRect(QRectF(QPointF(0, 0), QSizeF(pixelSize)), 12 * ratio, 12 * ratio);
    painter.setClipPath(path);
    painter.drawPixmap(0, 0, scaled);
    painter.end();
    rounded.setDevicePixelRatio(ratio);
    return rounded;
}

QLabel* makeSectionTitle(const QString& text)
{
    auto* label = new QLabel(text);
    label->setObjectName(QStringLiteral("playlistSectionTitle"));
    label->setMinimumHeight(42);
    return label;
}

QPushButton* makePlainButton(const QString& text)
{
    auto* button = new QPushButton(text);
    button->setProperty("plainActionButton", true);
    button->setCursor(Qt::PointingHandCursor);
    button->setMinimumHeight(34);
    return button;
}
}

PlaylistModulePage::PlaylistModulePage(IPlaylistLibrary* library, QWidget* parent)
    : QWidget(parent)
    , m_store(QStringLiteral("QtMusicPlaylistMainConnection"))
    , m_repository(library)
    , m_stack(nullptr)
    , m_gridPage(nullptr)
    , m_gridTitle(nullptr)
    , m_gridSubtitle(nullptr)
    , m_scrollArea(nullptr)
    , m_gridContent(nullptr)
    , m_gridLayout(nullptr)
    , m_detailPage(nullptr)
    , m_detailCover(nullptr)
    , m_detailTitle(nullptr)
    , m_detailHint(nullptr)
    , m_songList(nullptr)
    , m_backButton(nullptr)
    , m_playAllButton(nullptr)
    , m_deleteButton(nullptr)
    , m_currentPlaylistId(-1)
    , m_gridColumns(1)
    , m_hasPendingMusic(false)
{
    setObjectName(QStringLiteral("playlistModulePage"));
    setAcceptDrops(true);
    setProperty("modulePage", true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(30, 24, 30, 22);
    PageInsets::apply(this);
    root->setSpacing(14);

    m_stack = new QStackedWidget(this);
    root->addWidget(m_stack, 1);

    m_gridPage = new QWidget(m_stack);
    m_gridPage->setObjectName(QStringLiteral("playlistGridPage"));
    auto* gridPageLayout = new QVBoxLayout(m_gridPage);
    gridPageLayout->setContentsMargins(0, 0, 0, 0);
    gridPageLayout->setSpacing(10);
    auto* gridHeader = new QFrame(m_gridPage);
    gridHeader->setObjectName(QStringLiteral("playlistPageHeader"));
    gridHeader->setProperty("pageHeader", true);
    auto* gridHeaderLayout = new QVBoxLayout(gridHeader);
    gridHeaderLayout->setContentsMargins(0, 0, 0, 16);
    gridHeaderLayout->setSpacing(4);
    m_gridTitle = makeSectionTitle(QStringLiteral("我的歌单"));
    m_gridSubtitle = new QLabel(QStringLiteral("整理你的本地与同步歌单"), gridHeader);
    m_gridSubtitle->setObjectName(QStringLiteral("playlistPageSubtitle"));
    gridHeaderLayout->addWidget(m_gridTitle);
    gridHeaderLayout->addWidget(m_gridSubtitle);
    gridPageLayout->addWidget(gridHeader);

    m_scrollArea = new QScrollArea(m_gridPage);
    m_scrollArea->setObjectName(QStringLiteral("playlistGridScroll"));
    m_scrollArea->setWidgetResizable(true);
    m_scrollArea->setFrameShape(QFrame::NoFrame);
    m_gridContent = new QWidget(m_scrollArea);
    m_gridContent->setObjectName(QStringLiteral("playlistGridContent"));
    m_gridLayout = new QGridLayout(m_gridContent);
    m_gridLayout->setContentsMargins(0, 18, 0, 0);
    m_gridLayout->setHorizontalSpacing(18);
    m_gridLayout->setVerticalSpacing(20);
    m_gridLayout->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_scrollArea->setWidget(m_gridContent);
    gridPageLayout->addWidget(m_scrollArea, 1);

    m_detailPage = new QWidget(m_stack);
    m_detailPage->setAcceptDrops(true);
    m_detailPage->installEventFilter(this);
    auto* detailLayout = new QVBoxLayout(m_detailPage);
    detailLayout->setContentsMargins(0, 0, 0, 0);
    detailLayout->setSpacing(12);

    auto* detailTop = new QHBoxLayout;
    m_backButton = makePlainButton(QStringLiteral("返回"));
    m_playAllButton = makePlainButton(QStringLiteral("播放全部"));
    m_deleteButton = makePlainButton(QStringLiteral("删除歌单"));
    m_deleteButton->setObjectName(QStringLiteral("playlistDeleteButton"));
    m_deleteButton->setIcon(style()->standardIcon(QStyle::SP_TrashIcon));
    m_detailCover = new QLabel(m_detailPage);
    m_detailCover->setObjectName(QStringLiteral("playlistDetailCover"));
    m_detailCover->setFixedSize(120, 120);
    m_detailCover->setScaledContents(true);
    m_detailCover->setAcceptDrops(true);
    m_detailCover->installEventFilter(this);
    m_detailTitle = new QLabel(m_detailPage);
    m_detailTitle->setObjectName(QStringLiteral("playlistDetailTitle"));
    m_detailTitle->setProperty("textRole", QStringLiteral("title"));
    m_detailHint = new QLabel(QStringLiteral("拖拽音乐文件到这里，会导入本地下载并加入当前歌单"), m_detailPage);
    m_detailHint->setObjectName(QStringLiteral("playlistHint"));
    m_detailHint->setWordWrap(true);
    m_detailHint->setProperty("textRole", QStringLiteral("secondary"));
    m_detailTitle->setWordWrap(true);

    auto* titleBox = new QVBoxLayout;
    titleBox->addWidget(m_detailTitle);
    titleBox->addWidget(m_detailHint);
    titleBox->addStretch();
    auto* detailActions = new QHBoxLayout;
    detailActions->addWidget(m_backButton);
    detailActions->addWidget(m_playAllButton);
    detailActions->addStretch();
    detailActions->addWidget(m_deleteButton);
    m_playAllButton->setProperty("primary", true);
    m_deleteButton->setProperty("quietAction", true);
    detailLayout->addLayout(detailActions);
    detailTop->addWidget(m_detailCover);
    detailTop->addLayout(titleBox, 1);
    detailLayout->addLayout(detailTop);

    m_songList = new QListWidget(m_detailPage);
    m_songList->setObjectName(QStringLiteral("playlistSongList"));
    m_songList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_songList->setResizeMode(QListView::Adjust);
    m_songList->setAcceptDrops(true);
    m_songList->installEventFilter(this);
    m_emptySongs = new QLabel(QStringLiteral("歌单还没有歌曲\n拖入音乐文件，或在歌曲菜单中添加到歌单"), m_songList->viewport());
    m_emptySongs->setObjectName(QStringLiteral("playlistEmptySongs"));
    m_emptySongs->setProperty("textRole", QStringLiteral("secondary"));
    m_emptySongs->setAlignment(Qt::AlignCenter);
    m_emptySongs->setWordWrap(true);
    m_emptySongs->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto* emptyLayout = new QVBoxLayout(m_songList->viewport());
    emptyLayout->setContentsMargins(20, 20, 20, 20);
    emptyLayout->addWidget(m_emptySongs);
    detailLayout->addWidget(m_songList, 1);

    m_stack->addWidget(m_gridPage);
    m_stack->addWidget(m_detailPage);
    PageTransitionController::install(m_stack);
    PageTransitionController::watch(this);

    connect(m_backButton, &QPushButton::clicked, this, &PlaylistModulePage::showGridPage);
    connect(m_deleteButton, &QPushButton::clicked, this, [this]() {
        if (m_currentPlaylistId <= 0)
        {
            return;
        }
        const QString name = m_detailTitle->text();
        if (!MusicFeedback::confirm(
                this,
                QStringLiteral("删除歌单"),
                QStringLiteral("确定删除歌单“%1”吗？歌曲文件不会被删除。").arg(name),
                QStringLiteral("删除歌单"), true))
        {
            return;
        }
        if (!repository().deletePlaylist(m_currentPlaylistId))
        {
            MusicFeedback::warning(
                this,
                QStringLiteral("删除失败"),
                repository().lastError().isEmpty()
                    ? QStringLiteral("暂时无法删除该歌单。")
                    : repository().lastError());
            return;
        }
        showGridPage();
    });
    connect(m_playAllButton, &QPushButton::clicked, this, [this]() {
        if (m_currentPlaylistId <= 0)
        {
            return;
        }

        const QList<PlaylistSong> songs = repository().songsOfPlaylist(m_currentPlaylistId);
        if (!songs.isEmpty())
        {
            emit playPlaylistRequested(songs, 0);
        }
    });
    connect(m_songList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (!item || m_currentPlaylistId <= 0)
        {
            return;
        }

        const int row = m_songList->row(item);
        const QList<PlaylistSong> songs = repository().songsOfPlaylist(m_currentPlaylistId);
        if (row >= 0 && row < songs.size())
        {
            emit playPlaylistRequested(songs, row);
        }
    });

    if (ensureStoreReady())
    {
        refreshPlaylistGrid();
    }
}

bool PlaylistModulePage::ensureStoreReady()
{
    if (m_repository)
    {
        return true;
    }
    if (UserDataRuntimeContext::canWrite())
    {
        MusicFeedback::critical(this,
                              QStringLiteral("歌单"),
                              QStringLiteral("宿主未提供 LibraryCore 歌单能力。"));
        return false;
    }
    if (!m_store.open(playlistDbPath()))
    {
        MusicFeedback::critical(this, QStringLiteral("歌单"), QStringLiteral("数据库初始化失败:\n%1").arg(m_store.lastError()));
        return false;
    }
    return true;
}

IPlaylistLibrary& PlaylistModulePage::repository()
{
    return m_repository ? *m_repository : static_cast<IPlaylistLibrary&>(m_store);
}

const IPlaylistLibrary& PlaylistModulePage::repository() const
{
    return m_repository ? *m_repository : static_cast<const IPlaylistLibrary&>(m_store);
}

void PlaylistModulePage::selectPlaylistForMusic(const Music& music)
{
    if (!ensureStoreReady())
    {
        return;
    }

    m_pendingMusic = music;
    m_hasPendingMusic = true;
    m_currentPlaylistId = -1;
    updateGridTitle();
    refreshPlaylistGrid();
    m_stack->setCurrentWidget(m_gridPage);
}

void PlaylistModulePage::updateGridTitle()
{
    if (!m_gridTitle)
    {
        return;
    }

    if (m_hasPendingMusic)
    {
        m_gridTitle->setText(QStringLiteral("选择歌单：%1").arg(m_pendingMusic.getMusicName()));
        m_gridSubtitle->setText(QStringLiteral("选择已有歌单，或新建后立即加入"));
    }
    else
    {
        m_gridTitle->setText(QStringLiteral("我的歌单"));
        m_gridSubtitle->setText(QStringLiteral("整理你的本地与同步歌单"));
    }
}

void PlaylistModulePage::refreshPlaylistGrid()
{
    for (int column = 0; column < m_gridLayout->columnCount(); ++column) {
        m_gridLayout->setColumnMinimumWidth(column, 0);
        m_gridLayout->setColumnStretch(column, 0);
    }
    for (int row = 0; row < m_gridLayout->rowCount(); ++row) {
        m_gridLayout->setRowMinimumHeight(row, 0);
        m_gridLayout->setRowStretch(row, 0);
    }
    m_gridColumns = desiredGridColumns();
    while (QLayoutItem* item = m_gridLayout->takeAt(0))
    {
        if (item->widget())
        {
            item->widget()->deleteLater();
        }
        delete item;
    }

    const QList<PlaylistInfo> playlists = repository().allPlaylists();
    int index = 0;
    if (playlists.isEmpty())
    {
        m_gridLayout->addWidget(createAddPlaylistCard(), 0, 0, Qt::AlignLeft | Qt::AlignTop);
        m_gridLayout->setRowStretch(1, 1);
        return;
    }

    for (const PlaylistInfo& info : playlists)
    {
        m_gridLayout->addWidget(createPlaylistCard(info),
                                index / m_gridColumns,
                                index % m_gridColumns,
                                Qt::AlignLeft | Qt::AlignTop);
        ++index;
    }
    m_gridLayout->addWidget(createAddPlaylistCard(),
                            index / m_gridColumns,
                            index % m_gridColumns,
                            Qt::AlignLeft | Qt::AlignTop);
    m_gridLayout->setRowStretch(index / m_gridColumns + 1, 1);
}

int PlaylistModulePage::desiredGridColumns() const
{
    const int viewportWidth = m_scrollArea
        ? m_scrollArea->viewport()->width()
        : width();
    const int availableWidth = qMax(176, viewportWidth);
    return qMax(1, (availableWidth + 18) / 194);
}

void PlaylistModulePage::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    m_detailCover->setFixedSize(width() < 800 ? 88 : 120, width() < 800 ? 88 : 120);
    QTimer::singleShot(0, this, [this]() {
        if (m_gridLayout && desiredGridColumns() != m_gridColumns)
        {
            refreshPlaylistGrid();
        }
    });
}

QWidget* PlaylistModulePage::createPlaylistCard(const PlaylistInfo& info)
{
    auto* card = new QWidget(m_gridContent);
    card->setObjectName(QStringLiteral("playlistCard"));
    card->setFixedSize(176, 222);
    card->setCursor(Qt::PointingHandCursor);
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(8, 8, 8, 10);
    layout->setSpacing(8);

    auto* imageButton = new PlaylistCoverButton(card);
    imageButton->setAccessibleName(info.name);
    imageButton->setFixedSize(160, 160);
    imageButton->setIcon(QIcon(roundedPixmap(info.coverPath, QSize(160, 160), info.name)));
    imageButton->setIconSize(QSize(160, 160));
    imageButton->setCursor(Qt::PointingHandCursor);
    imageButton->setProperty("playlistCoverButton", true);

    auto* nameLabel = new ElidedLabel(card);
    nameLabel->setText(info.name);
    nameLabel->setToolTip(info.name + (info.description.isEmpty() ? QString() : "\n" + info.description));
    nameLabel->setObjectName(QStringLiteral("playlistCardName"));
    nameLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    layout->addWidget(imageButton);
    layout->addWidget(nameLabel);

    connect(imageButton, &QPushButton::clicked, this, [this, id = info.id]() {
        if (m_hasPendingMusic)
        {
            addMusicToPlaylist(m_pendingMusic, id);
            m_hasPendingMusic = false;
            updateGridTitle();
            openPlaylist(id);
            return;
        }
        openPlaylist(id);
    });
    return card;
}

QWidget* PlaylistModulePage::createAddPlaylistCard()
{
    auto* card = new QWidget(m_gridContent);
    card->setObjectName(QStringLiteral("playlistAddCard"));
    card->setFixedSize(176, 222);
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(8, 8, 8, 10);
    layout->setSpacing(8);

    auto* addButton = new ThemedIconButton(card);
    addButton->setFixedSize(160, 160);
    addButton->setIconStem(QStringLiteral("add"));
    addButton->setIconSize(QSize(48, 48));
    addButton->setCursor(Qt::PointingHandCursor);
    addButton->setProperty("playlistAddCoverButton", true);

    auto* nameLabel = new QLabel(m_hasPendingMusic ? QStringLiteral("新建并加入") : QStringLiteral("新建歌单"), card);
    nameLabel->setObjectName(QStringLiteral("playlistAddName"));
    nameLabel->setAlignment(Qt::AlignCenter);

    layout->addWidget(addButton);
    layout->addWidget(nameLabel);
    connect(addButton, &QPushButton::clicked, this, [this]() {
        const int playlistId = createPlaylist();
        if (playlistId > 0 && m_hasPendingMusic)
        {
            addMusicToPlaylist(m_pendingMusic, playlistId);
            m_hasPendingMusic = false;
            updateGridTitle();
            openPlaylist(playlistId);
        }
    });
    return card;
}

int PlaylistModulePage::createPlaylist()
{
    const QString coverPath = QFileDialog::getOpenFileName(this,
                                                           QStringLiteral("选择歌单封面"),
                                                           QDir::homePath(),
                                                           QStringLiteral("图片文件 (*.png *.jpg *.jpeg *.bmp)"));
    if (coverPath.isEmpty())
    {
        return -1;
    }

    const QString name = MusicFeedback::text(this,
                                               QStringLiteral("新建歌单"),
                                               QStringLiteral("歌单名称"));
    if (name.trimmed().isEmpty())
    {
        return -1;
    }

    const QString storedCover = copyCoverToPlaylistDir(coverPath);
    if (!repository().createPlaylist(name, QString(), storedCover))
    {
        MusicFeedback::warning(this, QStringLiteral("新建失败"), repository().lastError());
        return -1;
    }

    refreshPlaylistGrid();

    const QList<PlaylistInfo> playlists = repository().allPlaylists();
    for (const PlaylistInfo& info : playlists)
    {
        if (info.name == name.trimmed())
        {
            syncPlaylistToServer(info);
            return info.id;
        }
    }
    return -1;
}

QString PlaylistModulePage::copyCoverToPlaylistDir(const QString& sourcePath) const
{
    QDir dir(playlistCoverDir());
    if (!dir.exists())
    {
        dir.mkpath(QStringLiteral("."));
    }

    const QFileInfo sourceInfo(sourcePath);
    const QString suffix = sourceInfo.suffix().isEmpty() ? QStringLiteral("png") : sourceInfo.suffix();
    QString targetPath = dir.filePath(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss_zzz")) + QStringLiteral(".") + suffix);
    int index = 1;
    while (QFileInfo::exists(targetPath))
    {
        targetPath = dir.filePath(QStringLiteral("%1_%2.%3")
                                      .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss_zzz")))
                                      .arg(index++)
                                      .arg(suffix));
    }

    if (QFile::copy(sourcePath, targetPath))
    {
        return targetPath;
    }
    return sourcePath;
}

void PlaylistModulePage::openPlaylist(int playlistId)
{
    const QList<PlaylistInfo> playlists = repository().allPlaylists();
    for (const PlaylistInfo& info : playlists)
    {
        if (info.id == playlistId)
        {
            m_currentPlaylistId = playlistId;
            m_detailTitle->setText(info.name);
            m_detailCover->setPixmap(roundedPixmap(info.coverPath, QSize(120, 120), info.name));
            refreshSongList();
            m_stack->setCurrentWidget(m_detailPage);
            return;
        }
    }
}

void PlaylistModulePage::showGridPage()
{
    m_currentPlaylistId = -1;
    m_hasPendingMusic = false;
    updateGridTitle();
    refreshPlaylistGrid();
    m_stack->setCurrentWidget(m_gridPage);
}

void PlaylistModulePage::refreshSongList()
{
    m_songList->clear();
    m_emptySongs->setVisible(true);
    m_playAllButton->setEnabled(false);
    if (m_currentPlaylistId <= 0)
    {
        return;
    }

    const QList<PlaylistSong> songs = repository().songsOfPlaylist(m_currentPlaylistId);
    m_emptySongs->setVisible(songs.isEmpty());
    m_playAllButton->setEnabled(!songs.isEmpty());
    for (const PlaylistSong& song : songs)
    {
        auto* listItemBox = new ListItemBox(m_songList);
        listItemBox->setTrackDetails(m_songList->count() + 1, song.durationMs);
        listItemBox->setMusicName(song.title);
        listItemBox->setMusicSinger(song.artist);
        listItemBox->setMusicAlbum(song.album);
        listItemBox->setShowLikeBtn(false);
        listItemBox->setShowDownloadBtn(false);
        listItemBox->setShowAddPlaylistBtn(false);

        const QUrl sourceUrl = QUrl::fromEncoded(song.sourceUrl.toUtf8());
        listItemBox->setShowLogoLabel(true);
        listItemBox->setSourceTag(!sourceUrl.isLocalFile());

        auto* item = new QListWidgetItem(m_songList);
        item->setSizeHint(QSize(0, listItemBox->sizeHint().height()));
        item->setToolTip(song.sourceUrl);
        m_songList->setItemWidget(item, listItemBox);
    }
}

void PlaylistModulePage::dragEnterEvent(QDragEnterEvent* event)
{
    if (m_stack->currentWidget() == m_detailPage && event->mimeData()->hasUrls())
    {
        event->acceptProposedAction();
        return;
    }
    QWidget::dragEnterEvent(event);
}

void PlaylistModulePage::dropEvent(QDropEvent* event)
{
    if (m_stack->currentWidget() != m_detailPage || m_currentPlaylistId <= 0 || !event->mimeData()->hasUrls())
    {
        QWidget::dropEvent(event);
        return;
    }

    if (handlePlaylistDropUrls(event->mimeData()->urls()))
    {
        event->acceptProposedAction();
        return;
    }

    QWidget::dropEvent(event);
}

bool PlaylistModulePage::eventFilter(QObject* watched, QEvent* event)
{
    const bool isDetailDropTarget = watched == m_detailPage || watched == m_detailCover || watched == m_songList;
    if (!isDetailDropTarget || m_stack->currentWidget() != m_detailPage || m_currentPlaylistId <= 0)
    {
        return QWidget::eventFilter(watched, event);
    }

    if (event->type() == QEvent::DragEnter)
    {
        auto* dragEvent = static_cast<QDragEnterEvent*>(event);
        if (dragEvent->mimeData()->hasUrls())
        {
            dragEvent->acceptProposedAction();
            return true;
        }
    }

    if (event->type() == QEvent::Drop)
    {
        auto* dropEvent = static_cast<QDropEvent*>(event);
        if (dropEvent->mimeData()->hasUrls() && handlePlaylistDropUrls(dropEvent->mimeData()->urls()))
        {
            dropEvent->acceptProposedAction();
            return true;
        }
    }

    return QWidget::eventFilter(watched, event);
}

bool PlaylistModulePage::handlePlaylistDropUrls(const QList<QUrl>& urls)
{
    if (m_currentPlaylistId <= 0)
    {
        return false;
    }

    QStringList paths;
    for (const QUrl& url : urls)
    {
        if (url.isLocalFile())
        {
            paths.append(url.toLocalFile());
        }
    }

    if (paths.isEmpty())
    {
        return false;
    }

    emit importFilesToPlaylist(paths, m_currentPlaylistId);
    return true;
}

PlaylistSong PlaylistModulePage::songFromLocalPath(const QString& path) const
{
    Music music(QUrl::fromLocalFile(path));
    PlaylistSong song;
    song.musicId = music.getMusicId();
    song.title = music.getMusicName();
    song.artist = music.getMusicSinger();
    song.album = music.getMusicAlbum();
    song.sourceUrl = QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded);
    return song;
}

PlaylistSong PlaylistModulePage::songFromMusic(const Music& music) const
{
    PlaylistSong song;
    song.musicId = music.getMusicId();
    song.libraryEntryId = music.getLibraryEntryId();
    song.title = music.getMusicName();
    song.artist = music.getMusicSinger();
    song.album = music.getMusicAlbum();
    song.sourceUrl = music.getMusicUrl().toString(QUrl::FullyEncoded);
    song.coverUrl = music.getCoverUrl();
    song.lyricUrl = music.getLyricUrl();
    song.downloadUrl = music.getDownloadUrl();
    song.quality = music.getQuality();
    song.durationMs = music.getMusicDuration();
    return song;
}

bool PlaylistModulePage::addMusicToPlaylist(const Music& music, int playlistId)
{
    if (playlistId <= 0)
    {
        return false;
    }

    const PlaylistSong song = songFromMusic(music);
    const bool added = repository().addSongToPlaylist(playlistId, song);
    if (added)
    {
        syncSongToServer(playlistId, song);
        refreshPlaylistGrid();
        if (m_currentPlaylistId == playlistId)
        {
            refreshSongList();
        }
        return true;
    }

    MusicFeedback::information(this, QStringLiteral("歌单"), QStringLiteral("这首歌已经在该歌单中，或暂时无法加入。"));
    return false;
}

void PlaylistModulePage::addImportedMusicToPlaylist(const QStringList& importedPaths, int playlistId)
{
    if (playlistId <= 0)
    {
        return;
    }

    for (const QString& path : importedPaths)
    {
        PlaylistSong song = songFromLocalPath(path);
        if (repository().addSongToPlaylist(playlistId, song))
        {
            syncSongToServer(playlistId, song);
        }
    }

    if (m_currentPlaylistId == playlistId)
    {
        refreshSongList();
    }
    refreshPlaylistGrid();
}

void PlaylistModulePage::syncPlaylistToServer(const PlaylistInfo& info)
{
    Q_UNUSED(info);
    // Reserved: package playlist metadata and send it to the server later.
}

void PlaylistModulePage::syncSongToServer(int playlistId, const PlaylistSong& song)
{
    Q_UNUSED(playlistId);
    Q_UNUSED(song);
    // Reserved: package playlist-song changes and send them to the server later.
}
