#pragma once
#include "petanimation.h"
#include <QMovie>
#include <QPointer>
#include <QSet>

namespace DesktopPet {

// One decoder per active timeline. The desktop and in-page preview use the
// same entrance, landing and loop rules, including the timed idle blink.
class PetClipPlayer final : public QObject
{
    Q_OBJECT
public:
    explicit PetClipPlayer(QObject* parent = nullptr) : QObject(parent) {}
    void play(Action action, bool bottomPeek = false, const QString& danceFile = {});
    void clear();
    QMovie* movie() const { return m_movie.data(); }
    Action action() const { return m_action; }
    bool settled() const { return m_settled; }
    bool inEntry() const { return m_movie && m_part == Part::Entry; }
    bool inLoop() const { return m_movie && m_part == Part::Loop; }
    bool returning() const { return m_movie && m_part == Part::Return; }

signals:
    void frameChanged();
    void landed();

private:
    enum class Part { Entry, Body, Return, Loop, Custom };
    bool startPart(Part part, const QString& name);
    void finishPart();
    void dropMovie();

    QPointer<QMovie> m_movie;
    QSet<QString> m_failed;
    Action m_action = Action::Idle;
    Part m_part = Part::Body;
    bool m_bottomPeek = false;
    bool m_settled = false;
    QString m_danceFile;
};
}
