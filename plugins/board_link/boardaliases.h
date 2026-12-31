#pragma once
#include "interface/IPhonePlayback.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>

// A managed import copies a song to <app>/musics and changes its opaque host ID.
// This optional local receipt has only hashes and lengths. Never use a filename,
// a path or a command received from a board to open a file.
namespace BoardAliases
{
inline QJsonObject receipts()
{
    QFile f(QCoreApplication::applicationDirPath() + "/user_data/lingxi/aliases.json");
    if (!f.open(QIODevice::ReadOnly) || f.size() > 256 * 1024)
        return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}
inline QString match(const QJsonObject& table, IPhonePlayback* host, const QString& id, bool toBoard)
{
    static const QRegularExpression valid("^[0-9a-f]{64}$");
    if (!host || !valid.match(id).hasMatch())
        return {};
    for (auto it = table.constBegin(); it != table.constEnd(); ++it)
    {
        const auto row = it.value().toObject();
        const auto local = row.value("local").toString();
        if ((toBoard ? local : it.key()) != id || !valid.match(it.key()).hasMatch() ||
            !valid.match(local).hasMatch())
            continue;
        const auto path = host->localAudioPath(local);
        const QFileInfo info(path);
        if (path.isEmpty() || !info.isFile() || info.isSymLink() || info.size() <= 0 ||
            info.size() > 32 * 1024 * 1024 || info.size() != row.value("bytes").toInteger())
            continue;
        QFile file(path);
        QCryptographicHash sha(QCryptographicHash::Sha256);
        if (!file.open(QIODevice::ReadOnly) || !sha.addData(&file) ||
            sha.result().toHex() != row.value("sha256").toString().toLatin1())
            continue;
        return toBoard ? it.key() : local;
    }
    return {};
}
} // namespace BoardAliases
