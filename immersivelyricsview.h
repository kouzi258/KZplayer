#ifndef IMMERSIVELYRICSVIEW_H
#define IMMERSIVELYRICSVIEW_H

#include "themeawarewidget.h"

#include <QStringList>
#include <QVector>

class QVariantAnimation;

struct ImmersiveLyricsSnapshot
{
    QStringList previousLines;
    QString currentLine;
    QStringList nextLines;
    QVector<qint64> lineTimes;
    qint64 currentTimeMs = 0;
    bool hasLyrics = false;
};

class ImmersiveLyricsView final : public ThemeAwareWidget
{
    Q_OBJECT
public:
    explicit ImmersiveLyricsView(QWidget* parent = nullptr);

    void renderLyrics(const ImmersiveLyricsSnapshot& snapshot);
    QSize sizeHint() const override;

signals:
    void lineSeekRequested(qint64 positionMs);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

private:
    QStringList visibleLines() const;

private:
    QVariantAnimation* m_transition;
    ImmersiveLyricsSnapshot m_snapshot;
    qreal m_transitionProgress = 1.0;
};

#endif // IMMERSIVELYRICSVIEW_H
