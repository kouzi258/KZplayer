#pragma once

#include <QPushButton>
#include <QSlider>
#include <QVariantAnimation>

// Only the poster and controls are painted by Qt. VLC owns a separate native
// output, never a child of a fading widget or an animation snapshot.
class MvPoster final : public QPushButton
{
public:
    enum class Mode { Choose, Replay, Retry, Waiting, Unavailable };
    explicit MvPoster(QWidget* parent);
    void present(Mode mode, const QString& heading, const QString& hint);
    void setDropReady(bool ready);

protected:
    void paintEvent(QPaintEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;
    void hideEvent(QHideEvent*) override;

private:
    void animateHover(bool over);
    Mode m_mode = Mode::Choose;
    QString m_heading, m_hint, m_scene;
    QPixmap m_artwork;
    QVariantAnimation m_emphasis;
    qreal m_amount = 0.;
    bool m_dropReady = false;
};

class MvTransportButton final : public QPushButton
{
public:
    enum Glyph { Play, Pause, Stop, BackFive, ForwardFive, Volume, Muted, Expand, Collapse };
    MvTransportButton(Glyph glyph, const QString& label, QWidget* parent);
    void setGlyph(Glyph glyph, const QString& label);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    Glyph m_glyph;
};

// Mouse tracking is immediate, while the owner only commits a time seek on
// sliderReleased. Keyboard and wheel changes continue to use QSlider semantics.
class MvSlider final : public QSlider
{
public:
    explicit MvSlider(QWidget* parent);
    void setDuration(qint64 duration) { m_duration = duration; }
    void cancelDrag();
    static QString timeText(qint64 milliseconds);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void hideEvent(QHideEvent*) override;

private:
    int valueAt(int x) const;
    qint64 m_duration = 0;
    int m_hover = -1;
};
