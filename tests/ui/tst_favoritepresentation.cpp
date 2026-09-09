#include "interface/FavoritePresentation.h"

#include <QtTest>

class FavoritePresentationTest final : public QObject
{
    Q_OBJECT

private slots:
    void showsFavoriteSourceAndSyncIndependently()
    {
        const FavoritePresentationState state = presentFavorite(
            true, true, true, true, FavoriteSyncState::Pending);
        QVERIFY(state.favoriteIcon.contains(QStringLiteral("heart-filled")));
        QVERIFY(state.sourceIcons.contains(QStringLiteral("source-local")));
        QVERIFY(state.sourceIcons.contains(QStringLiteral("source-server")));
        QVERIFY(state.availabilityIcon.contains(QStringLiteral("download-complete")));
        QVERIFY(state.syncIcon.contains(QStringLiteral("sync-pending")));
    }
};

QTEST_MAIN(FavoritePresentationTest)
#include "tst_favoritepresentation.moc"
