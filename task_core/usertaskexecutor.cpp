#include "usertaskexecutor.h"

#include "library_core/librarycore.h"
#include "task_core/usertaskstore.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QSet>

namespace
{
bool isAudioFile(const QString& path)
{
    static const QSet<QString> extensions = {
        QStringLiteral("mp3"), QStringLiteral("flac"), QStringLiteral("wav"),
        QStringLiteral("m4a"), QStringLiteral("ogg"), QStringLiteral("aac"),
        QStringLiteral("wma"), QStringLiteral("mpga")
    };
    return extensions.contains(QFileInfo(path).suffix().toLower());
}

QStringList collectAudioFiles(const QJsonArray& roots)
{
    QSet<QString> seen;
    QStringList files;
    for (const QJsonValue& value : roots)
    {
        const QFileInfo info(value.toString());
        if (info.isDir())
        {
            QDirIterator iterator(info.absoluteFilePath(), QDir::Files, QDirIterator::Subdirectories);
            while (iterator.hasNext())
            {
                const QFileInfo child(iterator.next());
                const QString path = child.canonicalFilePath().isEmpty()
                    ? child.absoluteFilePath() : child.canonicalFilePath();
                if (isAudioFile(path) && !seen.contains(path))
                {
                    seen.insert(path);
                    files.append(path);
                }
            }
        }
        else if (info.isFile() && isAudioFile(info.absoluteFilePath()))
        {
            const QString path = info.canonicalFilePath().isEmpty()
                ? info.absoluteFilePath() : info.canonicalFilePath();
            if (!seen.contains(path))
            {
                seen.insert(path);
                files.append(path);
            }
        }
    }
    files.sort(Qt::CaseInsensitive);
    return files;
}

QJsonObject reservationMap(const QJsonObject& checkpoint)
{
    return checkpoint.value(QStringLiteral("reservations")).toObject();
}

bool sameFileContent(const QString& first, const QString& second)
{
    const QFileInfo firstInfo(first);
    const QFileInfo secondInfo(second);
    if (!firstInfo.isFile() || !secondInfo.isFile())
        return false;
    if (firstInfo.canonicalFilePath() == secondInfo.canonicalFilePath())
        return true;
    if (firstInfo.size() != secondInfo.size())
        return false;

    QFile input(first);
    QFile existing(second);
    if (!input.open(QIODevice::ReadOnly)
        || !existing.open(QIODevice::ReadOnly))
        return false;
    while (!input.atEnd())
    {
        if (input.read(1024 * 1024)
            != existing.read(1024 * 1024))
            return false;
    }
    return existing.atEnd();
}

QString reserveDestination(const QString& source,
                           const QString& destinationDirectory,
                           const QString& taskId,
                           int index)
{
    const QFileInfo sourceInfo(source);
    QDir destination(destinationDirectory);
    const QString plain = destination.filePath(sourceInfo.fileName());
    if (!QFileInfo::exists(plain))
    {
        return plain;
    }
    if (sameFileContent(source, plain))
    {
        return plain;
    }
    const QString suffix = sourceInfo.suffix();
    const QString stem = sourceInfo.completeBaseName();
    const QString marker = taskId.left(8);
    const QString fileName = suffix.isEmpty()
        ? QStringLiteral("%1_%2_%3").arg(stem, marker).arg(index + 1)
        : QStringLiteral("%1_%2_%3.%4").arg(stem, marker).arg(index + 1).arg(suffix);
    return destination.filePath(fileName);
}

bool copyAtomically(const QString& source,
                    const QString& destination,
                    const QString& stagingDirectory,
                    QString* error)
{
    if (QFileInfo::exists(destination))
    {
        if (sameFileContent(source, destination))
            return true;
        *error = QStringLiteral("导入目标已存在且内容不同：%1").arg(destination);
        return false;
    }
    if (!QDir().mkpath(stagingDirectory))
    {
        *error = QStringLiteral("无法创建导入暂存目录：%1").arg(stagingDirectory);
        return false;
    }
    const QString stage = QDir(stagingDirectory).filePath(
        QFileInfo(destination).fileName() + QStringLiteral(".part"));
    QFile::remove(stage);
    if (!QFile::copy(source, stage))
    {
        *error = QStringLiteral("复制到暂存区失败：%1").arg(source);
        return false;
    }
    QFile staged(stage);
    if (!staged.rename(destination))
    {
        *error = QStringLiteral("无法原子提交文件：%1").arg(destination);
        QFile::remove(stage);
        return false;
    }
    return true;
}

UserTaskExecutionResult executeReconcile(const UserTaskExecutor::Cancelled& cancelled,
                                         const UserTaskExecutor::Progress& progress,
                                         LibraryCore* libraryCore)
{
    UserTaskExecutionResult result;
    if (!libraryCore || !libraryCore->isReady())
    {
        result.error = QStringLiteral("LibraryCore 不可用");
        return result;
    }
    QString rootsError;
    const QList<LibraryRoot> roots = libraryCore->roots(&rootsError);
    if (!rootsError.isEmpty())
    {
        result.error = rootsError;
        return result;
    }
    QJsonArray summaries;
    QStringList errors;
    for (int index = 0; index < roots.size(); ++index)
    {
        if (cancelled())
        {
            result.cancelled = true;
            return result;
        }
        const LibraryReconcileResult scan = libraryCore->reconcileRoot(
            roots.at(index).rootId, cancelled);
        QJsonObject summary{
            {QStringLiteral("rootId"), scan.rootId},
            {QStringLiteral("discovered"), scan.discovered},
            {QStringLiteral("inserted"), scan.inserted},
            {QStringLiteral("moved"), scan.moved},
            {QStringLiteral("changed"), scan.changed},
            {QStringLiteral("offline"), scan.offline}
        };
        summaries.append(summary);
        errors.append(scan.errors);
        progress(index + 1, roots.size(), QJsonObject{{QStringLiteral("roots"), summaries}});
    }
    result.succeeded = errors.isEmpty();
    result.error = errors.join(QLatin1Char('\n'));
    result.result.insert(QStringLiteral("roots"), summaries);
    return result;
}

UserTaskExecutionResult executeImport(const UserTaskSnapshot& task,
                                      LibraryCore* libraryCore,
                                      const QString& taskDatabasePath,
                                      const UserTaskExecutor::Cancelled& cancelled,
                                      const UserTaskExecutor::Progress& progress)
{
    UserTaskExecutionResult result;
    const QString destinationDirectory =
        task.payload.value(QStringLiteral("destinationDirectory")).toString();
    const QStringList sources = collectAudioFiles(
        task.payload.value(QStringLiteral("sourcePaths")).toArray());
    if (destinationDirectory.isEmpty())
    {
        result.error = QStringLiteral("导入目标目录为空");
        return result;
    }
    if (!QDir().mkpath(destinationDirectory))
    {
        result.error = QStringLiteral("无法创建导入目标目录：%1").arg(destinationDirectory);
        return result;
    }

    QJsonObject checkpoint = task.checkpoint;
    QJsonObject reservations = reservationMap(checkpoint);
    QSet<QString> completed;
    for (const QJsonValue& value : checkpoint.value(QStringLiteral("completed")).toArray())
    {
        completed.insert(value.toString());
    }

    UserTaskStore checkpointStore;
    QString storeError;
    if (!checkpointStore.open(taskDatabasePath, &storeError))
    {
        result.error = QStringLiteral("无法打开任务检查点：%1").arg(storeError);
        return result;
    }

    QJsonArray imported;
    QStringList errors;
    const QString stagingDirectory = QDir(destinationDirectory).filePath(
        QStringLiteral(".qtmusic-staging/%1").arg(task.taskId));
    for (int index = 0; index < sources.size(); ++index)
    {
        if (cancelled())
        {
            result.cancelled = true;
            result.checkpoint = checkpoint;
            return result;
        }
        const QString source = sources.at(index);
        QString destination = reservations.value(source).toString();
        if (destination.isEmpty())
        {
            destination = reserveDestination(source, destinationDirectory, task.taskId, index);
            reservations.insert(source, destination);
            checkpoint.insert(QStringLiteral("reservations"), reservations);
            checkpointStore.updateProgress(task.taskId, index, sources.size(), checkpoint, nullptr);
        }
        if (!completed.contains(source))
        {
            QString copyError;
            if (!copyAtomically(source, destination, stagingDirectory, &copyError))
            {
                errors.append(copyError);
                continue;
            }
            const QFileInfo sourceInfo(source);
            const QString lyric = QDir(sourceInfo.absolutePath()).filePath(
                sourceInfo.completeBaseName() + QStringLiteral(".lrc"));
            if (QFileInfo::exists(lyric))
            {
                const QFileInfo destinationInfo(destination);
                const QString lyricDestination = QDir(destinationInfo.absolutePath()).filePath(
                    destinationInfo.completeBaseName() + QStringLiteral(".lrc"));
                QString lyricError;
                if (!copyAtomically(lyric, lyricDestination, stagingDirectory, &lyricError))
                {
                    errors.append(lyricError);
                }
            }
            completed.insert(source);
            QJsonArray completedArray;
            for (const QString& path : completed)
            {
                completedArray.append(path);
            }
            checkpoint.insert(QStringLiteral("completed"), completedArray);
        }
        imported.append(destination);
        checkpointStore.updateProgress(task.taskId, index + 1, sources.size(), checkpoint, nullptr);
        progress(index + 1, sources.size(), checkpoint);
    }
    QDir(stagingDirectory).removeRecursively();
    if (libraryCore && libraryCore->isReady())
    {
        QString rootsError;
        const QList<LibraryRoot> roots = libraryCore->roots(&rootsError);
        if (!rootsError.isEmpty())
        {
            errors.append(rootsError);
        }
        for (const LibraryRoot& root : roots)
        {
            if (QDir::cleanPath(root.path).compare(
                    QDir::cleanPath(destinationDirectory), Qt::CaseInsensitive) == 0)
            {
                const LibraryReconcileResult scan = libraryCore->reconcileRoot(root.rootId, cancelled);
                errors.append(scan.errors);
                break;
            }
        }
    }
    result.succeeded = errors.isEmpty() || !imported.isEmpty();
    result.error = errors.join(QLatin1Char('\n'));
    result.checkpoint = checkpoint;
    result.result.insert(QStringLiteral("importedPaths"), imported);
    result.result.insert(QStringLiteral("targetPlaylistId"),
                         task.payload.value(QStringLiteral("targetPlaylistId")).toInt(-1));
    result.result.insert(QStringLiteral("errorCount"), errors.size());
    return result;
}
}

UserTaskExecutionResult UserTaskExecutor::execute(const UserTaskSnapshot& task,
                                                  LibraryCore* libraryCore,
                                                  const QString& taskDatabasePath,
                                                  const Cancelled& cancelled,
                                                  const Progress& progress)
{
    switch (task.kind)
    {
    case UserTaskKind::ManagedImport:
        return executeImport(task, libraryCore, taskDatabasePath, cancelled, progress);
    case UserTaskKind::LibraryReconcile:
        return executeReconcile(cancelled, progress, libraryCore);
    case UserTaskKind::CacheExport:
    default:
        return UserTaskExecutionResult{
            false, false, task.checkpoint, {},
            QStringLiteral("缓存导出必须由 Media Cache Adapter 执行")};
    }
}
