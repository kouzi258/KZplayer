#include "usersessionservice.h"

#include "authsession.h"

UserSessionService::UserSessionService(const AuthSession* session,
                                       QObject* parent)
    : QObject(parent)
    , m_session(session)
{
}

bool UserSessionService::isLoggedIn() const
{
    return m_session && m_session->isLoggedIn();
}

QString UserSessionService::userId() const
{
    return m_session ? m_session->userId() : QString();
}

QString UserSessionService::username() const
{
    return m_session ? m_session->currentLoginName() : QString();
}

QString UserSessionService::token() const
{
    return m_session ? m_session->token() : QString();
}
