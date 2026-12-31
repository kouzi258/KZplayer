#ifndef ADMINPAGE_H
#define ADMINPAGE_H

#include "interface/IServerAdministrationService.h"
#include "interface/IMusicTagService.h"

#include <QWidget>

class CatalogScene;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QTabWidget;

class AdminPage final : public QWidget
{
    Q_OBJECT

public:
    explicit AdminPage(QWidget* parent = nullptr);
    void render(const ServerAdministrationSnapshot& snapshot);
    void renderTags(const MusicTagServiceSnapshot& snapshot,
                    bool serverCapabilityAvailable);
    bool managementControlsVisible() const;
    bool reviewControlsVisible() const;
    bool requestRejectForCurrent(const QString& reason);
    bool tagReviewControlsVisible() const;

signals:
    void statusRequested();
    void createUserRequested(const QString& username,
                             const QString& displayName,
                             const QString& password);
    void usersRequested();
    void devicesRequested();
    void revokeDeviceRequested(const QString& deviceId);
    void uploadsRequested();
    void previewUploadRequested(const QString& uploadId);
    void approveUploadRequested(const QString& uploadId,
                                const QString& operationId);
    void rejectUploadRequested(const QString& uploadId,
                               const QString& operationId,
                               const QString& reason);
    void retryUploadRequested(const QString& uploadId,
                              const QString& operationId,
                              const QString& reason);
    void tagProposalsRequested();
    void tagReviewRequested(const QString& proposalId,
                            const MusicTagReviewDecision& decision);

private:
    void updateDeviceAction();
    bool m_canRevoke = false;
    QString m_activeServer;
    CatalogScene* m_scene = nullptr;
    QString selectedUploadId() const;
    QString selectedUploadState() const;
    void updateUploadActions(bool busy);
    void updateCreateUserEnabled();
    QString selectedTagProposalId() const;
    void refreshUploadTagSummaries();

    QLabel* m_serverId = nullptr;
    QLabel* m_status = nullptr;
    QWidget* m_signInHint = nullptr;
    QGroupBox* m_managementGroup = nullptr;
    QTabWidget* m_managementTabs = nullptr;
    QPushButton* m_usersButton = nullptr;
    QLineEdit* m_newUsername = nullptr;
    QLineEdit* m_newDisplayName = nullptr;
    QLineEdit* m_newPassword = nullptr;
    QPushButton* m_createUserButton = nullptr;
    QPushButton* m_devicesButton = nullptr;
    QPushButton* m_revokeDeviceButton = nullptr;
    QGroupBox* m_uploadReviewGroup = nullptr;
    QPushButton* m_uploadRefreshButton = nullptr;
    QPushButton* m_uploadPreviewButton = nullptr;
    QPushButton* m_uploadApproveButton = nullptr;
    QPushButton* m_uploadRejectButton = nullptr;
    QPushButton* m_uploadRetryButton = nullptr;
    QTableWidget* m_uploads = nullptr;
    QTableWidget* m_users = nullptr;
    QTableWidget* m_devices = nullptr;
    QGroupBox* m_tagReviewGroup = nullptr;
    QPushButton* m_tagRefreshButton = nullptr;
    QPushButton* m_tagAcceptButton = nullptr;
    QPushButton* m_tagMergeButton = nullptr;
    QPushButton* m_tagRejectButton = nullptr;
    QTableWidget* m_tagProposals = nullptr;
    MusicTagServiceSnapshot m_tagSnapshot;
    bool m_serverTagCapabilityAvailable = false;
    bool m_uploadReviewAvailable = false;
    bool m_busy = false;
    bool m_canCreateUser = false;
};

#endif // ADMINPAGE_H
