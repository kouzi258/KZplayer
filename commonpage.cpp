#include "widgets/pageinsets.h"
#include "widgets/recordsleeve.h"
#include "widgets/libraryart.h"
#include "commonpage.h"

#include "widgets/librarytrackview.h"
#include "listitembox.h"
#include "themediconbutton.h"
#include "themeruntime.h"

#include <QCoreApplication>
#include <QComboBox>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include "widgets/musicfeedback.h"
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QHBoxLayout>
#include <QLabel>
#include <utility>
#include <QPushButton>
#include <QSizePolicy>
#include <QStyle>
#include <QVBoxLayout>
#include <QVariant>
#include <QResizeEvent>

namespace {
class LibraryBanner final : public QFrame
{
public:
    using QFrame::QFrame;

protected:
    void paintEvent(QPaintEvent*) override
    {
        // A transparent QFrame can have a black Window brush even with a light theme.
        const QColor paper(ThemeRuntime::instance().token(QStringLiteral("color.windowBg"),
                                                          QStringLiteral("#fbfaf7")).toString());
        const QString scene = ThemeRuntime::instance().token(QStringLiteral("scene.image")).toString();
        const QString path = LibraryArt::image(paper, scene);
        // Limit the crop on ultra-wide windows so the boat stays in frame.
        const int artWidth = qMin(width(), qRound(height() * 4.8));
        const QSize pixels = QSize(artWidth, height()) * devicePixelRatioF();
        if (pixels.isEmpty()) return;
        if (pixels != m_art.size() || path != m_path) {
            m_path = path;
            QPixmap source(path);
            if (source.isNull() && !scene.isEmpty()) source.load(LibraryArt::image(paper, {}));
            const auto scaled = source.scaled(pixels, Qt::KeepAspectRatioByExpanding,
                                              Qt::SmoothTransformation);
            m_art = scaled.copy(scaled.width() - pixels.width(),
                                (scaled.height() - pixels.height()) / 2,
                                pixels.width(), pixels.height());
        }
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QPainterPath shape;
        shape.addRoundedRect(QRectF(rect()), 16, 16);
        painter.setClipPath(shape);
        const QColor base = !scene.isEmpty() ? paper
            : paper.lightness() < 135 ? QColor("#102b40") : QColor("#f8ebd7");
        painter.fillRect(rect(), base);
        const int left = width() - artWidth;
        painter.drawPixmap(QRect(left, 0, artWidth, height()), m_art);
        const int end = qMax(left + artWidth / 2, qMin(440, width() * 2 / 3));
        QLinearGradient veil(left, 0, end, 0);
        veil.setColorAt(0, base);
        QColor tint = base;
        tint.setAlpha(220);
        veil.setColorAt(0.45, tint);
        tint.setAlpha(0);
        veil.setColorAt(1, tint);
        painter.fillRect(rect(), veil);
    }

private:
    QPixmap m_art;
    QString m_path;
};

}

CommonPage::CommonPage(QWidget* parent)
    : ThemeAwareWidget(parent)
    , m_titleLabel(new QLabel(this))
    , m_coverLabel(new RecordSleeve(this))
    , m_playAllButton(new ThemedIconButton(this))
    , m_extractAudioButton(new QPushButton(QStringLiteral("提取音频"), this))
    , m_musicListWidget(new LibraryTrackView(this))
    , m_favoriteFilter(new QComboBox(this))
    , pageType(LOCAL_PAGE)
{
    setObjectName(QStringLiteral("commonLibraryPage"));
    setProperty("surfaceRole", QStringLiteral("window"));
    setAutoFillBackground(true);

    m_titleLabel->setObjectName(QStringLiteral("libraryPageTitle"));
    m_titleLabel->setProperty("textRole", QStringLiteral("title"));
    m_titleLabel->setText(QStringLiteral("音乐"));
    m_coverLabel->setObjectName(QStringLiteral("libraryPageCover"));
    m_coverLabel->setFixedSize(146, 116);
    m_coverLabel->setAlignment(Qt::AlignCenter);
    m_coverLabel->setAccessibleName(tr("唱片封套"));
    ThemeRuntime::instance().registerWidget(this);
    ThemeRuntime::instance().registerWidget(m_coverLabel);

    m_playAllButton->setText(QStringLiteral("播放全部"));
    m_playAllButton->setIconStem(QStringLiteral("play_2"));
    m_playAllButton->setMinimumWidth(118);
    m_playAllButton->setMinimumHeight(34);
    m_playAllButton->setSizePolicy(
        QSizePolicy::Minimum,
        QSizePolicy::Fixed);
    m_playAllButton->setProperty("primary", true);
    m_playAllButton->setEnabled(false);
    m_extractAudioButton->setProperty("quietAction", true);
    m_extractAudioButton->setMinimumHeight(34);
    m_favoriteFilter->addItem(QStringLiteral("全部"));
    m_favoriteFilter->addItem(QStringLiteral("本地来源"));
    m_favoriteFilter->addItem(QStringLiteral("服务器来源"));
    m_favoriteFilter->setVisible(false);

    auto* pageHeader = new LibraryBanner(this);
    m_header = pageHeader;
    pageHeader->setObjectName(QStringLiteral("libraryPageHeader"));
    auto* actionLayout = new QHBoxLayout(pageHeader);
    actionLayout->setContentsMargins(30, 18, 20, 18);
    actionLayout->setSpacing(18);
    auto* titleLayout = new QVBoxLayout;
    titleLayout->setSpacing(6);
    titleLayout->addStretch();
    titleLayout->addWidget(m_titleLabel);
    m_trackCount = new QLabel(tr("0 首歌曲"), this);
    m_trackCount->setObjectName("libraryTrackCount");
    m_trackCount->setProperty("textRole", QStringLiteral("secondary"));
    titleLayout->addWidget(m_trackCount);
    titleLayout->addSpacing(10);
    auto* buttonLayout = new QHBoxLayout;
    buttonLayout->setSpacing(10);
    m_importButton = new QPushButton(tr("导入音乐"), pageHeader);
    m_importButton->setObjectName("libraryImport");
    m_importButton->setCursor(Qt::PointingHandCursor);
    m_importButton->setMinimumHeight(36);
    m_playAllButton->setCursor(Qt::PointingHandCursor);
    m_extractAudioButton->setToolTip(tr("从视频文件提取音频"));
    connect(m_importButton, &QPushButton::clicked, this, &CommonPage::importRequested);
    buttonLayout->addWidget(m_playAllButton);
    buttonLayout->addWidget(m_importButton);
    buttonLayout->addWidget(m_favoriteFilter);
    buttonLayout->addWidget(m_extractAudioButton);
    buttonLayout->addStretch(1);
    titleLayout->addLayout(buttonLayout);
    titleLayout->addStretch();
    actionLayout->addWidget(m_coverLabel, 0, Qt::AlignVCenter);
    actionLayout->addLayout(titleLayout, 1);

    auto* columnHeaderFrame = new QFrame(this);
    m_columns = columnHeaderFrame;
    columnHeaderFrame->setObjectName(QStringLiteral("libraryColumnHeader"));
    auto* columnHeader = new QHBoxLayout(columnHeaderFrame);
    columnHeader->setContentsMargins(16, 0, 12, 0);
    columnHeader->setSpacing(8);
    auto* numberHeader = new QLabel(QStringLiteral("#"));
    m_numberHeader = numberHeader;
    numberHeader->setFixedWidth(32);
    numberHeader->setProperty("columnHeader", true);
    numberHeader->setAlignment(Qt::AlignCenter);
    columnHeader->addWidget(numberHeader);
    auto* nameHeader = new QLabel(QStringLiteral("歌曲"));
    auto* artistHeader = new QLabel(QStringLiteral("歌手"));
    auto* albumHeader = new QLabel(QStringLiteral("专辑"));
    m_albumHeader = albumHeader;
    nameHeader->setProperty("textRole", QStringLiteral("secondary"));
    artistHeader->setProperty("textRole", QStringLiteral("secondary"));
    albumHeader->setProperty("textRole", QStringLiteral("secondary"));
    nameHeader->setProperty("columnHeader", true);
    artistHeader->setProperty("columnHeader", true);
    albumHeader->setProperty("columnHeader", true);
    columnHeader->addWidget(nameHeader, 3);
    columnHeader->addWidget(artistHeader, 2);
    columnHeader->addWidget(albumHeader, 2);
    auto* duration = new QLabel(tr("时长"));
    duration->setFixedWidth(58);
    duration->setAlignment(Qt::AlignCenter);
    duration->setProperty("columnHeader", true);
    columnHeader->addWidget(duration);
    auto* actionsHeader = new QWidget;
    actionsHeader->setFixedWidth(148);
    columnHeader->addWidget(actionsHeader);

    m_musicListWidget->viewport()->installEventFilter(this);

    auto* listPanel = new QFrame(this);
    listPanel->setObjectName(QStringLiteral("libraryListPanel"));
    auto* listPanelLayout = new QVBoxLayout(listPanel);
    listPanelLayout->setContentsMargins(0, 0, 0, 0);
    listPanelLayout->setSpacing(0);
    listPanelLayout->addWidget(columnHeaderFrame);
    m_emptyPanel = new QWidget(listPanel);
    auto* emptyLayout = new QVBoxLayout(m_emptyPanel);
    emptyLayout->setContentsMargins(0, 0, 0, 0);
    emptyLayout->setSpacing(18);
    auto* sleeve = RecordSleeve::createPlaceholder(m_emptyPanel);
    emptyLayout->addStretch();
    emptyLayout->addWidget(sleeve, 0, Qt::AlignHCenter);
    m_emptyState = new QLabel(m_emptyPanel);
    m_emptyState->setObjectName(QStringLiteral("libraryEmptyState"));
    m_emptyState->setProperty("textRole", QStringLiteral("secondary"));
    m_emptyState->setAlignment(Qt::AlignCenter);
    m_emptyState->setWordWrap(true);
    emptyLayout->addWidget(m_emptyState);
    emptyLayout->addStretch();
    listPanelLayout->addWidget(m_emptyPanel, 1);
    m_musicListWidget->hide();
    listPanelLayout->addWidget(m_musicListWidget, 1);

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(28, 24, 28, 24);
    PageInsets::apply(this);
    rootLayout->addWidget(pageHeader);
    rootLayout->addWidget(listPanel, 1);
    updateLibraryHeader();

    connect(m_playAllButton, &QPushButton::clicked, this, [this]() {
        emit playAll(pageType);
    });

    connect(m_extractAudioButton,
            &QPushButton::clicked,
            this,
            &CommonPage::on_extractAudioBtn_clicked);

    connect(m_musicListWidget, &QListView::doubleClicked, this, [this](const QModelIndex& index) {
        emit playMusicByIndex(this, index.row());
    });
    connect(m_favoriteFilter, &QComboBox::currentIndexChanged,
            this, [this]() {
        if (pageType == LIKE_PAGE)
            reFresh(m_favorites);
    });
}

CommonPage::~CommonPage() = default;

void CommonPage::resizeEvent(QResizeEvent* event)
{
    ThemeAwareWidget::resizeEvent(event);
    m_albumHeader->setVisible(m_musicListWidget->viewport()->width() >= 620);
    m_header->setFixedHeight(qBound(156, height() / 3, 224));
    updateCoverVisibility();
}

bool CommonPage::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_musicListWidget->viewport() && event->type() == QEvent::Resize)
        m_albumHeader->setVisible(static_cast<QResizeEvent*>(event)->size().width() >= 620);
    return ThemeAwareWidget::eventFilter(watched, event);
}

void CommonPage::setMusicListType(PageType pageType)
{
    this->pageType = pageType;
    m_extractAudioButton->setVisible(pageType != ONLINE_PAGE);
    m_favoriteFilter->setVisible(pageType == LIKE_PAGE);
    updateLibraryHeader();
}

void CommonPage::updateLibraryHeader()
{
    const int count = m_musicListWidget->count();
    m_numberHeader->setFixedWidth(ListItemBox::numberColumnWidth(count));
    const bool local = pageType == LOCAL_PAGE;
    updateCoverVisibility();
    m_importButton->setVisible(local);
    if (m_importButton->property("primary").toBool() != (count == 0)) {
        m_importButton->setProperty("primary", count == 0);
        m_importButton->style()->unpolish(m_importButton);
        m_importButton->style()->polish(m_importButton);
    }
    m_playAllButton->setVisible(count > 0);
    m_playAllButton->setEnabled(count > 0);
    m_trackCount->setText(tr("%1 首歌曲").arg(count));
    m_columns->setVisible(count > 0);
    m_emptyPanel->setVisible(count == 0);
    m_musicListWidget->setVisible(count > 0);
    if (!count) {
        if (local)
            m_emptyState->setText(tr("将音乐文件或文件夹拖到这里\n也可以点击上方的“导入音乐”选择文件"));
        else if (pageType == LIKE_PAGE)
            m_emptyState->setText(m_favoriteFilter->currentIndex() == 0
                ? tr("还没有收藏歌曲\n点击歌曲旁的爱心，就能在这里找到它")
                : tr("此来源下暂无收藏，试试切换到“全部”"));
        else if (pageType == HISTORY_PAGE)
            m_emptyState->setText(tr("播放过的歌曲会出现在这里"));
        else
            m_emptyState->setText(tr("暂无歌曲"));
    }
}

void CommonPage::setCommonPageUI(const QString &text, const QString &imagePath)
{
    m_titleLabel->setText(text);
    setMusicImage(imagePath.isEmpty() ? QPixmap() : QPixmap(imagePath));
}

void CommonPage::reFresh(const MusicList& musicList)
{
    const int filter = m_favoriteFilter->currentIndex();
    if (pageType == LIKE_PAGE && &musicList != &m_favorites)
        m_favorites = musicList;

    QVector<Music> tracks;
    tracks.reserve(musicList.size());
    for (const auto& song : musicList) {
        switch (pageType) {
        case LIKE_PAGE:
            if (!song.getIsLike() || (filter == 1 && !song.hasLocalSource())
                || (filter == 2 && !song.hasServerSource()))
                continue;
            break;
        case LOCAL_PAGE:
            if (!song.getMusicUrl().isLocalFile()) continue;
            break;
        case HISTORY_PAGE:
            if (!song.getIsHistory()) continue;
            break;
        case ONLINE_PAGE:
            break;
        }
        tracks.append(song);
    }
    m_musicListWidget->setTracks(std::move(tracks), pageType, m_mvAssets);
    updateLibraryHeader();
}

void CommonPage::updateFavorite(const QString& musicId, bool liked)
{
    if (pageType == LIKE_PAGE) {
        if (!m_favorites.setLiked(musicId, liked)) return;
        if (liked) {
            reFresh(m_favorites);
            return;
        }
    }
    m_musicListWidget->updateFavorite(musicId, liked);
    if (pageType == LIKE_PAGE) updateLibraryHeader();
}

void CommonPage::setFavoritePending(const QString& musicId, bool pending)
{
    m_musicListWidget->setFavoritePending(musicId, pending);
}

MusicList CommonPage::visibleMusicList()
{
    return m_musicListWidget->visibleTracks();
}

void CommonPage::setMusicImage(QPixmap pixmap)
{
    m_coverLabel->setPixmap(pixmap);
    updateCoverVisibility();
}

void CommonPage::updateCoverVisibility()
{
    m_coverLabel->setVisible(pageType != LOCAL_PAGE && width() >= 920
                             && m_musicListWidget->count() > 0 && !m_coverLabel->pixmap().isNull());
}

QString CommonPage::getMusicIdByIndex(int index)
{
    return m_musicListWidget->musicIdAt(index);
}

void CommonPage::on_extractAudioBtn_clicked()
{
    const QString selectedVideoPath = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("选择视频文件"),
        QString(),
        QStringLiteral("视频文件 (*.mp4 *.mkv *.avi *.mov *.flv)"));
    if (selectedVideoPath.isEmpty())
    {
        return;
    }

    QDir targetMusicDir(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("musics")));
    if (!targetMusicDir.exists() && !targetMusicDir.mkpath(QStringLiteral(".")))
    {
        MusicFeedback::warning(this,
                             QStringLiteral("提取失败"),
                             QStringLiteral("无法创建音乐目录：%1").arg(targetMusicDir.absolutePath()));
        return;
    }

    const QString timeText = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
    QString extractedAudioPath = targetMusicDir.filePath(timeText + QStringLiteral(".mp3"));
    int duplicateIndex = 1;
    while (QFile::exists(extractedAudioPath))
    {
        extractedAudioPath = targetMusicDir.filePath(QStringLiteral("%1_%2.mp3").arg(timeText).arg(duplicateIndex++));
    }

    QStringList arguments;
    arguments << QStringLiteral("-y")
              << QStringLiteral("-i") << selectedVideoPath
              << QStringLiteral("-vn")
              << QStringLiteral("-codec:a") << QStringLiteral("libmp3lame")
              << QStringLiteral("-b:a") << QStringLiteral("320k")
              << extractedAudioPath;

    auto* process = new QProcess(this);
    m_extractAudioButton->setEnabled(false);

    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
        {
            return;
        }

        m_extractAudioButton->setEnabled(true);
        process->setProperty("startFailed", true);
        MusicFeedback::warning(this,
                             QStringLiteral("提取失败"),
                             QStringLiteral("无法启动 ffmpeg，请确认 ffmpeg 已安装并在 PATH 中。"));
        process->deleteLater();
    });

    connect(process,
            QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this,
            [this, process, extractedAudioPath](int exitCode, QProcess::ExitStatus exitStatus) {
        m_extractAudioButton->setEnabled(true);
        if (process->property("startFailed").toBool())
        {
            process->deleteLater();
            return;
        }

        const bool ok = exitStatus == QProcess::NormalExit && exitCode == 0 && QFile::exists(extractedAudioPath);
        if (ok)
        {
            emit localAudioExtracted(extractedAudioPath);
            MusicFeedback::notify(this, tr("音频已提取"), QDir::toNativeSeparators(extractedAudioPath));
        }
        else
        {
            const QString errorText = QString::fromLocal8Bit(process->readAllStandardError()).trimmed();
            MusicFeedback::warning(this,
                                 QStringLiteral("提取失败"),
                                 errorText.isEmpty()
                                     ? QStringLiteral("音频提取失败，请检查 ffmpeg 是否支持该视频格式。")
                                     : errorText.left(600));
            QFile::remove(extractedAudioPath);
        }

        process->deleteLater();
    });

    process->start(QStringLiteral("ffmpeg"), arguments);
}
