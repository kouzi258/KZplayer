#include "usertaskexecutor.h"

#include "library_core/librarycore.h"
#include "library_core/audioformats.h"
#include "library_core/lyricsidecar.h"
#include "task_core/usertaskstore.h"

#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QScopeGuard>
#include <QSet>

namespace
{
QStringList collectAudioFiles(const QJsonArray& roots, const UserTaskExecutor::Cancelled& cancelled)
{
    QSet<QString> seen;
    QStringList files;
    auto collect = [&](const QFileInfo& file) {
        if (!AudioFormats::supports(file))
            return;
        auto path = file.canonicalFilePath();
        if (path.isEmpty())
            path = file.absoluteFilePath();
        if (!seen.contains(path) && (!file.isSymLink() || AudioFormats::supports(QFileInfo(path)))) {
            seen.insert(path);
            files.append(path);
        }
    };
    for (const QJsonValue& value : roots) {
        if (cancelled()) return {};
        const QFileInfo info(value.toString());
        if (info.isDir()) {
            QDirIterator iterator(info.absoluteFilePath(), QDir::Files, QDirIterator::Subdirectories);
            while (iterator.hasNext()) {
                if (cancelled()) return {};
                collect(iterator.nextFileInfo());
            }
        } else if (info.isFile()) {
            collect(info);
        }
    }
    files.sort(Qt::CaseInsensitive);
    return files;
}

bool sameFileContent(const QString& first, const QString& second, const UserTaskExecutor::Cancelled& cancelled)
{
    const QFileInfo firstInfo(first);
    const QFileInfo secondInfo(second);
    if (!firstInfo.isFile() || !secondInfo.isFile())
        return false;
    const QString canonical = firstInfo.canonicalFilePath();
    if (!canonical.isEmpty() && canonical == secondInfo.canonicalFilePath())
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
        const auto block = input.read(1024 * 1024);
        if (cancelled() || block.isEmpty() || block != existing.read(block.size()))
            return false;
    }
    return existing.atEnd();
}

QString reserveDestination(const QString& source, const QString& plain, const QString& earlierSource,
                           const QString& taskId, int index, const UserTaskExecutor::Cancelled& cancelled)
{
    const QFileInfo sourceInfo(source);
    const QDir destination = QFileInfo(plain).absoluteDir();
    const auto other = earlierSource.isEmpty() ? plain : earlierSource;
    if ((earlierSource.isEmpty() && !QFileInfo::exists(plain)) || sameFileContent(source, other, cancelled))
        return plain;
    const QString suffix = sourceInfo.suffix();
    const QString stem = sourceInfo.completeBaseName();
    const QString marker = taskId.left(8);
    const QString fileName = suffix.isEmpty()
        ? QStringLiteral("%1_%2_%3").arg(stem, marker).arg(index + 1)
        : QStringLiteral("%1_%2_%3.%4").arg(stem, marker).arg(index + 1).arg(suffix);
    return destination.filePath(fileName);
}

QJsonObject planDestinations(const UserTaskSnapshot& task, const QStringList& sources,
                             const QString& destinationDirectory, const UserTaskExecutor::Cancelled& cancelled)
{
    auto reservations = task.checkpoint.value(QStringLiteral("reservations")).toObject();
    // Reserve first, before a crash could leave an unrecorded renamed copy.
    // Within one batch two unlike recordings may still have the same basename.
    QHash<QString, QString> claimed;
    auto pathKey = [](QString path) {
#ifdef Q_OS_WIN
        return path.toCaseFolded();
#else
        return path;
#endif
    };
    for (auto it = reservations.constBegin(); it != reservations.constEnd(); ++it)
        claimed.insert(pathKey(it.value().toString()), it.key());
    for (int index = 0; index < sources.size(); ++index) {
        if (cancelled()) return {};
        const auto& source = sources.at(index);
        if (!reservations.value(source).toString().isEmpty())
            continue;
        const QString plain = QDir(destinationDirectory).filePath(QFileInfo(source).fileName());
        const QString destination = reserveDestination(source, plain, claimed.value(pathKey(plain)),
                                                       task.taskId, index, cancelled);
        reservations.insert(source, destination);
        claimed.insert(pathKey(destination), source);
    }
    return reservations;
}

bool copyToStage(const QString& source, const QString& stage,
                 const UserTaskExecutor::Cancelled& cancelled)
{
    constexpr qint64 blockSize = 1024 * 1024;
    const QFileInfo before(source);
    const qint64 size = before.size();
    if (size <= blockSize)
        return QFile::copy(source, stage);

    // A single QFile::copy cannot observe cancellation during a large transfer.
    QFile input(source);
    QFile output(stage);
    if (!input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return false;
    auto cleanup = qScopeGuard([&] { output.remove(); });
    const auto modified = before.lastModified();
    QByteArray block(blockSize, Qt::Uninitialized);
    qint64 remaining = size;
    while (remaining > 0) {
        if (cancelled()) return false;
        const auto n = input.read(block.data(), qMin(remaining, blockSize));
        if (n <= 0 || output.write(block.constData(), n) != n)
            return false;
        remaining -= n;
    }
    const QFileInfo after(source);
    if (cancelled() || !output.flush() || after.size() != size || after.lastModified() != modified)
        return false;
    output.close();
    output.setPermissions(input.permissions());
    cleanup.dismiss();
    return true;
}

bool copyAtomically(const QString& source,
                    const QString& destination,
                    const QString& stagingDirectory,
                    const UserTaskExecutor::Cancelled& cancelled, QString* error)
{
    if (QFileInfo::exists(destination))
    {
        if (sameFileContent(source, destination, cancelled))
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
    if (!copyToStage(source, stage, cancelled))
    {
        if (!cancelled())
            *error = QStringLiteral("文件已变化或复制到暂存区失败：%1").arg(source);
        return false;
    }
    QFile staged(stage);
    if (cancelled()) {
        staged.remove();
        return false;
    }
    if (!staged.rename(destination))
    {
        *error = QStringLiteral("无法原子提交文件：%1").arg(destination);
        QFile::remove(stage);
        return false;
    }
    return true;
}

void copyLyrics(const QString& source, const QString& destination, const QString& stagingDirectory,
                const UserTaskExecutor::Cancelled& cancelled, QStringList& errors)
{
    const QFileInfo sourceInfo(source);
    const QFileInfo destinationInfo(destination);
    for (const auto& extension : {QStringLiteral(".lrc"), QStringLiteral(".yrc")}) {
        const auto lyric = LyricSidecar::path(sourceInfo, extension);
        if (cancelled() || !QFileInfo(lyric).isFile())
            continue;
        const auto target = LyricSidecar::path(destinationInfo, extension);
        QString error;
        if (!copyAtomically(lyric, target, stagingDirectory, cancelled, &error))
            errors.append(error);
    }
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
    auto roots = libraryCore->roots(&rootsError);
    if (!rootsError.isEmpty())
    {
        result.error = rootsError;
        return result;
    }
    // Remote availability belongs to catalog sync. A lan:// URI is never
    // a missing local directory, including while the server is disconnected.
    roots.removeIf([](const LibraryRoot& root) { return root.kind == LibraryRootKind::Remote; });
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
        if (scan.cancelled || cancelled()) {
            result.cancelled = true;
            return result;
        }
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
        task.payload.value(QStringLiteral("sourcePaths")).toArray(), cancelled);
    result.checkpoint = task.checkpoint;
    if (cancelled()) {
        result.cancelled = true;
        return result;
    }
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
    const auto reservations = planDestinations(task, sources, destinationDirectory, cancelled);
    if (cancelled()) {
        result.cancelled = true;
        return result;
    }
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

    checkpoint.insert(QStringLiteral("reservations"), reservations);
    QJsonArray imported;
    int startIndex = 0;
    while (startIndex < sources.size() && completed.contains(sources.at(startIndex))) {
        const auto destination = reservations.value(sources.at(startIndex)).toString();
        if (!QFileInfo(destination).isFile() || cancelled())
            break;
        imported.append(destination);
        ++startIndex;
    }
    QElapsedTimer saveClock;
    const int batchSize = qMax(32, int(sources.size() / 64));
    auto persist = [&](int current) {
        checkpoint.insert(QStringLiteral("completed"), QJsonArray::fromStringList(completed.values()));
        result.checkpoint = checkpoint;
        if (cancelled()) {
            result.cancelled = true;
            return false;
        }
        if (!checkpointStore.updateProgress(task.taskId, current, sources.size(), checkpoint, &storeError)) {
            result.cancelled = cancelled();
            result.error = storeError;
            return false;
        }
        progress(current, sources.size(), checkpoint);
        saveClock.start();
        return true;
    };
    if (!persist(startIndex))
        return result;

    QStringList errors;
    const QString stagingDirectory = QDir(destinationDirectory).filePath(
        QStringLiteral(".qtmusic-staging/%1").arg(task.taskId));
    for (int index = startIndex; index < sources.size(); ++index) {
        const auto& source = sources.at(index);
        const QString destination = reservations.value(source).toString();
        if (!cancelled() && (!completed.contains(source) || !QFileInfo(destination).isFile())) {
            QString copyError;
            if (!copyAtomically(source, destination, stagingDirectory, cancelled, &copyError)) {
                errors.append(copyError);
                completed.remove(source);
            } else {
                copyLyrics(source, destination, stagingDirectory, cancelled, errors);
                if (!cancelled())
                    completed.insert(source);
            }
        }
        if (completed.contains(source))
            imported.append(destination);
        const int current = index + 1;
        if (current == sources.size() || current % batchSize == 0 || saveClock.elapsed() >= 250 || cancelled()) {
            if (!persist(current))
                return result;
        }
    }
    QDir().rmdir(stagingDirectory);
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
            if (root.kind == LibraryRootKind::Remote)
                continue;
            if (QDir::cleanPath(root.path).compare(
                    QDir::cleanPath(destinationDirectory), Qt::CaseInsensitive) == 0)
            {
                const LibraryReconcileResult scan = libraryCore->reconcileRoot(root.rootId, cancelled);
                if (scan.cancelled || cancelled()) {
                    result.cancelled = true;
                    return result;
                }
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
