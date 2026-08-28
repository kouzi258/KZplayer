#ifndef USERDATARUNTIMECONTEXT_H
#define USERDATARUNTIMECONTEXT_H

#include "userdatatypes.h"

class UserDataRuntimeContext final
{
public:
    static void install(const UserDataPaths& paths, UserDataAccessMode mode);
    static UserDataAccessMode accessMode();
    static UserDataPaths paths();
    static bool canWrite(QString* errorMessage = nullptr);
};

#endif // USERDATARUNTIMECONTEXT_H
