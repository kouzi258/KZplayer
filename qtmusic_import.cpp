#include "qtmusic.h"
#include "qtmusicshell.h"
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
#include <QMessageBox>
#include <QMimeData>
#include <QProgressDialog>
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
        QMessageBox::warning(this,
                             QStringLiteral("导入音乐"),
                             QStringLiteral("持久化任务调度器不可用，当前模式禁止写入曲库。"));
        return;
    }

    auto* progressDialog = new QProgressDialog(
        QStringLiteral("正在准备导入音乐..."),
        QStringLiteral("取消"),
        0,
        0,
        this);
    progressDialog->setWindowTitle(QStringLiteral("导入本地音乐"));
    progressDialog->setWindowModality(Qt::ApplicationModal);
    progressDialog->setMinimumDuration(0);
    progressDialog->setAutoClose(false);
    progressDialog->setAutoReset(false);
    progressDialog->show();

    QString submitError;
    const QString taskId = userTaskRuntime->submitManagedImport(
        paths,
        localMusicImportDir(),
        targetPlaylistId,
        &submitError);
    if (taskId.isEmpty())
    {
        progressDialog->deleteLater();
        QMessageBox::warning(this, QStringLiteral("导入音乐"), submitError);
        return;
    }

    connect(progressDialog, &QProgressDialog::canceled, this,
            [this, taskId]() {
                if (userTaskRuntime)
                {
                    userTaskRuntime->cancel(taskId, nullptr);
                }
            });
    connect(userTaskRuntime, &UserTaskRuntime::taskChanged, progressDialog,
            [progressDialog, taskId](const UserTaskSnapshot& task) {
        if (task.taskId != taskId)
        {
            return;
        }
        const int current = task.progressCurrent;
        const int total = task.progressTotal;
        progressDialog->setMaximum(total);
        progressDialog->setValue(current);
        if (total <= 0)
        {
            progressDialog->setLabelText(QStringLiteral("正在收集音频文件..."));
            return;
        }
        progressDialog->setLabelText(
            QStringLiteral("正在导入音乐：%1 / %2").arg(current).arg(total));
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
        progressDialog->hide();
        progressDialog->deleteLater();
        Q_UNUSED(completedPlaylistId);
        if (!warning.isEmpty())
        {
            QMessageBox::warning(this,
                                 QStringLiteral("导入完成"),
                                 QStringLiteral("已导入 %1 首音乐，部分文件未能导入。\n%2")
                                     .arg(importedPaths.size())
                                     .arg(warning));
        }
        else if (!importedPaths.isEmpty())
        {
            QMessageBox::information(this,
                                     QStringLiteral("导入完成"),
                                     QStringLiteral("已导入 %1 首音乐。").arg(importedPaths.size()));
        }
        else
        {
            QMessageBox::information(this,
                                     QStringLiteral("导入音乐"),
                                     QStringLiteral("没有找到可导入的音频文件。"));
        }
    });
    connect(userTaskRuntime, &UserTaskRuntime::taskFailed, progressDialog,
            [this, progressDialog, taskId](const QString& failedTaskId, const QString& message) {
        if (failedTaskId != taskId)
        {
            return;
        }
        progressDialog->hide();
        progressDialog->deleteLater();
        QMessageBox::warning(this, QStringLiteral("导入失败"), message);
    });
}


void QtMusic::on_addLocal_clicked()
{
    const QStringList filePaths = QFileDialog::getOpenFileNames(
        this,
        QStringLiteral("导入本地音乐"),
        QDir::homePath(),
        QStringLiteral("音频文件 (*.mp3 *.flac *.wav *.m4a *.ogg *.aac *.wma *.mpga);;所有文件 (*.*)"));

    importLocalMusicPaths(filePaths);
}


