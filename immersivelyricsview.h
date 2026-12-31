#ifndef IMMERSIVELYRICSVIEW_H
#define IMMERSIVELYRICSVIEW_H

#include "themeawarewidget.h"
#include "lyricword.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QStringList>
#include <QVector>

class QLabel;
class QVariantAnimation;
class QTimer;

struct ImmersiveLyricsSnapshot
{
    QStringList previousLines;
    QString currentLine;
    QStringList nextLines;
    QVector<qint64> lineTimes;
    qint64 currentTimeMs = 0;
    bool hasLyrics = false;
    QVector<LyricWord> words;
    bool nextTimed = false;
    bool hasWordTiming = false;
};

class ImmersiveLyricsView final : public ThemeAwareWidget
{
    Q_OBJECT
public:
    explicit ImmersiveLyricsView(QWidget* parent = nullptr);

    void renderLyrics(const ImmersiveLyricsSnapshot& snapshot);
    void setPlayback(qint64 position, qint64 duration, bool playing, double rate = 1.);
    QLabel* createCompactLabel(QWidget* parent);
    void setAnimationEnabled(bool enabled);
    QSize sizeHint() const override;

signals:
    void lineSeekRequested(qint64 positionMs);
    void timedLineReached(qint64 positionMs);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void leaveEvent(QEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;

private:
    class CompactLabel;
    struct Line {
        QString text;
        qint64 ms;
        qreal start, end;
        qreal opacity;
        bool leaving;
        qreal previousFill = 0.;
        bool previousTimed = false;
    };
    void syncMotion();
    void settle();
    qreal center(qreal slot) const;
    qreal slot(const Line& line) const;
    qreal opacity(const Line& line) const;
    const Line* lineAt(qreal y) const;
    qint64 displayedPosition() const;
    int interpolationLimit() const;
    qint64 nextLineTime() const;
    qint64 lineEnd() const;
    qreal fraction() const;
    LyricCursor wordCursor(const QWidget* target) const;

    QVariantAnimation* m_transition;
    QTimer* m_tick;
    QPointer<QLabel> m_compact;
    ImmersiveLyricsSnapshot m_snapshot;
    QVector<Line> m_lines;
    QElapsedTimer m_clock;
    qreal m_progress = 1.;
    qreal m_mouseY = -1.;
    qreal m_visibleFill = 0.;
    double m_rate = 1.;
    qint64 m_position = 0;
    qint64 m_duration = 0;
    bool m_playing = false;
    bool m_animate = true;
    bool m_boundarySent = false;
};

#endif
