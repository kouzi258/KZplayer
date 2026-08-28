#ifndef LIBRARYSCANCONTROLLER_H
#define LIBRARYSCANCONTROLLER_H

#include "librarytypes.h"

#include <QObject>
class UserTaskRuntime;

class LibraryScanController final : public QObject
{
    Q_OBJECT

public:
    explicit LibraryScanController(
        UserTaskRuntime* taskRuntime,
        QObject* parent = nullptr);
    ~LibraryScanController() override;

    void requestFullScan();
    void shutdown();

signals:
    void scanFinished(const QList<LibraryReconcileResult>& results);
    void scanFailed(const QString& message);

private:
    UserTaskRuntime* m_taskRuntime = nullptr;
    bool m_shuttingDown = false;
};

#endif // LIBRARYSCANCONTROLLER_H
