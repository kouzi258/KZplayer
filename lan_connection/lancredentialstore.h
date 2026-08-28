#ifndef LANCREDENTIALSTORE_H
#define LANCREDENTIALSTORE_H

#include "lanconnectiontypes.h"

#include <QHash>
#include <QString>

#include <optional>

class ILanCredentialStore
{
public:
    virtual ~ILanCredentialStore() = default;
    virtual bool save(const LanServerCredential& credential,
                      QString* errorMessage = nullptr) = 0;
    virtual std::optional<LanServerCredential> load(
        const QString& serverId,
        QString* errorMessage = nullptr) const = 0;
    virtual QList<LanServerCredential> loadAll(
        QString* errorMessage = nullptr) const = 0;
    virtual bool remove(const QString& serverId,
                        QString* errorMessage = nullptr) = 0;
    virtual bool persistenceAvailable() const = 0;
};

class EphemeralLanCredentialStore final
    : public ILanCredentialStore
{
public:
    bool save(const LanServerCredential& credential,
              QString* errorMessage = nullptr) override;
    std::optional<LanServerCredential> load(
        const QString& serverId,
        QString* errorMessage = nullptr) const override;
    QList<LanServerCredential> loadAll(
        QString* errorMessage = nullptr) const override;
    bool remove(const QString& serverId,
                QString* errorMessage = nullptr) override;
    bool persistenceAvailable() const override;

private:
    QHash<QString, LanServerCredential> m_credentials;
};

class DpapiLanCredentialStore final
    : public ILanCredentialStore
{
public:
    explicit DpapiLanCredentialStore(const QString& directory);

    bool save(const LanServerCredential& credential,
              QString* errorMessage = nullptr) override;
    std::optional<LanServerCredential> load(
        const QString& serverId,
        QString* errorMessage = nullptr) const override;
    QList<LanServerCredential> loadAll(
        QString* errorMessage = nullptr) const override;
    bool remove(const QString& serverId,
                QString* errorMessage = nullptr) override;
    bool persistenceAvailable() const override;

private:
    QString filePath(const QString& serverId) const;
    std::optional<LanServerCredential> loadFile(
        const QString& path,
        QString* errorMessage) const;

    QString m_directory;
};

#endif // LANCREDENTIALSTORE_H
