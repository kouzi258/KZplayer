#ifndef IMMERSIVELYRICSVIEW_H
#define IMMERSIVELYRICSVIEW_H

#include "themeawarewidget.h"

#include <QStringList>

class QVariantAnimation;

struct ImmersiveLyricsSnapshot
{
    QStringList previousLines;
    QString currentLine;
    QStringList nextLines;
    bool hasLyrics = false;
};

class ImmersiveLyricsView final : public ThemeAwareWidget
{
public:
    explicit ImmersiveLyricsView(QWidget* parent = nullptr);

    void renderLyrics(const ImmersiveLyricsSnapshot& snapshot);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QStringList visibleLines() const;

private:
    QVariantAnimation* m_transition;
    ImmersiveLyricsSnapshot m_snapshot;
    qreal m_transitionProgress = 1.0;
};

#endif // IMMERSIVELYRICSVIEW_H
