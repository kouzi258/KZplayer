#include "libraryscancontroller.h"

#include "task_core/usertaskruntime.h"

LibraryScanController::LibraryScanController(
    UserTaskRuntime* taskRuntime,
    QObject* parent)
    : QObject(parent)
    , m_taskRuntime(taskRuntime)
{
    if (!m_taskRuntime)
    {
        return;
    }
    connect(m_taskRuntime,
            &UserTaskRuntime::libraryReconcileFinished,
            this,
            [this](const QString&, const QJsonObject&) {
                if (!m_shuttingDown)
                {
                    emit scanFinished({});
                }
            });
    connect(m_taskRuntime,
            &UserTaskRuntime::libraryReconcileFailed,
            this,
            [this](const QString&, const QString& message) {
                if (!m_shuttingDown)
                {
                    emit scanFailed(message);
                }
            });
}

LibraryScanController::~LibraryScanController()
{
    shutdown();
}

void LibraryScanController::requestFullScan()
{
    if (m_shuttingDown || !m_taskRuntime)
    {
        return;
    }
    QString error;
    if (m_taskRuntime->submitLibraryReconcile(&error).isEmpty())
    {
        emit scanFailed(error);
    }
}

void LibraryScanController::shutdown()
{
    m_shuttingDown = true;
}
