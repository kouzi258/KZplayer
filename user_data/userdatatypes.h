#ifndef USERDATATYPES_H
#define USERDATATYPES_H

#include <QList>
#include <QString>
#include <QStringList>

enum class UserDataAccessMode
{
    ReadWrite,
    ReadOnlyRecovery
};

enum class UserDataBootstrapStatus
{
    Ready,
    ReadOnlyRecovery,
    InUse,
    Fatal
};

struct UserDataPaths
{
    QString root;
    QString databaseDirectory;
    QString backupDirectory;
    QString exportDirectory;
    QString recoveryDirectory;
    QString lockFilePath;
    bool portable = false;
    QStringList legacyDirectories;

    QStringList legacyDatabaseCandidates(const QString& fileName) const;
};

struct UserDataDiagnostic
{
    QString stage;
    QString sourcePath;
    QString category;
    QString message;
};

struct UserDataBootstrapOptions
{
    QString applicationDirectory;
    QString workingDirectory;
    QStringList arguments;
    QString standardDataRoot;
};

struct UserDataBootstrapResult
{
    UserDataBootstrapStatus status = UserDataBootstrapStatus::Fatal;
    UserDataPaths paths;
    QString message;
    QList<UserDataDiagnostic> diagnostics;

    bool mayStart() const
    {
        return status == UserDataBootstrapStatus::Ready
            || status == UserDataBootstrapStatus::ReadOnlyRecovery;
    }
};

#endif // USERDATATYPES_H
