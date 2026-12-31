#include "qtmusic.h"
#include "qtmusicshell.h"
#include "library_core/audioformats.h"
#include "qtmusic_helpers.h"
#include "interface/PluginEvents.h"
#include "library_core/libraryscancontroller.h"
#include "task_core/usertaskruntime.h"
#include "plugincore.h"

#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include "widgets/musicfeedback.h"
#include <QMimeData>
#include <QUrl>

using namespace QtMusicInternal;
void QtMusic::dragEnterEvent(QDragEnterEvent* event)
{
    if (!event || !event->mimeData() || !event->mimeData()->hasUrls())
    {
        QWidget::dragEnterEvent(event);
        return;
    }

    for (const QUrl& url : event->mimeData()->urls())
    {
        if (url.isLocalFile())
        {
            event->acceptProposedAction();
            return;
        }
    }

    QWidget::dragEnterEvent(event);
}


void QtMusic::dropEvent(QDropEvent* event)
{
    if (!event || !event->mimeData() || !event->mimeData()->hasUrls())
    {
        QWidget::dropEvent(event);
        return;
    }

    QStringList paths;
    for (const QUrl& url : event->mimeData()->urls())
    {
        if (!url.isLocalFile())
        {
            continue;
        }

        const QString localPath = url.toLocalFile();
        if (!localPath.isEmpty())
        {
            paths.append(localPath);
        }
    }

    if (!paths.isEmpty())
    {
        event->acceptProposedAction();
        importLocalMusicPaths(paths);
        return;
    }

    QWidget::dropEvent(event);
}


void QtMusic::reloadLocalMusicLibrary(bool switchToLocalPage)
{
    if (libraryScanController)
    {
        requestLibraryScan(switchToLocalPage);
        return;
    }

    musicList.clear();
    scanLocalMusicFolders(musicList);
    musicList.readFromDB(false);
    musicList.writeToDB();

    refreshLikePage();
    ui->localPage->reFresh(musicList);

    if (switchToLocalPage)
    {
        ui->stackedWidget->setCurrentWidget(ui->localPage);
        currentPage = ui->localPage;
        updateBtformAnimal();
    }
}


void QtMusic::appendImportedLocalMusic(const QStringList& importedPaths, bool switchToLocalPage)
{
    if (libraryScanController)
    {
        Q_UNUSED(importedPaths);
        requestLibraryScan(switchToLocalPage);
        return;
    }

    QList<QUrl> newMusicUrls;
    for (const QString& path : importedPaths)
    {
        const QString absolutePath = QFileInfo(path).absoluteFilePath();
        if (!musicList.containsLocalPath(absolutePath))
        {
            newMusicUrls.append(QUrl::fromLocalFile(absolutePath));
        }
    }

    if (newMusicUrls.isEmpty())
    {
        return;
    }

    musicList.addMusicsByUrl(newMusicUrls);
    musicList.writeToDB();

    refreshLikePage();
    ui->localPage->reFresh(musicList);

    if (switchToLocalPage)
    {
        ui->stackedWidget->setCurrentWidget(ui->localPage);
        currentPage = ui->localPage;
        updateBtformAnimal();
    }
}

void QtMusic::requestLibraryScan(bool switchToLocalPage)
{
    if (!libraryScanController)
    {
        return;
    }
    switchToLocalAfterScan = switchToLocalAfterScan || switchToLocalPage;
    libraryScanController->requestFullScan();
}


void QtMusic::importLocalMusicPaths(const QStringList& paths, int targetPlaylistId)
{
    if (paths.isEmpty())
    {
        return;
    }

    if (!userTaskRuntime)
    {
        MusicFeedback::warning(this,
                             QStringLiteral("导入音乐"),
                             QStringLiteral("持久化任务调度器不可用，当前模式禁止写入曲库。"));
        return;
    }

    QString submitError;
    const QString taskId = userTaskRuntime->submitManagedImport(
        paths,
        localMusicImportDir(),
        targetPlaylistId,
        &submitError);
    if (taskId.isEmpty())
    {
        MusicFeedback::warning(this, QStringLiteral("导入音乐"), submitError);
        return;
    }

    auto* progressDialog = new MusicFeedback::ImportStatus(this, [this,taskId] {
        return userTaskRuntime && userTaskRuntime->cancel(taskId, nullptr);
    });
    connect(userTaskRuntime, &UserTaskRuntime::taskChanged, progressDialog,
            [this, progressDialog, taskId](const UserTaskSnapshot& task) {
        if (task.taskId != taskId) return;
        if (task.state == UserTaskState::Cancelled) {
            progressDialog->finish();
            MusicFeedback::notify(this, tr("已取消导入"), {}, MusicFeedback::Tone::Info);
            return;
        }
        progressDialog->updateProgress(task.progressCurrent,task.progressTotal);
    });
    connect(userTaskRuntime, &UserTaskRuntime::importFinished, progressDialog,
            [this, progressDialog, taskId](const QString& completedTaskId,
                                           const QStringList& importedPaths,
                                           int completedPlaylistId,
                                           const QString& warning) {
        if (completedTaskId != taskId)
        {
            return;
        }
        progressDialog->finish();
        Q_UNUSED(completedPlaylistId);
        if (!warning.isEmpty())
        {
            MusicFeedback::warning(this,
                                 QStringLiteral("导入完成"),
                                 QStringLiteral("已导入 %1 首音乐，部分文件未能导入。\n%2")
                                     .arg(importedPaths.size())
                                     .arg(warning));
        }
        else if (!importedPaths.isEmpty())
        {
            MusicFeedback::notify(this, tr("导入完成"), tr("已导入 %1 首音乐").arg(importedPaths.size()));
        }
        else
        {
            MusicFeedback::notify(this, tr("没有找到可导入的音频文件"), {}, MusicFeedback::Tone::Info);
        }
    });
    connect(userTaskRuntime, &UserTaskRuntime::taskFailed, progressDialog,
            [this, progressDialog, taskId](const QString& failedTaskId, const QString& message) {
        if (failedTaskId != taskId)
        {
            return;
        }
        progressDialog->finish();
        MusicFeedback::warning(this, QStringLiteral("导入失败"), message);
    });
}


void QtMusic::on_addLocal_clicked()
{
    const QStringList filePaths = QFileDialog::getOpenFileNames(
        this,
        QStringLiteral("导入本地音乐"),
        QDir::homePath(),
        tr("音频文件 (%1);;所有文件 (*.*)").arg(AudioFormats::nameFilters().join(' ')));

    importLocalMusicPaths(filePaths);
}


