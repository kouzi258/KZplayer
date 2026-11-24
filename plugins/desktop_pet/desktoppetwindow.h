#pragma once
#include "petanimation.h"
#include <QElapsedTimer>
#include <QHash>
#include <QPixmap>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QWidget>

class QMovie;
class QMenu;
class QPainter;
class QScreen;
class StickerPopup;
class PetChatPopup;

class DesktopPetWindow final : public QWidget
{
    Q_OBJECT
public:
    enum class DockEdge { None, Left, Right, Bottom };
    DockEdge dockedEdge() const { return m_dockEdge; }
    void dockToEdge(DockEdge edge);
    void undock();
    explicit DesktopPetWindow(QWidget* parent = nullptr);
    /// Horizontal walking speed while a walk action plays, as a fraction of the
    /// pet size per second. Expressed against the pet rather than in raw pixels
    /// so an enlarged pet keeps a believable pace instead of shuffling.
    static constexpr double kWalkSpeedPerSize = 0.30;
    void setPlayback(quint64 session, bool playing, const QString& title);
    void setAudio(quint64 session, double rms, double bass, double beat, double confidence);
    void setDanceEnabled(bool enabled);
    void setVoiceEnabled(bool enabled);
    bool voiceEnabled() const { return m_voiceEnabled; }
    void setAutoWalkEnabled(bool enabled);
    bool autoWalkEnabled() const { return m_autoWalkEnabled; }
    void setPointerInteractionEnabled(bool enabled);
    bool pointerInteractionEnabled() const { return m_pointerInteractionEnabled; }
    void setPetSize(int size);
    int petSize() const { return m_size; }
    void setAlwaysOnTop(bool enabled);
    bool loadDanceClip(const QString& path, QString* error = nullptr);
    void resetPosition();
    void keepOnScreen();
    void noteUserActivity();
    /// Runs `action` as a one-off reaction: it owns the pet for the action's
    /// tuned duration and then hands back. `seconds` overrides that duration,
    /// which is what a caller needs when the reaction has to outlive something
    /// else it is being observed alongside.
    void perform(DesktopPet::Action action, double seconds = -1.0, bool userInitiated = true, bool replyReaction = false);
    DesktopPet::Action action() const { return m_animation.action(); }
    /// Pops the expression sticker up above the pet. Returns false when the
    /// bundled art for it is missing, in which case nothing is shown and any
    /// sticker already on screen is left alone.
    bool showSticker(DesktopPet::Sticker sticker);
    void hideSticker();
    bool stickerVisible() const;
    /// What the pet is saying right now; empty once the bubble has timed out.
    /// A sticker and a bubble never coexist, so this is empty whenever
    /// `stickerVisible()` is true.
    QString currentMessage() const { return m_messageSeconds > 0 ? m_message : QString(); }
    /// Fills `menu` with the pet's actions, including the expression submenu.
    void buildMenu(QMenu& menu);
    bool animationRunning() const { return m_timer.isActive(); }
    bool audioFresh() const { return m_animation.audioFresh(); }
    /// True once an action with a separate tail clip has stopped playing its
    /// entrance and moved on to the repeated part.
    bool clipInTailLoop() const { return m_clipInLoop; }
    /// True once a one-shot clip has played through and parked on its final
    /// drawing. "Finished and stopped" is not the same state as "was stopped",
    /// and only this tells them apart -- which is what keeps the sync that
    /// restarts a stalled clip from replaying a one-shot forever.
    bool clipSettled() const { return m_clipSettled; }
    bool clipInEntry() const { return !m_clipEntry.isNull(); }
    bool clipReturning() const { return !m_clipReturn.isNull(); }
    /// True while a walking action is actually carrying the window across the
    /// desktop. Goes false at the edge of the screen, where the walk stops.
    bool walking() const { return m_walkDirection != 0; }
    QPixmap currentSprite() const;
    PetChatPopup* chatPopup() const { return m_chat; }
    void setChatCapabilityObject(QObject* capability);

signals:
    void visibilityChanged(bool visible);
    void placementChanged();
    void sizeChanged(int size);
    void danceEnabledChanged(bool enabled);
    void voiceEnabledChanged(bool enabled);
    void autoWalkEnabledChanged(bool enabled);
    void pointerInteractionEnabledChanged(bool enabled);
    void playbackCommand(const QString& command);
    void settingsRequested();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void paintEvent(QPaintEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void closeEvent(QCloseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    void tick();
    /// Brings the walk direction in step with the current action and reports
    /// whether the pet should be walking. Does not move anything, so callers
    /// that change the action outside a tick can keep `walking()` honest.
    bool syncWalkDirection();
    /// Carries the window across the desktop while a walk action is playing, and
    /// stops the walk when there is no desktop left in that direction.
    void advanceWalk(double dt);
    void stopAutonomousWalk();
    void startAutonomousAction(DesktopPet::Action action);
    /// Available geometry of the screen the pet is currently standing on.
    QRect walkArea() const;
    void watchScreen(QScreen* screen);
    void placeDocked();
    void dockAfterDrag();
    void say(const QString& message);
    void syncMovie();
    /// Brings the built-in animated clip for the current action up to date and
    /// releases the clips that are no longer showing.
    void syncClip();
    /// Clip currently being drawn, or nullptr when the action falls back to a
    /// spritesheet. The user's own dance animation outranks the bundled one.
    QMovie* activeClip() const;
    QMovie* createClip(const QString& stem);
    void releaseClips();
    /// Switches from an action's entrance clip to the repeated tail clip.
    void startLoopClip();
    void startEntryClip();
    void finishBodyClip();
    void releaseRecoveryClips();
    QPixmap spriteFor(int frame) const;
    void drawSprite(QPainter& painter, double shearPx, double opacity = 1.0);
    void drawFrame(QPainter& painter, const QPixmap& frame, double shearPx, double opacity);
    QImage followThrough(const QPixmap& frame, double shearPx) const;
    DesktopPet::Animation m_animation;
    DesktopPet::IdleSchedule m_idleSchedule;
    DesktopPet::PointerAttention m_pointerAttention;
    bool m_autonomousGesture = false;
    QPixmap m_transitionFrame;
    double m_transitionRemaining = 0;
    DockEdge m_dockEdge = DockEdge::None;
    QPointer<QScreen> m_dockScreen;
    QPoint m_positionBeforeDock;
    QHash<QString, QPixmap> m_sheets;
    /// Built-in clips, keyed by Action. Only the one being shown is kept alive:
    /// a decoded clip costs about 25 MB, so holding all eight would cost more
    /// than a desktop pet has any business using.
    QHash<int, QPointer<QMovie>> m_clips;
    /// Repeated tail clip for the current action, when it has one.
    QPointer<QMovie> m_clipLoop;
    QPointer<QMovie> m_clipEntry;
    QPointer<QMovie> m_clipReturn;
    bool m_clipInLoop = false;
    /// True once a one-shot clip has played through and parked on its final
    /// drawing. Without this the sync that keeps the shown clip running would
    /// read "not running" as "was stopped" and start it again every tick.
    bool m_clipSettled = false;
    /// Stems that failed to decode, so the lookup is not retried every tick.
    QSet<QString> m_clipFailed;
    QTimer m_timer;
    QTimer m_clickTimer;
    QElapsedTimer m_elapsed;
    QPointer<QMovie> m_movie;
    QPointer<QMenu> m_menu;
    /// Owned child window, so it is hidden and destroyed with the pet.
    StickerPopup* m_sticker = nullptr;
    PetChatPopup* m_chat = nullptr;
    /// Sticker art, keyed by `DesktopPet::stickerName`. Loaded on first use and
    /// then kept: six 512 px PNGs together weigh less than one decoded clip.
    QHash<QString, QPixmap> m_stickers;
    QString m_title;
    QString m_message;
    double m_messageSeconds = 0;
    int m_size = 220;
    /// +1 walking right, -1 walking left, 0 standing still. Kept separate from
    /// the action so the "she hit the edge" stop survives until the action ends.
    int m_walkDirection = 0;
    /// Sub-pixel carry so a slow walk still advances at a steady rate instead of
    /// rounding to a standstill on a fast tick.
    double m_walkRemainder = 0.0;
    bool m_danceEnabled = true;
    bool m_voiceEnabled = true;
    bool m_autoWalkEnabled = true;
    bool m_pointerInteractionEnabled = true;
    bool m_pointerInside = false;
    bool m_pressed = false;
    bool m_dragged = false;
    bool m_doubleClick = false;
    QPoint m_pressGlobal;
    QPoint m_pressPosition;
    QPoint m_lastPointerPosition;
};
