#include "commonpage.h"

#include "listitembox.h"
#include "themediconbutton.h"
#include "themeruntime.h"

#include <QCoreApplication>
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

CommonPage::CommonPage(QWidget* parent)
    : ThemeAwareWidget(parent)
    , m_titleLabel(new QLabel(this))
    , m_coverLabel(new QLabel(this))
    , m_playAllButton(new ThemedIconButton(this))
    , m_extractAudioButton(new QPushButton(QStringLiteral("提取音频"), this))
    , m_musicListWidget(new QListWidget(this))
    , pageType(LOCAL_PAGE)
{
    setProperty("surfaceRole", QStringLiteral("window"));
    setAutoFillBackground(true);

    m_titleLabel->setProperty("textRole", QStringLiteral("title"));
    m_titleLabel->setText(QStringLiteral("音乐"));
    m_coverLabel->setFixedSize(88, 88);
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
    m_extractAudioButton->setMinimumHeight(34);

    auto* actionLayout = new QHBoxLayout;
    actionLayout->setSpacing(10);
    actionLayout->addWidget(m_coverLabel);
    auto* titleLayout = new QVBoxLayout;
    titleLayout->addWidget(m_titleLabel);
    auto* buttonLayout = new QHBoxLayout;
    buttonLayout->addWidget(m_playAllButton);
    buttonLayout->addWidget(m_extractAudioButton);
    buttonLayout->addStretch(1);
    titleLayout->addLayout(buttonLayout);
    titleLayout->addStretch(1);
    actionLayout->addLayout(titleLayout, 1);

    auto* columnHeader = new QHBoxLayout;
    columnHeader->setContentsMargins(14, 0, 14, 0);
    auto* nameHeader = new QLabel(QStringLiteral("歌曲"));
    auto* artistHeader = new QLabel(QStringLiteral("歌手"));
    auto* albumHeader = new QLabel(QStringLiteral("专辑"));
    nameHeader->setProperty("textRole", QStringLiteral("secondary"));
    artistHeader->setProperty("textRole", QStringLiteral("secondary"));
    albumHeader->setProperty("textRole", QStringLiteral("secondary"));
    nameHeader->setFixedWidth(340);
    artistHeader->setFixedWidth(180);
    columnHeader->addWidget(nameHeader);
    columnHeader->addWidget(artistHeader);
    columnHeader->addWidget(albumHeader, 1);
    columnHeader->addSpacing(140);

    m_musicListWidget->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_musicListWidget->setFrameShape(QFrame::NoFrame);
    m_musicListWidget->setAlternatingRowColors(true);
    m_musicListWidget->setSpacing(1);

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(24, 20, 24, 16);
    rootLayout->setSpacing(12);
    rootLayout->addLayout(actionLayout);
    rootLayout->addLayout(columnHeader);
    rootLayout->addWidget(m_musicListWidget, 1);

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
}

CommonPage::~CommonPage() = default;

void CommonPage::setMusicListType(PageType pageType)
{
    this->pageType = pageType;
    m_extractAudioButton->setVisible(pageType != ONLINE_PAGE);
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
            if (music.getIsLike())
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
    m_musicListWidget->clear();
    addMusicToMusicPage(musicList);

    for (const auto& musicId : musicOfPage)
    {
        auto it = musicList.findMusicByMusicId(musicId);
        if (it == musicList.end())
        {
            continue;
        }

        auto* listItemBox = new ListItemBox(this);
        listItemBox->setMusicName(it->getMusicName());
        listItemBox->setMusicSinger(it->getMusicSinger());
        listItemBox->setMusicAlbum(it->getMusicAlbum());
        listItemBox->setLikeMusic(it->getIsLike());

        const QString itemMusicId = it->getMusicId();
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
        item->setSizeHint(QSize(listItemBox->sizeHint().width(), listItemBox->sizeHint().height()));
        m_musicListWidget->setItemWidget(item, listItemBox);

        connect(listItemBox, &ListItemBox::setIsLike, this, [this, itemMusicId](bool isLike) {
            emit updataLikeMusic(isLike, itemMusicId);
        });

        connect(listItemBox, &ListItemBox::addToPlaylistRequested, this, [this, itemMusicId]() {
            emit addToPlaylistRequested(itemMusicId);
        });

        if (pageType == ONLINE_PAGE)
        {
            connect(listItemBox, &ListItemBox::downloadRequested, this, [this, itemMusicId](const QUrl& url) {
                emit downloadRequested(url, itemMusicId);
            });
        }
    }

    repaint();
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
