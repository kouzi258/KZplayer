#include "plugins/lan_library/lanlibrarymodel.h"

#include <QTest>

namespace
{
LanLibraryServer server(
    const QString& id,
    const QString& name,
    LanLibraryServerState state)
{
    LanLibraryServer value;
    value.serverId = id;
    value.displayName = name;
    value.state = state;
    return value;
}

LanLibraryTrack track(
    const QString& serverId,
    const QString& mediaId,
    const QString& title,
    const QString& artist,
    const QString& album)
{
    LanLibraryTrack value;
    value.media.requestContextId = serverId;
    value.media.mediaId = mediaId;
    value.media.title = title;
    value.media.artist = artist;
    value.media.album = album;
    value.available = true;
    return value;
}
}

class LanLibraryModelTest final : public QObject
{
    Q_OBJECT

private slots:
    void groupsOnlineServersBeforeDiscoveredAndOffline();
    void projectsOnlyTheSelectedServerAndSearchMatch();
    void dropsASelectionThatNoLongerExists();
    void updatesFavoriteProjectionWithoutChangingSourceIdentity();
};

void LanLibraryModelTest::groupsOnlineServersBeforeDiscoveredAndOffline()
{
    LanLibrarySnapshot snapshot;
    snapshot.activeServerId = QStringLiteral("online");
    snapshot.servers = {
        server(QStringLiteral("offline"), QStringLiteral("A Offline"),
               LanLibraryServerState::Offline),
        server(QStringLiteral("found"), QStringLiteral("B Found"),
               LanLibraryServerState::Discovered),
        server(QStringLiteral("online"), QStringLiteral("C Online"),
               LanLibraryServerState::Online)
    };

    LanLibraryModel model;
    model.setSnapshot(snapshot);
    const QList<LanLibraryServer> rows = model.serverRows();

    QCOMPARE(rows.size(), 3);
    QCOMPARE(rows.at(0).serverId, QStringLiteral("online"));
    QCOMPARE(rows.at(1).serverId, QStringLiteral("found"));
    QCOMPARE(rows.at(2).serverId, QStringLiteral("offline"));
}

void LanLibraryModelTest::projectsOnlyTheSelectedServerAndSearchMatch()
{
    LanLibrarySnapshot snapshot;
    snapshot.activeServerId = QStringLiteral("server-a");
    snapshot.servers = {
        server(QStringLiteral("server-a"), QStringLiteral("Living Room"),
               LanLibraryServerState::Online),
        server(QStringLiteral("server-b"), QStringLiteral("Study"),
               LanLibraryServerState::Online)
    };
    snapshot.tracks = {
        track(QStringLiteral("server-a"), QStringLiteral("a-1"),
              QStringLiteral("Blue Hour"), QStringLiteral("Mori"),
              QStringLiteral("Transit")),
        track(QStringLiteral("server-a"), QStringLiteral("a-2"),
              QStringLiteral("Night Walk"), QStringLiteral("Lin"),
              QStringLiteral("City")),
        track(QStringLiteral("server-b"), QStringLiteral("b-1"),
              QStringLiteral("Blue Hour"), QStringLiteral("Other"),
              QStringLiteral("Remote"))
    };

    LanLibraryModel model;
    model.setSnapshot(snapshot);
    model.setSearchText(QStringLiteral("mori"));
    const QList<LanLibraryTrack> visible = model.visibleTracks();

    QCOMPARE(visible.size(), 1);
    QCOMPARE(visible.constFirst().media.mediaId, QStringLiteral("a-1"));
    QCOMPARE(visible.constFirst().media.requestContextId,
             QStringLiteral("server-a"));
}

void LanLibraryModelTest::dropsASelectionThatNoLongerExists()
{
    LanLibraryModel model;
    LanLibrarySnapshot first;
    first.activeServerId = QStringLiteral("server-a");
    first.servers = {
        server(QStringLiteral("server-a"), QStringLiteral("A"),
               LanLibraryServerState::Online)
    };
    model.setSnapshot(first);

    LanLibrarySnapshot second;
    second.activeServerId = QStringLiteral("server-b");
    second.servers = {
        server(QStringLiteral("server-b"), QStringLiteral("B"),
               LanLibraryServerState::Discovered)
    };
    model.setSnapshot(second);

    QCOMPARE(model.activeServer(), QStringLiteral("server-b"));
}

void LanLibraryModelTest::updatesFavoriteProjectionWithoutChangingSourceIdentity()
{
    LanLibrarySnapshot snapshot;
    snapshot.activeServerId = QStringLiteral("server-a");
    snapshot.servers = {
        server(QStringLiteral("server-a"), QStringLiteral("A"),
               LanLibraryServerState::Online)
    };
    snapshot.tracks = {
        track(QStringLiteral("server-a"), QStringLiteral("track-a"),
              QStringLiteral("Title"), QStringLiteral("Artist"),
              QStringLiteral("Album"))
    };

    LanLibraryModel model;
    model.setSnapshot(snapshot);
    model.setFavorite(QStringLiteral("track-a"), true);
    const LanLibraryTrack projected = model.visibleTracks().constFirst();

    QVERIFY(projected.favorite);
    QCOMPARE(projected.media.mediaId, QStringLiteral("track-a"));
    QCOMPARE(projected.media.requestContextId, QStringLiteral("server-a"));
}

QTEST_GUILESS_MAIN(LanLibraryModelTest)
#include "tst_lanlibrarymodel.moc"
