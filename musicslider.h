#ifndef MUSICSLIDER_H
#define MUSICSLIDER_H

#include "themeawarewidget.h"

class QMouseEvent;
class QPaintEvent;

class MusicSlider : public ThemeAwareWidget
{
    Q_OBJECT

public:
    explicit MusicSlider(QWidget* parent = nullptr);
    ~MusicSlider() override;

    void setStep(float ratio);
    float step() const;
    QSize sizeHint() const override;

signals:
    void seekPreviewed(float ratio);
    void setMusicSliderPositon(float ratio);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    void updateFromPosition(int x, bool emitPosition);

private:
    float m_ratio = 0.0F;
};

#endif // MUSICSLIDER_H
