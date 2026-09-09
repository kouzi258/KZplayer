#ifndef ADMINPAGE_H
#define ADMINPAGE_H

#include "interface/IServerAdministrationService.h"

#include <QWidget>

class QGroupBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

class AdminPage final : public QWidget
{
    Q_OBJECT

public:
    explicit AdminPage(QWidget* parent = nullptr);
    void render(const ServerAdministrationSnapshot& snapshot);
    bool managementControlsVisible() const;
    bool reviewControlsVisible() const;
    bool requestRejectForCurrent(const QString& reason);

signals:
    void statusRequested(const QString& serverId);
    void initializeOwnerRequested(const QString& serverId,
                                  const QString& code,
                                  const QString& username,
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

private:
    QString selectedUploadId() const;
    QString selectedUploadState() const;
    void updateUploadActions(bool busy);

    QLineEdit* m_serverId = nullptr;
    QLabel* m_status = nullptr;
    QGroupBox* m_bootstrapGroup = nullptr;
    QLineEdit* m_code = nullptr;
    QLineEdit* m_username = nullptr;
    QLineEdit* m_password = nullptr;
    QGroupBox* m_managementGroup = nullptr;
    QPushButton* m_usersButton = nullptr;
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
    bool m_uploadReviewAvailable = false;
    bool m_busy = false;
};

#endif // ADMINPAGE_H
