#include "musiclineedit.h"

#include <QInputMethodEvent>
#include <QKeyEvent>

MusicLineEdit::MusicLineEdit(QWidget* parent) : QLineEdit(parent)
{
    setMinimumHeight(40);
    setTextMargins(8, 0, 8, 0);
    setClearButtonEnabled(true);
    // The existing host QLineEdit theme owns rounded borders, focus and colors.
    // A local stylesheet installs another QStyleSheetStyle which can retain old
    // palette colors. Keep the shared geometry here and theme rendering in the host.
    connect(this, &QLineEdit::returnPressed, this, [this] {
        if (!m_composing && !m_compositionKey && !text().trimmed().isEmpty())
            emit submissionRequested(text());
    });
}

void MusicLineEdit::inputMethodEvent(QInputMethodEvent* event)
{
    m_composing = !event->preeditString().isEmpty();
    QLineEdit::inputMethodEvent(event);
}

void MusicLineEdit::keyPressEvent(QKeyEvent* event)
{
    // A Return/Escape used to accept/dismiss an IME candidate must never send a
    // command or close the popup. The platform IME normally consumes these;
    // this guard also covers input methods that forward them to the widget.
    if (event->key() == Qt::Key_Escape && !m_composing) {
        emit escapePressed();
        event->accept();
        return;
    }
    m_compositionKey = m_composing;
    QLineEdit::keyPressEvent(event);
    m_compositionKey = false;
}
