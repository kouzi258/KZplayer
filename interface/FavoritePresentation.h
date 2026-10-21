#ifndef FAVORITEPRESENTATION_H
#define FAVORITEPRESENTATION_H

#include <QString>
#include <QStringList>

enum class FavoriteSyncState
{
    DeviceOnly,
    Synced,
    Pending,
    Failed
};

struct FavoritePresentationState
{
    QString favoriteIcon;
    QStringList sourceIcons;
    QString availabilityIcon;
    QString syncIcon;
};

inline FavoritePresentationState presentFavorite(
    bool favorite,
    bool hasLocalSource,
    bool hasServerSource,
    bool downloadComplete,
    FavoriteSyncState syncState)
{
    FavoritePresentationState result;
    result.favoriteIcon = favorite
        ? QStringLiteral("heart-filled")
        : QStringLiteral("heart-outline");
    if (hasLocalSource) result.sourceIcons.append(QStringLiteral("source-local"));
    if (hasServerSource) result.sourceIcons.append(QStringLiteral("source-server"));
    if (downloadComplete) result.availabilityIcon = QStringLiteral("download-complete");
    switch (syncState)
    {
    case FavoriteSyncState::Pending:
        result.syncIcon = QStringLiteral("sync-pending");
        break;
    case FavoriteSyncState::Failed:
        result.syncIcon = QStringLiteral("sync-error");
        break;
    case FavoriteSyncState::Synced:
        result.syncIcon = QStringLiteral("sync-complete");
        break;
    case FavoriteSyncState::DeviceOnly:
        result.syncIcon = QStringLiteral("device-only");
        break;
    }
    return result;
}

#endif // FAVORITEPRESENTATION_H
