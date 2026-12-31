#pragma once
#include "petclipplayer.h"
#include <QAbstractButton>
#include <QElapsedTimer>
#include <QTimer>
#include <QVariantAnimation>

class DesktopPetWindow;
class StickerPopup;

// A click in the player has exactly one target. Mirror the real pet if visible,
// otherwise play locally without opening a window or subscribing to audio.
class PetPreview final : public QAbstractButton
{
    Q_OBJECT
public:
    explicit PetPreview(DesktopPetWindow* pet, QWidget* parent);
    void setRunning(bool running);
    void setInViewport(bool inViewport);
    void setSong(bool dancing, const QString& danceFile);
    void perform(DesktopPet::Action action, bool bottomPeek = false);
    void sendSticker(DesktopPet::Sticker sticker);
    void touch();
    DesktopPet::Action currentAction() const;

signals:
    void interactionStarted();
    void actionChanged(DesktopPet::Action action);

protected:
    void paintEvent(QPaintEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void refresh();
    void stopPreview();
    void rest();
    void frameReady();
    void syncTurn();
    void showMood(DesktopPet::Sticker sticker);
    void positionBubble(DesktopPet::Sticker* sticker = nullptr);
    QPointer<DesktopPetWindow> m_pet;
    DesktopPet::PetClipPlayer m_preview{this};
    StickerPopup* m_bubble;
    QPixmap m_idle;
    QPixmap m_last;
    QTimer m_return;
    QTimer m_greeting;
    QVariantAnimation m_hover{this};
    QElapsedTimer m_clock;
    qreal m_angle = 0;
    bool m_inside = false;
    QString m_danceFile;
    DesktopPet::Action m_displayed = DesktopPet::Action::Idle;
    bool m_running = false;
    bool m_inViewport = true;
    bool m_dancing = false;
    bool m_live = false;
    bool m_mirror = false;
    bool m_requested = false;
    bool m_motion = true;
};
