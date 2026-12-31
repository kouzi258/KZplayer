#ifndef LANLIBRARYPAGE_H
#define LANLIBRARYPAGE_H

#include "interface/ILanLibraryService.h"
#include "lanlibrarymodel.h"

#include <QWidget>
#include <QSet>

class RemoteCatalog;
class CatalogScene;
class QPushButton;
class QBoxLayout;

namespace Ui
{
class LanLibraryPage;
}

class LanLibraryPage final : public QWidget
{
    Q_OBJECT

public:
    explicit LanLibraryPage(
        ILanLibraryService* service,
        QWidget* parent = nullptr);
    ~LanLibraryPage() override;
    void setAcceptingRequests(bool accepting);
    void setRegistrationAvailable(bool available);
    QString activeServerId() const;
    void setMvAssets(const QSet<QString>& assets);

signals:
    void accountRegistrationRequested(const QString& serverId);
    void accountLoginRequested(const QString& serverId);
    void accountServerChanged();
    void mvRequested(const QString& assetId);
    void playRequested(const QList<HostMediaTrack>& tracks,
                       int startIndex);
    void downloadRequested(const HostMediaTrack& track);
    void favoriteRequested(const HostMediaTrack& track,
                           bool favorite);

private:
    bool acceptsCommands() const;
protected:
    void resizeEvent(QResizeEvent* event) override;
private:
    void render(const LanLibrarySnapshot& snapshot);
    void rebuildServers();
    void rebuildTracks();
    void renderActiveServer();
    void updatePairButton();
    void selectServerRow(int row);
    QList<HostMediaTrack> visibleMedia() const;

    Ui::LanLibraryPage* ui;
    ILanLibraryService* m_service;
    LanLibraryModel m_model;
    bool m_acceptingRequests = true;
    QMetaObject::Connection m_observation;
    QWidget* m_accountPanel = nullptr;
    bool m_registrationAvailable = false;
    CatalogScene* m_scene = nullptr;
    QPushButton* m_certificate = nullptr;
    QBoxLayout* m_tools = nullptr;
    RemoteCatalog* m_catalog = nullptr;
    QString m_pairingServer;
    QString m_pairingFingerprint;
    int m_railTarget = 0;
};

#endif // LANLIBRARYPAGE_H
