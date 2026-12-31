#include "widgets/pageinsets.h"
#include "widgets/libraryart.h"
#include "themeswitcherplugin.h"
#include "qtmusic_tool_readme.h"
#include "themehelper.h"
#include "widgets/pagetransitioncontroller.h"

#include <QIcon>
#include <QLabel>
#include <QLayoutItem>
#include <QPushButton>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QScrollArea>
#include <QFileDialog>
#include "widgets/musicfeedback.h"
#include <QWidget>
#include <QPainter>
#include <QPainterPath>
#include <QImageReader>
#include <QEvent>
#include <QTimer>
#include <algorithm>

namespace {
QImage readScene(const QString& path)
{
    QImageReader reader(path);
    const auto size = reader.size();
    if (size.isValid()) reader.setScaledSize(size.scaled(224, 80, Qt::KeepAspectRatioByExpanding));
    return reader.read();
}

QIcon themePreview(const QtMusicTheme::ThemeConfig& theme, const QImage& image = {})
{
    QPixmap preview(244, 136);
    preview.fill(Qt::transparent);
    preview.setDevicePixelRatio(2);
    QPainter p(&preview);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addRoundedRect(QRectF(1, 1, 112, 66), 7, 7);
    p.setClipPath(clip);
    p.fillPath(clip, theme.backgroundColor);
    if (!image.isNull())
        p.drawImage(QRectF(1, 1, 112, 40), image,
                    QRectF(image.width() - 224, (image.height() - 80) / 2, 224, 80));
    else {
        QLinearGradient colors(0, 0, 112, 40);
        colors.setColorAt(0, theme.accentColor);
        colors.setColorAt(1, theme.accentSecondaryColor);
        p.fillRect(QRectF(1, 1, 112, 40), colors);
    }
    p.setPen(Qt::NoPen);
    p.setBrush(theme.accentColor);
    p.drawEllipse(QPointF(14, 54), 7, 7);
    p.setBrush(theme.backgroundColor);
    p.drawPolygon(QPolygonF{{12, 51}, {17, 54}, {12, 57}});
    p.fillRect(QRectF(27, 50, 35, 2), theme.textColor);
    p.fillRect(QRectF(27, 56, 24, 2), theme.textSecondaryColor);
    p.setBrush(theme.accentColor);
    p.drawEllipse(QPointF(90, 54), 4, 4);
    p.setBrush(theme.accentSecondaryColor);
    p.drawEllipse(QPointF(102, 54), 4, 4);
    p.setClipping(false);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(theme.borderColor, 0.8));
    p.drawPath(clip);
    p.end();
    return QIcon(preview);
}
}

ThemeSwitcherPlugin::ThemeSwitcherPlugin(QObject* parent)
    : QObject(parent)
    , m_core(nullptr)
{
    m_previewTimer.setSingleShot(true);
    m_previewTimer.setInterval(8);
    connect(&m_previewTimer, &QTimer::timeout, this, &ThemeSwitcherPlugin::loadNextPreview);
}

ThemeSwitcherPlugin::~ThemeSwitcherPlugin()
{
    cleanup();
}

QString ThemeSwitcherPlugin::name() const { return QStringLiteral("Theme Switcher"); }
QString ThemeSwitcherPlugin::version() const { return QStringLiteral("0.1.0"); }
QString ThemeSwitcherPlugin::description() const { return QStringLiteral("Switches QtMusic host and plugin themes."); }
QString ThemeSwitcherPlugin::author() const { return QStringLiteral("QtMusic"); }
void ThemeSwitcherPlugin::setCore(IBasePlugin* core) { m_core = core; }
IBasePlugin* ThemeSwitcherPlugin::core() const { return m_core; }
QStringList ThemeSwitcherPlugin::dependencies() const { return {}; }
IBaseEventBus* ThemeSwitcherPlugin::eventManager() const { return m_core ? m_core->eventManager() : nullptr; }
IDatabaseManager* ThemeSwitcherPlugin::databaseManager() const { return m_core ? m_core->databaseManager() : nullptr; }
ILogManager* ThemeSwitcherPlugin::logManager() const { return m_core ? m_core->logManager() : nullptr; }
IHttpClientManager* ThemeSwitcherPlugin::httpClientManager() const { return m_core ? m_core->httpClientManager() : nullptr; }
IConfigManager* ThemeSwitcherPlugin::configManager() const { return m_core ? m_core->configManager() : nullptr; }
IThemeManager* ThemeSwitcherPlugin::themeManager() const { return m_core ? m_core->themeManager() : nullptr; }

bool ThemeSwitcherPlugin::initialize()
{
    buildPage();
    return true;
}

bool ThemeSwitcherPlugin::startPlugin()
{
    if (!m_page)
    {
        buildPage();
    }
    if (themeManager() && m_page)
    {
        themeManager()->registerWidget(QStringLiteral("qt_music.theme_switcher"), m_page);
    }
    // initialize() already builds the thumbnails. A different host may
    // provide a new list on restart.
    const auto themes = themeManager() ? themeManager()->availableThemes() : QStringList();
    if (m_themeOrder != themes)
        rebuildThemeChoices();
    m_running = true;
    refreshState();
    return true;
}

bool ThemeSwitcherPlugin::stopPlugin()
{
    m_running = false;
    return true;
}

QByteArray ThemeSwitcherPlugin::toolReadme() const { return QByteArray(qtMusicToolReadme); }

QJsonObject ThemeSwitcherPlugin::invokeTool(const QString& command, const QJsonObject& args, QString* error)
{
    auto* themes = themeManager();
    if (!m_running || !m_page || !themes) { *error = "PLUGIN_TOOL_UNAVAILABLE"; return {}; }
    const auto available = themes->availableThemes();
    if (command == "plugin.theme.set") {
        const auto id = args.value("id").toString();
        if (!available.contains(id)) { *error = "THEME_UNAVAILABLE"; return {}; }
        applyTheme(id);
        if (themes->currentTheme() != id) { *error = "THEME_UNAVAILABLE"; return {}; }
    } else if (command != "plugin.theme.list") {
        *error = "UNKNOWN_COMMAND";
        return {};
    }
    const auto current = themes->currentTheme();
    auto message = tr("当前主题为%1。").arg(displayNameForTheme(current).section(" · ", 0, 0));
    if (command == "plugin.theme.list") {
        QStringList labels;
        for (const auto& id : available) labels << displayNameForTheme(id).section(" · ", 0, 0);
        message += tr("可选主题有%1。").arg(labels.join("、"));
    }
    return {{"id",current},{"message",message}};
}

void ThemeSwitcherPlugin::cleanup()
{
    m_running = false;
    m_previewTimer.stop();
    m_pendingScenes.clear();
    m_themeOrder.clear();
    m_themeButtons.clear();
    m_choicesLayout = nullptr;
    if (m_page)
    {
        delete m_page;
        m_page = nullptr;
    }
}

QWidget* ThemeSwitcherPlugin::widget() const
{
    return m_page;
}

QString ThemeSwitcherPlugin::widgetTitle() const
{
    return QStringLiteral("主题中心");
}

QIcon ThemeSwitcherPlugin::widgetIcon() const
{
    return QIcon(QStringLiteral(":/images/skin.png"));
}

QString ThemeSwitcherPlugin::widgetIconStem() const
{
    return QStringLiteral("skin");
}

void ThemeSwitcherPlugin::buildPage()
{
    if (m_page)
    {
        return;
    }

    auto* page = new QWidget;
    page->setObjectName(QStringLiteral("themeSwitcherPage"));
    page->setProperty("pluginPage", true);
    m_page = page;
    page->installEventFilter(this);

    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(28, 28, 28, 28);
    layout->setSpacing(14);
    PageInsets::apply(page, 960);

    auto* title = new QLabel(QStringLiteral("主题中心"));
    title->setObjectName(QStringLiteral("themeSwitcherTitle"));
    title->setProperty("textRole", QStringLiteral("title"));
    m_currentLabel = new QLabel;
    m_currentLabel->setObjectName(QStringLiteral("themeSwitcherCurrent"));
    m_currentLabel->setProperty("textRole", QStringLiteral("secondary"));

    auto* choices = new QWidget(page);
    choices->setObjectName(QStringLiteral("themeSwitcherChoices"));
    m_choicesLayout = new QGridLayout(choices);
    m_choicesLayout->setContentsMargins(0, 0, 0, 0);
    m_choicesLayout->setSpacing(14);
    m_choicesLayout->setColumnStretch(0,1);
    m_choicesLayout->setColumnStretch(1,1);
    m_choicesLayout->setAlignment(Qt::AlignTop);
    auto* scroll = new QScrollArea(page);
    scroll->setObjectName(QStringLiteral("themeChoicesScroll"));
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setWidget(choices);
    scroll->viewport()->installEventFilter(this);

    auto* heading = new QHBoxLayout;
    heading->addWidget(title);
    heading->addStretch();
    auto* background = new QPushButton(QStringLiteral("更换背景图…"),page);
    background->setObjectName(QStringLiteral("themeBackgroundButton"));
    background->setToolTip(QStringLiteral("为当前主题选择图片，立即生效并保存到主题 JSON。"));
    background->setEnabled(themeManager() != nullptr);
    connect(background,&QPushButton::clicked,this,&ThemeSwitcherPlugin::chooseBackgroundImage);
    heading->addWidget(background);
    layout->addLayout(heading);
    layout->addWidget(m_currentLabel);
    layout->addWidget(scroll,1);

    rebuildThemeChoices();
    PageTransitionController::watch(page);
}

void ThemeSwitcherPlugin::rebuildThemeChoices()
{
    if (!m_choicesLayout)
    {
        return;
    }

    m_previewTimer.stop();
    m_pendingScenes.clear();
    m_themeButtons.clear();
    m_themeOrder.clear();
    while (QLayoutItem* item = m_choicesLayout->takeAt(0))
    {
        delete item->widget();
        delete item;
    }

    const QStringList themeIds =
        themeManager() ? themeManager()->availableThemes()
                       : QStringList();
    int choiceIndex = 0;
    for (const QString& themeId : themeIds)
    {
        const QString normalizedId =
            themeId.trimmed().toLower();
        if (normalizedId.isEmpty())
        {
            continue;
        }

        auto* button = new QPushButton(
            displayNameForTheme(normalizedId).replace(QStringLiteral(" · "), QStringLiteral("\n")),
            m_page);
        button->setObjectName(
            QStringLiteral("themeChoiceButton"));
        button->setProperty("themeChoice", true);
        button->setProperty("themeId", normalizedId);
        button->setCheckable(true);
        button->setFixedHeight(108);
        button->setCursor(Qt::PointingHandCursor);
        const auto theme = QtMusicTheme::themeById(normalizedId);
        button->setIcon(themePreview(theme));
        const auto path = LibraryArt::image(theme.backgroundColor, theme.sceneImage);
        auto entry = std::find_if(m_pendingScenes.begin(), m_pendingScenes.end(),
            [&](const auto& batch) { return batch.first == path; });
        if (entry == m_pendingScenes.end()) m_pendingScenes.append({path, QStringList{normalizedId}});
        else entry->second.append(normalizedId);
        button->setIconSize(QSize(122,68));
        button->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        m_choicesLayout->addWidget(button,choiceIndex/2,choiceIndex%2);
        ++choiceIndex;
        m_themeButtons.insert(normalizedId, button);
        m_themeOrder.append(normalizedId);
        connect(button,
                &QPushButton::clicked,
                this,
                [this, normalizedId]() {
            applyTheme(normalizedId);
        });
    }
    reflowChoices();
    if (m_page->isVisible() && !m_pendingScenes.isEmpty()) m_previewTimer.start();
}

void ThemeSwitcherPlugin::loadNextPreview()
{
    if (!m_page || !m_page->isVisible() || m_pendingScenes.isEmpty()) return;
    // Draw the palettes immediately. Decode at most one distinct landscape
    // per tick, sharing it across variants and starting with the first card.
    const auto batch = m_pendingScenes.takeFirst();
    const auto image = readScene(batch.first);
    for (const auto& id : batch.second)
        if (auto* button = m_themeButtons.value(id).data())
            button->setIcon(themePreview(QtMusicTheme::themeById(id), image));
    if (!m_pendingScenes.isEmpty()) m_previewTimer.start();
}

void ThemeSwitcherPlugin::reflowChoices()
{
    if (!m_page || !m_choicesLayout) return;
    auto* scroll = m_page->findChild<QScrollArea*>(QStringLiteral("themeChoicesScroll"));
    const int columns = scroll && scroll->viewport()->width() >= 650 ? 2 : 1;
    while (auto* item = m_choicesLayout->takeAt(0)) delete item;
    m_choicesLayout->setColumnStretch(1, columns == 2 ? 1 : 0);
    int index=0;
    for (const auto& id : m_themeOrder) if (m_themeButtons.value(id)) {
        m_choicesLayout->addWidget(m_themeButtons.value(id), index / columns, index % columns);
        ++index;
    }
}

bool ThemeSwitcherPlugin::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_page) {
        if (event->type() == QEvent::Show && !m_pendingScenes.isEmpty()) m_previewTimer.start();
        if (event->type() == QEvent::Hide) m_previewTimer.stop();
    }
    if (event->type() == QEvent::Resize) QTimer::singleShot(0, this, [this] { reflowChoices(); });
    return QObject::eventFilter(watched,event);
}

void ThemeSwitcherPlugin::applyTheme(const QString& themeId)
{
    if (themeManager())
    {
        themeManager()->setTheme(themeId);
    }
    refreshState();
}

void ThemeSwitcherPlugin::chooseBackgroundImage()
{
    if (!themeManager()) return;
    const QString file = QFileDialog::getOpenFileName(m_page,QStringLiteral("选择当前主题的背景图"),{},
        QStringLiteral("背景图片 (*.png *.jpg *.jpeg *.webp *.bmp)"));
    if (file.isEmpty()) return;
    QString error;
    if (!themeManager()->setBackgroundImage(file,&error)) {
        MusicFeedback::warning(m_page,QStringLiteral("无法更换背景图"),error);
        return;
    }
    const auto id = themeManager()->currentTheme();
    if (auto* button = m_themeButtons.value(id).data()) {
        for (auto& batch : m_pendingScenes) batch.second.removeAll(id);
        m_pendingScenes.removeIf([](const auto& batch) { return batch.second.isEmpty(); });
        const auto theme = QtMusicTheme::themeById(id);
        button->setIcon(themePreview(theme, readScene(LibraryArt::image(theme.backgroundColor, theme.sceneImage))));
    }
    refreshState();
}

void ThemeSwitcherPlugin::refreshState()
{
    const ThemeSnapshot snapshot = themeManager() ? themeManager()->currentSnapshot() : ThemeSnapshot{};
    const QString themeId = snapshot.themeId.isEmpty() ? QStringLiteral("unknown") : snapshot.themeId;
    if (m_currentLabel)
    {
        m_currentLabel->setText(QStringLiteral("正在使用「%1」")
            .arg(displayNameForTheme(themeId).section(QStringLiteral(" · "), 0, 0)));
    }
    setChoiceState(themeId);
}

void ThemeSwitcherPlugin::setChoiceState(const QString& themeId)
{
    for (auto iterator = m_themeButtons.begin();
         iterator != m_themeButtons.end();
         ++iterator)
    {
        if (iterator.value())
        {
            iterator.value()->setChecked(
                iterator.key() == themeId);
        }
    }
    if (m_page)
    {
        m_page->update();
    }
}

QString ThemeSwitcherPlugin::displayNameForTheme(
    const QString& themeId) const
{
    if (themeId == QStringLiteral("midnight_forest")) return QStringLiteral("午夜森林 · 松绿与柔金");
    if (themeId == QStringLiteral("stage_dark")) return QStringLiteral("月下行舟 · 深蓝与琥珀色");
    if (themeId == QStringLiteral("studio_light")) return QStringLiteral("湖畔日落 · 暖白与陶土色");
    if (themeId == QStringLiteral("warm_paper")) return QStringLiteral("暖纸 · 奶油纸色与陶土红");
    if (themeId == QStringLiteral("cyberpunk")) return QStringLiteral("赛博朋克 · 雨夜都市 / 霓虹玻璃");
    if (themeId == QStringLiteral("tavern_adventure")) return QStringLiteral("酒馆冒险 · 深木棕与烛光金");
    QStringList words =
        themeId.split(QLatin1Char('_'), Qt::SkipEmptyParts);
    for (QString& word : words)
    {
        if (!word.isEmpty())
        {
            word[0] = word.at(0).toUpper();
        }
    }
    return words.isEmpty() ? themeId : words.join(QLatin1Char(' '));
}
