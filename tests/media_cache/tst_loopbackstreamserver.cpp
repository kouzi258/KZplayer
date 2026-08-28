#include "media_cache/loopbackstreamserver.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QHostAddress>
#include <QTcpSocket>
#include <QTest>

class LoopbackStreamServerTest : public QObject
{
    Q_OBJECT

private slots:
    void servesTokenizedHeadRange();
    void rejectsUnknownToken();
};

namespace
{
QByteArray request(const QUrl& url,
                   const QByteArray& requestText)
{
    QTcpSocket socket;
    socket.connectToHost(
        QHostAddress::LocalHost,
        static_cast<quint16>(url.port()));
    QElapsedTimer timer;
    timer.start();
    while (socket.state()
               == QAbstractSocket::ConnectingState
           && timer.elapsed() < 1000)
    {
        QCoreApplication::processEvents(
            QEventLoop::AllEvents,
            10);
    }
    if (socket.state()
        != QAbstractSocket::ConnectedState)
    {
        return {};
    }
    socket.write(requestText);
    QByteArray response;
    timer.restart();
    while (socket.state()
               != QAbstractSocket::UnconnectedState
           && timer.elapsed() < 2000)
    {
        QCoreApplication::processEvents(
            QEventLoop::AllEvents,
            10);
        response.append(socket.readAll());
    }
    response.append(socket.readAll());
    return response;
}
}

void LoopbackStreamServerTest::servesTokenizedHeadRange()
{
    LoopbackStreamServer server;
    QVERIFY(server.start());
    const QUrl url = server.createLease(
        1,
        QString(64, QLatin1Char('a')),
        1024,
        512,
        QStringLiteral("audio/mpeg"),
        QDateTime::currentMSecsSinceEpoch() + 60000);
    QVERIFY(url.isValid());

    const QByteArray response = request(
        url,
        QByteArrayLiteral("HEAD ")
            + url.path(QUrl::FullyEncoded).toLatin1()
            + QByteArrayLiteral(
                " HTTP/1.1\r\n"
                "Host: 127.0.0.1\r\n"
                "Range: bytes=100-199\r\n\r\n"));
    QVERIFY(response.startsWith(
        QByteArrayLiteral("HTTP/1.1 206")));
    QVERIFY(response.contains(
        QByteArrayLiteral(
            "Content-Range: bytes 100-199/1024")));
    QVERIFY(response.contains(
        QByteArrayLiteral("Content-Length: 100")));
}

void LoopbackStreamServerTest::rejectsUnknownToken()
{
    LoopbackStreamServer server;
    QVERIFY(server.start());
    QUrl url;
    url.setScheme(QStringLiteral("http"));
    url.setHost(QStringLiteral("127.0.0.1"));
    url.setPort(server.port());
    url.setPath(
        QStringLiteral("/unknown/%1")
            .arg(QString(64, QLatin1Char('a'))));

    const QByteArray response = request(
        url,
        QByteArrayLiteral("HEAD ")
            + url.path(QUrl::FullyEncoded).toLatin1()
            + QByteArrayLiteral(
                " HTTP/1.1\r\n"
                "Host: 127.0.0.1\r\n\r\n"));
    QVERIFY(response.startsWith(
        QByteArrayLiteral("HTTP/1.1 404")));
}

QTEST_APPLESS_MAIN(LoopbackStreamServerTest)

#include "tst_loopbackstreamserver.moc"
