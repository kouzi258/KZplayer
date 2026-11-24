#include "petchatbubble.h"
#include <QAbstractTextDocumentLayout>
#include <QCoreApplication>
#include <QLabel>
#include <QPainter>
#include <QScrollArea>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtMath>

namespace
{
// Size the entire plain-text document, leaving scrolling to the surrounding conversation.
// QLabel's minimum size permits squeezed rows and cannot wrap long uninterrupted words.
class BubbleText final : public QTextBrowser
{
  public:
    BubbleText(const QString &text, QWidget *parent) : QTextBrowser(parent)
    {
        setObjectName("petBubbleText");
        setFrameShape(QFrame::NoFrame);
        setReadOnly(true);
        setOpenLinks(false);
        setOpenExternalLinks(false);
        setFocusPolicy(Qt::NoFocus);
        setTextInteractionFlags(Qt::TextSelectableByMouse);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        setFixedWidth(282);
        // Override the host's general QTextEdit input-box padding without caching theme colors.
        setStyleSheet(QStringLiteral(
            "QTextBrowser#petBubbleText { background: transparent; border: none; "
            "padding: 0; margin: 0; color: palette(window-text); }"));
        viewport()->setAutoFillBackground(false);
        document()->setDocumentMargin(0);
        connect(document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged,
                this, [this](const QSizeF &size) { setFixedHeight(qCeil(size.height()) + 2); });
        setPlainText(text);
        document()->setTextWidth(282);
        setFixedHeight(qCeil(document()->size().height()) + 2);
    }

  protected:
    void wheelEvent(QWheelEvent *event) override
    {
        // An inner text viewport consumes wheel delivery even with its scrollbars disabled.
        for (auto *ancestor = parentWidget(); ancestor; ancestor = ancestor->parentWidget())
            if (auto *scroll = qobject_cast<QScrollArea *>(ancestor))
            {
                QWheelEvent forwarded(scroll->viewport()->mapFromGlobal(event->globalPosition()),
                                      event->globalPosition(), event->pixelDelta(), event->angleDelta(),
                                      event->buttons(), event->modifiers(), event->phase(),
                                      event->inverted(), event->source(), event->pointingDevice());
                QCoreApplication::sendEvent(scroll->viewport(), &forwarded);
                event->setAccepted(forwarded.isAccepted());
                return;
            }
        event->ignore();
    }
};
} // namespace

PetChatBubble::PetChatBubble(const QString &text, const QString &emotion, bool fromUser,
                             QWidget *parent)
    : QWidget(parent), m_fromUser(fromUser)
{
    setObjectName(fromUser ? "petUserBubble" : "petAssistantBubble");
    setFixedWidth(310);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Minimum);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(8);
    layout->setSizeConstraint(QLayout::SetMinimumSize);
    const QStringList emotions{"happy", "angry", "sad", "joy", "surprised", "cry"};
    if (!fromUser && emotions.contains(emotion))
    {
        auto *portrait = new QLabel(this);
        portrait->setObjectName("petChatExpression");
        portrait->setFixedSize(64, 64);
        portrait->setPixmap(QPixmap(QStringLiteral(":/desktop_pet/stickers/%1.png").arg(emotion))
                                .scaled(64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        portrait->setAccessibleName(QStringLiteral("小汐的表情：%1").arg(emotion));
        layout->addWidget(portrait);
    }
    layout->addWidget(new BubbleText(text, this));
}
void PetChatBubble::paintEvent(QPaintEvent *)
{
    if (property("toastPresentation").toBool()) return;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const auto base = palette().color(QPalette::Window);
    const auto accent = palette().color(QPalette::Highlight);
    const double amount = m_fromUser ? 0.24 : 0.09;
    const QColor fill(qRound(base.red() * (1 - amount) + accent.red() * amount),
                      qRound(base.green() * (1 - amount) + accent.green() * amount),
                      qRound(base.blue() * (1 - amount) + accent.blue() * amount));
    painter.setPen(QPen(palette().color(QPalette::Mid), 0.7));
    painter.setBrush(fill);
    painter.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 14, 14);
}
