#include "mobilesession.h"
#include "user_data/userdatabootstrap.h"
#include "user_data/userdataruntimecontext.h"
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QStandardPaths>

int main(int argc, char* argv[])
{
    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("QtMusic"));
    QCoreApplication::setApplicationName(QStringLiteral("QtMusicMobile"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("QtMusic"));
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    QString root = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
#ifdef Q_OS_WIN
    // A portable desktop preview keeps its mobile library beside the executable.
    const QDir previewDir(QCoreApplication::applicationDirPath());
    if (QFileInfo(previewDir.filePath(QStringLiteral("portable.flag"))).isFile())
        root = previewDir.filePath(QStringLiteral("data"));
#endif
    UserDataBootstrap bootstrap; // Retains the process lock until all runtimes are destroyed.
    UserDataBootstrapOptions options;
    options.standardDataRoot = root;
    // Deliberately never inspect the desktop executable/current directory for legacy databases.
    options.applicationDirectory = root;
    options.workingDirectory = root;
    UserDataBootstrapResult storage;
    if (!root.isEmpty()) storage = bootstrap.prepare(options);
    if (storage.status != UserDataBootstrapStatus::Ready) {
        QQmlApplicationEngine errorEngine;
        errorEngine.setInitialProperties({{"message", storage.message.isEmpty()
            ? QStringLiteral("无法安全打开应用数据目录，请关闭其他实例后重试。") : storage.message}});
        errorEngine.loadFromModule(QStringLiteral("QtMusic.Mobile"), QStringLiteral("StartupFailure"));
        if (errorEngine.rootObjects().isEmpty()) return 2;
        return app.exec();
    }
    UserDataRuntimeContext::install(storage.paths, UserDataAccessMode::ReadWrite);
    MobileSession session(root);
    QQmlApplicationEngine engine;
    engine.setInitialProperties({{QStringLiteral("session"), QVariant::fromValue(&session)}});
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule(QStringLiteral("QtMusic.Mobile"), QStringLiteral("Main"));
    return app.exec();
}
