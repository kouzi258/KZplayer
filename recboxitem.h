#ifndef RECBOXITEM_H
#define RECBOXITEM_H

#include <QPixmap>
#include <QWidget>

class QEnterEvent;
class QMouseEvent;

class RecBoxItem : public QWidget
{
    Q_OBJECT

public:
    explicit RecBoxItem(QWidget* parent = nullptr);
    ~RecBoxItem() override;

    void setRecText(const QString& text);
    void setRecImage(const QString& imagePath);
    QSize sizeHint() const override;

signals:
    void keywordRequested(const QString& keyword);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    QPixmap m_image;
    QString m_text;
    bool m_hovered = false;
};

#endif // RECBOXITEM_H
