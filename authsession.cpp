#include "authsession.h"

#include <QSettings>

namespace
{
inline const QString SettingsOrganization = QStringLiteral("QtMusic");
inline const QString SettingsApplication = QStringLiteral("QtMusic");
inline const QString TokenKey = QStringLiteral("auth/token");
inline const QString UserIdKey = QStringLiteral("auth/user_id");
inline const QString NicknameKey = QStringLiteral("auth/nickname");
inline const QString UsernameKey = QStringLiteral("auth/username");
}

AuthSession::AuthSession()
{
}

void AuthSession::loadRemembered()
{
    m_token = storedValue(TokenKey);
    m_userId = storedValue(UserIdKey);
    m_username = storedValue(UsernameKey);
    if (m_username.isEmpty())
    {
        m_username = storedValue(NicknameKey);
    }
}

void AuthSession::applyLogin(const QString& token,
                             const QString& userId,
                             const QString& nickname,
                             const QString& username,
                             bool remember)
{
    m_token = token.trimmed();
    m_userId = userId.trimmed();
    m_username = displayName(username, userId, nickname);

    if (!remember)
    {
        forgetRemembered();
        return;
    }

    QSettings settings(SettingsOrganization, SettingsApplication);
    settings.setValue(TokenKey, m_token);
    settings.setValue(UserIdKey, m_userId);
    settings.setValue(NicknameKey, nickname.trimmed());
    settings.setValue(UsernameKey, m_username);
}

void AuthSession::forgetRemembered()
{
    QSettings settings(SettingsOrganization, SettingsApplication);
    settings.remove(TokenKey);
    settings.remove(UserIdKey);
    settings.remove(NicknameKey);
    settings.remove(UsernameKey);
}

void AuthSession::clearCurrent()
{
    m_token.clear();
    m_userId.clear();
    m_username.clear();
}

bool AuthSession::isLoggedIn() const
{
    return !m_token.trimmed().isEmpty();
}

QString AuthSession::token() const
{
    return m_token.trimmed();
}

QString AuthSession::userId() const
{
    return m_userId.trimmed();
}

QString AuthSession::username() const
{
    return m_username.trimmed();
}

QString AuthSession::currentLoginName() const
{
    if (!username().isEmpty())
    {
        return username();
    }

    const QString storedUsername = storedValue(UsernameKey);
    if (!storedUsername.isEmpty())
    {
        return storedUsername;
    }

    return storedValue(NicknameKey);
}

QString AuthSession::storedValue(const QString& key) const
{
    QSettings settings(SettingsOrganization, SettingsApplication);
    return settings.value(key).toString().trimmed();
}

QString AuthSession::displayName(const QString& username,
                                 const QString& userId,
                                 const QString& nickname)
{
    const QString trimmedUsername = username.trimmed();
    if (!trimmedUsername.isEmpty())
    {
        return trimmedUsername;
    }

    const QString trimmedUserId = userId.trimmed();
    if (!trimmedUserId.isEmpty())
    {
        return trimmedUserId;
    }

    return nickname.trimmed();
}
