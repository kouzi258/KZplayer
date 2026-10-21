#include "listitembox.h"

#include "duotoneiconrenderer.h"
#include "themediconbutton.h"
#include "interface/FavoritePresentation.h"

#include <QEnterEvent>
#include <QContextMenuEvent>
#include <QMenu>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>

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
    , m_nameLabel(new QLabel(this))
    , m_singerLabel(new QLabel(this))
    , m_albumLabel(new QLabel(this))
    , m_sourceLabel(new QLabel(this))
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
    setMinimumHeight(48);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAttribute(Qt::WA_Hover, true);

    m_nameLabel->setMinimumWidth(180);
    m_nameLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_singerLabel->setFixedWidth(180);
    m_albumLabel->setMinimumWidth(120);
    m_albumLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_sourceLabel->setFixedWidth(150);
    m_sourceLabel->setAlignment(Qt::AlignCenter);
    m_sourceLabel->hide();
    m_downloadButton->hide();
    m_mvButton = makeIconButton(QStringLiteral(":/images/mv.png"),
                               QStringLiteral("播放这首歌的 MV（本地优先）"), this);
    m_mvButton->setObjectName(QStringLiteral("musicMvButton"));
    m_mvButton->setCursor(Qt::PointingHandCursor);
    m_mvButton->setAccessibleName(QStringLiteral("播放 MV"));
    m_mvButton->hide();

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(14, 6, 10, 6);
    layout->setSpacing(8);
    layout->addWidget(m_nameLabel, 2);
    layout->addWidget(m_singerLabel);
    layout->addWidget(m_albumLabel, 1);
    layout->addWidget(m_sourceLabel);
    layout->addWidget(m_likeButton);
    layout->addWidget(m_mvButton);
    layout->addWidget(m_downloadButton);
    layout->addWidget(m_addPlaylistButton);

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
    QMenu menu(this);
    QAction* keep = menu.addAction(QStringLiteral("仅保留在此设备"));
    QAction* hide = menu.addAction(QStringLiteral("在此设备隐藏"));
    QAction* selected = menu.exec(event->globalPos());
    if (selected == keep) emit keepFavoriteOnDeviceRequested();
    else if (selected == hide) emit hideFavoriteOnDeviceRequested();
}

void ListItemBox::setDownloadUrl(const QUrl& url)
{
    m_downloadUrl = url;
}

QSize ListItemBox::sizeHint() const
{
    return QSize(760, 48);
}

void ListItemBox::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    if (m_hovered)
    {
        QColor hover = palette().color(QPalette::Highlight);
        hover.setAlpha(28);
        painter.setPen(Qt::NoPen);
        painter.setBrush(hover);
        painter.drawRoundedRect(rect().adjusted(2, 1, -2, -1), 5, 5);
    }

    painter.setPen(QPen(palette().color(QPalette::Mid), 1));
    painter.drawLine(12, height() - 1, width() - 12, height() - 1);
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
    m_isLike = !m_isLike;
    updateLikeIcon();
    emit setIsLike(m_isLike);
}

void ListItemBox::updateLikeIcon()
{
    m_likeButton->setIconStem(
        m_isLike
            ? QStringLiteral("like_2")
            : QStringLiteral("like_3"));
}
