#ifndef IUSERSESSIONSERVICE_H
#define IUSERSESSIONSERVICE_H

#include <QString>

class IUserSessionService
{
public:
    virtual ~IUserSessionService() = default;

    virtual bool isLoggedIn() const = 0;
    virtual QString userId() const = 0;
    virtual QString username() const = 0;
    virtual QString token() const = 0;
};

#endif // IUSERSESSIONSERVICE_H
