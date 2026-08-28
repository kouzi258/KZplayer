#ifndef USERTASKEXECUTOR_H
#define USERTASKEXECUTOR_H

#include "usertasktypes.h"

#include <functional>

class LibraryCore;

class UserTaskExecutor final
{
public:
    using Cancelled = std::function<bool()>;
    using Progress = std::function<void(int, int, const QJsonObject&)>;

    static UserTaskExecutionResult execute(const UserTaskSnapshot& task,
                                           LibraryCore* libraryCore,
                                           const QString& taskDatabasePath,
                                           const Cancelled& cancelled,
                                           const Progress& progress);
};

#endif // USERTASKEXECUTOR_H
