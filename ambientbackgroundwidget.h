#ifndef AMBIENTBACKGROUNDWIDGET_H
#define AMBIENTBACKGROUNDWIDGET_H

#include "themeawarewidget.h"

#include <QColor>
#include <QPixmap>
#include <QVector>

class QVariantAnimation;
class QHideEvent;

class AmbientBackgroundWidget final : public ThemeAwareWidget
{
public:
    explicit AmbientBackgroundWidget(QWidget* parent = nullptr);

    void setCoverPixmap(const QPixmap& cover);
    void setAnimationEnabled(bool enabled);
    void setAudioEnergy(qreal rms, qreal beatStrength);

protected:
    void paintEvent(QPaintEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void onThemeChanged() override;

private:
    void updateTargetColors(bool animated);
    void updateScene();
    QPixmap m_scene;
    qreal m_energy=0.;
    QVector<QColor> sampledColors() const;

private:
    QVariantAnimation* m_transition;
    QPixmap m_cover;
    QColor m_fromPrimary;
    QColor m_fromSecondary;
    QColor m_fromTertiary;
    QColor m_primary;
    QColor m_secondary;
    QColor m_tertiary;
    QColor m_targetPrimary;
    QColor m_targetSecondary;
    QColor m_targetTertiary;
    bool m_animationEnabled = true;
};

#endif // AMBIENTBACKGROUNDWIDGET_H
