#pragma once
#include <QList>
#include <QString>
#include <QtGlobal>
#include <QRandomGenerator>

namespace DesktopPet {
/// Actions fall into two kinds of drawing source. The legacy sheet actions are
/// sliced out of a bundled spritesheet and posed by `pose()`; the clip actions
/// are full animated WebPs and are played frame by frame instead. `sheetName()`
/// returns an empty string for the clip-only actions, which is how the rest of
/// the code tells the two apart.
enum class Action { Idle, Dance, DanceEnd, Pet, Feed, Play, Drag, Sleep, Wake,
                    Welcome, Sing, WalkLeft, WalkRight,
                    // Idle gestures (batch6). Unlike everything above, these have
                    // no host event behind them: they exist so the companion has
                    // something of her own to do. Each is a finished animated clip,
                    // so every one of them resolves through `clipName()` and none
                    // of them falls back to a spritesheet.
                    Peek, SitIdle, Nod, Stretch, Yawn, Think, Startled, Cheer, Stomp,
                    Tumble,
                    // The side-edge peek comes in two directions for the same
                    // reason the walk does: the right one is a pixel-exact mirror
                    // of the left, so the pair costs one generation and no drift.
                    PeekSideLeft, PeekSideRight,
                    // Only a completed drag plays the hands-on-hips reaction.
                    Protest };

/// Expression stickers: one bundled portrait per mood.
///
/// A sticker is deliberately *not* a sprite replacement. It is a head-and-
/// shoulders portrait cropped to a square, so drawing it where the pet stands
/// leaves a floating head with no body and no ground shadow. It pops up beside
/// her instead, the way a chat sticker does.
enum class Sticker { Happy, Angry, Sad, Joy, Surprised, Cry };

/// Resource stem for a sticker; path is `:/desktop_pet/stickers/<name>.png`.
QString stickerName(Sticker sticker);
/// Menu label for a sticker.
QString stickerLabel(Sticker sticker);
/// Every sticker, in the order the menu and the review sheet list them.
QList<Sticker> allStickers();
bool stickerForAction(Action action, Sticker* out);

/// Every idle gesture. One place to enumerate them, so the asset guard, the
/// settings page and whatever schedules them cannot drift apart -- adding a
/// gesture to the enum without adding it here is the one mistake this shape
/// does not protect against, so the asset guard also asserts the count.
QList<Action> allGestures();
QString gestureLabel(Action action);

/// Continuous motion layered on top of the drawn poses.
///
/// The bundled sheets only carry one to three drawings per action, so pose
/// changes alone read as a slideshow. Every field here is driven by a clock
/// that never stops, which is what makes the pet look alive between poses.
/// `lift` and `shear` are normalised (-1..1); the widget converts them to
/// pixels using the current pet size.
struct Motion
{
    double scaleX = 1.0;
    double scaleY = 1.0;
    double rotateDeg = 0.0;
    double lift = 0.0;
    double shear = 0.0;
};

/// Two adjacent drawn poses plus how far to cross-fade between them.
/// `blend` == 1.0 means "draw `to` only".
struct Pose
{
    int from = 0;
    int to = 0;
    double blend = 1.0;
};

class Animation
{
public:
    void setPlayback(quint64 session, bool playing);
    void setAudio(quint64 session, double rms, double bass, double beat, double confidence);
    void setDanceEnabled(bool enabled);
    static constexpr double SleepAfterSeconds = 120.0;
    static constexpr double WakeAfterSeconds = 240.0;
    static constexpr double HeartbeatAfterSeconds = 300.0;
    void interact(Action action, double seconds = 2.5, bool userInitiated = true, bool replyReaction = false);
    void noteInteraction() { m_idleTime = 0; m_heartbeatSent = false; }
    bool heartbeatDue() const { return !m_playing && m_idleTime >= HeartbeatAfterSeconds && !m_heartbeatSent; }
    bool takeHeartbeat() { if (!heartbeatDue()) return false; m_heartbeatSent = true; return true; }
    double idleSeconds() const { return m_idleTime; }
    /// Drop the timed interaction early and fall back to whatever the pet would
    /// be doing on its own. Used when a walking action runs out of desktop.
    void cancelInteract();
    void setDragging(bool dragging);
    void cancelDrag();
    void advance(double seconds);
    /// Wait for a clip to finish without resetting the user's inactivity clock.
    void holdInteraction(double seconds);
    Action action() const;
    bool audioFresh() const { return m_audioAge < 0.8; }
    bool playing() const { return m_playing; }
    double energy() const { return m_energy; }
    double phase() const { return m_phase; }
    double beatAccent() const;
    double actionTime() const { return m_actionTime; }
    static QString sheetName(Action action);
    /// Animated WebP stem for this action, or an empty string when the action
    /// still draws from a spritesheet. Resource path is `:/desktop_pet/anim/<name>.webp`.
    static QString clipName(Action action);
    /// Optional prop preparation and recovery. Both play once around the main clip.
    static QString clipEntryName(Action action);
    static QString clipReturnName(Action action);
    /// Second clip that takes over after `clipName()` has played once, for
    /// actions that settle before they settle *down*: the first clip is the
    /// entrance and this one is repeated. Empty when one clip is enough.
    static QString clipLoopName(Action action);
    /// True for a clip that is over when it is over: `clipName()` plays through
    /// once and then holds its final drawing (or completes clipReturnName()),
    /// with no repeated tail clip and no rewind.
    /// Repeating one of these would undo the very thing it exists to say -- the
    /// wind-down played twice reads as dancing again, not as stopping.
    static bool clipPlaysOnce(Action action);
    /// True when the action is drawn from a clip rather than a spritesheet.
    static bool usesClip(Action action) { return !clipName(action).isEmpty(); }
    static int frameCount(Action action);
    /// Pose to draw, with the cross-fade weight used between two drawings.
    Pose pose() const;
    /// Pose held for the current frame; kept for callers that want one sprite.
    int frameIndex() const { return pose().to; }
    /// Ready-to-apply continuous motion for the current action.
    const Motion& motion() const { return m_motion; }

private:
    static double frameRate(Action action);
    static double motionRate(Action action);
    void updateMotion();

    quint64 m_session = 0;
    bool m_playing = false;
    bool m_danceEnabled = true;
    bool m_dragging = false;
    bool m_heartbeatSent = false;
    bool m_overrideUserInitiated = true;
    bool m_overrideReplyReaction = false;
    double m_clock = 0;
    double m_idleTime = 0;
    double m_overrideUntil = 0;
    double m_audioAge = 100;
    double m_targetEnergy = 0;
    double m_energy = 0;
    double m_phase = 0;
    double m_lastBeat = -100;
    bool m_beatSignalHigh = false;
    double m_actionTime = 0;
    double m_motionClock = 0;
    Motion m_motion;
    Action m_override = Action::Idle;
};

// Schedules quiet gestures, without treating the pet's own movement as human activity.
class IdleSchedule
{
public:
    explicit IdleSchedule(quint32 seed = QRandomGenerator::global()->generate()) : m_random(seed) { reset(); }
    void reset();
    Action advance(double seconds, const Animation& animation, bool inhibited, bool allowWalking = false);
private:
    QRandomGenerator m_random;
    double m_remaining = 0;
    int m_last = -1;
    int m_gesturesSinceWalk = 2;
};

// A brief greeting after the pointer rests on her; never repeat while it stays there.
class PointerAttention
{
public:
    bool advance(double seconds, bool inside, bool available);
    void consumeVisit() { m_dwell = 0; m_greeted = true; }
private:
    double m_dwell = 0;
    double m_cooldown = 0;
    bool m_greeted = false;
};
}
