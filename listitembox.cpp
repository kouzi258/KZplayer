#include "listitembox.h"

#include "duotoneiconrenderer.h"
#include "themediconbutton.h"
#include "interface/FavoritePresentation.h"
#include "widgets/elidedlabel.h"

#include <QApplication>
#include <QEnterEvent>
#include <QContextMenuEvent>
#include <QMenu>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QResizeEvent>
#include <QVBoxLayout>

namespace
{
ThemedIconButton* makeIconButton(const QString& iconPath,
                                 const QString& toolTip,
                                 QWidget* parent)
{
    auto* button = new ThemedIconButton(parent);
    button->setIconStem(
        DuotoneIconRenderer::stemFromLegacyPath(iconPath));
    button->setToolTip(toolTip);
    button->setFixedSize(34, 34);
    button->setFlat(true);
    return button;
}
}

ListItemBox::ListItemBox(QWidget* parent)
    : QWidget(parent)
    , m_nameLabel(new ElidedLabel(this))
    , m_singerLabel(new ElidedLabel(this))
    , m_albumLabel(new ElidedLabel(this))
    , m_sourceLabel(new ElidedLabel(this))
    , m_number(new QLabel(this))
    , m_duration(new QLabel(this))
    , m_likeButton(makeIconButton(QStringLiteral(":/images/like_3.png"),
                                  QStringLiteral("收藏"),
                                  this))
    , m_downloadButton(makeIconButton(QStringLiteral(":/images/download.png"),
                                      QStringLiteral("下载"),
                                      this))
    , m_addPlaylistButton(makeIconButton(QStringLiteral(":/images/add.png"),
                                         QStringLiteral("添加到歌单"),
                                         this))
{
    setMinimumHeight(RowHeight);
    m_likeButton->setObjectName(QStringLiteral("musicFavoriteButton"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAttribute(Qt::WA_Hover, true);

    m_nameLabel->setObjectName(QStringLiteral("trackRowTitle"));
    m_singerLabel->setObjectName(QStringLiteral("trackRowArtist"));
    m_albumLabel->setObjectName(QStringLiteral("trackRowAlbum"));
    m_singerLabel->setProperty("textRole", QStringLiteral("secondary"));
    m_albumLabel->setProperty("textRole", QStringLiteral("secondary"));
    m_sourceLabel->setProperty("textRole", QStringLiteral("secondary"));
    QFont sourceFont = m_sourceLabel->font();
    sourceFont.setPointSize(8);
    m_sourceLabel->setFont(sourceFont);
    m_sourceLabel->hide();
    m_downloadButton->hide();
    m_mvButton = makeIconButton(QStringLiteral(":/images/mv.png"),
                               QStringLiteral("播放这首歌的 MV（本地优先）"), this);
    m_mvButton->setObjectName(QStringLiteral("musicMvButton"));
    m_mvButton->setCursor(Qt::PointingHandCursor);
    m_mvButton->setAccessibleName(QStringLiteral("播放 MV"));
    m_mvButton->hide();

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(16, 6, 12, 6);
    layout->setSpacing(8);
    m_number->setFixedWidth(32);
    m_duration->setFixedWidth(58);
    for (auto* field : {m_number, m_duration}) {
        field->setAlignment(Qt::AlignCenter);
        field->setProperty("textRole", "utility");
        field->hide();
    }
    layout->addWidget(m_number);
    auto* titleColumn = new QVBoxLayout;
    titleColumn->setSpacing(2);
    titleColumn->addWidget(m_nameLabel);
    titleColumn->addWidget(m_sourceLabel);
    layout->addLayout(titleColumn, 3);
    layout->addWidget(m_singerLabel, 2);
    layout->addWidget(m_albumLabel, 2);
    layout->addWidget(m_duration);
    auto* actions = new QWidget(this);
    actions->setObjectName(QStringLiteral("trackRowActions"));
    actions->setFixedWidth(148);
    auto* actionLayout = new QHBoxLayout(actions);
    actionLayout->setContentsMargins(0, 0, 0, 0);
    actionLayout->setSpacing(4);
    actionLayout->addStretch();
    actionLayout->addWidget(m_likeButton);
    actionLayout->addWidget(m_mvButton);
    actionLayout->addWidget(m_downloadButton);
    actionLayout->addWidget(m_addPlaylistButton);
    layout->addWidget(actions);

    connect(m_likeButton,
            &QPushButton::clicked,
            this,
            &ListItemBox::onLikeButtonClicked);
    connect(m_mvButton, &QPushButton::clicked, this, &ListItemBox::mvRequested);
    connect(m_downloadButton, &QPushButton::clicked, this, [this]() {
        if (!m_downloadUrl.isEmpty())
        {
            emit downloadRequested(m_downloadUrl);
        }
    });
    connect(m_addPlaylistButton,
            &QPushButton::clicked,
            this,
            &ListItemBox::addToPlaylistRequested);
}

ListItemBox::~ListItemBox() = default;
int ListItemBox::numberColumnWidth(int count)
{
    if (count < 1000) return 32;
    const auto digits = QString::number(count).size();
    const QFontMetrics metrics(QApplication::font());
    return qMax(32, metrics.horizontalAdvance(QString(digits, QLatin1Char('8'))) + 4);
}

void ListItemBox::setTrackDetails(int number, qint64 durationMs, int count)
{
    m_number->setFixedWidth(numberColumnWidth(count));
    m_number->setText(QString::number(number).rightJustified(2, '0'));
    m_number->show();
    const qint64 seconds = durationMs / 1000;
    m_duration->setText(seconds > 0
        ? QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QChar('0'))
        : QStringLiteral("—"));
    m_duration->show();
}

void ListItemBox::setShowMvButton(bool show) { m_mvButton->setVisible(show); }

void ListItemBox::setMusicName(const QString& musicName)
{
    m_nameLabel->setText(musicName);
    m_nameLabel->setToolTip(musicName);
}

void ListItemBox::setMusicSinger(const QString& musicSinger)
{
    m_singerLabel->setText(musicSinger);
    m_singerLabel->setToolTip(musicSinger);
}

void ListItemBox::setMusicAlbum(const QString& musicAlbum)
{
    m_albumLabel->setText(musicAlbum);
    m_albumLabel->setToolTip(musicAlbum);
}

void ListItemBox::setMusicId(const QString& id)
{
    if (m_musicId == id) return;
    // A pressed editor can leave the viewport before the mouse is released.
    for (auto* button : {m_likeButton, m_addPlaylistButton, m_mvButton, m_downloadButton})
        button->setDown(false);
    m_musicId = id;
}

void ListItemBox::setFavoritePending(bool pending)
{
    m_likeButton->setEnabled(!pending);
    m_likeButton->setToolTip(pending ? tr("正在保存收藏…") : tr("收藏"));
}

void ListItemBox::setLikeMusic(bool isLike)
{
    m_isLike = isLike;
    updateLikeIcon();
}

void ListItemBox::setShowLikeBtn(bool show)
{
    m_likeButton->setVisible(show);
}

void ListItemBox::setShowDownloadBtn(bool show)
{
    m_downloadButton->setVisible(show);
}

void ListItemBox::setShowAddPlaylistBtn(bool show)
{
    m_addPlaylistButton->setVisible(show);
}

void ListItemBox::setShowExtractAudioBtn(bool show)
{
    Q_UNUSED(show);
}

void ListItemBox::setShowLogoLabel(bool show)
{
    m_hasFavoriteContext = false;
    m_sourceLabel->setVisible(show);
}

void ListItemBox::setSourceTag(bool isOnline)
{
    m_sourceLabel->setText(isOnline ? QStringLiteral("云") : QStringLiteral("本地"));
    m_sourceLabel->setToolTip(isOnline ? QStringLiteral("在线音乐") : QStringLiteral("本地音乐"));
}

void ListItemBox::setFavoritePresentation(
    bool favorite,
    bool hasLocalSource,
    bool hasServerSource,
    bool downloadComplete,
    const QString& syncState)
{
    FavoriteSyncState state = FavoriteSyncState::DeviceOnly;
    if (syncState == QStringLiteral("pending")) state = FavoriteSyncState::Pending;
    else if (syncState == QStringLiteral("failed")) state = FavoriteSyncState::Failed;
    else if (syncState == QStringLiteral("synced")) state = FavoriteSyncState::Synced;
    const FavoritePresentationState presentation = presentFavorite(
        favorite, hasLocalSource, hasServerSource, downloadComplete, state);
    QStringList labels;
    if (presentation.sourceIcons.contains(QStringLiteral("source-local")))
        labels.append(QStringLiteral("本地"));
    if (presentation.sourceIcons.contains(QStringLiteral("source-server")))
        labels.append(QStringLiteral("云端"));
    if (!presentation.availabilityIcon.isEmpty() && !hasLocalSource)
        labels.append(QStringLiteral("已下载"));
    if (state == FavoriteSyncState::Pending) labels.append(QStringLiteral("待同步"));
    else if (state == FavoriteSyncState::Failed) labels.append(QStringLiteral("同步失败"));
    else if (state == FavoriteSyncState::DeviceOnly) labels.append(QStringLiteral("仅本机"));
    m_sourceLabel->setText(labels.join(QStringLiteral(" · ")));
    m_sourceLabel->setToolTip(labels.join(QStringLiteral("，")));
    m_sourceLabel->setVisible(!labels.isEmpty());
    m_hasFavoriteContext = favorite;
}

void ListItemBox::contextMenuEvent(QContextMenuEvent* event)
{
    if (!m_hasFavoriteContext)
    {
        QWidget::contextMenuEvent(event);
        return;
    }
    const QString originalId = m_musicId;
    QMenu menu(this);
    QAction* keep = menu.addAction(QStringLiteral("仅保留在此设备"));
    QAction* hide = menu.addAction(QStringLiteral("在此设备隐藏"));
    QAction* selected = menu.exec(event->globalPos());
    if (originalId != m_musicId || !m_hasFavoriteContext) return;
    if (selected == keep) emit keepFavoriteOnDeviceRequested();
    else if (selected == hide) emit hideFavoriteOnDeviceRequested();
}

void ListItemBox::setDownloadUrl(const QUrl& url)
{
    m_downloadUrl = url;
}

QSize ListItemBox::sizeHint() const
{
    return QSize(480, RowHeight);
}

void ListItemBox::resizeEvent(QResizeEvent* event)
{
    m_albumLabel->setVisible(width() >= 620);
    QWidget::resizeEvent(event);
}

void ListItemBox::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    if (m_hovered)
    {
        QColor hover = palette().color(QPalette::Highlight);
        hover.setAlpha(16);
        painter.setPen(Qt::NoPen);
        painter.setBrush(hover);
        painter.drawRoundedRect(rect().adjusted(2, 1, -2, -1), 5, 5);
    }

}

void ListItemBox::enterEvent(QEnterEvent* event)
{
    m_hovered = true;
    update();
    QWidget::enterEvent(event);
}

void ListItemBox::leaveEvent(QEvent* event)
{
    m_hovered = false;
    update();
    QWidget::leaveEvent(event);
}

void ListItemBox::onLikeButtonClicked()
{
    // The model updates the icon only after the host has saved the change.
    emit setIsLike(!m_isLike);
}

void ListItemBox::updateLikeIcon()
{
    m_likeButton->setIconStem(
        m_isLike
            ? QStringLiteral("like_2")
            : QStringLiteral("like_3"));
}
