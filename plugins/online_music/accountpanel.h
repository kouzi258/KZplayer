#ifndef ACCOUNTPANEL_H
#define ACCOUNTPANEL_H

#include "interface/AccountSyncTypes.h"

#include <QFrame>

class QCheckBox;
class QDialog;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;

class AccountPanel final : public QFrame
{
    Q_OBJECT

public:
    explicit AccountPanel(QWidget* parent = nullptr);

    void setServerId(const QString& serverId, const QString& name = {});
    void setRegistrationAvailable(bool available);
    void openRegistration();
    void render(const AccountSessionSnapshot& account,
                const UserDataSyncSnapshot& sync);

signals:
    void loginRequested(const QString& serverId,
                        const QString& username,
                        const QString& password,
                        bool remember);
    void logoutRequested();
    void retrySyncRequested();
    void inboxRequested();
    void connectionSettingsRequested();
    void registrationRequested(const QString& serverId, const QString& username,
                               const QString& displayName, const QString& password, bool remember);

private:
    void updateLoginEnabled();
    void submitLogin();
    void updateRegistrationEnabled();
    QString m_serverId;
    bool m_authenticating = false;
    bool m_refreshing = false;
    bool m_signedIn = false;
    bool m_registrationAvailable = false;
    bool m_registrationInFlight = false;
    QDialog* m_registrationDialog = nullptr;
    QLineEdit* m_registrationUsername = nullptr;
    QLineEdit* m_registrationDisplayName = nullptr;
    QLineEdit* m_registrationPassword = nullptr;
    QLineEdit* m_registrationConfirm = nullptr;
    QCheckBox* m_registrationRemember = nullptr;
    QLabel* m_registrationStatus = nullptr;
    QLabel* m_registrationServer = nullptr;
    QPushButton* m_registrationSubmit = nullptr;
    QPushButton* m_connectionButton = nullptr;
    QPushButton* m_registrationButton = nullptr;
    QStackedWidget* m_stack;
    QLabel* m_serverLabel;
    QLabel* m_accountLabel;
    QLabel* m_syncLabel;
    QLabel* m_errorLabel;
    QLineEdit* m_username;
    QLineEdit* m_password;
    QCheckBox* m_remember;
    QPushButton* m_loginButton;
    QPushButton* m_logoutButton;
    QPushButton* m_retryButton;
    QPushButton* m_inboxButton;
    QPushButton* m_cancelButton;
};

#endif // ACCOUNTPANEL_H
