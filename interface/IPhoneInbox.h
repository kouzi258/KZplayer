#pragma once
#include <QtPlugin>

// Optional desktop capability. Neither the Android client nor a remote path
// chooses the destination directory.
class IPhoneInbox {
public:
    virtual ~IPhoneInbox() = default;
    virtual QString inboxDirectory() const = 0;
    virtual void receivedAudio(const QString& localPath) = 0;
};
Q_DECLARE_INTERFACE(IPhoneInbox, "com.qtmusic.IPhoneInbox/1.0")
