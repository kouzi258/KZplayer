#ifndef QTMUSICSHELL_H
#define QTMUSICSHELL_H

#include "btform.h"
#include "commonpage.h"
#include "musicslider.h"
#include "recbox.h"
#include "themediconbutton.h"
#include "interface/AccountSyncTypes.h"

#include <QLabel>
#include <QLineEdit>
#include <QObject>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWidget>

#include <memory>

namespace Ui
{
class QtMusic;
}

class QtMusicShell final : public QObject
{
    Q_OBJECT

public:
    explicit QtMusicShell(QObject* parent = nullptr);
    ~QtMusicShell() override;

    void setupUi(QWidget* host);
    QWidget* rootWidget() const;

    BtForm* like = nullptr;
    CommonPage* likePage = nullptr;
    QLineEdit* lineEdit = nullptr;
    ThemedIconButton* mailbox = nullptr;
    QPushButton* accountButton = nullptr;
    QLabel* mailboxUnreadBadge = nullptr;
    BtForm* local = nullptr;
    CommonPage* localPage = nullptr;
    QPushButton* lrcWord = nullptr;
    QWidget* myMusicPluginHost = nullptr;
    QVBoxLayout* myMusicPluginLayout = nullptr;
    QWidget* onlineMusicPluginHost = nullptr;
    QVBoxLayout* onlineMusicPluginLayout = nullptr;
    QPushButton* max = nullptr;
    BtForm* music = nullptr;
    QLabel* musicCover = nullptr;
    QLabel* musicName = nullptr;
    QLabel* musicSinger = nullptr;
    ThemedIconButton* play = nullptr;
    ThemedIconButton* pluginSettings = nullptr;
    ThemedIconButton* playMode = nullptr;
    ThemedIconButton* playDown = nullptr;
    ThemedIconButton* playUp = nullptr;
    MusicSlider* progressBar = nullptr;
    BtForm* radio = nullptr;
    QWidget* radioPage = nullptr;
    BtForm* rec = nullptr;
    QWidget* recPage = nullptr;
    BtForm* recent = nullptr;
    CommonPage* recentPage = nullptr;
    RecBox* recMusicBox = nullptr;
    QWidget* settingBox = nullptr;
    ThemedIconButton* skin = nullptr;
    QStackedWidget* stackedWidget = nullptr;
    RecBox* supplyMuscBox = nullptr;
    QLabel* currentTime = nullptr;
    QLabel* totalTime = nullptr;
    ThemedIconButton* volume = nullptr;

    void setUnreadInboxCount(int count);
    int unreadInboxCount() const;
    void setAccountSnapshot(const AccountSessionSnapshot& account);

private:
    QWidget* m_host = nullptr;
    std::unique_ptr<Ui::QtMusic> m_generatedUi;
    int m_unreadInboxCount = 0;
};

#endif // QTMUSICSHELL_H
