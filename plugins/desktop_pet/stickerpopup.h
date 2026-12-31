#pragma once
#include "petanimation.h"
#include <QElapsedTimer>
#include <QPixmap>
#include <QTimer>
#include <QWidget>

/// A short-lived, click-through portrait that pops up beside the pet.
///
/// A separate top-level window rather than a child of the pet window. The pet
/// window is only `petSize + 80` wide, so a sticker big enough to read a face in
/// would either be clipped or force the pet window -- and with it the pet's
/// on-screen geometry and its entire input path -- to grow. A pop-up costs
/// neither.
///
/// The window is transparent for mouse events, so it never steals a click meant
/// for the pet or for whatever happens to be underneath it.
class StickerPopup final : public QWidget
{
    Q_OBJECT
public:
    enum class Placement { Desktop, Inline };
    explicit StickerPopup(QWidget* parent = nullptr, Placement placement = Placement::Desktop);

    /// Pop in, settle, hold, fade out. Kept as named constants so a test can
    /// walk the whole curve without waiting for wall-clock animation.
    static constexpr double kPopSeconds = 0.18;
    static constexpr double kSettleSeconds = 0.10;
    static constexpr double kHoldSeconds = 1.55;
    static constexpr double kFadeSeconds = 0.38;
    static constexpr double kTotalSeconds =
        kPopSeconds + kSettleSeconds + kHoldSeconds + kFadeSeconds;
    /// Longest a sticker is ever on screen, for callers that want to wait it out.
    static constexpr int kTotalMs = int(kTotalSeconds * 1000) + 40;

    /// Shows `art` in a `side` px square, horizontally centred on `anchor` with
    /// its bottom edge at `anchor.y()`. The position is clamped to the available
    /// desktop so a pet parked in a corner still shows the whole sticker.
    void showSticker(const QPixmap& art, int side, const QPoint& anchor);
    bool showExpression(DesktopPet::Sticker sticker, int side, const QPoint& anchor);
    void moveToAnchor(const QPoint& anchor, int side);
    void hideSticker();
    bool active() const { return m_visible; }
    /// Scale and opacity of the pop-in / hold / fade curve. Exposed rather than
    /// only painted so the shape of the animation is testable.
    double stickerScale() const;
    double stickerOpacity() const;

protected:
    void paintEvent(QPaintEvent*) override;

private:
    void tick();

    QPixmap m_art;
    const Placement m_placement;
    QPixmap m_bubble;
    bool m_pointsLeft = true;
    QTimer m_timer;
    QElapsedTimer m_clock;
    double m_elapsed = 0.0;
    bool m_visible = false;
    bool m_reducedMotion = false;
};
