#ifndef VINYLRECORDWIDGET_H
#define VINYLRECORDWIDGET_H

#include "themeawarewidget.h"

#include <QElapsedTimer>
#include <QPixmap>

class QTimer;
class QVariantAnimation;
class QHideEvent;
class QShowEvent;

class VinylRecordWidget final : public ThemeAwareWidget
{
public:
    explicit VinylRecordWidget(QWidget* parent = nullptr);

    void setCoverPixmap(const QPixmap& cover);
    void setPlaying(bool playing);
    void setAnimationEnabled(bool enabled);
    void setAudioEnergy(qreal rms, qreal peak);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void updateAnimationState();

private:
    QTimer* m_rotationTimer;
    QVariantAnimation* m_stopAnimation;
    QVariantAnimation* m_coverTransition;
    QElapsedTimer m_elapsed;
    QPixmap m_cover;
    QPixmap m_previousCover;
    qreal m_angle = 0.0;
    qreal m_coverTransitionProgress = 1.0;
    qreal m_audioRms = 0.0;
    qreal m_audioPeak = 0.0;
    bool m_playing = false;
    bool m_animationEnabled = true;
};

#endif // VINYLRECORDWIDGET_H
