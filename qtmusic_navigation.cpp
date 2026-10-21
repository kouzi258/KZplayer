#include "qtmusic.h"
#include "qtmusicshell.h"
#include "qtmusic_helpers.h"
#include "downloadpage.h"
#include "downloadruntime.h"
#include "interface/PluginCapabilities.h"
#include "interface/PluginEvents.h"
#include "plugincore.h"
#include "plugincontrolpage.h"
#include "pluginmanager.h"
#include "pluginwidgethost.h"
#include "playlistpluginmessages.h"
#include "recbox.h"
#include "immersiveplaybackpage.h"
#include "library_core/libraryuserdatacoordinator.h"
#include "library_core/librarycore.h"
#include "library_core/libraryprojectionadapter.h"

#include <QDebug>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QUrl>
#include <QEvent>
#include <QResizeEvent>
#include <QWindow>

using namespace QtMusicInternal;

void QtMusic::onPluginWidgetCloseRequested(const QString& eventType,
                                           const QVariantMap& data)
{
    Q_UNUSED(eventType);
    const QString pluginId = data.value(QStringLiteral("pluginId")).toString().trimmed();
    if (!pluginId.isEmpty() && pluginWidgetHost && pluginWidgetHost->contains(pluginId))
    {
        returnFromModulePage();
    }
}

void QtMusic::onPluginWidgetOpenRequested(
    const QString& eventType,
    const QVariantMap& data)
{
    Q_UNUSED(eventType);
    QString pluginId =
        data.value(QStringLiteral("pluginId"))
            .toString()
            .trimmed();
    if (pluginId.isEmpty() && pluginSystem)
    {
        const QString capability =
            data.value(QStringLiteral("capability"))
                .toString()
                .trimmed();
        if (!capability.isEmpty())
        {
            pluginId =
                pluginSystem->pluginIdForCapability(
                    capability);
        }
    }
    if (!pluginId.isEmpty()
        && pluginWidgetHost
        && pluginWidgetHost->contains(pluginId))
    {
        showPluginWidgetPage(pluginId);
        return;
    }
    showModulePage(pluginControlPage);
}

void QtMusic::onOnlineSearchAccepted(
    const QString& eventType,
    const QVariantMap& data)
{
    Q_UNUSED(eventType);
    const QString pluginId =
        data.value(QStringLiteral("pluginId"))
            .toString()
            .trimmed();
    if (!pluginId.isEmpty())
    {
        showPluginWidgetPage(pluginId);
    }
}

void QtMusic::initDownloadPage()
{
    downloadPage = new DownloadPage(this);
    downloadPage->setObjectName("downloadPage");
    ui->stackedWidget->addWidget(downloadPage);
    if (downloadRuntime)
    {
        downloadRuntime->setPresentation(downloadPage);
        downloadRuntime->setMediaBaseUrl(QUrl(mediaBaseUrl));
    }

    auto* settingLayout = qobject_cast<QHBoxLayout*>(ui->settingBox->layout());
    if (settingLayout)
    {
        downloadEntryButton = makeIconButton(":/images/download.png", tr("下载管理"));
        settingLayout->insertWidget(1, downloadEntryButton);
        connect(downloadEntryButton, &QPushButton::clicked, this, &QtMusic::showDownloadPage);
    }

    connect(downloadPage, &DownloadPage::backRequested, this, &QtMusic::returnFromDownloadPage);
    connect(downloadPage, &DownloadPage::openDirectoryRequested, this, [this](const QString& path) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    });
}


void QtMusic::initModulePages()
{
    pluginControlPage = new PluginControlPage(this);

    ui->stackedWidget->addWidget(pluginControlPage);

    connect(pluginControlPage, &PluginControlPage::backRequested, this, &QtMusic::returnFromModulePage);
    connect(pluginControlPage, &PluginControlPage::openPluginRequested, this, &QtMusic::showPluginWidgetPage);
}

void QtMusic::connectSignalAndSlots()
{

    connect(ui->rec, &BtForm::btClick, this, &QtMusic::onBtFormClick);
    connect(ui->radio, &BtForm::btClick, this, &QtMusic::onBtFormClick);
    connect(ui->music, &BtForm::btClick, this, &QtMusic::onBtFormClick);
    connect(ui->like, &BtForm::btClick, this, &QtMusic::onBtFormClick);
    connect(ui->local, &BtForm::btClick, this, &QtMusic::onBtFormClick);
    connect(ui->recent, &BtForm::btClick, this, &QtMusic::onBtFormClick);
    connect(ui->pluginSettings, &QPushButton::clicked, this, [this]() {
        showModulePage(pluginControlPage);
    });
    connect(ui->mailbox, &QPushButton::clicked, this, [this]() {
        const QString mailboxPluginId = QStringLiteral("qt_music.mailbox");
        showPluginWidgetPage(mailboxPluginId);
        if (!pluginWidgetHost || !pluginWidgetHost->contains(mailboxPluginId))
            showModulePage(pluginControlPage);
    });
    connect(ui->accountButton, &QPushButton::clicked, this, [this]() {
        const QString accountPluginId = QStringLiteral("qt_music.online_music");
        showPluginWidgetPage(accountPluginId);
        if (!pluginWidgetHost || !pluginWidgetHost->contains(accountPluginId))
            showModulePage(pluginControlPage);
    });
    connect(ui->lineEdit, &QLineEdit::returnPressed, this, [this]() {
        if (corePluginAdapter
            && corePluginAdapter->eventManager())
        {
            corePluginAdapter->eventManager()->publish(
                PluginEvents::OnlineSearchRequested,
                QVariantMap{
                    {QStringLiteral("keyword"),
                     ui->lineEdit->text()},
                    {QStringLiteral("source"),
                     QStringLiteral("search")}});
        }
    });
    connect(ui->recMusicBox, &RecBox::keywordRequested, this, [this](const QString& keyword) {
        if (corePluginAdapter
            && corePluginAdapter->eventManager())
        {
            corePluginAdapter->eventManager()->publish(
                PluginEvents::OnlineSearchRequested,
                QVariantMap{
                    {QStringLiteral("keyword"), keyword},
                    {QStringLiteral("source"),
                     QStringLiteral("recommendation")}});
        }
    });
    connect(ui->supplyMuscBox, &RecBox::keywordRequested, this, [this](const QString& keyword) {
        if (corePluginAdapter
            && corePluginAdapter->eventManager())
        {
            corePluginAdapter->eventManager()->publish(
                PluginEvents::OnlineSearchRequested,
                QVariantMap{
                    {QStringLiteral("keyword"), keyword},
                    {QStringLiteral("source"),
                     QStringLiteral("recommendation")}});
        }
    });

    connect(ui->likePage, &CommonPage::updataLikeMusic, this, &QtMusic::updateLikeMusicAndPage);
    connect(ui->localPage, &CommonPage::updataLikeMusic, this, &QtMusic::updateLikeMusicAndPage);
    connect(ui->recentPage, &CommonPage::updataLikeMusic, this, &QtMusic::updateLikeMusicAndPage);
    connect(ui->likePage, &CommonPage::addToPlaylistRequested, this, &QtMusic::onAddToPlaylistRequested);
    connect(ui->localPage, &CommonPage::addToPlaylistRequested, this, &QtMusic::onAddToPlaylistRequested);
    connect(ui->recentPage, &CommonPage::addToPlaylistRequested, this, &QtMusic::onAddToPlaylistRequested);
    connect(ui->likePage, &CommonPage::keepFavoriteOnDeviceRequested,
            this, [this](const QString& musicId) {
        QString error;
        if (!libraryUserDataCoordinator
            || !libraryUserDataCoordinator->keepFavoriteOnDevice(musicId, &error))
            qWarning() << "Unable to keep favorite on device:" << error;
        refreshLikePage();
    });
    connect(ui->likePage, &CommonPage::hideFavoriteOnDeviceRequested,
            this, [this](const QString& musicId) {
        QString error;
        if (!libraryUserDataCoordinator
            || !libraryUserDataCoordinator->hideFavoriteOnDevice(musicId, &error))
            qWarning() << "Unable to hide favorite on device:" << error;
        refreshLikePage();
    });
    connect(ui->likePage, &CommonPage::localAudioExtracted, this, [this](const QString& filePath) {
        appendImportedLocalMusic(QStringList{filePath});
    });
    connect(ui->localPage, &CommonPage::localAudioExtracted, this, [this](const QString& filePath) {
        appendImportedLocalMusic(QStringList{filePath});
    });
    connect(ui->recentPage, &CommonPage::localAudioExtracted, this, [this](const QString& filePath) {
        appendImportedLocalMusic(QStringList{filePath});
    });


    connect(ui->play, &QPushButton::clicked, this, &QtMusic::onPlayMusic);
    connect(ui->playUp, &QPushButton::clicked, this, &QtMusic::onPlayUpClicked);
    connect(ui->playDown, &QPushButton::clicked, this, &QtMusic::onPlayDownClicked);
    connect(ui->playMode, &QPushButton::clicked, this, &QtMusic::onPlaybackModeClicked);


    connect(ui->likePage, &CommonPage::playAll, this, &QtMusic::onPlayAll);
    connect(ui->localPage, &CommonPage::playAll, this, &QtMusic::onPlayAll);
    connect(ui->recentPage, &CommonPage::playAll, this, &QtMusic::onPlayAll);


    connect(ui->likePage, &CommonPage::playMusicByIndex, this, &QtMusic::playMusicByIndex);
    connect(ui->localPage, &CommonPage::playMusicByIndex, this, &QtMusic::playMusicByIndex);
    connect(ui->recentPage, &CommonPage::playMusicByIndex, this, &QtMusic::playMusicByIndex);


    connect(ui->lrcWord, &QPushButton::clicked, this, &QtMusic::onLrcWordClicked);


    connect(volumeTool, &VolumeTool::setMusicMuted, this, &QtMusic::setPlayerMuted);


    connect(volumeTool, &VolumeTool::setMusicVolume, this, &QtMusic::setPlayerVolume);


    connect(ui->progressBar, &MusicSlider::setMusicSliderPositon, this, &QtMusic::onMusicSliderChanged);
    connect(ui->progressBar,
            &MusicSlider::seekPreviewed,
            playbackCoordinator,
            &PlaybackCoordinator::previewSeekRatio);
}


void QtMusic::updateBtformAnimal()
{
    if (!currentPage)
    {
        const QList<BtForm*> btForms = this->findChildren<BtForm*>();
        for (auto btForm : btForms)
        {
            btForm->showAnimal(false);
        }
        return;
    }

    int index = ui->stackedWidget->indexOf(currentPage);
    if(-1 == index)
    {
        qDebug()<<"该页面不存在";
        return;
    }


    QList<BtForm*> btForms = this->findChildren<BtForm*>();
    for(auto btForm : btForms)
    {
        if(btForm->getPageId() == index)
        {

            btForm->showAnimal(true);
        }
        else
        {
            btForm->showAnimal(false);
        }
    }
}


void QtMusic::onQtMusicQuit()
{
    if (!libraryCore)
    {
        musicList.writeToDB();
        recentMusicList.writeToDB();
        sqlite.close();
    }


    close();

    QCoreApplication::quit();
}


void QtMusic::mousePressEvent(QMouseEvent* event)
{
    QWidget* header = findChild<QWidget*>(
        QStringLiteral("headerBar"));
    const bool inHeader = header
        && header->geometry().contains(
            event->position().toPoint());
    if (event->button() == Qt::LeftButton
        && inHeader
        && windowHandle()
        && windowHandle()->startSystemMove())
    {
        event->accept();
        return;
    }

    QWidget::mousePressEvent(event);
}

void QtMusic::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    if (immersivePlaybackPage)
    {
        immersivePlaybackPage->setGeometry(rect());
    }
}

void QtMusic::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (immersivePlaybackPage
        && event
        && event->type() == QEvent::WindowStateChange)
    {
        immersivePlaybackPage->setVisualActivity(!isMinimized());
    }
    if (ui && ui->max
        && event
        && event->type() == QEvent::WindowStateChange)
    {
        const bool maximized = isMaximized();
        ui->max->setText(maximized
                             ? QStringLiteral("❐")
                             : QStringLiteral("□"));
        ui->max->setToolTip(maximized
                                ? QStringLiteral("还原")
                                : QStringLiteral("最大化"));
    }
}

bool QtMusic::eventFilter(QObject* watched, QEvent* event)
{
    const bool playbackEntry =
        watched == ui->musicCover
        || watched == ui->musicName
        || watched == ui->musicSinger;
    if (playbackEntry
        && event
        && event->type() == QEvent::MouseButtonPress)
    {
        auto* mouseEvent = static_cast<QMouseEvent*>(event);
        if (mouseEvent->button() == Qt::LeftButton)
        {
            return true;
        }
    }
    if (playbackEntry
        && event
        && event->type() == QEvent::MouseButtonRelease)
    {
        auto* mouseEvent = static_cast<QMouseEvent*>(event);
        if (mouseEvent->button() == Qt::LeftButton)
        {
            showImmersivePlaybackPage();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}


void QtMusic::on_quit_clicked()
{
    hide();
}


void QtMusic::showDownloadPage()
{
    if (!downloadPage)
    {
        return;
    }

    pageBeforeDownload = currentPage;
    currentPage = nullptr;
    ui->stackedWidget->setCurrentWidget(downloadPage);
    updateBtformAnimal();
}


void QtMusic::returnFromDownloadPage()
{
    if (!downloadPage)
    {
        return;
    }

    QWidget* targetPage = pageBeforeDownload ? static_cast<QWidget*>(pageBeforeDownload) : static_cast<QWidget*>(ui->localPage);
    ui->stackedWidget->setCurrentWidget(targetPage);
    currentPage = pageBeforeDownload ? pageBeforeDownload : ui->localPage;
    pageBeforeDownload = nullptr;
    updateBtformAnimal();
}


void QtMusic::showModulePage(QWidget* page)
{
    if (!page)
    {
        return;
    }

    pageBeforeModule = currentPage;
    currentPage = nullptr;
    ui->stackedWidget->setCurrentWidget(page);
    updateBtformAnimal();
}


void QtMusic::returnFromModulePage()
{
    if (!pageBeforeModule)
    {
        showMainPage();
        return;
    }

    ui->stackedWidget->setCurrentWidget(pageBeforeModule);
    currentPage = qobject_cast<CommonPage*>(pageBeforeModule);
    pageBeforeModule = nullptr;
    updateBtformAnimal();
}


void QtMusic::onAddToPlaylistRequested(const QString& musicId)
{
    if (musicId.trimmed().isEmpty())
    {
        return;
    }

    Music* targetMusic = nullptr;
    auto localIt = musicList.findMusicByMusicId(musicId);
    if (localIt != musicList.end())
    {
        targetMusic = &(*localIt);
    }

    if (!targetMusic)
    {
        auto recentIt = recentMusicList.findMusicByMusicId(musicId);
        if (recentIt != recentMusicList.end())
        {
            targetMusic = &(*recentIt);
        }
    }

    if (!targetMusic)
    {
        return;
    }

    const QString playlistPluginId = pluginSystem
        ? pluginSystem->pluginIdForCapability(
              PluginCapabilities::PlaylistManagement)
        : QString();
    if (playlistPluginId.isEmpty())
    {
        showModulePage(pluginControlPage);
        return;
    }

    showPluginWidgetPage(playlistPluginId);
    if (!pluginWidgetHost
        || !pluginWidgetHost->contains(playlistPluginId))
    {
        showModulePage(pluginControlPage);
        return;
    }

    if (corePluginAdapter && corePluginAdapter->eventManager())
    {
        corePluginAdapter->eventManager()->publish(PluginEvents::PlaylistSelectMusic,
                                                   PlaylistPluginMessages::selectMusicPayload(*targetMusic));
    }
}

void QtMusic::onPlaylistPluginImportRequested(const QString& eventType, const QVariantMap& data)
{
    Q_UNUSED(eventType);

    const QStringList paths = PlaylistPluginMessages::pathsFromImportPayload(data);
    const int playlistId = PlaylistPluginMessages::playlistIdFromPayload(data);
    if (!paths.isEmpty())
    {
        importLocalMusicPaths(paths, playlistId);
    }
}

void QtMusic::onPlaylistPluginPlayRequested(const QString& eventType, const QVariantMap& data)
{
    Q_UNUSED(eventType);

    onPlaylistPlayRequested(PlaylistPluginMessages::songsFromPlayPayload(data),
                            PlaylistPluginMessages::playIndexFromPayload(data));
}


void QtMusic::onBtFormClick(int pageId)
{
    if (!networkFeaturesEnabled()
        && (pageId == 0 || pageId == 1 || pageId == 2))
    {
        return;
    }

    QList<BtForm*> btFormList = this->findChildren<BtForm*>();
    for(auto btForm : btFormList)
    {
        if(btForm->getPageId() != pageId)
        {
            btForm->clearBackground();
        }
    }

    QWidget* targetPage = nullptr;
    switch (pageId)
    {
    case 0:
        targetPage = ui->recPage;
        break;
    case 1:
        targetPage = ui->radioPage;
        break;
    case 2:
        return;
        break;
    case 3:
        targetPage = ui->likePage;
        break;
    case 4:
        targetPage = ui->localPage;
        break;
    case 5:
        targetPage = ui->recentPage;
        break;
    default:
        targetPage = ui->localPage;
        break;
    }

    if (targetPage)
    {
        ui->stackedWidget->setCurrentWidget(targetPage);
        currentPage = qobject_cast<CommonPage*>(targetPage);
    }

    qDebug()<<"切换页面"<<pageId;

    if (pageId == 3)
    {
        refreshLikePage();
    }
    else if (pageId == 5 && libraryCore && libraryCore->isReady())
    {
        QString error;
        recentMusicList = LibraryProjectionAdapter::toMusicList(
            libraryCore->tracks(LibraryView::Recent, &error));
        if (error.isEmpty())
            ui->recentPage->reFresh(recentMusicList);
        else
            qWarning() << "Unable to refresh recent projection:" << error;
    }
}

void QtMusic::showMainPage()
{
    currentPage = ui->localPage;
    ui->stackedWidget->setCurrentWidget(ui->localPage);
    updateBtformAnimal();
}


void QtMusic::on_skin_clicked()
{
    const QString themePluginId = pluginSystem
        ? pluginSystem->pluginIdForCapability(
              PluginCapabilities::ThemeSelector)
        : QString();
    showPluginWidgetPage(themePluginId);
    if (pluginWidgetHost
        && pluginWidgetHost->contains(themePluginId))
    {
        return;
    }

    showModulePage(pluginControlPage);
}


void QtMusic::on_min_clicked()
{
    showMinimized();
}

void QtMusic::on_max_clicked()
{
    if (isMaximized())
    {
        showNormal();
    }
    else
    {
        showMaximized();
    }
}



