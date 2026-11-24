#pragma once
#include <QWidget>
#include <QPixmap>

// A passive, resize-aware background owned by the existing theme runtime.
class ThemeSceneBackdrop final : public QWidget
{
public:
    explicit ThemeSceneBackdrop(QWidget* parent);
    void setImage(const QString& path);
protected:
    void paintEvent(QPaintEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;
private:
    QString m_path;
    QPixmap m_image;
};
