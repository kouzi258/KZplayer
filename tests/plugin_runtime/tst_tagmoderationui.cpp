#include "plugins/admin/adminpage.h"
#include "plugins/upload/uploadmodulepage.h"

#include <QComboBox>
#include <QFile>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QtTest>

class TagModerationUiTest final : public QObject
{
    Q_OBJECT

private slots:
    void uploadPageSubmitsAgainstCompletedUpload()
    {
        UploadModulePage page;
        MusicUploadSnapshot upload;
        upload.taskId = QStringLiteral("task-1");
        upload.localPath = QStringLiteral("C:/Music/track.mp3");
        upload.uploadId = QStringLiteral("upl-1");
        upload.state = QStringLiteral("pending_review");
        page.renderTasks({upload});
        auto* title = page.findChild<QLineEdit*>(QStringLiteral("uploadTagProposalTitle"));
        auto* submit = page.findChild<QPushButton*>(QStringLiteral("uploadTagSubmitButton"));
        QVERIFY(title);
        QVERIFY(submit);
        QString submittedUpload;
        QString submittedTitle;
        MusicTagProminence submittedProminence = MusicTagProminence::Primary;
        connect(&page, &UploadModulePage::tagProposalRequested, &page,
                [&](const QString& uploadId, const QString& value,
                    MusicTagProminence prominence) {
            submittedUpload = uploadId;
            submittedTitle = value;
            submittedProminence = prominence;
        });
        title->setText(QStringLiteral("Jazz"));
        submit->click();
        QCOMPARE(submittedUpload, QStringLiteral("upl-1"));
        QCOMPARE(submittedTitle, QStringLiteral("Jazz"));
        QCOMPARE(submittedProminence, MusicTagProminence::Secondary);
    }

    void adminPageRequiresRoleAndServerCapability()
    {
        AdminPage page;
        ServerAdministrationSnapshot administration;
        administration.statusKnown = true;
        administration.initialized = true;
        administration.authorized = true;
        administration.capabilities = {QStringLiteral("upload-review"),
                                       QStringLiteral("tag-admin")};
        administration.uploads.append({QStringLiteral("upl-1"),
            QStringLiteral("alice"), QStringLiteral("track.mp3"), 10,
            QStringLiteral("now"), QStringLiteral("pending_review"), {}});
        page.render(administration);

        MusicTagServiceSnapshot tags;
        tags.canModerate = true;
        tags.pendingProposals.append({QStringLiteral("p-1"),
            QStringLiteral("upl-1"), {}, QStringLiteral("account-a"),
            QStringLiteral("Jazz"), MusicTagProminence::Primary});
        page.renderTags(tags, true);
        QVERIFY(page.tagReviewControlsVisible());
        auto* uploads = page.findChild<QTableWidget*>(QStringLiteral("adminUploadTable"));
        QCOMPARE(uploads->item(0, 5)->text(), QStringLiteral("待审 1"));

        auto* proposals = page.findChild<QTableWidget*>(QStringLiteral("adminTagProposalTable"));
        auto* accept = page.findChild<QPushButton*>(QStringLiteral("adminTagAcceptButton"));
        QVERIFY(proposals);
        QVERIFY(accept);
        proposals->setCurrentCell(0, 0);
        QString reviewed;
        connect(&page, &AdminPage::tagReviewRequested, &page,
                [&](const QString& proposalId, const MusicTagReviewDecision&) {
            reviewed = proposalId;
        });
        accept->click();
        QCOMPARE(reviewed, QStringLiteral("p-1"));

        page.renderTags(tags, false);
        QVERIFY(!page.tagReviewControlsVisible());
    }

    void pluginSourcesDoNotOwnTransportOrStorage()
    {
        const QStringList files{
            QStringLiteral(QTMUSIC_SOURCE_DIR "/plugins/upload/uploadplugin.cpp"),
            QStringLiteral(QTMUSIC_SOURCE_DIR "/plugins/upload/uploadmodulepage.cpp"),
            QStringLiteral(QTMUSIC_SOURCE_DIR "/plugins/admin/adminplugin.cpp"),
            QStringLiteral(QTMUSIC_SOURCE_DIR "/plugins/admin/adminpage.cpp")};
        for (const QString& path : files)
        {
            QFile file(path);
            QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(path));
            const QByteArray source = file.readAll();
            QVERIFY(!source.contains("Authorization"));
            QVERIFY(!source.contains("Bearer"));
            QVERIFY(!source.contains("QNetworkAccessManager"));
            QVERIFY(!source.contains("QSql"));
        }
    }
};

QTEST_MAIN(TagModerationUiTest)
#include "tst_tagmoderationui.moc"
