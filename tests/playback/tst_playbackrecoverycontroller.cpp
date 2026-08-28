#include "playbackrecoverycontroller.h"

#include <QSignalSpy>
#include <QTest>

namespace
{
PlaybackRecoveryRequest httpFailure(
    quint64 sessionId = 1,
    quint64 queueRevision = 7,
    int queueIndex = 2,
    const QString& mediaId = QStringLiteral("media-17"))
{
    PlaybackRecoveryRequest request;
    request.failureCode =
        PlaybackRecoveryFailureCode::Network;
    request.sourceKind = MediaSourceKind::Http;
    request.sourceUrl =
        QUrl(QStringLiteral("https://music.test/stream/17"));
    request.playbackSessionId = sessionId;
    request.queueRevision = queueRevision;
    request.queueIndex = queueIndex;
    request.mediaId = mediaId;
    request.resumePositionMs = 10000;
    request.recoverable = true;
    request.playbackRequested = true;
    return request;
}
}

class PlaybackRecoveryControllerTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void acceptsOnlyEligibleHttpFailures();
    void followsBoundedAttemptOrder();
    void coalescesDuplicateFailureWhileWaiting();
    void cancellationInvalidatesPendingRetry();
    void successClearsActiveCycle();
    void identityChangeStartsFreshCycle();
};

void PlaybackRecoveryControllerTest::initTestCase()
{
    qRegisterMetaType<PlaybackRecoveryTicket>();
    qRegisterMetaType<PlaybackRecoverySnapshot>();
}

void PlaybackRecoveryControllerTest::
    acceptsOnlyEligibleHttpFailures()
{
    PlaybackRecoveryRequest request = httpFailure();
    QVERIFY(PlaybackRecoveryController::isEligible(request));

    request.sourceKind = MediaSourceKind::Local;
    QVERIFY(!PlaybackRecoveryController::isEligible(request));
    request = httpFailure();
    request.failureCode =
        PlaybackRecoveryFailureCode::Authentication;
    QVERIFY(!PlaybackRecoveryController::isEligible(request));
    request = httpFailure();
    request.recoverable = false;
    QVERIFY(!PlaybackRecoveryController::isEligible(request));
    request = httpFailure();
    request.playbackRequested = false;
    QVERIFY(!PlaybackRecoveryController::isEligible(request));
}

void PlaybackRecoveryControllerTest::followsBoundedAttemptOrder()
{
    PlaybackRecoveryPolicy policy;
    policy.retryDelaysMs = {0, 0, 0};
    policy.resumeGuardMs = 1500;
    PlaybackRecoveryController controller(policy);
    QSignalSpy retrySpy(
        &controller,
        &PlaybackRecoveryController::retryReady);
    QSignalSpy exhaustedSpy(
        &controller,
        &PlaybackRecoveryController::recoveryExhausted);

    QCOMPARE(static_cast<int>(
                 controller.considerFailure(httpFailure(1))),
             static_cast<int>(PlaybackRecoveryDecision::Waiting));
    QTRY_COMPARE(retrySpy.count(), 1);
    PlaybackRecoveryTicket ticket =
        retrySpy.at(0).at(0).value<PlaybackRecoveryTicket>();
    QCOMPARE(ticket.attempt, 1);
    QCOMPARE(ticket.maxAttempts, 3);
    QCOMPARE(ticket.resumePositionMs, qint64(8500));

    QCOMPARE(static_cast<int>(
                 controller.considerFailure(httpFailure(2))),
             static_cast<int>(PlaybackRecoveryDecision::Waiting));
    QTRY_COMPARE(retrySpy.count(), 2);
    ticket = retrySpy.at(1).at(0)
                 .value<PlaybackRecoveryTicket>();
    QCOMPARE(ticket.attempt, 2);
    QCOMPARE(ticket.resumePositionMs, qint64(8500));

    QCOMPARE(static_cast<int>(
                 controller.considerFailure(httpFailure(3))),
             static_cast<int>(PlaybackRecoveryDecision::Waiting));
    QTRY_COMPARE(retrySpy.count(), 3);
    ticket = retrySpy.at(2).at(0)
                 .value<PlaybackRecoveryTicket>();
    QCOMPARE(ticket.attempt, 3);

    QCOMPARE(static_cast<int>(
                 controller.considerFailure(httpFailure(4))),
             static_cast<int>(PlaybackRecoveryDecision::Exhausted));
    QCOMPARE(exhaustedSpy.count(), 1);
    QVERIFY(!controller.snapshot().active);
}

void PlaybackRecoveryControllerTest::
    coalescesDuplicateFailureWhileWaiting()
{
    PlaybackRecoveryPolicy policy;
    policy.retryDelaysMs = {60000, 60000, 60000};
    PlaybackRecoveryController controller(policy);

    QCOMPARE(static_cast<int>(
                 controller.considerFailure(httpFailure(5))),
             static_cast<int>(PlaybackRecoveryDecision::Waiting));
    QCOMPARE(static_cast<int>(
                 controller.considerFailure(httpFailure(5))),
             static_cast<int>(PlaybackRecoveryDecision::Duplicate));
    QCOMPARE(controller.snapshot().attempt, 1);
    controller.cancel();
}

void PlaybackRecoveryControllerTest::
    cancellationInvalidatesPendingRetry()
{
    PlaybackRecoveryPolicy policy;
    policy.retryDelaysMs = {60000};
    PlaybackRecoveryController controller(policy);
    QSignalSpy retrySpy(
        &controller,
        &PlaybackRecoveryController::retryReady);

    QCOMPARE(static_cast<int>(
                 controller.considerFailure(httpFailure())),
             static_cast<int>(PlaybackRecoveryDecision::Waiting));
    controller.cancel();
    QVERIFY(!controller.snapshot().active);
    QCOMPARE(retrySpy.count(), 0);
}

void PlaybackRecoveryControllerTest::successClearsActiveCycle()
{
    PlaybackRecoveryPolicy policy;
    policy.retryDelaysMs = {0};
    PlaybackRecoveryController controller(policy);
    QSignalSpy retrySpy(
        &controller,
        &PlaybackRecoveryController::retryReady);

    controller.considerFailure(httpFailure());
    QTRY_COMPARE(retrySpy.count(), 1);
    const PlaybackRecoveryTicket ticket =
        retrySpy.at(0).at(0).value<PlaybackRecoveryTicket>();
    controller.markSucceeded(ticket.recoveryId);
    QVERIFY(!controller.snapshot().active);
    QVERIFY(!controller.currentTicket().isValid());
}

void PlaybackRecoveryControllerTest::
    identityChangeStartsFreshCycle()
{
    PlaybackRecoveryPolicy policy;
    policy.retryDelaysMs = {60000};
    PlaybackRecoveryController controller(policy);

    controller.considerFailure(httpFailure(1, 3, 0,
                                           QStringLiteral("a")));
    const quint64 firstId =
        controller.currentTicket().recoveryId;
    controller.considerFailure(httpFailure(2, 4, 1,
                                           QStringLiteral("b")));
    const PlaybackRecoveryTicket replacement =
        controller.currentTicket();
    QVERIFY(replacement.recoveryId != firstId);
    QCOMPARE(replacement.queueRevision, quint64(4));
    QCOMPARE(replacement.queueIndex, 1);
    QCOMPARE(replacement.mediaId, QStringLiteral("b"));
    QCOMPARE(replacement.attempt, 1);
    controller.cancel();
}

QTEST_GUILESS_MAIN(PlaybackRecoveryControllerTest)

#include "tst_playbackrecoverycontroller.moc"
