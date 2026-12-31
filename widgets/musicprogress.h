#pragma once

#include <QProgressBar>
#include <QTimer>
#include <QElapsedTimer>

// Keep QProgressBar's range, value and accessibility contract. Only the
// painted edge eases between task updates. An unknown total remains unknown.
class MusicProgress final : public QProgressBar
{
public:
    explicit MusicProgress(QWidget* parent = nullptr);
    void setBusy();
    void setProgress(int current, int total);

protected:
    void paintEvent(QPaintEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;

private:
    void advance();
    QTimer m_tick;
    QElapsedTimer m_elapsed;
    qreal m_fraction = 0;
    qreal m_phase = 0;
};
