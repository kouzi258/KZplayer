#include "qtmusic.h"
#include "qtmusicshell.h"
#include "qtmusic_helpers.h"
#include "library_core/librarycore.h"
#include "library_core/mvlibrarybridge.h"
#include "library_core/librarymvstore.h"
#include "interface/IMvPlayerService.h"
#include "interface/PluginCapabilities.h"
#include "pluginmanager.h"
#include "library_core/libraryprojectionadapter.h"
#include "user_data/userdataruntimecontext.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QCoreApplication>
#include <QDir>
#include <QDebug>
#include <QFileInfo>
#include <QMessageBox>
#include <QSqlQuery>
#include <QStringList>

#include <algorithm>
#include <random>

using namespace QtMusicInternal;
void QtMusic::initSqlite()
{

    sqlite = QSqlDatabase::addDatabase("QSQLITE");

    if (!UserDataRuntimeContext::canWrite())
    {
        sqlite.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
    }

    QString legacyDatabasePath = QStringLiteral("QtMusic.db");
    const UserDataPaths userDataPaths = UserDataRuntimeContext::paths();
    const QStringList legacyCandidates = {
        QDir(userDataPaths.databaseDirectory).filePath(QStringLiteral("QtMusic.db")),
        QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("QtMusic.db")),
        QDir(QDir::currentPath()).filePath(QStringLiteral("QtMusic.db"))
    };
    for (const QString& candidate : legacyCandidates)
    {
        if (QFileInfo::exists(candidate))
        {
            legacyDatabasePath = candidate;
            break;
        }
    }
    sqlite.setDatabaseName(legacyDatabasePath);


    if(!sqlite.open())
    {
        QMessageBox::critical(this, "QtMusic", "数据库打开失败!!!");
        return;
    }

    qDebug()<<"QtMusic数据库连接成功";

    if (!UserDataRuntimeContext::canWrite())
    {
        return;
    }


    QString sql = "CREATE TABLE IF NOT EXISTS MusicInfo(\
                      id INTEGER PRIMARY KEY AUTOINCREMENT,\
                      musicId varchar(50) UNIQUE,\
                      musicName varchar(50),\
                      musicSinger varchar(50), \
                      albumName varchar(50),\
                      musicUrl varchar(256),\
                      duration BIGINT,\
                      isLike INTEGER,\
                      isHistory INTEGER)";

    QSqlQuery query;
    if(!query.exec(sql))
    {
        QMessageBox::critical(this, "QtMusic", "初始化错误!!!");
        return;
    }

    qDebug()<<"QtMusic表创建成功!!!";
}


void QtMusic::initMusicList()
{
    if (libraryCore && libraryCore->isReady())
    {
        reloadLibraryProjections();
    }
    else
    {
        musicList.clear();
        scanLocalMusicFolders(musicList);
        musicList.readFromDB(false);

        recentMusicList.clear();
        recentMusicList.readFromDB(true);

        ui->likePage->setMusicListType(PageType::LIKE_PAGE);
        refreshLikePage();

        ui->localPage->setMusicListType(PageType::LOCAL_PAGE);
        ui->localPage->reFresh(musicList);

        ui->recentPage->setMusicListType(PageType::HISTORY_PAGE);
        ui->recentPage->reFresh(recentMusicList);
    }

    QWidget* legacyMusicPage = ui->stackedWidget->findChild<QWidget*>("musicPage");
    if (legacyMusicPage)
    {
        ui->stackedWidget->removeWidget(legacyMusicPage);
        legacyMusicPage->deleteLater();
    }
}

void QtMusic::reloadLibraryProjections()
{
    if (!libraryCore || !libraryCore->isReady())
    {
        return;
    }

    QString localError;
    QSet<QString> mvAssets;
    if (mvLibrary) for (const auto& mv : mvLibrary->videos())
        if (!mv.audioAssetId.isEmpty() && !mv.preferredUrl().isEmpty()) mvAssets.insert(mv.audioAssetId);
    for (auto* page : {ui->localPage, ui->likePage, ui->recentPage}) page->setMvAssets(mvAssets);
    const QList<LibraryTrack> localTracks = libraryCore->tracks(
        LibraryView::Local,
        &localError);
    if (localError.isEmpty())
    {
        musicList = LibraryProjectionAdapter::toMusicList(localTracks);
    }
    else
    {
        qWarning() << "Unable to refresh local library projection:" << localError;
    }

    QString recentError;
    const QList<LibraryTrack> recentTracks = libraryCore->tracks(
        LibraryView::Recent,
        &recentError);
    if (recentError.isEmpty())
    {
        recentMusicList = LibraryProjectionAdapter::toMusicList(recentTracks);
    }
    else
    {
        qWarning() << "Unable to refresh recent library projection:" << recentError;
    }

    ui->likePage->setMusicListType(PageType::LIKE_PAGE);
    refreshLikePage();

    ui->localPage->setMusicListType(PageType::LOCAL_PAGE);
    ui->localPage->reFresh(musicList);

    ui->recentPage->setMusicListType(PageType::HISTORY_PAGE);
    ui->recentPage->reFresh(recentMusicList);
}

void QtMusic::playBoundMv(const QString& audioAssetId)
{
    if (!libraryCore || !pluginSystem) return;
    QString error;
    const auto videos = LibraryMvStore(libraryCore->databasePath(), true).videos(&error);
    QUrl source;
    for (const auto& video : videos) if (video.audioAssetId == audioAssetId) { source = video.preferredUrl(); break; }
    auto* object = pluginSystem->pluginCapability(PluginCapabilities::MvPlayer, QStringLiteral(">=1.0.0 <2.0.0"));
    auto* service = object ? qobject_cast<IMvPlayerService*>(object) : nullptr;
    if (error.isEmpty() && source.isEmpty()) error = QStringLiteral("本地 MV 不存在，也没有可用的 Web 地址，请打开 MV 视频库编辑绑定。");
    if (error.isEmpty() && !service) error = QStringLiteral("请先在插件管理中启用 MV 播放器。");
    if (error.isEmpty()) {
        showPluginWidgetPage(QStringLiteral("qt_music.mv_player"));
        if (service->executeVideoCommand(QStringLiteral("video.play"), {{"source", source.toString(QUrl::FullyEncoded)}}, &error)) {
            playbackCoordinator->pause();
            return;
        }
        error = QStringLiteral("无法打开 MV，请检查文件或网络地址。");
    }
    auto* prompt = new QMessageBox(QMessageBox::Information, QStringLiteral("MV"), error, QMessageBox::Ok, this);
    prompt->setAttribute(Qt::WA_DeleteOnClose); prompt->open();
}

QJsonArray QtMusic::randomPiction()
{

    QVector<QString> vecImageName;
    vecImageName<<"001.png"<<"003.png"<<"004.png"<<"005.png"<<"006.png"<<"007.png"
                <<"008.png"<<"009.png"<<"010.png"<<"011.png"<<"012.png"<<"013.png"
                <<"014.png"<<"015.png"<<"016.png"<<"017.png"<<"018.png"<<"019.png"
                <<"020.png"<<"021.png"<<"022.png"<<"023.png"<<"024.png"<<"025.png"
                <<"026.png"<<"027.png"<<"028.png"<<"029.png"<<"030.png"<<"031.png"
                <<"032.png"<<"033.png"<<"034.png"<<"035.png"<<"036.png"<<"037.png"
                <<"038.png"<<"039.png"<<"040.png";

    std::mt19937 rng(std::random_device{}());
    std::shuffle(vecImageName.begin(), vecImageName.end(), rng);
    QVector<QString> keywords = {
        QStringLiteral("华语流行"),
        QStringLiteral("新歌"),
        QStringLiteral("治愈"),
        QStringLiteral("古风"),
        QStringLiteral("摇滚"),
        QStringLiteral("民谣"),
        QStringLiteral("电子"),
        QStringLiteral("轻音乐"),
        QStringLiteral("影视原声"),
        QStringLiteral("粤语"),
        QStringLiteral("欧美"),
        QStringLiteral("日语"),
        QStringLiteral("夜晚"),
        QStringLiteral("学习"),
        QStringLiteral("运动"),
        QStringLiteral("怀旧"),
        QStringLiteral("周杰伦"),
        QStringLiteral("林俊杰"),
        QStringLiteral("陈奕迅"),
        QStringLiteral("Taylor Swift"),
        QStringLiteral("纯音乐"),
        QStringLiteral("钢琴"),
        QStringLiteral("说唱"),
        QStringLiteral("独立音乐")
    };
    std::shuffle(keywords.begin(), keywords.end(), rng);

    QJsonArray objArray;
    for(int i = 0; i < vecImageName.size(); ++i)
    {
        QJsonObject obj;
        obj.insert("path", ":/images/rec/"+vecImageName[i]);

        QString strText = keywords[i % keywords.size()];
        obj.insert("text", strText);
        obj.insert("keyword", strText);

        objArray.append(obj);

    }

    return objArray;
}


