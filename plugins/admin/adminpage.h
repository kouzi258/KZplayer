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

signals:
    void statusRequested(const QString& serverId);
    void initializeOwnerRequested(const QString& serverId,
                                  const QString& code,
                                  const QString& username,
                                  const QString& password);
    void usersRequested();
    void devicesRequested();
    void revokeDeviceRequested(const QString& deviceId);

private:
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
    QTableWidget* m_users = nullptr;
    QTableWidget* m_devices = nullptr;
};

#endif // ADMINPAGE_H
