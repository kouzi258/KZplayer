#pragma once
#include "librarytypes.h"
#include <QJsonArray>

// One transaction contains playlist changes, sync outbox and the replay result.
// scope includes server + account; operationId is supplied by the host runtime.
class MusicPlaylistCommands
{
  public:
    explicit MusicPlaylistCommands(QString databasePath);
    QStringList visibleIds(const QString &scope, const QString &accountId, QString *error) const;
    QJsonObject create(const QString &scope, const QString &accountId, const QString &operationId,
                       const QString &name, const QString &description, QString *error,
                       const QList<LibraryPlaylistItem> &items = {}) const;
    QJsonObject add(const QString &scope, const QString &accountId, const QString &operationId,
                    const QString &playlistId, const QList<LibraryPlaylistItem> &items,
                    QString *error) const;

  private:
    QJsonObject execute(const QString &scope, const QString &accountId, const QString &operationId,
                        const QJsonObject &arguments, const QList<LibraryPlaylistItem> &items,
                        QString *error) const;
    QString m_path;
};
