#include "widgets/pageinsets.h"
#include "commonpage.h"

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
#include <QMessageBox>
#include <QProcess>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSizePolicy>
#include <QVBoxLayout>
#include <QVariant>
#include <QResizeEvent>

CommonPage::CommonPage(QWidget* parent)
    : ThemeAwareWidget(parent)
    , m_titleLabel(new QLabel(this))
    , m_coverLabel(new QLabel(this))
    , m_playAllButton(new ThemedIconButton(this))
    , m_extractAudioButton(new QPushButton(QStringLiteral("提取音频"), this))
    , m_musicListWidget(new QListWidget(this))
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
    m_coverLabel->setFixedSize(104, 104);
    m_coverLabel->setAlignment(Qt::AlignCenter);
    m_coverLabel->setText(QStringLiteral("封面"));
    m_coverLabel->setProperty("surfaceRole", QStringLiteral("elevated"));
    m_coverLabel->setAutoFillBackground(true);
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

    auto* pageHeader = new QFrame(this);
    pageHeader->setObjectName(QStringLiteral("libraryPageHeader"));
    pageHeader->setProperty("pageHeader", true);
    auto* actionLayout = new QHBoxLayout(pageHeader);
    actionLayout->setContentsMargins(0, 0, 0, 16);
    actionLayout->setSpacing(24);
    m_coverLabel->hide();
    actionLayout->addWidget(m_coverLabel);
    auto* titleLayout = new QVBoxLayout;
    titleLayout->setSpacing(14);
    auto* eyebrow = new QLabel(tr("你的音乐收藏"), this);
    eyebrow->setProperty("textRole", QStringLiteral("eyebrow"));
    titleLayout->addWidget(eyebrow);
    titleLayout->addWidget(m_titleLabel);
    auto* buttonLayout = new QHBoxLayout;
    buttonLayout->addWidget(m_playAllButton);
    buttonLayout->addWidget(m_extractAudioButton);
    buttonLayout->addWidget(m_favoriteFilter);
    buttonLayout->addStretch(1);
    titleLayout->addLayout(buttonLayout);
    titleLayout->addStretch(1);
    actionLayout->addLayout(titleLayout, 1);

    auto* columnHeaderFrame = new QFrame(this);
    columnHeaderFrame->setObjectName(QStringLiteral("libraryColumnHeader"));
    auto* columnHeader = new QHBoxLayout(columnHeaderFrame);
    columnHeader->setContentsMargins(16, 0, 12, 0);
    columnHeader->setSpacing(8);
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
    auto* actionsHeader = new QWidget;
    actionsHeader->setFixedWidth(148);
    columnHeader->addWidget(actionsHeader);

    m_musicListWidget->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_musicListWidget->setObjectName(QStringLiteral("libraryMusicList"));
    m_musicListWidget->setFrameShape(QFrame::NoFrame);
    m_musicListWidget->setAlternatingRowColors(false);
    m_musicListWidget->setSpacing(0);
    m_musicListWidget->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_musicListWidget->setResizeMode(QListView::Adjust);
    m_musicListWidget->viewport()->installEventFilter(this);

    auto* listPanel = new QFrame(this);
    listPanel->setObjectName(QStringLiteral("libraryListPanel"));
    auto* listPanelLayout = new QVBoxLayout(listPanel);
    listPanelLayout->setContentsMargins(0, 0, 0, 0);
    listPanelLayout->setSpacing(0);
    listPanelLayout->addWidget(columnHeaderFrame);
    m_emptyState = new QLabel(tr("把喜欢的音乐，留在这里\n\n导入音乐，或从音乐馆开始聆听。"), listPanel);
    m_emptyState->setObjectName(QStringLiteral("libraryEmptyState"));
    m_emptyState->setProperty("textRole", QStringLiteral("secondary"));
    m_emptyState->setAlignment(Qt::AlignCenter);
    m_emptyState->setWordWrap(true);
    m_emptyState->setMinimumHeight(100);
    listPanelLayout->addWidget(m_emptyState, 1);
    m_musicListWidget->hide();
    listPanelLayout->addWidget(m_musicListWidget, 1);

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(28, 24, 28, 24);
    PageInsets::apply(this);
    rootLayout->setSpacing(0);
    rootLayout->addWidget(pageHeader);
    rootLayout->addSpacing(16);
    rootLayout->addWidget(listPanel, 1);

    connect(m_playAllButton, &QPushButton::clicked, this, [this]() {
        emit playAll(pageType);
    });

    connect(m_extractAudioButton,
            &QPushButton::clicked,
            this,
            &CommonPage::on_extractAudioBtn_clicked);

    connect(m_musicListWidget, &QListWidget::doubleClicked, this, [this](const QModelIndex& index) {
        emit playMusicByIndex(this, index.row());
    });
    connect(m_favoriteFilter, &QComboBox::currentIndexChanged,
            this, [this]() {
        if (pageType == LIKE_PAGE)
            reFresh(m_currentMusicList);
    });
}

CommonPage::~CommonPage() = default;

void CommonPage::resizeEvent(QResizeEvent* event)
{
    ThemeAwareWidget::resizeEvent(event);
    const bool compact = width() < 760;
    m_albumHeader->setVisible(m_musicListWidget->viewport()->width() >= 620);
    m_coverLabel->setFixedSize(compact ? 80 : 104, compact ? 80 : 104);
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
}

void CommonPage::setCommonPageUI(const QString &text, const QString &imagePath)
{
    m_titleLabel->setText(text);
    m_coverLabel->setPixmap(QPixmap(imagePath));
    m_coverLabel->setScaledContents(true);
}

void CommonPage::addMusicToMusicPage(MusicList &musicList)
{
    musicOfPage.clear();

    for (const auto& music : musicList)
    {
        switch (pageType)
        {
        case LIKE_PAGE:
            if (music.getIsLike()
                && (m_favoriteFilter->currentIndex() == 0
                    || (m_favoriteFilter->currentIndex() == 1 && music.hasLocalSource())
                    || (m_favoriteFilter->currentIndex() == 2 && music.hasServerSource())))
            {
                musicOfPage.push_back(music.getMusicId());
            }
            break;
        case LOCAL_PAGE:
            if (music.getMusicUrl().isLocalFile())
            {
                musicOfPage.push_back(music.getMusicId());
            }
            break;
        case HISTORY_PAGE:
            if (music.getIsHistory())
            {
                musicOfPage.push_back(music.getMusicId());
            }
            break;
        case ONLINE_PAGE:
            musicOfPage.push_back(music.getMusicId());
            break;
        default:
            qDebug() << "Unsupported page type";
            break;
        }
    }
}

void CommonPage::reFresh(MusicList &musicList)
{
    if (&musicList != &m_currentMusicList)
        m_currentMusicList = musicList;
    m_musicListWidget->clear();
    addMusicToMusicPage(m_currentMusicList);

    for (const auto& musicId : musicOfPage)
    {
        auto it = m_currentMusicList.findMusicByMusicId(musicId);
        if (it == m_currentMusicList.end())
        {
            continue;
        }

        auto* listItemBox = new ListItemBox(this);
        listItemBox->setMusicName(it->getMusicName());
        listItemBox->setMusicSinger(it->getMusicSinger());
        listItemBox->setMusicAlbum(it->getMusicAlbum());
        listItemBox->setLikeMusic(it->getIsLike());
        if (pageType == LIKE_PAGE)
        {
            listItemBox->setFavoritePresentation(
                it->getIsLike(), it->hasLocalSource(), it->hasServerSource(),
                it->isDownloadComplete(), it->getFavoriteSyncState());
        }

        const QString itemMusicId = it->getMusicId();
        listItemBox->setShowMvButton(m_mvAssets.contains(itemMusicId));
        connect(listItemBox, &ListItemBox::mvRequested, this, [this, itemMusicId] { emit mvRequested(itemMusicId); });
        const QUrl itemDownloadUrl = QUrl(it->getDownloadUrl());

        if (pageType == ONLINE_PAGE)
        {
            listItemBox->setShowDownloadBtn(true);
            listItemBox->setShowLogoLabel(false);
            listItemBox->setShowExtractAudioBtn(false);
            listItemBox->setDownloadUrl(itemDownloadUrl);
        }
        else if (pageType == HISTORY_PAGE)
        {
            listItemBox->setShowLogoLabel(true);
            listItemBox->setSourceTag(!it->getMusicUrl().isLocalFile());
        }
        else
        {
            listItemBox->setShowLogoLabel(false);
        }

        auto* item = new QListWidgetItem(m_musicListWidget);
        item->setSizeHint(QSize(0, listItemBox->sizeHint().height()));
        m_musicListWidget->setItemWidget(item, listItemBox);

        connect(listItemBox, &ListItemBox::setIsLike, this, [this, itemMusicId](bool isLike) {
            emit updataLikeMusic(isLike, itemMusicId);
        });

        connect(listItemBox, &ListItemBox::addToPlaylistRequested, this, [this, itemMusicId]() {
            emit addToPlaylistRequested(itemMusicId);
        });
        connect(listItemBox, &ListItemBox::keepFavoriteOnDeviceRequested,
                this, [this, itemMusicId]() {
            emit keepFavoriteOnDeviceRequested(itemMusicId);
        });
        connect(listItemBox, &ListItemBox::hideFavoriteOnDeviceRequested,
                this, [this, itemMusicId]() {
            emit hideFavoriteOnDeviceRequested(itemMusicId);
        });

        if (pageType == ONLINE_PAGE)
        {
            connect(listItemBox, &ListItemBox::downloadRequested, this, [this, itemMusicId](const QUrl& url) {
                emit downloadRequested(url, itemMusicId);
            });
        }
    }

    const bool empty = m_musicListWidget->count() == 0;
    m_emptyState->setVisible(empty);
    m_musicListWidget->setVisible(!empty);
    m_playAllButton->setEnabled(!empty);
    update();
}

MusicList CommonPage::visibleMusicList()
{
    MusicList result;
    for (const QString& musicId : musicOfPage)
    {
        auto music = m_currentMusicList.findMusicByMusicId(musicId);
        if (music != m_currentMusicList.end()) result.append(*music);
    }
    return result;
}

void CommonPage::setMusicImage(QPixmap pixmap)
{
    m_coverLabel->setPixmap(pixmap);
    m_coverLabel->setScaledContents(true);
}

QString CommonPage::getMusicIdByIndex(int index)
{
    if (index < 0 || index >= musicOfPage.size())
    {
        qDebug() << "No music at index" << index;
        return QString();
    }

    return musicOfPage[index];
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
        QMessageBox::warning(this,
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
        QMessageBox::warning(this,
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
            QMessageBox::information(this,
                                     QStringLiteral("提取成功"),
                                     QStringLiteral("音频已提取并保存到：%1").arg(extractedAudioPath));
        }
        else
        {
            const QString errorText = QString::fromLocal8Bit(process->readAllStandardError()).trimmed();
            QMessageBox::warning(this,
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
