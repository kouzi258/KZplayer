#pragma once
#include <QStringList>

// Visual reactions only: no playback, movement, docking, shell or arbitrary commands.
inline const QStringList &petReplyActions()
{
    static const QStringList actions{"none", "welcome", "pet", "dance", "sing", "peek",
        "sit-idle", "nod", "stretch", "yawn", "think", "startled", "cheer", "stomp", "tumble"};
    return actions;
}
