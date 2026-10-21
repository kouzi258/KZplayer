#include "themeswitcherplugin.h"

#include <QIcon>
#include <QLabel>
#include <QLayoutItem>
#include <QPushButton>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QScrollArea>
#include <QFileDialog>
#include <QMessageBox>
#include <QWidget>

ThemeSwitcherPlugin::ThemeSwitcherPlugin(QObject* parent)
    : QObject(parent)
    , m_core(nullptr)
{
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
    rebuildThemeChoices();
    refreshState();
    return true;
}

bool ThemeSwitcherPlugin::stopPlugin()
{
    return true;
}

void ThemeSwitcherPlugin::cleanup()
{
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
    return QStringLiteral("Theme");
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

    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(28, 28, 28, 28);
    layout->setSpacing(14);

    auto* title = new QLabel(QStringLiteral("主题中心"));
    title->setObjectName(QStringLiteral("themeSwitcherTitle"));
    title->setProperty("textRole", QStringLiteral("title"));
    auto* subtitle = new QLabel(
        QStringLiteral("选择一套主题，宿主与所有插件页面会同步更新。"));
    subtitle->setObjectName(QStringLiteral("themeSwitcherSubtitle"));
    subtitle->setProperty("textRole", QStringLiteral("secondary"));
    subtitle->setWordWrap(true);
    m_currentLabel = new QLabel;
    m_currentLabel->setObjectName(QStringLiteral("themeSwitcherCurrent"));
    m_currentLabel->setProperty("textRole", QStringLiteral("secondary"));

    auto* choices = new QWidget(page);
    choices->setObjectName(QStringLiteral("themeSwitcherChoices"));
    m_choicesLayout = new QGridLayout(choices);
    m_choicesLayout->setContentsMargins(0, 0, 0, 0);
    m_choicesLayout->setSpacing(18);
    m_choicesLayout->setColumnStretch(0,1);
    m_choicesLayout->setColumnStretch(1,1);
    m_choicesLayout->setAlignment(Qt::AlignTop);
    auto* scroll = new QScrollArea(page);
    scroll->setObjectName(QStringLiteral("themeChoicesScroll"));
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setWidget(choices);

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
    layout->addWidget(subtitle);
    layout->addSpacing(10);
    layout->addWidget(scroll,1);
    layout->addWidget(m_currentLabel);

    rebuildThemeChoices();
}

void ThemeSwitcherPlugin::rebuildThemeChoices()
{
    if (!m_choicesLayout)
    {
        return;
    }

    m_themeButtons.clear();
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
        button->setMinimumHeight(110);
        button->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        m_choicesLayout->addWidget(button,choiceIndex/2,choiceIndex%2);
        ++choiceIndex;
        m_themeButtons.insert(normalizedId, button);
        connect(button,
                &QPushButton::clicked,
                this,
                [this, normalizedId]() {
            applyTheme(normalizedId);
        });
    }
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
        QMessageBox::warning(m_page,QStringLiteral("无法更换背景图"),error);
        return;
    }
    refreshState();
}

void ThemeSwitcherPlugin::refreshState()
{
    const ThemeSnapshot snapshot = themeManager() ? themeManager()->currentSnapshot() : ThemeSnapshot{};
    const QString themeId = snapshot.themeId.isEmpty() ? QStringLiteral("unknown") : snapshot.themeId;
    if (m_currentLabel)
    {
        m_currentLabel->setText(
            QStringLiteral("当前主题：%1")
                .arg(snapshot.displayName.isEmpty()
                         ? displayNameForTheme(themeId)
                         : snapshot.displayName));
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
    if (themeId == QStringLiteral("stage_dark")) return QStringLiteral("暗色舞台 · 经典深色与舞台蓝");
    if (themeId == QStringLiteral("studio_light")) return QStringLiteral("明亮工作室 · 清爽浅色与自然光");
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
