#pragma once
#include <QCheckBox>
#include <QPixmap>
#include <QScrollArea>
#include <QTabWidget>
#include <QVariantAnimation>
#include <QWidget>

class PetPreview;

namespace DesktopPet {

class CompanionPage final : public QScrollArea
{
public:
    QWidget* hero = nullptr;
protected:
    void resizeEvent(QResizeEvent* event) override;
};

// Reserve space for the selected tab only, so the actions grid cannot leave
// an empty band below the switches on the shorter preferences page.
class PetTabs final : public QTabWidget
{
public:
    explicit PetTabs(QWidget* parent);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
};

// The scenery is independent of the moving child. Cache it at the display's
// native resolution, invalidating only on resize or theme/scale changes.
class LakeScene final : public QWidget
{
public:
    explicit LakeScene(QWidget* parent);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QPixmap m_backdrop;
    QColor m_background;
};

class Switch final : public QCheckBox
{
public:
    explicit Switch(const QString& text, QWidget* parent = nullptr);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }
protected:
    void paintEvent(QPaintEvent*) override;
    bool hitButton(const QPoint& point) const override { return rect().contains(point); }
private:
    QVariantAnimation m_slide;
};

QWidget* reactionStrip(PetPreview* preview, QWidget* parent);
QIcon danceThumbnail(const QString& file);
}
