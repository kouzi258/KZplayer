#include "plugins/mv_player/mvplayerplugin.h"
#include "plugins/mv_player/mvplayerpage.h"
#include "plugins/mv_player/mvvideobackend.h"
#include "plugins/mv_player/mvcatalogwidget.h"
#include "listitembox.h"
#include "themediconbutton.h"
#include "duotoneiconrenderer.h"

#include <QCompleter>
#include <QComboBox>
#include <QDataStream>
#include <QDialog>
#include <QDialogButtonBox>
#include <QListWidget>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QHostAddress>
#include <QLabel>
#include <QJsonDocument>
#include <QLineEdit>
#include <QPluginLoader>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QSignalSpy>
#include <QSlider>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QVBoxLayout>
#include <QTabWidget>
#include <QTimer>
#include <QWindow>

namespace {

QJsonObject ownedVideoState(IMvPlayerService* service)
{
    // A host must own all data it retains after unloading a provider DLL.
    return QJsonDocument::fromJson(QJsonDocument(service->videoState())
        .toJson(QJsonDocument::Compact)).object();
}

class ScopedEnvironment final
{
public:
    ScopedEnvironment(const char* name, const QByteArray& value)
        : m_name(name), m_previous(qgetenv(name)), m_existed(qEnvironmentVariableIsSet(name))
    {
        qputenv(name, value);
    }
    ~ScopedEnvironment()
    {
        if (m_existed) qputenv(m_name.constData(), m_previous);
        else qunsetenv(m_name.constData());
    }
private:
    QByteArray m_name;
    QByteArray m_previous;
    bool m_existed;
};

// QPluginLoader's destructor does not guarantee an unload. In particular, a
// failing QVERIFY must not leave QWidget instances for process-exit cleanup
// after QApplication and the native window platform have already gone away.
class ScopedPluginCleanup final
{
public:
    ScopedPluginCleanup(QPluginLoader& loader, QObject* object)
        : m_loader(loader), m_object(object) {}
    ~ScopedPluginCleanup()
    {
        if (m_object) {
            if (auto* plugin = qobject_cast<IBasePlugin*>(m_object.data())) plugin->cleanup();
        }
        if (m_loader.isLoaded()) m_loader.unload();
    }
private:
    QPluginLoader& m_loader;
    QPointer<QObject> m_object;
};

QByteArray riffChunk(const char* type, const QByteArray& payload)
{
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.writeRawData(type, 4);
    stream << quint32(payload.size());
    stream.writeRawData(payload.constData(), payload.size());
    if (payload.size() % 2) stream << quint8(0);
    return bytes;
}

// A tiny, real video fixture. Uncompressed RGB avoids dependence on encoders,
// downloaded assets, audio devices, or copyrighted sample videos.
QByteArray shortAvi()
{
    constexpr quint32 width = 16, height = 16, fps = 10, frames = 30;
    constexpr quint32 frameBytes = width * height * 3;
    QByteArray header;
    QDataStream avih(&header, QIODevice::WriteOnly);
    avih.setByteOrder(QDataStream::LittleEndian);
    avih << quint32(1000000 / fps) << quint32(frameBytes * fps) << quint32(0)
         << quint32(0x10) << frames << quint32(0) << quint32(1) << frameBytes
         << width << height << quint32(0) << quint32(0) << quint32(0) << quint32(0);

    QByteArray streamHeader;
    QDataStream strh(&streamHeader, QIODevice::WriteOnly);
    strh.setByteOrder(QDataStream::LittleEndian);
    strh.writeRawData("vidsDIB ", 8);
    strh << quint32(0) << quint16(0) << quint16(0) << quint32(0)
         << quint32(1) << fps << quint32(0) << frames << frameBytes
         << quint32(0xffffffff) << quint32(0)
         << qint16(0) << qint16(0) << qint16(width) << qint16(height);

    QByteArray streamFormat;
    QDataStream strf(&streamFormat, QIODevice::WriteOnly);
    strf.setByteOrder(QDataStream::LittleEndian);
    strf << quint32(40) << qint32(width) << qint32(height)
         << quint16(1) << quint16(24) << quint32(0) << frameBytes
         << qint32(0) << qint32(0) << quint32(0) << quint32(0);
    const QByteArray streams = QByteArray("strl")
        + riffChunk("strh", streamHeader) + riffChunk("strf", streamFormat);
    const QByteArray headers = QByteArray("hdrl")
        + riffChunk("avih", header) + riffChunk("LIST", streams);

    QByteArray movie("movi"), index;
    QDataStream idx(&index, QIODevice::WriteOnly);
    idx.setByteOrder(QDataStream::LittleEndian);
    for (quint32 frame = 0; frame < frames; ++frame) {
        QByteArray pixels(frameBytes, '\0');
        for (quint32 pixel = 0; pixel < width * height; ++pixel) {
            pixels[int(pixel * 3)] = char(frame * 7);
            pixels[int(pixel * 3 + 1)] = char(pixel % width * 16);
            pixels[int(pixel * 3 + 2)] = char(200);
        }
        idx.writeRawData("00db", 4);
        idx << quint32(0x10) << quint32(movie.size()) << frameBytes;
        movie += riffChunk("00db", pixels);
    }
    return riffChunk("RIFF", QByteArray("AVI ") + riffChunk("LIST", headers)
        + riffChunk("LIST", movie) + riffChunk("idx1", index));
}

QString writeVideo(const QTemporaryDir& directory)
{
    const QString path = directory.filePath(QStringLiteral("本地 MV 示例.avi"));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return {};
    const QByteArray video = shortAvi();
    return file.write(video) == video.size() ? path : QString();
}

class LocalVideoServer final : public QTcpServer
{
public:
    QByteArray video = shortAvi();
    QList<QByteArray> requestTargets;

    LocalVideoServer()
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (hasPendingConnections()) {
                auto* socket = nextPendingConnection();
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                    QByteArray request = socket->property("request").toByteArray();
                    request += socket->readAll();
                    socket->setProperty("request", request);
                    if (!request.contains("\r\n\r\n") || socket->property("replied").toBool()) return;
                    socket->setProperty("replied", true);
                    requestTargets.append(request.left(request.indexOf("\r\n")).split(' ').value(1));
                    qint64 first = 0, last = video.size() - 1;
                    bool partial = false;
                    for (const auto& line : request.split('\n')) {
                        if (!line.toLower().startsWith("range: bytes=")) continue;
                        const auto range = line.mid(13).trimmed().split('-');
                        first = range.value(0).toLongLong();
                        if (!range.value(1).isEmpty()) last = range.value(1).toLongLong();
                        first = qBound(qint64(0), first, qint64(video.size() - 1));
                        last = qBound(first, last, qint64(video.size() - 1));
                        partial = true;
                    }
                    const QByteArray body = video.mid(first, last - first + 1);
                    QByteArray response = partial ? "HTTP/1.1 206 Partial Content\r\n"
                                                  : "HTTP/1.1 200 OK\r\n";
                    response += "Content-Type: video/x-msvideo\r\nAccept-Ranges: bytes\r\n";
                    response += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
                    if (partial) response += "Content-Range: bytes " + QByteArray::number(first)
                        + "-" + QByteArray::number(last) + "/" + QByteArray::number(video.size()) + "\r\n";
                    response += "Connection: close\r\n\r\n";
                    if (!request.startsWith("HEAD ")) response += body;
                    socket->write(response);
                    socket->disconnectFromHost();
                });
            }
        });
    }
};

} // namespace

class FakeMvCatalog final : public QObject, public IMvLibraryService {
    Q_OBJECT
    Q_INTERFACES(IMvLibraryService)
public:
    QList<MvVideo> records;
    bool deferResolution = false;
    ResolveCallback pending;
    QPointer<QObject> pendingContext;
    void resolveVideo(const QString& id, QObject* context, ResolveCallback callback) override {
        if (deferResolution) { pending = std::move(callback); pendingContext = context; }
        else IMvLibraryService::resolveVideo(id, context, std::move(callback));
    }
    void cancelVideoResolution(QObject* context) override {
        if (!context || context == pendingContext) { pending = {}; pendingContext.clear(); }
    }
    QList<MvVideo> videos(QString* = nullptr) const override { return records; }
    QList<MvAudio> audioChoices(QString* = nullptr) const override { return {{"audio", "Song", "Artist"}}; }
    bool saveBinding(const MvVideo& video, QString* = nullptr) override { records.append(video); emit changed(); return true; }
    void requestScan() override { emit changed(); }
    QString videoDirectory() const override { return "MV_Video"; }
    bool writable() const override { return true; }
    QMetaObject::Connection observe(QObject* context, std::function<void()> callback) override {
        return connect(this, &FakeMvCatalog::changed, context, std::move(callback));
    }
signals:
    void changed();
};

class MvPlayerTest final : public QObject
{
    Q_OBJECT

private slots:
    void filteringKeepsSelectionByIdentityAndNeverOpensHiddenRows()
    {
        FakeMvCatalog service;
        MvVideo a, b;
        a.mvId = "a";
        a.title = "Lagoon";
        a.webUrl = QUrl("https://media.test/one.mp4");
        b.mvId = "b";
        b.title = "Harbor";
        b.webUrl = QUrl("https://media.test/two.mp4");
        b.audioAssetId = "audio";
        service.records = {a, b};
        MvCatalogWidget panel;
        panel.setLibrary(&service);
        auto* search = panel.findChild<QLineEdit*>("mvCatalogSearch");
        auto* list = panel.findChild<QListWidget*>("mvCatalogList");
        auto* play = panel.findChild<QPushButton*>("mvCatalogPlay");
        auto* edit = panel.findChild<QPushButton*>("mvCatalogEdit");
        QVERIFY(search && list && play && edit);
        QSignalSpy selected(&panel, &MvCatalogWidget::sourceRequested);
        search->setText("ArTiSt");
        QVERIFY(list->item(0)->isHidden());
        QCOMPARE(list->currentRow(), 1);
        service.records = {b, a};
        service.requestScan();
        QCOMPARE(list->currentRow(), 0);
        list->setCurrentRow(1);
        play->click();
        QCOMPARE(selected.size(), 0);
        search->setText("does not exist");
        QCOMPARE(list->currentRow(), -1);
        QVERIFY(!play->isEnabled() && !edit->isEnabled());
        search->setText(" lagoon  ");
        QCOMPARE(list->currentRow(), 1);
        QTest::keyClick(search, Qt::Key_Return);
        QCOMPARE(selected.size(), 1);
        QCOMPARE(selected.takeFirst().first().toUrl(), a.webUrl);
        search->clear();
        QCOMPARE(list->currentRow(), 1);
        panel.setLibrary(nullptr);
        QCOMPARE(list->count(), 0);
        QVERIFY(!play->isEnabled());
    }

    void changeSelectionWhileResolvingDiscardsLateReplies()
    {
        FakeMvCatalog service;
        MvVideo a, b;
        a.mvId = "1";
        a.title = "Harbor";
        b.mvId = "2";
        b.title = "Sunset";
        service.records = {a, b};
        service.deferResolution = true;
        MvCatalogWidget panel;
        panel.setLibrary(&service);
        auto* search = panel.findChild<QLineEdit*>("mvCatalogSearch");
        auto* play = panel.findChild<QPushButton*>("mvCatalogPlay");
        auto* cancel = panel.findChild<QPushButton*>("mvCatalogCancel");
        auto* list = panel.findChild<QListWidget*>("mvCatalogList");
        QVERIFY(search && list && play && cancel);
        QSignalSpy opened(&panel, &MvCatalogWidget::sourceRequested);
        play->click();
        QVERIFY(service.pending && cancel->isVisible());
        const auto stale = service.pending;
        search->setText("Sunset");
        QVERIFY(!service.pending && play->isEnabled());
        stale(QUrl("https://media.test/expired.mp4"), {});
        QCOMPARE(opened.count(), 0);
        play->click();
        search->clear();
        QVERIFY(service.pending);
        list->setCurrentRow(0);
        QVERIFY(!service.pending && !cancel->isVisible());
        play->click();
        cancel->click();
        QVERIFY(!service.pending && !cancel->isVisible());
    }

    void bindingRejectsPartialSongQueriesAndPreservesTheSelectedId()
    {
        FakeMvCatalog service;
        MvVideo v;
        v.title = "Night";
        v.mvId = "night";
        v.audioAssetId = "audio";
        v.webUrl = QUrl("https://media.test/night.mp4");
        service.records.append(v);
        MvCatalogWidget panel;
        panel.setLibrary(&service);
        panel.findChild<QPushButton*>("mvCatalogEdit")->click();
        auto* audio = panel.findChild<QComboBox*>("mvBindingAudio");
        auto* buttons = panel.findChild<QDialogButtonBox*>();
        auto* message = panel.findChild<QLabel*>("mvBindingMessage");
        QVERIFY(audio && buttons && audio->isEditable() && audio->completer() && message);
        QCOMPARE(audio->currentData().toString(), QStringLiteral("audio"));
        audio->setEditText("ArTi");
        auto* completer = audio->completer();
        completer->setCompletionPrefix("ArTi");
        QCOMPARE(completer->completionCount(), 1);
        buttons->button(QDialogButtonBox::Save)->click();
        QCOMPARE(service.records.size(), 1);
        QVERIFY(!message->text().isEmpty());
        audio->setCurrentIndex(0);
        audio->setCurrentIndex(1);
        buttons->button(QDialogButtonBox::Save)->click();
        QCOMPARE(service.records.size(), 2);
        QCOMPARE(service.records.last().audioAssetId, QStringLiteral("audio"));
    }

    void editingOnlyTheTitleDoesNotDropAnUnavailableBinding()
    {
        FakeMvCatalog service;
        MvVideo v;
        v.title = "Test";
        v.mvId = "old";
        v.audioAssetId = "disconnected";
        v.webUrl = QUrl("https://media.test/old.mp4");
        service.records.append(v);
        MvCatalogWidget panel;
        panel.setLibrary(&service);
        panel.findChild<QPushButton*>("mvCatalogEdit")->click();
        auto* title = panel.findChild<QLineEdit*>("mvBindingTitle");
        auto* buttons = panel.findChild<QDialogButtonBox*>();
        QVERIFY(title && buttons);
        title->setText("Changed");
        buttons->button(QDialogButtonBox::Save)->click();
        QCOMPARE(service.records.size(), 2);
        QCOMPARE(service.records.last().audioAssetId, v.audioAssetId);
        QCOMPARE(service.records.last().title, QStringLiteral("Changed"));
    }

    void posterAndAddressInputHaveSeparateActions()
    {
        MvPlayerPage page;
        page.resize(840, 540);
        page.setActive(true);
        page.show();
        QCoreApplication::processEvents();
        auto* poster = page.findChild<QPushButton*>("mvPoster");
        auto* output = page.findChild<QWidget*>("mvVideoOutput");
        auto* address = page.findChild<QLineEdit*>("mvSourceAddress");
        auto* open = page.findChild<QPushButton*>("mvOpenStream");
        auto* level = page.findChild<QLabel*>("mvVolumeValue");
        QVERIFY(poster && output && address && open && level);
        QVERIFY(poster->isVisible() && !output->isVisible());
        QVERIFY(!open->isEnabled());
        page.setVolume(37);
        QCOMPARE(level->text(), QStringLiteral("37%"));
        page.setMuted(false);
        address->setFocus();
        QTest::keyClicks(address, "my mv");
        QCOMPARE(address->text(), QStringLiteral("my mv"));
        QVERIFY(!page.backend()->isMuted() && open->isEnabled());
        open->click();
        QVERIFY(poster->isVisible());
        QVERIFY(!page.backend()->hasMedia());
        poster->click();
        QVERIFY(page.isFileDialogOpen());
        page.setActive(false);
        QVERIFY(!page.isFileDialogOpen());
    }

    void scrubPreviewsThenCommitsOnceAndCatalogPausesPlayback()
    {
        if (QGuiApplication::platformName() == "offscreen" || QGuiApplication::platformName() == "minimal")
            QSKIP("Needs a native libVLC surface");
        FakeMvCatalog catalog;
        MvPlayerPage page;
        QTemporaryDir directory;
        const auto path = writeVideo(directory);
        page.setLibrary(&catalog);
        page.resize(920, 620);
        page.setActive(true);
        page.setMuted(true);
        page.show();
        auto* poster = page.findChild<QPushButton*>("mvPoster");
        auto* slider = page.findChild<QSlider*>("mvPosition");
        auto* tabs = page.findChild<QTabWidget*>("mvPlayerTabs");
        auto* time = page.findChild<QLabel*>("mvTime");
        auto* surface = page.findChild<QWidget*>("mvPlayerSurface");
        auto* output = page.findChild<QWidget*>("mvVideoOutput");
        QVERIFY(poster && slider && tabs && time && surface && output);
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        QVERIFY(page.openSource(QUrl::fromLocalFile(path)));
        QCOMPARE(page.backend()->state(), MvVideoBackend::State::Opening);
        QVERIFY(poster->isVisible());
        QVERIFY(output->windowHandle());
        QVERIFY(qAbs(output->windowHandle()->width() - poster->width()) <= 1);
        QVERIFY(output->windowHandle()->height() > poster->height() * 3 / 4);
        poster->click();
        QCOMPARE(page.backend()->state(), MvVideoBackend::State::Stopped);
        QVERIFY(poster->isVisible());
        poster->click();
        QTRY_COMPARE_WITH_TIMEOUT(page.backend()->state(), MvVideoBackend::State::Playing, 8000);
        QTRY_VERIFY_WITH_TIMEOUT(slider->isEnabled(), 8000);
        QVERIFY(!poster->isVisible());
        tabs->setCurrentIndex(1);
        QTRY_COMPARE_WITH_TIMEOUT(page.backend()->state(), MvVideoBackend::State::Paused, 3000);
        tabs->setCurrentIndex(0);
        QVERIFY(!poster->isVisible());
        QSignalSpy controls(&page, &MvPlayerPage::controlRequested);
        const QPoint half = slider->rect().center();
        QTest::mousePress(slider, Qt::LeftButton, {}, half);
        QVERIFY(slider->isSliderDown());
        QVERIFY(qAbs(slider->value() - 5000) < 120);
        QVERIFY(time->text().contains("00:01"));
        const auto further = QPoint(slider->width() * 3 / 4, half.y());
        QTest::mouseMove(slider, further);
        QTRY_VERIFY(time->text().contains("00:02"));
        QCOMPARE(controls.count(), 0);
        QTest::mouseRelease(slider, Qt::LeftButton, {}, further);
        QCOMPARE(controls.count(), 1);
        QVERIFY(!slider->isSliderDown());
        QVERIFY(qAbs(page.backend()->position() - 2250) < 120);
        surface->setFocus();
        QTest::keyClick(surface, Qt::Key_Left);
        QCOMPARE(controls.count(), 2);
        QCOMPARE(page.backend()->position(), 0);
        const bool muted = page.backend()->isMuted();
        QTest::keyClick(surface, Qt::Key_M);
        QCOMPARE(page.backend()->isMuted(), !muted);
        page.stopPlayback();
        QVERIFY(poster->isVisible());
        poster->click();
        QTRY_COMPARE_WITH_TIMEOUT(page.backend()->state(), MvVideoBackend::State::Playing, 6000);
        QVERIFY(!poster->isVisible());
    }

    void pendingCatalogOpenCancelsOnStopHideAndDisable()
    {
        FakeMvCatalog service; service.deferResolution = true;
        MvVideo video; video.mvId = QStringLiteral("server-mv"); video.title = QStringLiteral("Song");
        video.webUrl = QUrl(QStringLiteral("https://music.test/media/mv/one")); service.records.append(video);
        MvPlayerPage page; page.setLibrary(&service); page.setActive(true); page.show();
        QCoreApplication::processEvents();
        auto* play = page.findChild<QPushButton*>(QStringLiteral("mvCatalogPlay")); QVERIFY(play);
        play->click(); QVERIFY(service.pending); QCOMPARE(page.pendingOperationCount(), 1);
        const auto stale = service.pending;
        auto* stop = page.findChild<QPushButton*>(QStringLiteral("mvStop")); QVERIFY(stop); QVERIFY(stop->isEnabled());
        stop->click(); QVERIFY(!service.pending); QCOMPARE(page.pendingOperationCount(), 0);
        stale(QUrl(QStringLiteral("https://music.test/stale.mp4")), {});
        QVERIFY(page.backend()->source().isEmpty());
        play->click(); QVERIFY(service.pending);
        page.hide(); QCoreApplication::processEvents(); QVERIFY(!service.pending);
        page.show(); QCoreApplication::processEvents(); play->click(); QVERIFY(service.pending);
        page.setActive(false); QVERIFY(!service.pending); QCOMPARE(page.pendingOperationCount(), 0);
    }

    void compactMvActionIconAndCatalogPreview() {
        QWidget window; window.resize(960, 300);
        auto* layout = new QVBoxLayout(&window);
        auto* row = new ListItemBox(&window); layout->addWidget(row);
        row->setMusicName(QStringLiteral("夜曲")); row->setMusicSinger(QStringLiteral("歌手")); row->setMusicAlbum(QStringLiteral("专辑"));
        auto* button = row->findChild<QPushButton*>("musicMvButton"); QVERIFY(button); QVERIFY(button->isHidden());
        row->setShowMvButton(true); QVERIFY(!button->isHidden()); QVERIFY(button->width() <= 34);
        QVERIFY(button->text().isEmpty());
        QCOMPARE(button->size(), QSize(34,34));
        row->setShowDownloadBtn(true);
        QSignalSpy requests(row, &ListItemBox::mvRequested); button->click(); QCOMPARE(requests.count(), 1);
        FakeMvCatalog service; MvVideo video; video.mvId="mv"; video.audioAssetId="audio";
        video.title=QStringLiteral("夜曲"); video.localUrl=QUrl::fromLocalFile("D:/MV_Video/夜曲.mp4"); video.localAvailable=true;
        service.records.append(video);
        auto* catalog = new MvCatalogWidget(&window); layout->addWidget(catalog); catalog->setLibrary(&service);
        window.show(); QCoreApplication::processEvents();
        auto* mv = qobject_cast<ThemedIconButton*>(button); QVERIFY(mv); QCOMPARE(mv->iconStem(), QString("mv"));
        ThemedIconButton* like = nullptr; ThemedIconButton* download = nullptr;
        for (auto* action : row->findChildren<ThemedIconButton*>()) {
            if (action->iconStem() == "like_3") like = action;
            if (action->iconStem() == "download") download = action;
        }
        QVERIFY(like && download);
        QVERIFY(like->x() < mv->x()); QVERIFY(mv->x() < download->x());
        QCOMPARE(like->y(), mv->y()); QCOMPARE(mv->y(), download->y());
        QVERIFY(!DuotoneIconRenderer::render("mv", QSize(24,24), window.palette()).isNull());
        row->setShowMvButton(false); QVERIFY(button->isHidden());
        row->setShowMvButton(true);
        const QString preview = qEnvironmentVariable("QTMUSIC_MV_CATALOG_PREVIEW");
        if (!preview.isEmpty()) QVERIFY(window.grab().save(preview));
    }
    void catalogSelectsLocalThenWebAndSavesEditor() {
        QTemporaryDir directory;
        const QString path = writeVideo(directory); QVERIFY(!path.isEmpty());
        FakeMvCatalog service;
        MvVideo video; video.mvId="mv"; video.title="Song"; video.localUrl=QUrl::fromLocalFile(path);
        video.localAvailable=true; video.webUrl=QUrl("https://media.test/mv.mp4");
        service.records.append(video);
        MvCatalogWidget panel; panel.setLibrary(&service);
        QSignalSpy selected(&panel, &MvCatalogWidget::sourceRequested);
        auto* play = panel.findChild<QPushButton*>("mvCatalogPlay"); QVERIFY(play);
        play->click(); QCOMPARE(selected.count(),1); QCOMPARE(selected.last().first().toUrl(),video.localUrl);
        QVERIFY(QFile::remove(path)); play->click(); QCOMPARE(selected.count(),2); QCOMPARE(selected.last().first().toUrl(),video.webUrl);
        panel.findChild<QPushButton*>("mvCatalogAdd")->click();
        auto* title = panel.findChild<QLineEdit*>("mvBindingTitle"); QVERIFY(title); title->setText("New MV");
        panel.findChild<QLineEdit*>("mvBindingWeb")->setText("https://media.test/new.mp4");
        auto* buttons = panel.findChild<QDialogButtonBox*>(); QVERIFY(buttons);
        buttons->button(QDialogButtonBox::Save)->click();
        QCOMPARE(service.records.size(),2); QCOMPARE(service.records.last().title,QString("New MV"));
        QCOMPARE(service.records.last().webUrl,QUrl("https://media.test/new.mp4"));
        QCOMPARE(panel.findChild<QListWidget*>("mvCatalogList")->count(),2);
    }
    void initTestCase()
    {
        qputenv("VLC_PLUGIN_PATH", QDir(QString::fromUtf8(MV_PLAYER_TEST_VLC_DIR))
            .filePath(QStringLiteral("plugins")).toUtf8());
    }

    void localSourcesPreserveUnicodeSpacesAndFileUrls()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const QString path = writeVideo(directory);
        QVERIFY(!path.isEmpty());
        QString error;
        const QUrl source = MvVideoBackend::normalizedSource(path, &error);
        QVERIFY2(!source.isEmpty(), qPrintable(error));
        QVERIFY(error.isEmpty());
        QCOMPARE(source.toLocalFile(), path);
        const QUrl fileUrl = MvVideoBackend::normalizedSource(
            QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded), &error);
        QCOMPARE(fileUrl, source);
        QVERIFY(MvVideoBackend::validateSource(source, &error));
        QVERIFY(error.isEmpty());

        const QUrl missing = MvVideoBackend::normalizedSource(
            directory.filePath(QStringLiteral("不存在.avi")), &error);
        QVERIFY(missing.isEmpty());
        QVERIFY(!error.isEmpty());
        QVERIFY(MvVideoBackend::normalizedSource(directory.path(), &error).isEmpty());
        QVERIFY(!error.isEmpty());
    }

    void streamSourcesPreserveEncodingAndRejectInvalidInputs()
    {
        QString error;
        const QByteArray encoded("https://media.example.test/MV%20%E7%A4%BA%E4%BE%8B.avi"
                                 "?token=a%2Bb%2Fc%3D&part=1%202&empty=");
        const QUrl source = MvVideoBackend::normalizedSource(QString::fromLatin1(encoded), &error);
        QVERIFY2(!source.isEmpty(), qPrintable(error));
        QCOMPARE(source.toEncoded(QUrl::FullyEncoded), encoded);
        for (const auto& text : {QStringLiteral("rtsp://127.0.0.1:8554/live"),
                                 QStringLiteral("rtmp://127.0.0.1/live/channel"),
                                 QStringLiteral("udp://@:1234"),
                                 QStringLiteral("srt://127.0.0.1:9000")}) {
            QVERIFY2(!MvVideoBackend::normalizedSource(text, &error).isEmpty(), qPrintable(error));
        }
        for (const auto& text : {QString(), QStringLiteral("  "),
                                 QStringLiteral("https:///video.avi"),
                                 QStringLiteral("https://[bad-host/video.avi"),
                                 QStringLiteral("ftp://host/video.avi"),
                                 QStringLiteral("javascript:alert(1)")}) {
            QVERIFY(MvVideoBackend::normalizedSource(text, &error).isEmpty());
            QVERIFY(!error.isEmpty());
        }
    }

    void disabledVlcReportsErrorWithoutRetainingMedia()
    {
        ScopedEnvironment disabled("QT_MUSIC_DISABLE_VLC", "1");
        QTemporaryDir directory;
        const QString path = writeVideo(directory);
        QVERIFY(!path.isEmpty());
        MvVideoBackend backend;
        QSignalSpy errors(&backend, &MvVideoBackend::errorOccurred);
        QVERIFY(!backend.open(QUrl::fromLocalFile(path)));
        QCOMPARE(backend.state(), MvVideoBackend::State::Error);
        QCOMPARE(errors.count(), 1);
        QVERIFY(!backend.errorString().isEmpty());
        QVERIFY(!backend.hasMedia());
        QVERIFY(!backend.isSeekable());
        backend.shutdown();
        QCOMPARE(backend.state(), MvVideoBackend::State::Idle);
        QVERIFY(backend.errorString().isEmpty());
    }

    void pageShowsValidationAndVlcFailures()
    {
        ScopedEnvironment disabled("QT_MUSIC_DISABLE_VLC", "1");
        MvPlayerPage page;
        page.setActive(true);
        auto* address = page.findChild<QLineEdit*>(QStringLiteral("mvSourceAddress"));
        auto* open = page.findChild<QPushButton*>(QStringLiteral("mvOpenStream"));
        auto* status = page.findChild<QLabel*>(QStringLiteral("mvStatus"));
        auto* stop = page.findChild<QPushButton*>(QStringLiteral("mvStop"));
        QVERIFY(address && open && status && stop);
        address->setText(QStringLiteral("javascript:alert(1)"));
        open->click();
        QVERIFY(status->text().contains(QStringLiteral("协议")));
        QVERIFY(!page.backend()->hasMedia());
        address->setText(QStringLiteral("https://media.example.test/video.avi?token=private-token"));
        open->click();
        QCOMPARE(page.backend()->state(), MvVideoBackend::State::Error);
        QCOMPARE(status->text(), page.backend()->errorString());
        QVERIFY(status->text().contains(QStringLiteral("VLC")));
        QVERIFY(!status->text().contains(QStringLiteral("private-token")));
        QVERIFY(!stop->isEnabled());
        page.setActive(false);
        QVERIFY(!page.isEnabled());
        QVERIFY(!page.openSource(QUrl(QStringLiteral("https://media.example.test/another.avi"))));
        QCOMPARE(page.backend()->state(), MvVideoBackend::State::Idle);
    }

    void realPluginSupportsLifecycleAndHostOwnedPageDestruction()
    {
        QPluginLoader loader;
        loader.setLoadHints(QLibrary::ResolveAllSymbolsHint);
        loader.setFileName(QString::fromUtf8(MV_PLAYER_PLUGIN_PATH));
        QPointer<QObject> object = loader.instance();
        ScopedPluginCleanup cleanup(loader, object.data());
        QVERIFY2(object, qPrintable(loader.errorString()));
        auto* plugin = qobject_cast<IBasePlugin*>(object.data());
        auto* ui = qobject_cast<IPluginWidget*>(object.data());
        auto* lifecycle = qobject_cast<IPluginLifecycleParticipant*>(object.data());
        QVERIFY(plugin && ui && lifecycle);
        QVERIFY(lifecycle->canHotReload());
        QVERIFY(plugin->initialize());
        QPointer<QWidget> page = ui->widget();
        QVERIFY(page);
        QVERIFY(plugin->initialize());
        QCOMPARE(ui->widget(), page.data());
        QVERIFY(plugin->startPlugin());
        QVERIFY(plugin->startPlugin());
        QVERIFY(lifecycle->beginQuiesce(QDeadlineTimer(1000)));
        QCOMPARE(lifecycle->pendingOperationCount(), 0);
        QVERIFY(lifecycle->resumeAfterRollback());
        lifecycle->cancelPendingOperations();
        QVERIFY(plugin->stopPlugin());
        QVERIFY(!lifecycle->resumeAfterRollback());
        QVERIFY(plugin->startPlugin());

        // The plugin host can destroy its mounted page before cleaning up the
        // module. Cleanup and a subsequent start must remain safe.
        auto* hostWindow = new QWidget;
        page->setParent(hostWindow);
        delete hostWindow;
        QVERIFY(page.isNull());
        QVERIFY(!ui->widget());
        QVERIFY(plugin->stopPlugin());
        plugin->cleanup();
        QVERIFY(plugin->startPlugin());
        page = ui->widget();
        QVERIFY(page);
        QVERIFY(plugin->stopPlugin());
        plugin->cleanup();
        plugin->cleanup();
        QVERIFY(page.isNull());
        QVERIFY2(loader.unload(), qPrintable(loader.errorString()));
        QVERIFY(object.isNull());
    }

    void loadedPluginQuiescesAndUnloadsDuringPlayback()
    {
        if (QGuiApplication::platformName() == QStringLiteral("offscreen")
            || QGuiApplication::platformName() == QStringLiteral("minimal"))
            QSKIP("Video rendering requires a native window platform.");
        QTemporaryDir directory;
        const QString path = writeVideo(directory);
        QVERIFY(!path.isEmpty());
        QPluginLoader loader;
        loader.setLoadHints(QLibrary::ResolveAllSymbolsHint);
        loader.setFileName(QString::fromUtf8(MV_PLAYER_PLUGIN_PATH));
        QPointer<QObject> object = loader.instance();
        ScopedPluginCleanup cleanup(loader, object.data());
        QVERIFY2(object, qPrintable(loader.errorString()));
        auto* plugin = qobject_cast<IBasePlugin*>(object.data());
        auto* ui = qobject_cast<IPluginWidget*>(object.data());
        auto* lifecycle = qobject_cast<IPluginLifecycleParticipant*>(object.data());
        QVERIFY(plugin && ui && lifecycle);
        QVERIFY(plugin->startPlugin());
        QPointer<QWidget> page = ui->widget();
        QVERIFY(page);
        // Only cross the plugin boundary through its published interfaces and
        // Qt widget types. The executable has a separate MvPlayerPage metaobject.
        const auto startVideo = [&path](QWidget* widget) -> QLabel* {
            auto* address = widget->findChild<QLineEdit*>(QStringLiteral("mvSourceAddress"));
            auto* open = widget->findChild<QPushButton*>(QStringLiteral("mvOpenStream"));
            auto* mute = widget->findChild<QPushButton*>(QStringLiteral("mvMute"));
            auto* status = widget->findChild<QLabel*>(QStringLiteral("mvStatus"));
            if (!address || !open || !mute || !status) return nullptr;
            mute->setChecked(true);
            address->setText(path);
            open->click();
            return status;
        };
        QLabel* status = startVideo(page);
        QVERIFY(status);
        QTRY_COMPARE_WITH_TIMEOUT(status->text(), QStringLiteral("正在播放"), 10000);
        QVERIFY(lifecycle->beginQuiesce(QDeadlineTimer(1000)));
        QCOMPARE(lifecycle->pendingOperationCount(), 0);
        QCOMPARE(status->text(), QStringLiteral("就绪"));
        QVERIFY(!page->isEnabled());
        QVERIFY(lifecycle->resumeAfterRollback());
        QVERIFY(page->isEnabled());
        status = startVideo(page);
        QVERIFY(status);
        QTRY_COMPARE_WITH_TIMEOUT(status->text(), QStringLiteral("正在播放"), 10000);
        delete page.data();
        QVERIFY(page.isNull());
        QVERIFY(!ui->widget());
        QVERIFY(plugin->startPlugin());
        page = ui->widget();
        QVERIFY(page);
        status = startVideo(page);
        QVERIFY(status);
        QTRY_COMPARE_WITH_TIMEOUT(status->text(), QStringLiteral("正在播放"), 10000);
        // Exercise the DLL destructor's cleanup with an active VLC player.
        QVERIFY2(loader.unload(), qPrintable(loader.errorString()));
        QVERIFY(page.isNull());
        QVERIFY(object.isNull());
        QTest::qWait(250); // Any leftover poll/callback would now touch unloaded code.
    }

    void stableVideoServiceValidatesCommandsAndUnloadsSubscriptions()
    {
        ScopedEnvironment disabled("QT_MUSIC_DISABLE_VLC", "1");
        QTemporaryDir directory;
        const QString path = writeVideo(directory);
        QVERIFY(!path.isEmpty());
        QPluginLoader loader;
        loader.setLoadHints(QLibrary::ResolveAllSymbolsHint);
        loader.setFileName(QString::fromUtf8(MV_PLAYER_PLUGIN_PATH));
        QPointer<QObject> object = loader.instance();
        ScopedPluginCleanup cleanup(loader, object.data());
        QVERIFY2(object, qPrintable(loader.errorString()));
        auto* plugin = qobject_cast<IBasePlugin*>(object.data());
        auto* ui = qobject_cast<IPluginWidget*>(object.data());
        auto* lifecycle = qobject_cast<IPluginLifecycleParticipant*>(object.data());
        auto* service = qobject_cast<IMvPlayerService*>(object.data());
        QVERIFY(plugin && ui && lifecycle && service);
        QString error;
        QCOMPARE(service->videoState().value("state").toString(), QStringLiteral("unavailable"));
        QVERIFY(!service->executeVideoCommand(QStringLiteral("video.open"), {}, &error));
        QCOMPARE(error, QStringLiteral("VIDEO_UNAVAILABLE"));
        QVERIFY(plugin->startPlugin());
        QCOMPARE(service->videoState().value("state").toString(), QStringLiteral("idle"));
        const QString initialRevision = service->videoState().value("controlRevision").toString();
        QVERIFY(!service->executeVideoCommand(QStringLiteral("video.resume"), {}, &error));
        QCOMPARE(error, QStringLiteral("NO_CURRENT_VIDEO"));
        QVERIFY(!service->executeVideoCommand(QStringLiteral("video.play"),
            {{QStringLiteral("source"), QStringLiteral("javascript:private-token")}}, &error));
        QCOMPARE(error, QStringLiteral("INVALID_VIDEO_SOURCE"));
        QVERIFY(!service->executeVideoCommand(QStringLiteral("video.play"),
            {{QStringLiteral("source"), path}, {QStringLiteral("unexpected"), true}}, &error));
        QCOMPARE(error, QStringLiteral("INVALID_VIDEO_SOURCE"));
        QVERIFY(!service->executeVideoCommand(QStringLiteral("video.open"),
            {{QStringLiteral("source"), path}}, &error));
        QCOMPARE(error, QStringLiteral("INVALID_VIDEO_ARGUMENTS"));
        QCOMPARE(service->videoState().value("controlRevision").toString(), initialRevision);

        int notifications = 0;
        QObject observer;
        auto connection = service->observeVideo(&observer, [&] { ++notifications; });
        QVERIFY(connection);
        QVERIFY(!service->observeVideo(nullptr, [] {}));
        QVERIFY(!service->executeVideoCommand(QStringLiteral("video.play"),
            {{QStringLiteral("source"), path}}, &error));
        QCOMPARE(error, QStringLiteral("VIDEO_PLAYBACK_FAILED"));
        const auto failed = ownedVideoState(service);
        QCOMPARE(failed.value("state").toString(), QStringLiteral("error"));
        QCOMPARE(failed.value("errorCode").toString(), QStringLiteral("VIDEO_PLAYBACK_FAILED"));
        QCOMPARE(failed.value("controlRevision").toString().toULongLong(), initialRevision.toULongLong() + 1);
        QVERIFY(!failed.value("playbackSessionId").toString().isEmpty());
        QVERIFY(!failed.contains("source"));
        QVERIFY(!failed.contains("url"));
        QVERIFY(!failed.contains("path"));
        QVERIFY(!QJsonDocument(failed).toJson().contains(directory.path().toUtf8()));
        QVERIFY(notifications > 0);
        QVERIFY(service->executeVideoCommand(QStringLiteral("video.open"), {}, &error));
        QVERIFY(error.isEmpty());
        QVERIFY(service->videoState().value("fileDialogOpen").toBool());
        QCOMPARE(service->videoState().value("playbackSessionId"), failed.value("playbackSessionId"));
        auto* dialog = ui->widget()->findChild<QFileDialog*>(QStringLiteral("mvFileDialog"));
        QVERIFY(dialog);
        dialog->reject();
        QTRY_VERIFY(!service->videoState().value("fileDialogOpen").toBool());
        int deadObserverNotifications = 0;
        auto* shortLived = new QObject;
        QVERIFY(service->observeVideo(shortLived, [&] { ++deadObserverNotifications; }));
        delete shortLived;
        const int beforeQuiesce = notifications;
        QVERIFY(lifecycle->beginQuiesce(QDeadlineTimer(1000)));
        QVERIFY(notifications > beforeQuiesce);
        QCOMPARE(deadObserverNotifications, 0);
        QCOMPARE(service->videoState().value("state").toString(), QStringLiteral("unavailable"));
        QVERIFY(!service->executeVideoCommand(QStringLiteral("video.play"),
            {{QStringLiteral("source"), path}}, &error));
        QCOMPARE(error, QStringLiteral("VIDEO_UNAVAILABLE"));
        const auto retained = ownedVideoState(service);
        QVERIFY2(loader.unload(), qPrintable(loader.errorString()));
        QVERIFY(object.isNull());
        const int afterUnload = notifications;
        QTest::qWait(250);
        QCOMPARE(notifications, afterUnload);
        QCOMPARE(retained.value("state").toString(), QStringLiteral("unavailable"));
    }

    void stableVideoServiceConfirmsPlaybackAndTracksUiControls()
    {
        if (QGuiApplication::platformName() == QStringLiteral("offscreen")
            || QGuiApplication::platformName() == QStringLiteral("minimal"))
            QSKIP("Video rendering requires a native window platform.");
        QTemporaryDir directory;
        const QString path = writeVideo(directory);
        QVERIFY(!path.isEmpty());
        QPluginLoader loader;
        loader.setLoadHints(QLibrary::ResolveAllSymbolsHint);
        loader.setFileName(QString::fromUtf8(MV_PLAYER_PLUGIN_PATH));
        QPointer<QObject> object = loader.instance();
        ScopedPluginCleanup cleanup(loader, object.data());
        QVERIFY2(object, qPrintable(loader.errorString()));
        auto* plugin = qobject_cast<IBasePlugin*>(object.data());
        auto* ui = qobject_cast<IPluginWidget*>(object.data());
        auto* service = qobject_cast<IMvPlayerService*>(object.data());
        QVERIFY(plugin && ui && service);
        QVERIFY(plugin->startPlugin());
        ui->widget()->resize(920, 620);
        ui->widget()->show();
        auto* mute = ui->widget()->findChild<QPushButton*>(QStringLiteral("mvMute"));
        auto* playPause = ui->widget()->findChild<QPushButton*>(QStringLiteral("mvPlayPause"));
        auto* fullScreen = ui->widget()->findChild<QPushButton*>(QStringLiteral("mvFullScreen"));
        QVERIFY(mute && playPause && fullScreen);
        mute->setChecked(true);
        const quint64 beforePlay = service->videoState().value("controlRevision").toString().toULongLong();
        QString error;
        QVERIFY2(service->executeVideoCommand(QStringLiteral("video.play"),
            {{QStringLiteral("source"), path}}, &error), qPrintable(error));
        QCOMPARE(service->videoState().value("state").toString(), QStringLiteral("opening"));
        const auto opened = ownedVideoState(service);
        const QString session = opened.value("playbackSessionId").toString();
        QVERIFY(!session.isEmpty());
        QCOMPARE(opened.value("controlRevision").toString().toULongLong(), beforePlay + 1);
        QTRY_COMPARE_WITH_TIMEOUT(service->videoState().value("state").toString(), QStringLiteral("playing"), 10000);
        QTest::qWait(250);
        QCOMPARE(service->videoState().value("controlRevision"), opened.value("controlRevision"));
        QVERIFY(service->videoState().value("positionMs").toDouble() > 0);
        QVERIFY(service->executeVideoCommand(QStringLiteral("video.pause"), {}, &error));
        QTRY_COMPARE_WITH_TIMEOUT(service->videoState().value("state").toString(), QStringLiteral("paused"), 5000);
        QCOMPARE(service->videoState().value("playbackSessionId").toString(), session);
        const QString pausedRevision = service->videoState().value("controlRevision").toString();
        fullScreen->click();
        QTRY_COMPARE_WITH_TIMEOUT(service->videoState().value("state").toString(), QStringLiteral("paused"), 5000);
        auto* window = ui->widget()->findChild<QDialog*>(QStringLiteral("mvFullScreenWindow"));
        QVERIFY(window);
        window->reject();
        QTRY_COMPARE_WITH_TIMEOUT(service->videoState().value("state").toString(), QStringLiteral("paused"), 5000);
        QCOMPARE(service->videoState().value("controlRevision").toString(), pausedRevision);
        QCOMPARE(service->videoState().value("playbackSessionId").toString(), session);
        playPause->click();
        QCOMPARE(service->videoState().value("controlRevision").toString().toULongLong(), pausedRevision.toULongLong() + 1);
        QTRY_COMPARE_WITH_TIMEOUT(service->videoState().value("state").toString(), QStringLiteral("playing"), 5000);
        QVERIFY(service->executeVideoCommand(QStringLiteral("video.stop"), {}, &error));
        QCOMPARE(service->videoState().value("state").toString(), QStringLiteral("stopped"));
        QVERIFY(service->executeVideoCommand(QStringLiteral("video.resume"), {}, &error));
        QTRY_COMPARE_WITH_TIMEOUT(service->videoState().value("state").toString(), QStringLiteral("playing"), 5000);
        QVERIFY(service->executeVideoCommand(QStringLiteral("video.play"),
            {{QStringLiteral("source"), path}}, &error));
        QVERIFY(service->videoState().value("playbackSessionId").toString() != session);
        const auto last = ownedVideoState(service);
        QVERIFY2(loader.unload(), qPrintable(loader.errorString()));
        QVERIFY(object.isNull());
        // The prior session cannot accidentally acknowledge a new DLL's request.
        object = loader.instance();
        ScopedPluginCleanup reloadedCleanup(loader, object.data());
        QVERIFY2(object, qPrintable(loader.errorString()));
        plugin = qobject_cast<IBasePlugin*>(object.data());
        service = qobject_cast<IMvPlayerService*>(object.data());
        QVERIFY(plugin && service && plugin->startPlugin());
        QVERIFY(service->executeVideoCommand(QStringLiteral("video.play"),
            {{QStringLiteral("source"), path}}, &error));
        QVERIFY(service->videoState().value("playbackSessionId") != last.value("playbackSessionId"));
        plugin->cleanup();
        QVERIFY(loader.unload());
    }

    void fullscreenPreservesPlaybackAndClosingRestoresSurface()
    {
        if (QGuiApplication::platformName() == QStringLiteral("offscreen")
            || QGuiApplication::platformName() == QStringLiteral("minimal"))
            QSKIP("Video rendering requires a native window platform.");
        QTemporaryDir directory;
        const QString path = writeVideo(directory);
        QVERIFY(!path.isEmpty());
        FakeMvCatalog catalog;
        MvPlayerPage page;
        page.setLibrary(&catalog);
        auto* tabs = page.findChild<QTabWidget*>(QStringLiteral("mvPlayerTabs"));
        QVERIFY(tabs);
        tabs->setCurrentIndex(1);
        page.resize(920, 620);
        page.setActive(true);
        page.setMuted(true);
        page.show();
        QSignalSpy errors(page.backend(), &MvVideoBackend::errorOccurred);
        QVERIFY(page.openSource(QUrl::fromLocalFile(path)));
        QCOMPARE(tabs->currentIndex(), 0);
        QTRY_COMPARE_WITH_TIMEOUT(page.backend()->state(), MvVideoBackend::State::Playing, 10000);
        const QString screenshot = qEnvironmentVariable("MV_PLAYER_TEST_SCREENSHOT");
        if (!screenshot.isEmpty()) QVERIFY(page.grab().save(screenshot));
        auto* surface = page.findChild<QWidget*>(QStringLiteral("mvPlayerSurface"));
        QVERIFY(surface);
        auto* idleWatch = page.findChild<QTimer*>("mvFullScreenIdle");
        auto* bar = page.findChild<QWidget*>("mvControlBar");
        QVERIFY(bar && idleWatch && !idleWatch->isActive());
        QPointer<QWidget> originalParent(surface->parentWidget());
        QVERIFY(originalParent && page.isAncestorOf(surface));
        auto* originalLayout = originalParent->layout();
        QVERIFY(originalLayout);
        const int originalIndex = originalLayout->indexOf(surface);
        QVERIFY(originalIndex >= 0);
        page.toggleFullScreen();
        QVERIFY(page.isVideoFullScreen());
        auto* window = page.findChild<QDialog*>(QStringLiteral("mvFullScreenWindow"));
        QVERIFY(window && surface);
        QCOMPARE(surface->parentWidget(), window);
        QTRY_COMPARE_WITH_TIMEOUT(page.backend()->state(), MvVideoBackend::State::Playing, 10000);
        QVERIFY(idleWatch->isActive());
        window->close();
        QVERIFY(!idleWatch->isActive() && bar->isVisible());
        QVERIFY(!page.isVideoFullScreen());
        QCOMPARE(surface->parentWidget(), originalParent.data());
        QCOMPARE(originalLayout->indexOf(surface), originalIndex);
        QVERIFY(!window->isVisible());
        QTRY_COMPARE_WITH_TIMEOUT(page.backend()->state(), MvVideoBackend::State::Playing, 10000);
        page.toggleFullScreen();
        QVERIFY(page.isVideoFullScreen());
        QTRY_COMPARE_WITH_TIMEOUT(page.backend()->state(), MvVideoBackend::State::Playing, 10000);
        window->reject(); // Exercise QDialog's Escape path independently of Close.
        QVERIFY(!page.isVideoFullScreen());
        QCOMPARE(surface->parentWidget(), originalParent.data());
        QCOMPARE(originalLayout->indexOf(surface), originalIndex);
        QTRY_COMPARE_WITH_TIMEOUT(page.backend()->state(), MvVideoBackend::State::Playing, 10000);
        page.backend()->pause();
        QTRY_COMPARE_WITH_TIMEOUT(page.backend()->state(), MvVideoBackend::State::Paused, 5000);
        page.backend()->seek(900);
        QTest::qWait(250); // Let VLC report the seek before moving its output.
        QTRY_VERIFY_WITH_TIMEOUT(qAbs(page.backend()->position() - 900) <= 250, 3000);
        const qint64 pausedPosition = page.backend()->position();
        page.toggleFullScreen();
        QVERIFY(page.isVideoFullScreen());
        QTRY_COMPARE_WITH_TIMEOUT(page.backend()->state(), MvVideoBackend::State::Paused, 5000);
        QVERIFY(!idleWatch->isActive() && bar->isVisible());
        QTRY_VERIFY2_WITH_TIMEOUT(qAbs(page.backend()->position() - pausedPosition) <= 250,
            qPrintable(QStringLiteral("Entering fullscreen: actual position %1 ms, expected %2 ms (+/- 250 ms)")
                .arg(page.backend()->position()).arg(pausedPosition)), 3000);
        window->close();
        QVERIFY(!page.isVideoFullScreen());
        QCOMPARE(surface->parentWidget(), originalParent.data());
        QCOMPARE(originalLayout->indexOf(surface), originalIndex);
        QTRY_COMPARE_WITH_TIMEOUT(page.backend()->state(), MvVideoBackend::State::Paused, 5000);
        QTRY_VERIFY2_WITH_TIMEOUT(qAbs(page.backend()->position() - pausedPosition) <= 250,
            qPrintable(QStringLiteral("Leaving fullscreen: actual position %1 ms, expected %2 ms (+/- 250 ms)")
                .arg(page.backend()->position()).arg(pausedPosition)), 3000);
        page.backend()->play();
        QTRY_COMPARE_WITH_TIMEOUT(page.backend()->state(), MvVideoBackend::State::Playing, 5000);
        page.hide();
        QTRY_COMPARE_WITH_TIMEOUT(page.backend()->state(), MvVideoBackend::State::Paused, 5000);
        QCOMPARE(errors.count(), 0);
        page.setActive(false);
        QCOMPARE(page.backend()->state(), MvVideoBackend::State::Idle);
        QVERIFY(!page.backend()->hasMedia());
    }

    void localVideoSupportsPauseSeekStopAndReplay()
    {
        if (QGuiApplication::platformName() == QStringLiteral("offscreen")
            || QGuiApplication::platformName() == QStringLiteral("minimal"))
            QSKIP("Video rendering requires a native window platform.");
        QTemporaryDir directory;
        const QString path = writeVideo(directory);
        QVERIFY(!path.isEmpty());
        QWidget video;
        video.setAttribute(Qt::WA_NativeWindow);
        video.resize(320, 180);
        MvVideoBackend backend;
        backend.setVideoOutput(video.winId());
        backend.setMuted(true);
        QSignalSpy errors(&backend, &MvVideoBackend::errorOccurred);
        QSignalSpy ended(&backend, &MvVideoBackend::ended);
        QVERIFY2(backend.open(QUrl::fromLocalFile(path)), qPrintable(backend.errorString()));
        QCOMPARE(backend.state(), MvVideoBackend::State::Stopped);
        backend.play();
        QTRY_COMPARE_WITH_TIMEOUT(backend.state(), MvVideoBackend::State::Playing, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(backend.isSeekable(), 5000);
        QVERIFY(backend.duration() >= 2900);
        backend.pause();
        QTRY_COMPARE_WITH_TIMEOUT(backend.state(), MvVideoBackend::State::Paused, 5000);
        backend.seek(1500);
        QTRY_VERIFY_WITH_TIMEOUT(qAbs(backend.position() - 1500) <= 250, 3000);
        backend.stop();
        QCOMPARE(backend.state(), MvVideoBackend::State::Stopped);
        QCOMPARE(backend.position(), qint64(0));
        QVERIFY(backend.hasMedia());
        for (int replay = 1; replay <= 2; ++replay) {
            backend.play();
            QTRY_COMPARE_WITH_TIMEOUT(backend.state(), MvVideoBackend::State::Playing, 10000);
            QTRY_COMPARE_WITH_TIMEOUT(ended.count(), replay, 10000);
            QCOMPARE(backend.state(), MvVideoBackend::State::Ended);
        }
        QCOMPARE(errors.count(), 0);
        backend.shutdown();
        QCOMPARE(backend.state(), MvVideoBackend::State::Idle);
        QVERIFY(!backend.hasMedia());
        QVERIFY(backend.source().isEmpty());
    }

    void streamsVideoFromLocalHttpServerWithSignedQuery()
    {
        if (QGuiApplication::platformName() == QStringLiteral("offscreen")
            || QGuiApplication::platformName() == QStringLiteral("minimal"))
            QSKIP("Video rendering requires a native window platform.");
        LocalVideoServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        const QByteArray target("/MV%20%E7%A4%BA%E4%BE%8B.avi?token=a%2Bb%2Fc%3D&part=1%202");
        const QUrl source = QUrl::fromEncoded("http://127.0.0.1:"
            + QByteArray::number(server.serverPort()) + target);
        QWidget video;
        video.setAttribute(Qt::WA_NativeWindow);
        video.resize(320, 180);
        MvVideoBackend backend;
        backend.setVideoOutput(video.winId());
        backend.setMuted(true);
        QSignalSpy errors(&backend, &MvVideoBackend::errorOccurred);
        QSignalSpy ended(&backend, &MvVideoBackend::ended);
        QVERIFY2(backend.open(source), qPrintable(backend.errorString()));
        backend.play();
        QTRY_COMPARE_WITH_TIMEOUT(backend.state(), MvVideoBackend::State::Playing, 10000);
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 10000);
        QVERIFY(!server.requestTargets.isEmpty());
        for (const auto& actual : server.requestTargets) QCOMPARE(actual, target);
        QCOMPARE(errors.count(), 0);
        backend.shutdown();
    }
};

QTEST_MAIN(MvPlayerTest)
#include "tst_mvplayer.moc"
