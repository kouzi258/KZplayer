#ifndef ACCOUNTPANEL_H
#define ACCOUNTPANEL_H

#include "interface/AccountSyncTypes.h"

#include <QWidget>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;

class AccountPanel final : public QWidget
{
    Q_OBJECT

public:
    explicit AccountPanel(QWidget* parent = nullptr);

    void setServerId(const QString& serverId);
    void render(const AccountSessionSnapshot& account,
                const UserDataSyncSnapshot& sync);

signals:
    void loginRequested(const QString& serverId,
                        const QString& username,
                        const QString& password,
                        bool remember);
    void logoutRequested();
    void retrySyncRequested();

private:
    QString m_serverId;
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
};

#endif // ACCOUNTPANEL_H
