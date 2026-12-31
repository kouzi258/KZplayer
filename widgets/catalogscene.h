#pragma once
#include <QPixmap>
#include <QVariantAnimation>
#include <QWidget>

class QLabel;
class QPushButton;

// Art behind a normal widget layout, so focus, hit testing and screen-reader
// names stay with the real controls.
class CatalogScene final : public QWidget
{
public:
    enum class Kind { Records, Network, Mixer, Upload };
    CatalogScene(Kind kind, QWidget* header);
    void layoutCompact(QLabel* title, QLabel* subtitle, QPushButton* action);
    void setBusy(bool active);
    void setConnected(bool connected);

protected:
    void paintEvent(QPaintEvent*) override;
    bool eventFilter(QObject*,QEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;

private:
    int headerHeight() const;
    void redrawSky();
    void syncMotion();
    Kind m_kind;
    QPixmap m_sky;
    QColor m_background;
    QVariantAnimation m_motion{this};
    qreal m_phase=0;
    bool m_hot=false;
    bool m_busy=false;
    bool m_connected=false;
};
