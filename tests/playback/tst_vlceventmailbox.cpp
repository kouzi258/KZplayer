#include "vlceventmailbox.h"

#include <QTest>

class VlcEventMailboxTest : public QObject
{
    Q_OBJECT

private slots:
    void coalescesLatestValues();
    void preservesTerminalMarkers();
    void schedulesOneDrainPerBurst();
    void rejectsWritesWhenInactive();
    void activationClearsPreviousGeneration();
    void copiesAndCoalescesAudioDeviceId();
    void cacheProgressPreservesTransportAcrossDrains();
};

void VlcEventMailboxTest::coalescesLatestValues()
{
    VlcEventMailbox mailbox;
    mailbox.activate(17, 23);

    QVERIFY(mailbox.recordPosition(100));
    QVERIFY(mailbox.recordPosition(240));
    QVERIFY(mailbox.recordDuration(8000));
    QVERIFY(mailbox.recordBuffering(14));
    QVERIFY(mailbox.recordBuffering(61));

    const VlcEventSnapshot snapshot =
        mailbox.takeSnapshot();
    QCOMPARE(snapshot.sessionId, quint64(17));
    QCOMPARE(snapshot.generation, quint64(23));
    QVERIFY(snapshot.has(VlcPositionPending));
    QVERIFY(snapshot.has(VlcDurationPending));
    QVERIFY(snapshot.has(VlcBufferingPending));
    QCOMPARE(snapshot.positionMs, qint64(240));
    QCOMPARE(snapshot.durationMs, qint64(8000));
    QCOMPARE(snapshot.bufferingPercent, 61);
}

void VlcEventMailboxTest::cacheProgressPreservesTransportAcrossDrains()
{
    VlcEventMailbox mailbox;
    mailbox.activate(17, 23);
    for (const auto transport : {VlcEventState::Playing, VlcEventState::Paused,
                                 VlcEventState::Stopped})
    {
        QVERIFY(mailbox.recordState(transport));
        mailbox.takeSnapshot();
        for (int progress : {0, 25, 100})
        {
            QVERIFY(mailbox.recordBuffering(progress));
            const auto snapshot = mailbox.takeSnapshot();
            QVERIFY(snapshot.has(VlcBufferingPending));
            QVERIFY(!snapshot.has(VlcStatePending));
            QCOMPARE(snapshot.state, transport);
            QCOMPARE(snapshot.bufferingPercent, progress);
        }
    }
}

void VlcEventMailboxTest::preservesTerminalMarkers()
{
    VlcEventMailbox mailbox;
    mailbox.activate(4, 9);

    QVERIFY(mailbox.recordState(VlcEventState::Opening));
    QVERIFY(mailbox.recordState(VlcEventState::Playing));
    QVERIFY(mailbox.recordEnd());
    QVERIFY(mailbox.recordError());

    const VlcEventSnapshot snapshot =
        mailbox.takeSnapshot();
    QVERIFY(snapshot.has(VlcStatePending));
    QVERIFY(snapshot.has(VlcEndPending));
    QVERIFY(snapshot.has(VlcErrorPending));
    QCOMPARE(static_cast<int>(snapshot.state),
             static_cast<int>(VlcEventState::Playing));
}

void VlcEventMailboxTest::schedulesOneDrainPerBurst()
{
    VlcEventMailbox mailbox;
    mailbox.activate(8, 12);

    QVERIFY(mailbox.recordPosition(10));
    QVERIFY(mailbox.requestDrain());
    QVERIFY(!mailbox.requestDrain());

    const VlcEventSnapshot first =
        mailbox.takeSnapshot();
    QVERIFY(first.has(VlcPositionPending));

    QVERIFY(mailbox.recordDuration(90));
    QVERIFY(mailbox.completeDrain());
    QVERIFY(!mailbox.requestDrain());

    const VlcEventSnapshot second =
        mailbox.takeSnapshot();
    QVERIFY(second.has(VlcDurationPending));
    QVERIFY(!mailbox.completeDrain());
}

void VlcEventMailboxTest::rejectsWritesWhenInactive()
{
    VlcEventMailbox mailbox;

    QVERIFY(!mailbox.recordPosition(100));
    QVERIFY(!mailbox.recordEnd());
    QVERIFY(!mailbox.requestDrain());

    mailbox.activate(1, 1);
    mailbox.deactivate();
    QVERIFY(!mailbox.recordState(VlcEventState::Playing));
    QVERIFY(!mailbox.recordError());
    QCOMPARE(mailbox.takeSnapshot().pendingMask,
             quint32(VlcNoPendingEvent));
}

void VlcEventMailboxTest::activationClearsPreviousGeneration()
{
    VlcEventMailbox mailbox;
    mailbox.activate(5, 10);
    QVERIFY(mailbox.recordPosition(100));
    QVERIFY(mailbox.requestDrain());

    mailbox.activate(6, 11);
    const VlcEventSnapshot snapshot =
        mailbox.takeSnapshot();
    QCOMPARE(snapshot.sessionId, quint64(6));
    QCOMPARE(snapshot.generation, quint64(11));
    QCOMPARE(snapshot.pendingMask,
             quint32(VlcNoPendingEvent));
    QVERIFY(mailbox.recordPosition(200));
    QVERIFY(mailbox.requestDrain());
}

void VlcEventMailboxTest::copiesAndCoalescesAudioDeviceId()
{
    VlcEventMailbox mailbox;
    mailbox.activate(7, 13);

    QByteArray first("speaker-1");
    QVERIFY(mailbox.recordAudioDevice(first.constData()));
    first.fill('x');
    const QByteArray second = QStringLiteral("蓝牙耳机")
                                  .toUtf8();
    QVERIFY(mailbox.recordAudioDevice(second.constData()));

    const VlcEventSnapshot snapshot = mailbox.takeSnapshot();
    QVERIFY(snapshot.has(VlcAudioDevicePending));
    QCOMPARE(snapshot.audioDeviceId,
             QStringLiteral("蓝牙耳机"));
}

QTEST_APPLESS_MAIN(VlcEventMailboxTest)

#include "tst_vlceventmailbox.moc"
