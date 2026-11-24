#include "themescenebackdrop.h"
#include <QEvent>
#include <QPainter>
#include <QLinearGradient>
#include <QImageReader>

ThemeSceneBackdrop::ThemeSceneBackdrop(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("themeSceneBackdrop"));
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    parent->installEventFilter(this);
    setGeometry(parent->rect());
    lower();
}
void ThemeSceneBackdrop::setImage(const QString& path)
{
    if (m_path != path) {
        m_path = path;
        QImageReader reader(path);
        reader.setAutoTransform(true);
        m_image = path.isEmpty() ? QPixmap() : QPixmap::fromImage(reader.read());
    }
    setVisible(!m_image.isNull());
    lower();
    update();
}
bool ThemeSceneBackdrop::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == parentWidget() && (event->type() == QEvent::Resize || event->type() == QEvent::Show)) {
        setGeometry(parentWidget()->rect());
        lower();
    }
    return false;
}
void ThemeSceneBackdrop::paintEvent(QPaintEvent*)
{
    if (m_image.isNull()) return;
    QPainter p(this);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    // Cover crop preserves architecture proportions at every window aspect.
    const qreal scale = qMax(qreal(width())/m_image.width(), qreal(height())/m_image.height());
    const QSizeF sourceSize(width()/scale, height()/scale);
    const QRectF source((m_image.width()-sourceSize.width())/2,
                        (m_image.height()-sourceSize.height())/2, sourceSize.width(), sourceSize.height());
    p.drawPixmap(QRectF(rect()), m_image, source);
    QLinearGradient shade(0,0,width(),0);
    shade.setColorAt(0,QColor(3,8,20,190));
    shade.setColorAt(.28,QColor(3,8,20,72));
    shade.setColorAt(.75,QColor(3,8,20,25));
    shade.setColorAt(1,QColor(3,8,20,75));
    p.fillRect(rect(),shade);
    QLinearGradient floor(0,0,0,height());
    floor.setColorAt(0,QColor(2,7,18,85));
    floor.setColorAt(.55,QColor(2,7,18,0));
    floor.setColorAt(1,QColor(2,7,18,125));
    p.fillRect(rect(),floor);
    // Subtle static scanlines; no timer or animation when music is idle.
    p.setPen(QColor(100,225,255,9));
    for (int y=0;y<height();y+=4) p.drawLine(0,y,width(),y);
    QLinearGradient edge(0,0,width(),0);
    edge.setColorAt(0,QColor(85,244,255,180));
    edge.setColorAt(.55,QColor(85,244,255,20));
    edge.setColorAt(1,QColor(255,112,206,180));
    p.setPen(QPen(QBrush(edge),2));
    p.drawRect(QRectF(rect()).adjusted(1,1,-1,-1));
}
