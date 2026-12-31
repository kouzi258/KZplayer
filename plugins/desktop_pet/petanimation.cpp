#include "petanimation.h"
#include <cmath>

namespace DesktopPet {
namespace {
double normalized(double value) { return std::isfinite(value) ? qBound(0.0, value, 1.0) : 0.0; }
constexpr double Tau = 6.283185307179586;
constexpr double Pi = 3.14159265358979323846;

double smoothstep(double u)
{
    u = qBound(0.0, u, 1.0);
    return u * u * (3.0 - 2.0 * u);
}

/// Motion budget per action. `rate` is the continuous layer's cycles per second;
/// the four gains scale that layer's individual channels. Frequencies are
/// deliberately independent of playback loudness - only amplitudes react, so a
/// loud passage cannot make the companion jitter.
struct Profile
{
    double rate;
    double breath;
    double sway;
    double lift;
    double tail;
};

// One small breath every five seconds. The clip articulates individual joints.
const Profile kIdle{0.20, 0.48, 0.0, 0.0, 0.0};
const Profile kDance{0.30, 1.00, 1.80, 0.00, 1.80};
// The wind-down hands over from Dance, so it keeps the dance's sway and tail or
// the overlay would drop in amplitude at the same instant the music stops. What
// it does not keep is `lift`: that gain is the beat accent, and the whole point
// of this action is that there is no beat left. The settling itself is in the
// footage -- this layer only rides on top of it.
const Profile kDanceEnd{0.30, 1.00, 1.80, 0.00, 1.80};
const Profile kPet{0.75, 1.20, 1.30, 0.90, 1.50};
const Profile kFeed{0.55, 1.10, 0.80, 0.70, 1.00};
const Profile kPlay{0.75, 1.00, 1.40, 0.60, 1.60};
const Profile kDrag{0.45, 1.00, 2.00, 0.50, 1.40};
const Profile kSleep{0.16, 1.70, 0.35, 0.90, 0.55};
const Profile kWake{0.50, 1.50, 1.00, 0.80, 1.20};
const Profile kWelcome{0.60, 1.20, 1.50, 0.80, 1.60};
// The clip actions already carry their own motion from the source footage, so
// this layer only adds a light overlay. Keeping it low stops the two from
// fighting each other, which reads as the character vibrating.
const Profile kSing{0.40, 0.60, 0.80, 0.30, 0.70};
const Profile kWalk{0.90, 0.35, 0.55, 0.25, 0.60};
// Idle gestures are whole animated clips the same way Sing and Walk are, so the
// overlay stays light for the same reason: two motion layers on one body read as
// the character vibrating. Amplitude is a little above the walk because these
// are stills of her standing about -- with the clip's own movement as small as
// it is, the breathing is what keeps her from looking switched off.
const Profile kGesture{0.45, 0.50, 0.70, 0.30, 0.60};

constexpr double BreathY = 0.0075;
constexpr double BreathX = 0.0050;
constexpr double SwayDeg = 0.90;
constexpr double SwayLag = 0.55;
constexpr double LiftLag = 0.20;
constexpr double TailLag = 1.15;
constexpr double BlendWindow = 0.32;

/// The idle sheet is a blink cycle: 0 open, 1 half, 2 closed.
Pose eyeBlend(double amount)
{
    if (amount <= 0.5) return {0, 1, smoothstep(amount / 0.5)};
    return {1, 2, smoothstep((amount - 0.5) / 0.5)};
}

const Profile& profileFor(Action action)
{
    switch (action) {
    case Action::Dance: return kDance;
    case Action::DanceEnd: return kDanceEnd;
    case Action::Pet: return kPet;
    case Action::Feed: return kFeed;
    case Action::Play: return kPlay;
    case Action::Drag: return kDrag;
    case Action::Protest: return kIdle;
    case Action::Sleep: return kSleep;
    case Action::Wake: return kWake;
    case Action::Welcome: return kWelcome;
    case Action::Sing: return kSing;
    case Action::WalkLeft: case Action::WalkRight: return kWalk;
    case Action::Peek: case Action::SitIdle: case Action::Nod: case Action::Stretch:
    case Action::Yawn: case Action::Think: case Action::Startled: case Action::Cheer:
    case Action::Stomp: case Action::Tumble:
    case Action::PeekSideLeft: case Action::PeekSideRight:
        return kGesture;
    default: return kIdle;
    }
}
}

void Animation::setPlayback(quint64 session, bool playing)
{
    if (m_session != session || m_playing != playing) {
        m_audioAge = 100;
        m_energy = m_targetEnergy = 0;
        m_phase = 0;
        m_lastBeat = -100;
        m_beatSignalHigh = false;
        noteInteraction();
        // A wind-down is the answer to "the music stopped". If it starts again
        // while she is still winding down, holding the pose would keep her
        // standing there after the song came back, so the override is dropped
        // and the dance picks up. Sleep is dropped for the same reason: hearing
        // music again is what wakes her.
        if (playing && (m_override == Action::Sleep || m_override == Action::DanceEnd))
            m_overrideUntil = 0;
    }
    m_session = session;
    m_playing = playing;
}

void Animation::setAudio(quint64 session, double rms, double bass, double beat, double confidence)
{
    if (!m_playing || session != m_session) return;
    m_audioAge = 0;
    m_targetEnergy = normalized(normalized(rms) * 2.5 + normalized(bass) * 0.45
                               + normalized(beat) * normalized(confidence) * 0.65);
    // Accent an onset once; sustained loudness and closely spaced transients
    // must not turn the companion into a rapid bouncing animation.
    const bool beatHigh = normalized(beat) * normalized(confidence) > 0.45;
    if (beatHigh && !m_beatSignalHigh && m_clock - m_lastBeat >= 0.65)
        m_lastBeat = m_clock;
    m_beatSignalHigh = beatHigh;
}

void Animation::setDanceEnabled(bool enabled) { m_danceEnabled = enabled; }

double Animation::beatAccent() const
{
    const double age = m_clock - m_lastBeat;
    if (!m_playing || !m_danceEnabled || !audioFresh() || age < 0 || age >= 0.55) return 0;
    return std::sin(age / 0.55 * Tau / 2);
}

void Animation::interact(Action action, double seconds, bool userInitiated, bool replyReaction)
{
    m_overrideUserInitiated = userInitiated;
    m_overrideReplyReaction = replyReaction;
    m_override = action;
    m_overrideUntil = m_clock + qBound(0.1, seconds, 3600.0);
    m_actionTime = 0;
    if (userInitiated) noteInteraction();
}

void Animation::cancelInteract()
{
    m_override = Action::Idle;
    m_overrideUntil = 0;
    m_actionTime = 0;
}

void Animation::holdInteraction(double seconds)
{
    if (m_clock < m_overrideUntil && std::isfinite(seconds) && seconds > 0)
        m_overrideUntil = qMax(m_overrideUntil, m_clock + seconds);
}

void Animation::setDragging(bool dragging)
{
    if (m_dragging == dragging) return;
    m_dragging = dragging;
    if (dragging) {
        cancelInteract();
        noteInteraction();
    } else {
        interact(Action::Protest, 1.6);
    }
    updateMotion();
}

void Animation::cancelDrag()
{
    // Hiding a window or cancelling input is not a drop.
    if (!m_dragging) return;
    m_dragging = false;
    cancelInteract();
    updateMotion();
}

Action Animation::action() const
{
    if (m_dragging) return Action::Drag;
    if (m_clock < m_overrideUntil && (m_overrideUserInitiated || m_overrideReplyReaction)) return m_override;
    if (m_playing && m_danceEnabled) return Action::Dance;
    if (!m_playing && m_idleTime >= SleepAfterSeconds && m_idleTime < WakeAfterSeconds) return Action::Sleep;
    if (!m_playing && m_idleTime >= WakeAfterSeconds && m_idleTime < WakeAfterSeconds + 3) return Action::Wake;
    if (m_clock < m_overrideUntil) return m_override;
    return Action::Idle;
}

void Animation::advance(double seconds)
{
    if (!std::isfinite(seconds) || seconds <= 0) return;
    const Action before = action();
    m_clock += seconds;
    m_idleTime = m_playing ? 0.0 : m_idleTime + seconds;
    m_audioAge += seconds;
    const double target = m_playing && m_danceEnabled && audioFresh() ? m_targetEnergy : 0;
    m_energy += (target - m_energy) * (1.0 - std::exp(-seconds * 9));
    // One relaxed sway every 3.3 seconds. Loudness only changes amplitude.
    m_phase = std::fmod(m_phase + seconds * Tau * 0.3, Tau);
    // The continuous motion layer runs on its own clock so each action can have
    // its own tempo without disturbing the sway above. Wrapping on a whole
    // number of turns keeps every fixed phase lag continuous.
    m_motionClock = std::fmod(m_motionClock + seconds * Tau * motionRate(before), Tau * 64.0);
    m_actionTime = before == action() ? m_actionTime + seconds : 0;
    updateMotion();
}

void IdleSchedule::reset()
{
    // One spontaneous reaction at most before the two-minute nap.
    m_remaining = 70 + m_random.bounded(41);
}

Action IdleSchedule::advance(double seconds, const Animation& animation, bool inhibited, bool allowWalking)
{
    if (!std::isfinite(seconds) || seconds <= 0 || inhibited || animation.playing() ||
        animation.action() != Action::Idle) return Action::Idle;
    m_remaining -= seconds;
    if (m_remaining > 0) return Action::Idle;
    reset();
    if (allowWalking && m_gesturesSinceWalk >= 2) {
        m_gesturesSinceWalk = 0;
        return m_random.bounded(2) ? Action::WalkLeft : Action::WalkRight;
    }
    static const QList<Action> choices{Action::Nod, Action::Stretch, Action::Think,
                                      Action::Yawn, Action::SitIdle};
    int selected = m_random.bounded(int(choices.size()) - (m_last >= 0 ? 1 : 0));
    if (m_last >= 0 && selected >= m_last) ++selected;
    m_last = selected;
    m_gesturesSinceWalk = qMin(2, m_gesturesSinceWalk + 1);
    return choices.at(selected);
}

bool PointerAttention::advance(double seconds, bool inside, bool available)
{
    if (!std::isfinite(seconds) || seconds <= 0) return false;
    m_cooldown = qMax(0.0, m_cooldown - seconds);
    if (!inside) {
        m_dwell = 0;
        m_greeted = false;
        return false;
    }
    if (!available || m_greeted || m_cooldown > 0) {
        m_dwell = 0;
        return false;
    }
    m_dwell += seconds;
    if (m_dwell < 0.8) return false;
    m_greeted = true;
    m_cooldown = 20;
    m_dwell = 0;
    return true;
}

void Animation::updateMotion()
{
    const Action current = action();
    const Profile& profile = profileFor(current);
    const double amplitude = 1.0 + 0.55 * qBound(0.0, m_energy, 1.0);
    const double c = m_motionClock;
    const double breath = std::sin(c);

    m_motion.scaleY = 1.0 + profile.breath * BreathY * amplitude * breath;
    m_motion.scaleX = 1.0 - profile.breath * BreathX * amplitude * breath;
    m_motion.rotateDeg = profile.sway * SwayDeg * amplitude * std::sin(c - SwayLag)
                       + (current == Action::Drag ? -9.0 : 0.0);

    double hop = 0.0;
    if (current == Action::Dance)
        hop = (1.0 - std::cos(c)) * 0.34 + beatAccent() * 0.90;
    else if (current == Action::Play)
        hop = qMax(0.0, std::sin(c)) * 0.70;
    m_motion.lift = profile.lift * amplitude * std::sin(c - LiftLag) + hop;
    m_motion.shear = profile.tail * amplitude * std::sin(c - TailLag);
}

// Manual gestures share the same six portraits as the expression menu.
// Automatic actions and chat replies are handled separately by the caller.
bool stickerForAction(Action action, Sticker* out)
{
    switch (action) {
    case Action::Pet: case Action::Sing: case Action::WalkLeft: case Action::WalkRight:
    case Action::Nod: case Action::Stretch: case Action::SitIdle:
        *out = Sticker::Happy; return true;
    case Action::Dance: case Action::Feed: case Action::Cheer:
        *out = Sticker::Joy; return true;
    case Action::Play: case Action::Wake: case Action::Peek: case Action::Startled: case Action::Think:
        *out = Sticker::Surprised; return true;
    case Action::Yawn: case Action::Sleep:
        *out = Sticker::Sad; return true;
    case Action::Protest: case Action::Stomp: case Action::Drag:
        *out = Sticker::Angry; return true;
    case Action::Tumble:
        *out = Sticker::Cry; return true;
    default: return false;
    }
}

QString stickerName(Sticker sticker)
{
    switch (sticker) {
    case Sticker::Happy: return QStringLiteral("happy");
    case Sticker::Angry: return QStringLiteral("angry");
    case Sticker::Sad: return QStringLiteral("sad");
    case Sticker::Joy: return QStringLiteral("joy");
    case Sticker::Surprised: return QStringLiteral("surprised");
    case Sticker::Cry: return QStringLiteral("cry");
    }
    return QString();
}

QString stickerLabel(Sticker sticker)
{
    switch (sticker) {
    case Sticker::Happy: return QStringLiteral("喜");
    case Sticker::Angry: return QStringLiteral("怒");
    case Sticker::Sad: return QStringLiteral("哀");
    case Sticker::Joy: return QStringLiteral("乐");
    case Sticker::Surprised: return QStringLiteral("惊讶");
    case Sticker::Cry: return QStringLiteral("哭哭");
    }
    return QString();
}

QList<Sticker> allStickers()
{
    return {Sticker::Happy, Sticker::Angry, Sticker::Sad, Sticker::Joy,
            Sticker::Surprised, Sticker::Cry};
}

QList<Action> allGestures()
{
    return {Action::Peek, Action::SitIdle, Action::Nod, Action::Stretch, Action::Yawn,
            Action::Think, Action::Startled, Action::Cheer, Action::Stomp, Action::Tumble,
            Action::PeekSideLeft, Action::PeekSideRight};
}

QString gestureLabel(Action action)
{
    const QStringList labels{QStringLiteral("探头张望"), QStringLiteral("坐下歇会儿"),
        QStringLiteral("点点头"), QStringLiteral("伸个懒腰"), QStringLiteral("打个哈欠"),
        QStringLiteral("歪头思考"), QStringLiteral("吓一跳"), QStringLiteral("欢呼一下"),
        QStringLiteral("跺跺脚"), QStringLiteral("摔坐摸头"),
        QStringLiteral("藏到左边缘"), QStringLiteral("藏到右边缘")};
    return labels.value(DesktopPet::allGestures().indexOf(action));
}

QString Animation::sheetName(Action action)
{
    switch (action) {
    case Action::Dance: return QStringLiteral("idle");
    case Action::Pet: return QStringLiteral("joy");
    case Action::Feed: return QStringLiteral("eat");
    case Action::Play: return QStringLiteral("play");
    case Action::Drag: return QStringLiteral("drag");
    case Action::Protest: return QStringLiteral("protest");
    case Action::Sleep: return QStringLiteral("sleep");
    case Action::Wake: return QStringLiteral("wake");
    case Action::Welcome: return QStringLiteral("welcome");
    default: return QStringLiteral("idle");
    }
}

QString Animation::clipName(Action action)
{
    switch (action) {
    // Dance is the other split action: the entrance is her getting into it, and
    // repeating it would restart the move from the top on every pass.
    case Action::Idle: return QStringLiteral("idle");
    case Action::Welcome: return QStringLiteral("welcome");
    case Action::Wake: return QStringLiteral("wake");
    case Action::Play: return QStringLiteral("play");
    case Action::Dance: return QStringLiteral("dance-in");
    // Not a state she sits in -- one pass, then done. See `clipPlaysOnce`.
    case Action::DanceEnd: return QStringLiteral("dance-end");
    case Action::Pet: return QStringLiteral("pet");
    case Action::Feed: return QStringLiteral("eat");
    case Action::Drag: return QStringLiteral("drag");
    case Action::Protest: return QStringLiteral("protest");
    // Sleep is the other action that settles: the entrance shows her dozing off,
    // and repeating it would wake her up again on every pass.
    case Action::Sleep: return QStringLiteral("sleep-in");
    case Action::Sing: return QStringLiteral("sing");
    case Action::WalkLeft: return QStringLiteral("walk-left");
    case Action::WalkRight: return QStringLiteral("walk-right");
    // Idle gestures. These have no spritesheet half at all: the whole action is
    // the clip, which is why `sheetName()` returning "idle" for them never gets
    // used -- `usesClip()` is true and the window draws the clip instead.
    case Action::Peek: return QStringLiteral("peek");
    case Action::SitIdle: return QStringLiteral("sit-idle");
    case Action::Nod: return QStringLiteral("nod");
    case Action::Stretch: return QStringLiteral("stretch");
    case Action::Yawn: return QStringLiteral("yawn");
    case Action::Think: return QStringLiteral("think");
    case Action::Startled: return QStringLiteral("startled");
    case Action::Cheer: return QStringLiteral("cheer");
    case Action::Stomp: return QStringLiteral("stomp");
    case Action::Tumble: return QStringLiteral("tumble");
    case Action::PeekSideLeft: return QStringLiteral("peek-side-left");
    case Action::PeekSideRight: return QStringLiteral("peek-side-right");
    default: return QString();
    }
}

QString Animation::clipLoopName(Action action)
{
    // Repeat the settled sleep poses, without replaying the eyelids closing.
    if (action == Action::Sleep) return QStringLiteral("sleep-loop");
    // The entrance transfers weight into the separately drawn repeating dance.
    if (action == Action::Dance) return QStringLiteral("dance-loop");
    return QString();
}

QString Animation::clipEntryName(Action action)
{
    return action == Action::Feed ? QStringLiteral("eat-entry") : QString();
}

QString Animation::clipReturnName(Action action)
{
    switch (action) {
    case Action::Feed: return QStringLiteral("eat-return");
    case Action::SitIdle: return QStringLiteral("sit-return");
    case Action::Tumble: return QStringLiteral("tumble-return");
    default: return {};
    }
}

bool Animation::clipPlaysOnce(Action action)
{
    // The entrance and recovery use matching neutral poses, and must play once.
    if (action == Action::Welcome || action == Action::Wake || action == Action::Protest ||
        action == Action::DanceEnd || action == Action::Feed || action == Action::Pet) return true;
    // Original full-body clips settle on a final drawing. The corrected side peeks
    // are a separately authored open/half/closed-eye sequence and can loop gently.
    switch (action) {
    case Action::Peek: case Action::SitIdle: case Action::Nod: case Action::Stretch:
    case Action::Yawn: case Action::Think: case Action::Startled: case Action::Cheer:
    case Action::Stomp: case Action::Tumble:
        return true;
    default:
        return false;
    }
}

int Animation::frameCount(Action action)
{
    switch (action) {
    case Action::Drag: case Action::Protest: return 1;
    case Action::Pet: case Action::Sleep: case Action::Wake: case Action::Welcome: return 2;
    default: return 3;
    }
}

/// Cadence of the pose cycle, in drawings per second.
///
/// The sheets hold one to three drawings per action and consecutive drawings
/// differ across most of the body (measured: 50-100% of the canvas). Cycling
/// them at video speed therefore does not read as animation, it reads as the
/// character flickering: the old values swapped the whole pose 4 to 8 times a
/// second. Each action now advances slowly enough that a swap looks like a
/// deliberate change of expression and the cross-fade has room to carry it.
double Animation::frameRate(Action action)
{
    switch (action) {
    case Action::Sleep: return 0.5;   // Dozing: one slow breath per two seconds.
    case Action::Feed: return 2.2;    // Three drawings, one chew per 0.45 s.
    case Action::Play: return 2.0;    // Three drawings, one bounce per 0.5 s.
    case Action::Pet: return 1.3;     // Two drawings, a contented sway.
    case Action::Welcome: return 1.4; // Two drawings, a calm greeting.
    default: return 1.3;              // Idle, Dance, DanceEnd and Wake use timelines in pose().
    }
}

double Animation::motionRate(Action action) { return profileFor(action).rate; }

Pose Animation::pose() const
{
    const Action current = action();
    const int count = frameCount(current);
    if (count <= 1) return {0, 0, 1.0};

    // The wind-down falls back to the idle sheet if its clip is missing, so it
    // takes the same blink timeline as these two rather than the generic pose
    // cycle -- cycling that sheet's three blink drawings at frameRate() is the
    // flicker the cadence values below exist to prevent.
    if (current == Action::Idle || current == Action::Dance || current == Action::DanceEnd) {
        // Match the long open gaze and short blink in the resting WebP.
        const bool idle = current == Action::Idle;
        const double t = idle ? (std::fmod(m_actionTime, 8.451) - 8.20) / 0.251
                              : (std::fmod(m_actionTime, 5.2) - 4.70) / 0.50;
        if (t <= 0.0 || t >= 1.0) return {0, 0, 1.0};
        return eyeBlend(qMin(1.0, 1.55 * std::sin(Pi * t)));
    }
    if (current == Action::Wake) {
        const double t = (m_actionTime - 0.95) / 0.25;
        if (t <= 0.0) return {0, 0, 1.0};
        if (t >= 1.0) return {1, 1, 1.0};
        return {0, 1, smoothstep(t)};
    }

    const double x = m_actionTime * frameRate(current);
    const int to = int(std::floor(x)) % count;
    const int from = (to + count - 1) % count;
    const double u = x - std::floor(x);
    if (u >= BlendWindow) return {to, to, 1.0};
    return {from, to, smoothstep(u / BlendWindow)};
}
}
