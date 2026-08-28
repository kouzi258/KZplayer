#include "userdataruntimecontext.h"

#include <QMutex>
#include <QMutexLocker>

namespace
{
struct RuntimeState
{
    QMutex mutex;
    UserDataPaths paths;
    UserDataAccessMode accessMode = UserDataAccessMode::ReadWrite;
};

RuntimeState& runtimeState()
{
    static RuntimeState state;
    return state;
}
}

void UserDataRuntimeContext::install(const UserDataPaths& paths,
                                     UserDataAccessMode mode)
{
    RuntimeState& state = runtimeState();
    const QMutexLocker locker(&state.mutex);
    state.paths = paths;
    state.accessMode = mode;
}

UserDataAccessMode UserDataRuntimeContext::accessMode()
{
    RuntimeState& state = runtimeState();
    const QMutexLocker locker(&state.mutex);
    return state.accessMode;
}

UserDataPaths UserDataRuntimeContext::paths()
{
    RuntimeState& state = runtimeState();
    const QMutexLocker locker(&state.mutex);
    return state.paths;
}

bool UserDataRuntimeContext::canWrite(QString* errorMessage)
{
    if (accessMode() == UserDataAccessMode::ReadWrite)
    {
        if (errorMessage)
        {
            errorMessage->clear();
        }
        return true;
    }

    if (errorMessage)
    {
        *errorMessage = QStringLiteral("数据库处于只读恢复模式");
    }
    return false;
}
