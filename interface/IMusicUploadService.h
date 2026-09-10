#ifndef IMUSICUPLOADSERVICE_H
#define IMUSICUPLOADSERVICE_H

#include <QList>
#include <QString>
#include <QStringList>
#include <QtPlugin>

#include <functional>

class QObject;

struct MusicUploadPolicy
{
    qint64 maxFileBytes = 200LL * 1024 * 1024;
    int maxAcceptedPerDay = 5;
    QStringList acceptedExtensions{
        QStringLiteral(".mp3"), QStringLiteral(".flac"),
        QStringLiteral(".wav"), QStringLiteral(".m4a"),
        QStringLiteral(".ogg"), QStringLiteral(".aac"),
        QStringLiteral(".wma")};
};

struct MusicUploadSnapshot
{
    QString taskId;
    QString localPath;
    qint64 sentBytes = 0;
    qint64 totalBytes = 0;
    QString uploadId;
    QString state;
    QString errorCode;
    QString errorMessage;
};

class IMusicUploadService
{
public:
    virtual ~IMusicUploadService() = default;
    virtual MusicUploadPolicy policy() const = 0;
    virtual QString enqueue(const QString& localPath) = 0;
    virtual void cancel(const QString& taskId) = 0;
    virtual QList<MusicUploadSnapshot> tasks() const = 0;
    virtual void observe(QObject* context, std::function<void()> observer) = 0;
};

#define IMUSICUPLOADSERVICE_IID "com.qtmusic.IMusicUploadService/1.0"
Q_DECLARE_INTERFACE(IMusicUploadService, IMUSICUPLOADSERVICE_IID)

#endif // IMUSICUPLOADSERVICE_H
