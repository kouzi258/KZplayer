#pragma once

#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <memory>

class LanConnectionService;
class AccountSessionRuntime;
class QSettings;
class MobileLibrary;
class MobilePlayer;

// UI projections only: credentials never cross the QML boundary.
class MobileSession final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList servers READ servers NOTIFY changed)
    Q_PROPERTY(QString selectedServerId READ selectedServerId NOTIFY changed)
    Q_PROPERTY(QVariantMap connection READ connection NOTIFY changed)
    Q_PROPERTY(QVariantMap account READ account NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool persistentCredentials READ persistentCredentials CONSTANT)
    Q_PROPERTY(bool dark READ dark WRITE setDark NOTIFY themeChanged)
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY themeChanged)
    Q_PROPERTY(QObject* library READ library CONSTANT)
    Q_PROPERTY(QObject* player READ player CONSTANT)
    Q_PROPERTY(bool reduceMotion READ reduceMotion WRITE setReduceMotion NOTIFY themeChanged)
public:
    explicit MobileSession(const QString& dataRoot, QObject* parent = nullptr);
    ~MobileSession() override;
    QVariantList servers() const;
    QString selectedServerId() const { return m_selectedId; }
    QVariantMap connection() const;
    QVariantMap account() const;
    QString message() const { return m_message; }
    bool persistentCredentials() const { return m_persistentCredentials; }
    bool dark() const;
    void setDark(bool value);
    QVariantMap colors() const;
    QObject* library() const;
    QObject* player() const;
    Q_INVOKABLE void playTrack(const QString& id, bool append = false);
    Q_INVOKABLE void playVisible();
    bool reduceMotion() const;
    void setReduceMotion(bool value);

    Q_INVOKABLE void addServer(const QString& address);
    Q_INVOKABLE void selectServer(const QString& serverId);
    Q_INVOKABLE void connectSelected();
    Q_INVOKABLE void pairSelected(const QString& code, bool fingerprintAccepted);
    Q_INVOKABLE void forgetSelected();
    Q_INVOKABLE void login(const QString& username, const QString& password, bool remember);
    Q_INVOKABLE void registerAccount(const QString& username, const QString& displayName,
                                     const QString& password, const QString& confirmation, bool remember);
    Q_INVOKABLE void logout();
    Q_INVOKABLE void retrySession();
signals:
    void changed();
    void themeChanged();
private:
    void refresh();
    bool mayChangeServer();
    void setMessage(const QString& value);
    std::unique_ptr<LanConnectionService> m_connections;
    std::unique_ptr<AccountSessionRuntime> m_accounts;
    std::unique_ptr<MobileLibrary> m_library;
    std::unique_ptr<MobilePlayer> m_player;
    QString m_playbackUserId;
    QSettings* m_settings = nullptr;
    QString m_selectedId;
    QString m_selectedAddress;
    QString m_message;
    bool m_persistentCredentials = false;
};
