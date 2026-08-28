#ifndef USERDATABOOTSTRAP_H
#define USERDATABOOTSTRAP_H

#include "userdatatypes.h"

#include <memory>

class QLockFile;

class UserDataBootstrap final
{
public:
    UserDataBootstrap();
    ~UserDataBootstrap();

    UserDataBootstrap(const UserDataBootstrap&) = delete;
    UserDataBootstrap& operator=(const UserDataBootstrap&) = delete;

    UserDataBootstrapResult prepare(const UserDataBootstrapOptions& options);

private:
    std::unique_ptr<QLockFile> m_lockFile;
};

#endif // USERDATABOOTSTRAP_H
