#ifndef USERSESSIONSERVICE_H
#define USERSESSIONSERVICE_H

#include "interface/IUserSessionService.h"

#include <QObject>

class AuthSession;

class UserSessionService final : public QObject, public IUserSessionService
{
public:
    explicit UserSessionService(const AuthSession* session,
                                QObject* parent = nullptr);

    bool isLoggedIn() const override;
    QString userId() const override;
    QString username() const override;
    QString token() const override;

private:
    const AuthSession* m_session;
};

#endif // USERSESSIONSERVICE_H
