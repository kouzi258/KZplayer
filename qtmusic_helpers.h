#ifndef QTMUSIC_HELPERS_H
#define QTMUSIC_HELPERS_H

#include "musiclist.h"
#include "runtimeconfig.h"
#include "themeruntime.h"
#include "themediconbutton.h"
#include "duotoneiconrenderer.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSize>
#include <QStyle>
#include <QStringList>
#include <QTextStream>
#include <QtGlobal>
#include <QUrl>
#include <QWidget>

namespace QtMusicInternal
{
inline void writeStartupTrace(const QString& s)
{
    const QString appDir = QCoreApplication::applicationDirPath();
    const QString tracePath = QDir(appDir).filePath("startup_trace.txt");
    QFile f(tracePath);
    if (f.open(QIODevice::Append | QIODevice::Text)) {
        QTextStream ts(&f);
        ts << QDateTime::currentDateTime().toString(Qt::ISODate) << " - " << s << "\n";
        ts.flush();
        f.close();
    }
}

inline void refreshStyle(QWidget* widget)
{
    if (!widget)
    {
        return;
    }

    ThemeRuntime::instance().registerWidget(widget);
    widget->update();
}

inline QLineEdit* makeAuthLineEdit(const QString& placeholder, bool password = false)
{
    auto* edit = new QLineEdit;
    edit->setProperty("authInput", true);
    edit->setPlaceholderText(placeholder);
    edit->setMinimumHeight(42);
    if (password)
    {
        edit->setEchoMode(QLineEdit::Password);
    }
    return edit;
}

inline QPushButton* makeAuthButton(const QString& text, bool primary)
{
    auto* button = new QPushButton(text);
    button->setProperty("authButton", true);
    button->setProperty("primary", primary);
    button->setMinimumHeight(42);
    button->setCursor(Qt::PointingHandCursor);
    return button;
}

inline QPushButton* makeIconButton(const QString& iconPath, const QString& tooltip)
{
    auto* button = new ThemedIconButton;
    button->setCursor(Qt::PointingHandCursor);
    button->setToolTip(tooltip);
    button->setMinimumSize(30, 30);
    button->setMaximumSize(30, 30);
    button->setProperty("chromeIconButton", true);
    button->setIconStem(
        DuotoneIconRenderer::stemFromLegacyPath(iconPath));
    button->setIconSize(QSize(18, 18));
    return button;
}

inline QString sanitizeFileName(QString fileName)
{
    fileName.replace(QRegularExpression(R"([\\/:*?"<>|])"), "_");
    return fileName.trimmed();
}

inline QUrl buildMediaBaseUrl()
{
    return QtMusicRuntime::mediaBaseUrl();
}

inline QUrl buildMailboxBaseUrl()
{
    return QtMusicRuntime::mailboxBaseUrl();
}

inline bool networkFeaturesEnabled()
{
    return QtMusicRuntime::networkFeaturesEnabled();
}

inline QUrl buildMediaEndpointUrl(const QUrl& baseUrl, const QString& path)
{
    QUrl rel(path);
    return baseUrl.resolved(rel);
}

inline void scanLocalMusicFolders(MusicList& musicList)
{
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        QDir(appDir).filePath("MUSIC"),
        QDir(appDir).filePath("musics"),
        QDir(appDir).filePath("../MUSIC"),
        QDir(appDir).filePath("../musics")
    };

    for (const QString& folderPath : candidates)
    {
        musicList.scanFromFolder(folderPath);
    }
}

inline QString localMusicImportDir()
{
    return QDir(QCoreApplication::applicationDirPath()).filePath("musics");
}
} // namespace QtMusicInternal

#endif // QTMUSIC_HELPERS_H
