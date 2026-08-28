#ifndef AUTHSESSION_H
#define AUTHSESSION_H

#include <QString>

class AuthSession
{
public:
    AuthSession();

    void loadRemembered();
    void applyLogin(const QString& token,
                    const QString& userId,
                    const QString& nickname,
                    const QString& username,
                    bool remember);
    void forgetRemembered();
    void clearCurrent();

    bool isLoggedIn() const;
    QString token() const;
    QString userId() const;
    QString username() const;
    QString currentLoginName() const;

private:
    QString storedValue(const QString& key) const;
    static QString displayName(const QString& username,
                               const QString& userId,
                               const QString& nickname);

private:
    QString m_token;
    QString m_userId;
    QString m_username;
};

#endif // AUTHSESSION_H
