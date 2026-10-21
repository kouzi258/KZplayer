#ifndef LANLIBRARYPAGE_H
#define LANLIBRARYPAGE_H

#include "interface/ILanLibraryService.h"
#include "lanlibrarymodel.h"

#include <QWidget>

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

signals:
    void accountRegistrationRequested(const QString& serverId);
    void accountLoginRequested(const QString& serverId);
    void accountServerChanged();
    void playRequested(const QList<HostMediaTrack>& tracks,
                       int startIndex);
    void downloadRequested(const HostMediaTrack& track);
    void favoriteRequested(const HostMediaTrack& track,
                           bool favorite);

private:
    bool acceptsCommands() const;
    void render(const LanLibrarySnapshot& snapshot);
    void rebuildServers();
    void rebuildTracks();
    void renderActiveServer();
    void selectServerRow(int row);
    QList<HostMediaTrack> visibleMedia() const;

    Ui::LanLibraryPage* ui;
    ILanLibraryService* m_service;
    LanLibraryModel m_model;
    bool m_acceptingRequests = true;
    QMetaObject::Connection m_observation;
    QWidget* m_accountPanel = nullptr;
    bool m_registrationAvailable = false;
};

#endif // LANLIBRARYPAGE_H
