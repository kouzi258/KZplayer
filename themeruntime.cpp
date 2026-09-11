#include "themeruntime.h"

#include <QApplication>
#include <QFont>
#include <QPalette>
#include <QStyleFactory>
#include <QWidget>

#include <utility>

namespace
{
void setPaletteColor(QPalette& palette,
                     QPalette::ColorRole role,
                     const QColor& color)
{
    palette.setColor(QPalette::Active, role, color);
    palette.setColor(QPalette::Inactive, role, color);
    palette.setColor(QPalette::Disabled, role, color);
}

QColor tokenColor(const ThemeSnapshot& snapshot,
                  const QString& name,
                  const QColor& fallback)
{
    const QColor color(snapshot.tokens.value(name).toString());
    return color.isValid() ? color : fallback;
}

QColor contrastText(const QColor& background)
{
    const int luminance = (background.red() * 299
                           + background.green() * 587
                           + background.blue() * 114) / 1000;
    return luminance < 150 ? QColor(QStringLiteral("#FFFFFF"))
                           : QColor(QStringLiteral("#17201C"));
}

QString rgbaCss(const QColor& color, int alpha)
{
    return QStringLiteral("rgba(%1, %2, %3, %4)")
        .arg(color.red())
        .arg(color.green())
        .arg(color.blue())
        .arg(qBound(0, alpha, 255));
}

QString themeStyleSheet(const QtMusicTheme::ThemeConfig& theme)
{
    QString style = QStringLiteral(R"QSS(
QWidget {
    color: @TEXT@;
    selection-background-color: @ACCENT@;
    selection-color: @HIGHLIGHTED_TEXT@;
}

QWidget#QtMusic {
    background: @WINDOW@;
    border: 5px solid @FRAME_BORDER@;
}

QFrame#headerBar {
    background: @PANEL@;
    border: none;
    border-bottom: 2px solid @DIVIDER@;
}

QFrame#navigationRail {
    background: @PANEL@;
    border: none;
    border-right: 2px solid @DIVIDER@;
}

QFrame#contentFrame {
    background: @WINDOW@;
    border: none;
}

QFrame#playbackBar {
    background: @ELEVATED@;
    border: none;
    border-top: 2px solid @DIVIDER@;
}

QWidget#immersiveContent,
QWidget#immersiveCenterColumn,
QWidget#immersiveLyricsColumn,
QFrame#immersiveTrackMeta,
QFrame#immersiveTransportBar {
    background: transparent;
    border: none;
}

QFrame#immersiveQueuePanel {
    background: @PANEL_GLASS@;
    border: 2px solid @BORDER@;
    border-radius: @RADIUS_LG@px;
}

QListWidget#immersiveQueueList {
    background: transparent;
    alternate-background-color: transparent;
    border: none;
    border-radius: @RADIUS_MD@px;
}

QListWidget#immersiveQueueList::item {
    border: 1px solid transparent;
    border-radius: @RADIUS_MD@px;
    padding: 7px 9px;
}

QListWidget#immersiveQueueList::item:selected {
    background: @LIST_SELECTED@;
    border-color: @ACCENT@;
}

QPushButton#immersiveBackButton {
    background: @PANEL_GLASS@;
    border: 1px solid @BORDER@;
    border-radius: @RADIUS_MD@px;
    padding: 6px 14px;
}

QPushButton#immersiveBackButton:hover {
    background: @BUTTON_HOVER@;
    border-color: @ACCENT@;
}

QPushButton[themeChoice="true"] {
    min-height: 62px;
    background: @PANEL@;
    border: 1px solid @BORDER@;
    border-radius: @RADIUS_MD@px;
    padding: 10px 14px;
    text-align: left;
}

QPushButton[themeChoice="true"]:hover {
    background: @LIST_HOVER@;
    border-color: @BORDER_STRONG@;
}

QPushButton[themeChoice="true"]:checked {
    background: @LIST_SELECTED@;
    border: 2px solid @ACCENT@;
}

QLabel#immersiveBrand {
    color: @TEXT_SECONDARY@;
    font-weight: 600;
}

QLabel#immersiveTrackState {
    color: @ACCENT@;
    font-weight: 600;
}

QLabel#immersiveTrackTitle {
    font-size: 26px;
    font-weight: 700;
}

QLabel#immersiveCompactLyric {
    color: @TEXT_SECONDARY@;
    font-size: 13px;
}

QLabel#immersivePlaybackError {
    color: @DANGER@;
}

QFrame[pageHeader="true"] {
    background: transparent;
    border: none;
    border-bottom: 1px solid @DIVIDER@;
    padding-bottom: 8px;
}

QFrame#lanConnectionBar {
    background: @ELEVATED@;
    border: 1px solid @BORDER@;
    border-radius: @RADIUS_MD@px;
}

QFrame#serverPanel {
    background: @PANEL@;
    border: 2px solid @BORDER@;
    border-radius: @RADIUS_MD@px;
}

QListWidget#serverList {
    background: transparent;
    border: none;
    border-radius: 0;
}

QListWidget#serverList::item {
    border-left: 3px solid transparent;
    border-radius: @RADIUS_SM@px;
    padding: 10px 9px;
}

QListWidget#serverList::item:selected {
    background: @LIST_SELECTED@;
    border-left-color: @ACCENT_SECONDARY@;
}

QFrame#lanStatusPanel {
    background: @PANEL@;
    border: 1px solid @BORDER@;
    border-left: 4px solid @ACCENT_SECONDARY@;
    border-radius: @RADIUS_MD@px;
}

QFrame#lanToolBar {
    background: transparent;
    border: none;
}

QWidget#emptyStatePage {
    background: @PANEL@;
    border: 2px solid @BORDER@;
    border-radius: @RADIUS_MD@px;
}

QLabel#lanEmptyState {
    color: @TEXT@;
    font-size: 18px;
    font-weight: 600;
}

QLabel#lanEmptyStateHint {
    color: @TEXT_SECONDARY@;
}

QLabel[textRole="sectionTitle"] {
    color: @TEXT@;
    font-size: 12px;
    font-weight: 600;
}

QLineEdit, QPlainTextEdit, QTextEdit, QSpinBox, QDoubleSpinBox, QComboBox {
    background: @PANEL@;
    color: @TEXT@;
    border: 1px solid @BORDER@;
    border-radius: @RADIUS_SM@px;
    padding: 6px 10px;
    selection-background-color: @ACCENT@;
}

QLineEdit:hover, QPlainTextEdit:hover, QTextEdit:hover,
QSpinBox:hover, QDoubleSpinBox:hover, QComboBox:hover {
    border-color: @ACCENT_SECONDARY@;
}

QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus,
QSpinBox:focus, QDoubleSpinBox:focus, QComboBox:focus {
    border: 2px solid @ACCENT@;
    padding: 5px 9px;
}

QPushButton {
    background: @ELEVATED@;
    color: @TEXT@;
    border: 1px solid @BORDER@;
    border-radius: @RADIUS_SM@px;
    padding: 6px 12px;
}

QPushButton:hover {
    background: @BUTTON_HOVER@;
    border-color: @ACCENT@;
}

QPushButton:pressed, QPushButton:checked {
    background: @LIST_SELECTED@;
    border-color: @ACCENT_SECONDARY@;
}

QPushButton:disabled {
    color: @TEXT_SECONDARY@;
    background: @WINDOW@;
    border-color: @BORDER@;
}

QPushButton[primary="true"] {
    background: @ACCENT@;
    color: @HIGHLIGHTED_TEXT@;
    border-color: @ACCENT@;
    font-weight: 600;
}

QPushButton[primary="true"]:hover {
    background: @ACCENT_SECONDARY@;
    border-color: @ACCENT_SECONDARY@;
}

QPushButton[primary="true"]:disabled {
    background: @ELEVATED@;
    color: @TEXT_SECONDARY@;
    border-color: @BORDER@;
}

QPushButton[quietAction="true"] {
    background: transparent;
    color: @TEXT_SECONDARY@;
}

QPushButton[quietAction="true"]:hover {
    color: @TEXT@;
    background: @BUTTON_HOVER@;
}

QSplitter::handle {
    background: transparent;
    width: 10px;
}

QPushButton[chromeIconButton="true"],
QPushButton#min, QPushButton#max, QPushButton#quit {
    background: transparent;
    border: 1px solid transparent;
    padding: 0;
}

QPushButton[chromeIconButton="true"]:hover,
QPushButton#min:hover, QPushButton#max:hover {
    background: @BUTTON_HOVER@;
    border-color: @BORDER@;
}

QLabel#mailboxUnreadBadge {
    background: @DANGER@;
    border: 2px solid @PANEL@;
    border-radius: 5px;
}

QPushButton#quit:hover {
    background: @DANGER_BACKGROUND@;
    border-color: @DANGER@;
    color: @DANGER_TEXT@;
}

QListWidget, QTreeWidget, QTableWidget, QTableView, QListView {
    background: @PANEL@;
    alternate-background-color: @ELEVATED@;
    color: @TEXT@;
    border: 2px solid @BORDER@;
    border-radius: @RADIUS_MD@px;
    gridline-color: @BORDER@;
    outline: none;
}

QListWidget::item, QTreeWidget::item, QTableWidget::item,
QTableView::item, QListView::item {
    border: none;
    padding: 5px;
}

QListWidget::item:hover, QTreeWidget::item:hover,
QTableWidget::item:hover, QTableView::item:hover,
QListView::item:hover {
    background: @LIST_HOVER@;
}

QListWidget::item:selected, QTreeWidget::item:selected,
QTableWidget::item:selected, QTableView::item:selected,
QListView::item:selected {
    background: @LIST_SELECTED@;
    color: @TEXT@;
}

QHeaderView::section {
    background: @ELEVATED@;
    color: @TEXT_SECONDARY@;
    border: none;
    border-bottom: 1px solid @BORDER@;
    padding: 8px;
    font-weight: 600;
}

QScrollBar:vertical {
    background: @SCROLL_TRACK@;
    width: 10px;
    margin: 0;
    border: none;
}

QScrollBar:horizontal {
    background: @SCROLL_TRACK@;
    height: 10px;
    margin: 0;
    border: none;
}

QScrollBar::handle {
    background: @SCROLL_HANDLE@;
    border-radius: 4px;
    min-width: 24px;
    min-height: 24px;
}

QScrollBar::handle:hover {
    background: @ACCENT_SECONDARY@;
}

QScrollBar::add-line, QScrollBar::sub-line,
QScrollBar::add-page, QScrollBar::sub-page {
    width: 0;
    height: 0;
    background: transparent;
    border: none;
}

QSlider::groove:horizontal {
    height: 4px;
    background: @BORDER@;
    border-radius: 2px;
}

QSlider::sub-page:horizontal {
    background: @ACCENT@;
    border-radius: 2px;
}

QSlider::handle:horizontal {
    width: 14px;
    margin: -5px 0;
    border-radius: 7px;
    background: @ACCENT_SECONDARY@;
    border: 2px solid @PANEL@;
}

QToolTip {
    background: @ELEVATED@;
    color: @TEXT@;
    border: 1px solid @BORDER_STRONG@;
    border-radius: @RADIUS_SM@px;
    padding: 5px 8px;
}
)QSS");

    style.replace(QStringLiteral("@WINDOW@"),
                  theme.backgroundColor.name(QColor::HexRgb));
    style.replace(QStringLiteral("@PANEL@"),
                  theme.panelColor.name(QColor::HexRgb));
    style.replace(QStringLiteral("@PANEL_GLASS@"),
                  rgbaCss(theme.panelColor, 214));
    style.replace(QStringLiteral("@ELEVATED@"),
                  theme.elevatedColor.name(QColor::HexRgb));
    style.replace(QStringLiteral("@TEXT@"),
                  theme.textColor.name(QColor::HexRgb));
    style.replace(QStringLiteral("@TEXT_SECONDARY@"),
                  theme.textSecondaryColor.name(QColor::HexRgb));
    style.replace(QStringLiteral("@ACCENT@"),
                  theme.accentColor.name(QColor::HexRgb));
    style.replace(QStringLiteral("@ACCENT_SECONDARY@"),
                  theme.accentSecondaryColor.name(QColor::HexRgb));
    style.replace(QStringLiteral("@BORDER@"),
                  theme.borderColor.name(QColor::HexRgb));
    style.replace(QStringLiteral("@FRAME_BORDER@"),
                  theme.frameBorderColor.name(QColor::HexRgb));
    style.replace(QStringLiteral("@DIVIDER@"),
                  theme.dividerColor.name(QColor::HexRgb));
    style.replace(QStringLiteral("@BORDER_STRONG@"),
                  theme.borderColor.darker(118).name(QColor::HexRgb));
    style.replace(QStringLiteral("@SCROLL_TRACK@"),
                  theme.scrollTrackColor.name(QColor::HexRgb));
    style.replace(QStringLiteral("@SCROLL_HANDLE@"),
                  theme.scrollHandleColor.name(QColor::HexRgb));
    style.replace(QStringLiteral("@DANGER@"),
                  theme.dangerColor.name(QColor::HexRgb));
    style.replace(QStringLiteral("@DANGER_TEXT@"),
                  theme.dangerTextColor.name(QColor::HexRgb));
    style.replace(QStringLiteral("@DANGER_BACKGROUND@"),
                  theme.dangerBackgroundColor);
    style.replace(QStringLiteral("@BUTTON_HOVER@"),
                  theme.buttonHoverColor);
    style.replace(QStringLiteral("@LIST_HOVER@"),
                  theme.listHoverColor);
    style.replace(QStringLiteral("@LIST_SELECTED@"),
                  theme.listSelectedColor);
    style.replace(QStringLiteral("@HIGHLIGHTED_TEXT@"),
                  contrastText(theme.accentColor).name(QColor::HexRgb));
    style.replace(QStringLiteral("@RADIUS_SM@"),
                  QString::number(theme.radiusSm));
    style.replace(QStringLiteral("@RADIUS_MD@"),
                  QString::number(theme.radiusMd));
    style.replace(QStringLiteral("@RADIUS_LG@"),
                  QString::number(theme.radiusLg));
    return style;
}
}

ThemeRuntime& ThemeRuntime::instance()
{
    static ThemeRuntime runtime;
    return runtime;
}

ThemeRuntime::ThemeRuntime(QObject* parent)
    : QObject(parent)
{
}

void ThemeRuntime::apply(QApplication& application,
                         const QtMusicTheme::ThemeConfig& theme)
{
    const QWidgetList topLevels = application.topLevelWidgets();
    for (QWidget* topLevel : topLevels)
    {
        if (topLevel)
        {
            topLevel->setUpdatesEnabled(false);
        }
    }

    if (!m_fusionInstalled)
    {
        if (QStyle* fusion = QStyleFactory::create(QStringLiteral("Fusion")))
        {
            application.setStyle(fusion);
        }
        m_fusionInstalled = true;
    }

    const QVariantMap nextTokens = QtMusicTheme::tokenMap(theme);
    const bool changed = m_snapshot.revision == 0
        || m_snapshot.themeId != theme.id
        || m_snapshot.tokens != nextTokens;
    if (changed)
    {
        ++m_snapshot.revision;
    }
    m_snapshot.themeId = theme.id;
    m_snapshot.displayName = theme.displayName;
    m_snapshot.apiVersion = QtMusicTheme::ThemeApiVersion;
    m_snapshot.tokens = nextTokens;

    m_palette = QPalette();
    setPaletteColor(m_palette, QPalette::Window, theme.backgroundColor);
    setPaletteColor(m_palette, QPalette::WindowText, theme.textColor);
    setPaletteColor(m_palette, QPalette::Base, theme.panelColor);
    setPaletteColor(m_palette, QPalette::AlternateBase, theme.elevatedColor);
    setPaletteColor(m_palette, QPalette::ToolTipBase, theme.elevatedColor);
    setPaletteColor(m_palette, QPalette::ToolTipText, theme.textColor);
    setPaletteColor(m_palette, QPalette::Text, theme.textColor);
    setPaletteColor(m_palette, QPalette::Button, theme.elevatedColor);
    setPaletteColor(m_palette, QPalette::ButtonText, theme.textColor);
    setPaletteColor(m_palette, QPalette::Light, theme.elevatedColor.lighter(112));
    setPaletteColor(m_palette, QPalette::Midlight, theme.elevatedColor.lighter(105));
    setPaletteColor(m_palette, QPalette::Dark, theme.borderColor.darker(112));
    setPaletteColor(m_palette, QPalette::Mid, theme.borderColor);
    setPaletteColor(m_palette, QPalette::BrightText, theme.dangerColor);
    setPaletteColor(m_palette, QPalette::Highlight, theme.accentColor);
    setPaletteColor(m_palette,
                    QPalette::HighlightedText,
                    contrastText(theme.accentColor));
    setPaletteColor(m_palette, QPalette::Link, theme.accentColor);
    setPaletteColor(m_palette, QPalette::LinkVisited, theme.accentSecondaryColor);
    setPaletteColor(m_palette, QPalette::PlaceholderText, theme.textSecondaryColor);
    setPaletteColor(m_palette, QPalette::Shadow, theme.borderColor.darker(140));
    m_palette.setColor(QPalette::Disabled,
                       QPalette::WindowText,
                       theme.textSecondaryColor);
    m_palette.setColor(QPalette::Disabled,
                       QPalette::Text,
                       theme.textSecondaryColor);
    m_palette.setColor(QPalette::Disabled,
                       QPalette::ButtonText,
                       theme.textSecondaryColor);

    application.setPalette(m_palette);
    QFont applicationFont(theme.bodyFont);
    applicationFont.setPointSize(10);
    application.setFont(applicationFont);
    application.setStyleSheet(themeStyleSheet(theme));
    publishApplicationProperties(application);

    pruneWidgets();
    const QWidgetList allWidgets = application.allWidgets();
    for (QWidget* widget : allWidgets)
    {
        applyPalette(widget);
    }
    for (const QPointer<QWidget>& widget : std::as_const(m_widgets))
    {
        applyPalette(widget);
    }

    if (changed)
    {
        emit themeChanged(m_snapshot);
    }

    for (QWidget* topLevel : topLevels)
    {
        if (topLevel)
        {
            topLevel->setUpdatesEnabled(true);
            topLevel->update();
        }
    }
}

void ThemeRuntime::registerWidget(QWidget* widget)
{
    if (!widget)
    {
        return;
    }

    for (const QPointer<QWidget>& registered : std::as_const(m_widgets))
    {
        if (registered == widget)
        {
            applyPalette(widget);
            return;
        }
    }

    m_widgets.append(QPointer<QWidget>(widget));
    applyPalette(widget);
}

ThemeSnapshot ThemeRuntime::current() const
{
    return m_snapshot;
}

QVariant ThemeRuntime::token(const QString& name, const QVariant& fallback) const
{
    return m_snapshot.tokens.value(name, fallback);
}

void ThemeRuntime::applyPalette(QWidget* widget)
{
    if (!widget)
    {
        return;
    }

    widget->setPalette(m_palette);
    widget->setProperty("themeRevision",
                        QVariant::fromValue<qulonglong>(m_snapshot.revision));
    applySemanticPresentation(widget);

    const QString surfaceRole = widget->property("surfaceRole").toString();
    const bool isPage = widget->property("modulePage").toBool()
        || widget->property("pluginPage").toBool();
    if (surfaceRole == QStringLiteral("window") || isPage)
    {
        QPalette palette = widget->palette();
        palette.setColor(QPalette::Window,
                         tokenColor(m_snapshot,
                                    QStringLiteral("color.windowBg"),
                                    m_palette.color(QPalette::Window)));
        widget->setPalette(palette);
        widget->setAutoFillBackground(true);
    }
    else if (surfaceRole == QStringLiteral("panel"))
    {
        QPalette palette = widget->palette();
        palette.setColor(QPalette::Window,
                         tokenColor(m_snapshot,
                                    QStringLiteral("color.panelBg"),
                                    m_palette.color(QPalette::Base)));
        widget->setPalette(palette);
        widget->setAutoFillBackground(true);
    }
    else if (surfaceRole == QStringLiteral("elevated"))
    {
        QPalette palette = widget->palette();
        palette.setColor(QPalette::Window,
                         tokenColor(m_snapshot,
                                    QStringLiteral("color.elevatedBg"),
                                    m_palette.color(QPalette::AlternateBase)));
        widget->setPalette(palette);
        widget->setAutoFillBackground(true);
    }

    widget->update();
}

void ThemeRuntime::applySemanticPresentation(QWidget* widget)
{
    const QString textRole = widget->property("textRole").toString();
    if (textRole.isEmpty()
        && !widget->property("primary").toBool())
    {
        return;
    }

    QFont font = widget->font();
    if (textRole == QStringLiteral("title"))
    {
        font.setFamily(m_snapshot.tokens.value(
            QStringLiteral("typography.displayFont"),
            font.family()).toString());
        font.setPointSize(18);
        font.setWeight(QFont::DemiBold);
    }
    else if (textRole == QStringLiteral("subtitle"))
    {
        font.setPointSize(11);
        font.setWeight(QFont::Medium);
    }
    else if (textRole == QStringLiteral("utility"))
    {
        font.setFamily(m_snapshot.tokens.value(
            QStringLiteral("typography.utilityFont"),
            font.family()).toString());
        font.setPointSize(9);
    }
    widget->setFont(font);

    if (textRole == QStringLiteral("secondary"))
    {
        QPalette palette = widget->palette();
        const QColor secondary = tokenColor(
            m_snapshot,
            QStringLiteral("color.textSecondary"),
            palette.color(QPalette::WindowText));
        palette.setColor(QPalette::WindowText, secondary);
        palette.setColor(QPalette::Text, secondary);
        widget->setPalette(palette);
    }

    if (widget->property("primary").toBool())
    {
        QPalette palette = widget->palette();
        palette.setColor(QPalette::Button,
                         m_palette.color(QPalette::Highlight));
        palette.setColor(QPalette::ButtonText,
                         m_palette.color(QPalette::HighlightedText));
        widget->setPalette(palette);
    }
}

void ThemeRuntime::publishApplicationProperties(QApplication& application)
{
    application.setProperty("qtMusicTheme.id", m_snapshot.themeId);
    application.setProperty("qtMusicTheme.displayName", m_snapshot.displayName);
    application.setProperty("qtMusicTheme.revision",
                            QVariant::fromValue<qulonglong>(m_snapshot.revision));
    for (auto it = m_snapshot.tokens.constBegin(); it != m_snapshot.tokens.constEnd(); ++it)
    {
        application.setProperty(
            ("qtMusicTheme." + it.key()).toUtf8().constData(),
            it.value());
    }
}

void ThemeRuntime::pruneWidgets()
{
    for (auto it = m_widgets.begin(); it != m_widgets.end();)
    {
        if (it->isNull())
        {
            it = m_widgets.erase(it);
        }
        else
        {
            ++it;
        }
    }
}
