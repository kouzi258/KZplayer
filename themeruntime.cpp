#include "themeruntime.h"
#include "themescenebackdrop.h"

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

QColor alternateRowColor(const QtMusicTheme::ThemeConfig& theme)
{
    return QColor::fromRgbF(
        theme.panelColor.redF() * 0.72 + theme.elevatedColor.redF() * 0.28,
        theme.panelColor.greenF() * 0.72 + theme.elevatedColor.greenF() * 0.28,
        theme.panelColor.blueF() * 0.72 + theme.elevatedColor.blueF() * 0.28);
}

QString themeStyleSheet(const QtMusicTheme::ThemeConfig& theme)
{
    QString style = QStringLiteral(R"QSS(
QWidget {
    font-family: "@BODY_FONT@";
    font-size: 14px;
    color: @TEXT@;
    selection-background-color: @ACCENT@;
    selection-color: @HIGHLIGHTED_TEXT@;
}

QLabel[textRole="title"] {
    color: @TEXT@;
    font-family: "@DISPLAY_FONT@";
    font-size: 30px;
    font-weight: 400;
}

QLabel[textRole="subtitle"] {
    color: @TEXT@;
    font-size: 16px;
    font-weight: 600;
}

QTabWidget::pane {
    border: none;
    background: transparent;
}

QTabBar::tab {
    color: @TEXT_SECONDARY@;
    background: transparent;
    border: none;
    border-bottom: 2px solid transparent;
    margin: 0 6px 4px 0;
    padding: 8px 12px;
}
QTabBar::tab:selected { color: @TEXT@; border-bottom-color: @ACCENT@; font-weight: 600; }
QTabBar::tab:!selected:hover { background: @BUTTON_HOVER@; color: @TEXT@; }
QTabBar::tab:disabled { color: @SCROLL_HANDLE@; }

QWidget#QtMusic {
    background: @WINDOW@;
    border: 1px solid @FRAME_BORDER@;
}

QFrame#headerBar {
    background: @WINDOW@;
    border: none;
}

QFrame#navigationRail {
    background: @ELEVATED@;
    border: none;
    border-right: 1px solid @DIVIDER@;
}

QFrame#contentFrame {
    background: @WINDOW@;
    border: none;
}

QFrame#playbackBar {
    background: @PANEL@;
    border: none;
    border-top: 1px solid @DIVIDER@;
}

QWidget#immersiveContent,
QWidget#immersiveCenterColumn,
QWidget#immersiveLyricsColumn,
QFrame#immersiveTrackMeta,
QFrame#immersiveTransportBar,
QFrame#immersivePlaybackDock,
QWidget#immersiveProgressRow,
QWidget[immersiveVisualizationHost="true"] > QWidget#visualizerPage {
    background: transparent;
    border: none;
}

QWidget#visualizerPage { background: @WINDOW@; border: none; }

QFrame#immersivePlaybackDock[visualization="true"] {
    background: @PANEL@;
    border: 1px solid @DIVIDER@;
    border-radius: 18px;
}

QLabel#immersiveTrackTitle[compact="true"] {
    font-size: 20px;
    font-weight: 500;
}

QFrame#immersiveQueuePanel {
    background: @PANEL_GLASS@;
    border: 1px solid @BORDER@;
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
    border-color: @BORDER_STRONG@;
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

QPushButton#collapseQueue {
    border: none;
    padding: 0;
    font-size: 20px;
    border-radius: 15px;
    color: @TEXT_SECONDARY@;
    background: transparent;
}
QPushButton#collapseQueue:hover, QPushButton#collapseQueue:focus {
    color: @ACCENT@;
    background: @BUTTON_HOVER@;
}
QLabel#immersiveTrackArtist {
    font-size: 14px;
    color: @TEXT_SECONDARY@;
}

QLabel#immersiveTrackState {
    color: @ACCENT@;
    font-weight: 600;
}

QLabel#immersiveTrackTitle {
    font-family: "@DISPLAY_FONT@";
    font-size: 30px;
    font-weight: 500;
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
    padding-bottom: 8px;
}

QFrame#lanConnectionBar {
    background: @ELEVATED@;
    border: 1px solid @BORDER@;
    border-radius: @RADIUS_MD@px;
}

QFrame#serverPanel {
    background: @PANEL@;
    border: 1px solid @BORDER@;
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
    border: 1px solid @BORDER@;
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

QWidget#commonLibraryPage,
QWidget#playlistModulePage,
QWidget#playlistGridPage,
QWidget#playlistGridContent {
    background: @WINDOW@;
}

QFrame#libraryPageHeader,
QFrame#playlistPageHeader {
    background: transparent;
    border: none;
}

QLabel#libraryPageTitle,
QLabel#playlistSectionTitle {
    color: @TEXT@;
    font-family: "@DISPLAY_FONT@";
    font-size: 34px;
    font-weight: 400;
}

QLabel#playlistPageSubtitle {
    color: @TEXT_SECONDARY@;
    font-size: 13px;
}

QLabel#playlistDetailCover {
    background: @ELEVATED@;
    border: 1px solid @BORDER@;
    border-radius: @RADIUS_MD@px;
}

QFrame#libraryListPanel {
    background: transparent;
    border: none;
}

QFrame#libraryColumnHeader {
    min-height: 36px;
    background: transparent;
    border: none;
    border-bottom: 1px solid @DIVIDER@;
    border-radius: 0;
}

QLabel[columnHeader="true"] {
    color: @TEXT_SECONDARY@;
    font-weight: 400;
    font-size: 13px;
}

QListView#libraryMusicList {
    background: transparent;
    alternate-background-color: transparent;
    border: none;
    border-radius: 0;
}

QListView#libraryMusicList::item {
    border: none;
    padding: 0;
}

QScrollArea#playlistGridScroll {
    background: transparent;
    border: none;
}

QWidget#playlistCard,
QWidget#playlistAddCard {
    background: @PANEL@;
    border: 1px solid @BORDER@;
    border-radius: @RADIUS_MD@px;
}

QPushButton[playlistCoverButton="true"] {
    background: @ELEVATED@;
    border: 1px solid @BORDER@;
    border-radius: @RADIUS_MD@px;
    padding: 0;
}

QPushButton[playlistCoverButton="true"]:hover {
    border: 2px solid @ACCENT@;
}

QPushButton[playlistAddCoverButton="true"] {
    background: transparent;
    border: none;
    padding: 0;
}

QPushButton[playlistAddCoverButton="true"]:hover {
    background: transparent;
    border: none;
}

QLabel#playlistCardName,
QLabel#playlistAddName {
    color: @TEXT@;
    font-weight: 600;
}

QLabel[textRole="sectionTitle"] {
    color: @TEXT@;
    font-size: 15px;
    font-weight: 600;
}

)QSS");
    style += QStringLiteral(R"QSS(
QLineEdit, QPlainTextEdit, QTextEdit, QSpinBox, QDoubleSpinBox, QComboBox {
    background: @PANEL@;
    color: @TEXT@;
    border: 1px solid @BORDER@;
    border-radius: @RADIUS_SM@px;
    padding: 7px 10px;
    selection-background-color: @ACCENT@;
}

QLineEdit:hover, QPlainTextEdit:hover, QTextEdit:hover,
QSpinBox:hover, QDoubleSpinBox:hover, QComboBox:hover {
    border-color: @BORDER_STRONG@;
}

QLineEdit:focus, QPlainTextEdit:focus, QTextEdit:focus,
QSpinBox:focus, QDoubleSpinBox:focus, QComboBox:focus {
    border: 1px solid @ACCENT@;
    padding: 7px 10px;
}

QPushButton {
    background: @PANEL@;
    color: @TEXT@;
    border: 1px solid @BORDER@;
    border-radius: @RADIUS_SM@px;
    padding: 7px 13px;
}

QPushButton:hover {
    background: @BUTTON_HOVER@;
    border-color: @BORDER_STRONG@;
}

QPushButton:focus {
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
    background: @ACCENT_HOVER@;
    border-color: @ACCENT_HOVER@;
}

QPushButton[primary="true"]:disabled {
    background: @ELEVATED@;
    color: @TEXT_SECONDARY@;
    border-color: @BORDER@;
}

QPushButton[quietAction="true"] {
    background: transparent;
    border-color: transparent;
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
    alternate-background-color: @ROW_ALTERNATE@;
    color: @TEXT@;
    border: 1px solid @BORDER@;
    border-radius: @RADIUS_MD@px;
    gridline-color: @BORDER@;
    outline: none;
}

QListWidget::item, QTreeWidget::item, QTableWidget::item,
QTableView::item, QListView::item {
    border: none;
    padding: 6px 9px;
}

QTableView::item, QTableWidget::item { padding: 3px 8px; }

QWidget#adminPage QTableWidget {
    selection-background-color: @LIST_SELECTED@;
    selection-color: @TEXT@;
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
    background: @WINDOW@;
    color: @TEXT_SECONDARY@;
    border: none;
    border-bottom: 1px solid @BORDER@;
    padding: 7px 9px;
    font-size: 12px;
    font-weight: 500;
}

QScrollBar:vertical {
    background: transparent;
    width: 6px;
    margin: 0;
    border: none;
}

QScrollBar:horizontal {
    background: transparent;
    height: 6px;
    margin: 0;
    border: none;
}

QScrollBar::handle {
    background: @SCROLL_HANDLE@;
    border-radius: 3px;
    min-width: 24px;
    min-height: 24px;
}

QScrollBar::handle:hover {
    background: @TEXT_SECONDARY@;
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

QLabel[textRole="secondary"], QLabel[textRole="utility"] { color: @TEXT_SECONDARY@; }
QFrame[surfaceRole="panel"] { background: @PANEL@; border: 1px solid @DIVIDER@; border-radius: @RADIUS_MD@px; }
QLabel#logo { color: @TEXT@; font-family: "Georgia"; font-size: 26px; font-weight: 600; }
QLabel#trackRowTitle { font-size: 15px; font-weight: 500; }
QFrame#headerBar, QFrame#navigationRail, QFrame#playbackBar { border-radius: 0; }
QLabel#onlineSectionLabel, QLabel#librarySectionLabel {
    color: @TEXT_SECONDARY@; font-size: 12px; padding: 14px 16px 6px 16px;
}
QScrollArea#navigationScroll, QWidget#navigationContent {
    background: transparent; border: none;
}
QLineEdit#lineEdit { background: @PANEL@; border: 1px solid @BORDER@; border-radius: 19px; padding: 6px 12px; }
QLineEdit#lineEdit:focus { border-color: @ACCENT@; }
QLineEdit#musicAssistantQuickInput { border: none; background: transparent; padding: 8px 0; font-size: 16px; }
QLineEdit#musicAssistantQuickInput:focus { border: none; padding: 8px 0; }
QPushButton#accountEntryButton { background: transparent; border: none; color: @TEXT_SECONDARY@; }
QPushButton#accountEntryButton:hover { background: @BUTTON_HOVER@; }
QLabel#musicName { font-size: 15px; font-weight: 600; }
QLabel#musicSinger { font-size: 13px; color: @TEXT_SECONDARY@; }
QWidget#settingBox { border-top: 1px solid @DIVIDER@; }
QPushButton#addLocal { background: @PANEL@; border-color: @DIVIDER@; }
QPushButton#addLocal:hover { border-color: @ACCENT@; }
QFrame#libraryPageHeader QPushButton { border-radius: 18px; min-height: 20px; padding: 7px 16px; }
QFrame#libraryPageHeader QPushButton[quietAction="true"] { background: @PANEL_GLASS@; color: @TEXT@; border-color: transparent; }
QFrame#libraryPageHeader QPushButton[quietAction="true"]:hover { border-color: @ACCENT@; }
QLabel#libraryPageTitle { font-size: 36px; font-weight: 600; }
QLabel#libraryTrackCount { font-size: 14px; }
QComboBox { padding-right: 28px; }
QComboBox::drop-down { border: none; width: 24px; }
QComboBox QAbstractItemView { background: @PANEL@; border: 1px solid @BORDER@; outline: none; }
QGroupBox { border: 1px solid @DIVIDER@; border-radius: @RADIUS_MD@px; margin-top: 14px; padding: 16px 12px 12px 12px; }
QGroupBox::title { subcontrol-origin: margin; left: 12px; padding: 0 5px; color: @TEXT_SECONDARY@; }
QGroupBox#adminManagementGroup { border: none; margin: 0; padding: 0; }
QProgressBar { border: none; border-radius: 4px; background: @ELEVATED@; text-align: center; min-height: 8px; }
QProgressBar::chunk { background: @ACCENT@; border-radius: 4px; }
QMenu { background: @PANEL@; border: 1px solid @BORDER@; padding: 5px; }
QMenu::item { padding: 7px 24px; border-radius: @RADIUS_SM@px; }
QMenu::item:selected { background: @LIST_SELECTED@; }
QMenu::separator { height: 1px; background: @DIVIDER@; margin: 5px; }
QCheckBox, QRadioButton { spacing: 8px; }
QAbstractScrollArea::corner { background: @PANEL@; border: none; }

QLabel[textRole="eyebrow"] { color: @ACCENT@; font-size: 12px; font-weight: 600; }
QLabel#assistantWelcome { font-family: "@DISPLAY_FONT@"; font-size: 36px; font-weight: 400; }
QFrame#assistantCommandCard { background: @PANEL@; border: 1px solid @BORDER_STRONG@; border-radius: @RADIUS_LG@px; }
QPushButton#musicAssistantOpenFeedback { background: transparent; border: none; color: @TEXT_SECONDARY@; }
QFrame#mailboxDetailCard { background: @PANEL@; border: 1px solid @DIVIDER@; border-radius: @RADIUS_LG@px; }
QTextEdit#mailboxDetailBody { background: transparent; border: none; padding: 0; }
QListWidget#mailboxMessageList { background: transparent; border: none; }
QLabel#mailboxDetailTitle { font-size: 22px; font-weight: 500; }
QFrame#petHero { background: transparent; border: none; }
QFrame#uploadHeader, QFrame#uploadListCard, QFrame#uploadTagPanel { border-radius: @RADIUS_LG@px; }
QLabel#uploadTaskTitle { font-size: 15px; font-weight: 600; }
QLabel#uploadTaskDetail, QLabel#uploadDirectory, QLabel#uploadQuota { color: @TEXT_SECONDARY@; font-size: 12px; }
QPushButton#uploadBackButton, QPushButton#mailboxBackButton { background: transparent; border-color: transparent; color: @TEXT_SECONDARY@; }
QPushButton#adminToggleCreateUser { background: @TEXT@; color: @PANEL@; border-color: @TEXT@; }
QFrame#serverPanel { background: @ELEVATED@; border: none; }
QFrame#lanStatusPanel { border-left: 1px solid @BORDER@; }
QLabel#libraryEmptyState { font-size: 16px; }
QLabel#musicSpeedValue { font-family: "Georgia"; font-size: 58px; color: @TEXT@; }
QWidget#musicSpeedPage QPushButton { padding: 7px 4px; border-radius: 10px; }
QWidget#musicSpeedPage QPushButton:checked { background: @ACCENT@; color: @HIGHLIGHTED_TEXT@; border-color: @ACCENT@; font-weight: 600; }
QPushButton[settingsEntry="true"] { text-align: left; background: transparent; border: none; border-bottom: 1px solid @DIVIDER@; border-radius: 0; }
QPushButton[settingsEntry="true"]:hover { background: @LIST_HOVER@; }
QPushButton[settingsEntry="true"]:focus { border-bottom-color: @ACCENT@; }
QLabel[textRole="utility"] { font-family: "@UTILITY_FONT@"; font-size: 12px; }
QLabel#currentTime, QLabel#totalTime { font-family: "@UTILITY_FONT@"; color: @TEXT_SECONDARY@; font-size: 12px; }
QFrame#mailboxListCard, QFrame#downloadListCard { background: @PANEL@; border: 1px solid @DIVIDER@; border-radius: @RADIUS_MD@px; }
QPushButton#settingsBackButton { background: transparent; border-color: transparent; color: @TEXT_SECONDARY@; }
QWidget#settingsTabBody { background: @PANEL@; border-radius: @RADIUS_MD@px; }
QFrame#uploadHeader { background: transparent; border: none; }
QPlainTextEdit#musicAssistantCommandHistory, QPlainTextEdit#musicAssistantFeedbackOutput {
    font-family: "@UTILITY_FONT@"; font-size: 13px; background: @PANEL@; padding: 10px;
}
QTableView:focus, QListView:focus, QTreeView:focus { border-color: @ACCENT@; }
)QSS");

    if (!theme.sceneImage.isEmpty()) {
        style += QStringLiteral(R"QSS(
QWidget#QtMusic { border: 1px solid @ACCENT@; }
QWidget#QtMusic QFrame#headerBar {
    background: @SCENE_HEADER@;
    border-bottom: 1px solid @ACCENT@;
}
QWidget#QtMusic QFrame#navigationRail {
    background: @SCENE_RAIL@;
    border-right: 1px solid @ACCENT@;
}
QWidget#QtMusic QFrame#playbackBar {
    background: @SCENE_HEADER@;
    border-top: 2px solid @ACCENT_SECONDARY@;
}
QWidget#QtMusic QFrame#contentFrame,
QWidget#QtMusic QStackedWidget,
QWidget#QtMusic QWidget[pluginPage="true"],
QWidget#QtMusic QWidget[modulePage="true"],
QWidget#QtMusic QWidget[surfaceRole="window"],
QWidget#QtMusic QWidget#commonLibraryPage,
QWidget#QtMusic QWidget#playlistModulePage,
QWidget#QtMusic QWidget#playlistGridPage,
QWidget#QtMusic QWidget#playlistGridContent,
QWidget#QtMusic QWidget#themeSwitcherChoices,
QWidget#QtMusic QScrollArea,
QWidget#QtMusic QWidget#qt_scrollarea_viewport {
    background: transparent; border: none;
}
QWidget#QtMusic QWidget#themeSwitcherPage {
    background: @SCENE_VEIL@;
}
QWidget#QtMusic QPushButton[themeChoice="true"] {
    background: @SCENE_CARD@;
    border: 1px solid @BORDER@;
    border-left: 3px solid @ACCENT_SECONDARY@;
    padding: 18px 20px;
}
QWidget#QtMusic QPushButton[themeChoice="true"]:hover {
    background: @SCENE_CARD_HOVER@;
    border-color: @ACCENT@;
}
QWidget#QtMusic QPushButton[themeChoice="true"]:checked {
    background: @SCENE_CARD_HOVER@;
    border: 2px solid @ACCENT@;
    border-left: 5px solid @ACCENT@;
}
QWidget#QtMusic QFrame#libraryListPanel,
QWidget#QtMusic QListView#libraryMusicList,
QWidget#QtMusic QWidget#playlistCard,
QWidget#QtMusic QWidget#emptyStatePage {
    background: @SCENE_CARD@;
}
)QSS");
        style.replace(QStringLiteral("@SCENE_HEADER@"), rgbaCss(theme.panelColor,185));
        style.replace(QStringLiteral("@SCENE_RAIL@"), rgbaCss(theme.panelColor,155));
        style.replace(QStringLiteral("@SCENE_VEIL@"), rgbaCss(theme.backgroundColor,35));
        style.replace(QStringLiteral("@SCENE_CARD@"), rgbaCss(theme.panelColor,205));
        style.replace(QStringLiteral("@SCENE_CARD_HOVER@"), rgbaCss(theme.elevatedColor,235));
    }
    const QColor alternate = alternateRowColor(theme);
    style.replace(QStringLiteral("@BODY_FONT@"), theme.bodyFont);
    style.replace(QStringLiteral("@DISPLAY_FONT@"), theme.displayFont);
    style.replace(QStringLiteral("@UTILITY_FONT@"), theme.utilityFont);
    style.replace(QStringLiteral("@ROW_ALTERNATE@"), alternate.name());
    style.replace(QStringLiteral("@ACCENT_HOVER@"), theme.accentColor.darker(110).name());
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
    setPaletteColor(m_palette, QPalette::AlternateBase, alternateRowColor(theme));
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

    if (application.palette() != m_palette)
        application.setPalette(m_palette);
    QFont applicationFont(theme.bodyFont);
    applicationFont.setPixelSize(14);
    if (application.font() != applicationFont)
        application.setFont(applicationFont);
    // New plugin widgets still receive semantic colors below. Reinstalling an
    // identical style sheet would repolish the entire desktop on every refresh.
    const QString sheet = themeStyleSheet(theme);
    if (application.styleSheet() != sheet)
        application.setStyleSheet(sheet);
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

    pruneWidgets();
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

    const QString sceneImage = m_snapshot.tokens.value(QStringLiteral("scene.image")).toString();
    QWidget* root = widget->window();
    const bool sceneSurface = root && root->objectName() == QStringLiteral("QtMusic")
        && !sceneImage.isEmpty();
    const QString objectName = widget->objectName();
    const bool sceneChrome = sceneSurface && (objectName == QStringLiteral("headerBar")
        || objectName == QStringLiteral("navigationRail") || objectName == QStringLiteral("playbackBar"));
    if (widget == root && root->objectName() == QStringLiteral("QtMusic")) {
        auto* backdrop = root->findChild<QWidget*>(QStringLiteral("themeSceneBackdrop"), Qt::FindDirectChildrenOnly);
        if (!backdrop && !sceneImage.isEmpty()) backdrop = new ThemeSceneBackdrop(root);
        if (backdrop) static_cast<ThemeSceneBackdrop*>(backdrop)->setImage(sceneImage);
    }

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
        widget->setAutoFillBackground(!sceneSurface || widget == root);
    }
    else if (surfaceRole == QStringLiteral("panel"))
    {
        QPalette palette = widget->palette();
        palette.setColor(QPalette::Window,
                         tokenColor(m_snapshot,
                                    QStringLiteral("color.panelBg"),
                                    m_palette.color(QPalette::Base)));
        widget->setPalette(palette);
        // QSS paints the rounded frame. Palette autofill would paint a second
        // opaque rectangle behind it and leave square corners on every card.
        widget->setAutoFillBackground(!sceneChrome && !widget->inherits("QFrame"));
    }
    else if (surfaceRole == QStringLiteral("elevated"))
    {
        QPalette palette = widget->palette();
        palette.setColor(QPalette::Window,
                         tokenColor(m_snapshot,
                                    QStringLiteral("color.elevatedBg"),
                                    m_palette.color(QPalette::AlternateBase)));
        widget->setPalette(palette);
        widget->setAutoFillBackground(!sceneChrome && !widget->inherits("QFrame"));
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
        font.setPixelSize(28);
        font.setWeight(QFont::Medium);
    }
    else if (textRole == QStringLiteral("subtitle"))
    {
        font.setPixelSize(16);
        font.setWeight(QFont::Medium);
    }
    else if (textRole == QStringLiteral("utility"))
    {
        font.setFamily(m_snapshot.tokens.value(
            QStringLiteral("typography.utilityFont"),
            font.family()).toString());
        font.setPixelSize(12);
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
