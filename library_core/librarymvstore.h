#pragma once
#include "interface/IMvLibraryService.h"
#include <QHash>

class LibraryMvStore {
public:
    explicit LibraryMvStore(QString databasePath, bool readOnly = false);
    QList<MvVideo> videos(QString* error = nullptr) const;
    QList<MvAudio> audioChoices(QString* error = nullptr) const;
    bool scanDirectory(const QString& directory, QString* error = nullptr) const;
    bool saveBinding(const MvVideo& video, QString* error = nullptr) const;
    QHash<QString, QString> remoteAudioAssetIds(const QString& serverId, QString* error = nullptr) const;
private:
    QString m_path;
    bool m_readOnly;
};
