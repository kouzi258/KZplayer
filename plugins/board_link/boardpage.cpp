#include "boardlinkplugin.h"
#include "cardexport.h"
#include "library_core/audioformats.h"
#include "interface/IPhonePlayback.h"
#include "interface/IPlaylistLibrary.h"
#include "music_commands/musiccommandcatalog.h"
#include "widgets/pageinsets.h"
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include "widgets/musicfeedback.h"
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QVBoxLayout>

namespace
{
QString stamp(qint64 ms)
{
    return QStringLiteral("%1:%2")
        .arg(ms / 60000, 2, 10, QChar('0'))
        .arg((ms / 1000) % 60, 2, 10, QChar('0'));
}
QPushButton* button(const QString& name, QWidget* w)
{
    auto b = new QPushButton(name, w);
    b->setMinimumHeight(32);
    b->setCursor(Qt::PointingHandCursor);
    return b;
}
QString sourceLabel(const QString& key)
{
    if (key == "tf")
        return QObject::tr("TF 卡");
    if (key == "demo")
        return QObject::tr("内置试听");
    return QObject::tr("板载曲库");
}
} // namespace
class BoardFace final : public QWidget
{
  public:
    using QWidget::QWidget;
    QJsonObject info;
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const int w = width(), h = height();
        const bool ready = !info.isEmpty(), pc = info.value("mode") == "pc";
        const bool playing = info.value("playing").toInt();
        const QColor mint("#90ddc4"), ivory("#fffbf1"), grey("#b4c4d0"), orange("#f5a477");
        QLinearGradient grad(0, 0, w, h);
        grad.setColorAt(0, QColor("#223844"));
        grad.setColorAt(1, QColor("#12202d"));
        p.setPen(Qt::NoPen);
        p.setBrush(grad);
        p.drawRoundedRect(rect(), 20, 20);
        int x = 22;
        if (w > 425)
        {
            p.save();
            p.translate(81, h / 2);
            p.setBrush(QColor("#10212b"));
            p.drawEllipse(QPoint(), 56, 56);
            for (int i = 25; i < 54; i += 5)
            {
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(QColor("#324b59"), 1));
                p.drawEllipse(QPoint(), i, i);
                p.setPen(QPen(QColor("#799099"), 1.4));
                p.drawArc(QRect(-i, -i, 2 * i, 2 * i), 108 * 16, 21 * 16);
                p.drawArc(QRect(-i, -i, 2 * i, 2 * i), 288 * 16, 21 * 16);
            }
            p.setBrush(ready ? orange : grey);
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPoint(), 19, 19);
            p.setBrush(QColor("#172d36"));
            p.drawEllipse(QPoint(), 4, 4);
            p.restore();
            x = 160;
        }
        auto label = [&](int top, int px, QColor color, const QString& s, bool bold = false) {
            auto f = font();
            f.setPixelSize(px);
            f.setBold(bold);
            p.setFont(f);
            p.setPen(color);
            p.drawText(QRect(x, top, w - x - 22, px + 10), Qt::AlignVCenter | Qt::AlignLeft,
                       p.fontMetrics().elidedText(s, Qt::ElideRight, w - x - 22));
        };
        const auto title = info.value("title").toString();
        const bool idle = pc && !playing && info.value("duration").toInt() == 0 &&
                          (title.isEmpty() || title == tr("等待播放") || title == "QtMusic");
        label(15, 13, mint,
              ready ? (pc ? tr("电脑遥控") : sourceLabel(info.value("source").toString())) +
                          (idle      ? tr("   /   待机")
                           : playing ? tr("   /   正在播放")
                                     : tr("   /   已暂停"))
                    : tr("QtMusic   /   灵犀板"));
        label(43, 21, ivory, ready ? (idle ? tr("电脑还没选歌") : title) : tr("连接你的灵犀音箱"), true);
        label(79, 13, grey,
              ready ? (pc ? tr("转动旋钮调节电脑音量，按下切换播放状态")
                       : info.value("lyric").toString().isEmpty() ? info.value("playlist").toString()
                                                                  : info.value("lyric").toString())
                    : tr("用 USB 数据线连接板上的 UART 接口，打开电源。"));
        qint64 at = info.value("position").toInteger(), duration = info.value("duration").toInteger();
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#415662"));
        p.drawRoundedRect(QRect(x, 115, w - x - 22, 4), 2, 2);
        if (duration > 0)
        {
            p.setBrush(orange);
            p.drawRoundedRect(QRect(x, 115, int((w - x - 22) * qBound(0., double(at) / duration, 1.)), 4),
                              2, 2);
        }
        const int seconds = info.value("sleep").toInt();
        if (idle)
            label(123, 12, grey,
                  tr("切换到独立播放即可收听音箱里的 %1 首歌").arg(info.value("count").toInt()));
        else
            label(123, 12, grey,
                  ready ? stamp(at) + "  /  " + stamp(duration) +
                              (seconds ? tr("       定时 %1").arg(stamp(seconds * 1000ll)) : "")
                        : tr("曲库和歌词可以提前导出到 TF 卡"));
    }
};

void BoardLinkPlugin::makePage()
{
    m_page = new QWidget;
    m_page->setObjectName("boardLinkPage");
    m_page->setProperty("pluginPage", true);
    auto outer = new QVBoxLayout(m_page);
    outer->setContentsMargins(0, 0, 0, 0);
    auto scroll = new QScrollArea(m_page);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    auto body = new QWidget;
    scroll->setWidget(body);
    outer->addWidget(scroll);
    auto layout = new QVBoxLayout(body);
    PageInsets::apply(body, 760);
    auto heading = new QHBoxLayout;
    auto title = new QLabel(name(), body);
    title->setProperty("textRole", "title");
    heading->addWidget(title);
    heading->addStretch();
    m_status = new QLabel(body);
    m_status->setProperty("textRole", "secondary");
    heading->addWidget(m_status);
    layout->addLayout(heading);
    m_face = new BoardFace(body);
    m_face->setFixedHeight(158);
    m_face->setAccessibleName(tr("播放状态"));
    layout->addWidget(m_face);
    m_controls = new QFrame(body);
    m_controls->setProperty("surfaceRole", "panel");
    auto panel = new QVBoxLayout(m_controls);
    panel->setContentsMargins(14, 14, 14, 14);
    panel->setSpacing(11);
    auto bar = new QHBoxLayout;
    auto prev = button(tr("上一首"), m_controls);
    m_play = button(tr("播放"), m_controls);
    m_play->setProperty("primary", true);
    auto next = button(tr("下一首"), m_controls);
    for (auto w : {prev, m_play, next})
        bar->addWidget(w, 1);
    m_volume = new QSlider(Qt::Horizontal, m_controls);
    m_volume->setRange(0, 100);
    m_volume->setAccessibleName(tr("音量"));
    m_volume->setMinimumWidth(60);
    bar->addWidget(m_volume, 2);
    m_value = new QLabel(m_controls);
    m_value->setMinimumWidth(34);
    bar->addWidget(m_value);
    panel->addLayout(bar);
    auto choices = new QGridLayout;
    auto combo = [&](const QString& label, const QStringList& values) {
        auto c = new QComboBox(m_controls);
        c->setAccessibleName(label);
        c->addItems(values);
        c->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        c->setMinimumContentsLength(4);
        c->setMinimumHeight(31);
        return c;
    };
    m_sources = combo(tr("音源"), {tr("TF 卡"), tr("板载曲库"), tr("内置试听")});
    m_tracks = combo(tr("设备歌单与歌曲"), {});
    m_led = combo(tr("灯光"), {tr("灯光关闭"), tr("音乐律动"), tr("柔和暖光")});
    m_loops = combo(tr("播放顺序"), {tr("列表循环"), tr("单曲循环"), tr("随机播放")});
    m_sleep = combo(tr("定时停止"), {tr("不定时"), tr("15 分钟"), tr("30 分钟"), tr("60 分钟")});
    choices->setVerticalSpacing(5);
    choices->setHorizontalSpacing(10);
    auto place = [&](QComboBox* selector, int row, int column, int span = 1) {
        auto label = new QLabel(selector->accessibleName(), m_controls);
        label->setProperty("textRole", "secondary");
        label->setBuddy(selector);
        choices->addWidget(label, row, column, 1, span);
        choices->addWidget(selector, row + 1, column, 1, span);
    };
    place(m_sources, 0, 0);
    place(m_tracks, 0, 1, 2);
    place(m_led, 2, 0);
    place(m_loops, 2, 1);
    place(m_sleep, 2, 2);
    for (int i = 0; i < 3; ++i)
        choices->setColumnStretch(i, 1);
    panel->addLayout(choices);
    auto hand = new QHBoxLayout;
    m_mode = button(tr("遥控电脑"), m_controls);
    m_transfer = button(tr("接到音箱"), m_controls);
    m_fetch = button(tr("转回电脑"), m_controls);
    for (auto w : {m_mode, m_transfer, m_fetch})
        hand->addWidget(w, 1);
    panel->addLayout(hand);
    layout->addWidget(m_controls);
    auto connections = new QHBoxLayout;
    m_port = new QComboBox(body);
    m_port->setAccessibleName(tr("串口选择"));
    m_port->addItem(tr("自动识别灵犀板"));
    m_port->addItems(m_link.candidates());
    m_port->setMinimumHeight(32);
    auto reconnect = button(tr("重新连接"), body);
    m_exportButton = button(tr("导出歌单到 TF 卡"), body);
    connections->addWidget(m_port);
    connections->addWidget(reconnect);
    connections->addStretch(1);
    connections->addWidget(m_exportButton);
    layout->addLayout(connections);
    m_feedback = new QLabel(tr("试着对小汐说“把这首歌接到灵犀音箱”。接力需要两端都有这首歌。"), body);
    m_feedback->setProperty("textRole", "secondary");
    m_feedback->setWordWrap(true);
    m_feedback->setTextFormat(Qt::PlainText);
    layout->addWidget(m_feedback);
    layout->addStretch();
    m_export = new CardExport(this);
    connect(m_export, &CardExport::progress, this, [this](int i, int n, const QString& s) {
        if (!m_page)
            return;
        m_exportButton->setText(tr("取消导出"));
        m_feedback->setText(tr("正在导出 %1 / %2   %3").arg(i).arg(n).arg(s));
    });
    connect(m_export, &CardExport::done, this, [this](bool ok, const QString& s) {
        if (!m_page)
            return;
        m_exportButton->setText(tr("导出歌单到 TF 卡"));
        m_feedback->setText(ok ? tr("导出完成，歌单位于 %1").arg(s) : s);
    });
    connect(m_exportButton, &QPushButton::clicked, this, &BoardLinkPlugin::exportList);
    connect(reconnect, &QPushButton::clicked, this, [this] {
        const QString port = m_port->currentIndex() > 0 ? m_port->currentText() : QString();
        m_port->clear();
        m_port->addItem(tr("自动识别灵犀板"));
        m_port->addItems(m_link.candidates());
        if (!port.isEmpty() && m_port->findText(port) >= 0)
            m_port->setCurrentText(port);
        m_link.choosePort(m_port->currentIndex() > 0 ? m_port->currentText() : QString());
    });
    auto transport = [this](const QString& action) {
        if (m_link.state().value("mode") == "pc")
            key(action, 0);
        else
            act("transport", {{"action", action}});
    };
    connect(prev, &QPushButton::clicked, this, [transport] { transport("prev"); });
    connect(next, &QPushButton::clicked, this, [transport] { transport("next"); });
    connect(m_play, &QPushButton::clicked, this,
            [this, transport] { transport(m_link.state().value("playing").toInt() ? "pause" : "play"); });
    connect(m_volume, &QSlider::valueChanged, this,
            [this](int v) { m_value->setText(QString::number(v)); });
    m_volumeCommit = new QTimer(m_page);
    m_volumeCommit->setSingleShot(true);
    m_volumeCommit->setInterval(95);
    auto scheduleVolume = [this] {
        m_volumeForPc = m_link.state().value("mode") == "pc";
        m_volumeCommit->start();
    };
    connect(m_volume, &QSlider::actionTriggered, m_page, scheduleVolume);
    connect(m_volume, &QSlider::sliderReleased, m_page, scheduleVolume);
    connect(m_volumeCommit, &QTimer::timeout, this, [this] {
        if (!m_started || !m_link.online())
            return;
        if (m_volumeForPc != (m_link.state().value("mode") == "pc"))
            return;
        if (m_link.busy() || m_volume->isSliderDown())
            m_volumeCommit->start();
        else if (m_volumeForPc)
            key("volume", m_volume->value());
        else
            act("volume", {{"level", m_volume->value()}});
    });
    connect(m_mode, &QPushButton::clicked, this,
            [this] { act("mode", {{"target", m_link.state().value("mode") == "pc" ? "board" : "pc"}}); });
    connect(m_transfer, &QPushButton::clicked, this, [this] { act("handoff", {{"target", "board"}}); });
    connect(m_fetch, &QPushButton::clicked, this, [this] { act("handoff", {{"target", "pc"}}); });
    connect(m_tracks, &QComboBox::activated, this, [this](int i) { act("track", {{"index", i + 1}}); });
    connect(m_sources, &QComboBox::activated, this,
            [this](int i) { act("source", {{"bank", QStringList{"tf", "flash", "demo"}.value(i)}}); });
    connect(m_led, &QComboBox::activated, this,
            [this](int i) { act("light", {{"style", QStringList{"off", "music", "warm"}.value(i)}}); });
    connect(m_loops, &QComboBox::activated, this,
            [this](int i) { act("repeat", {{"order", QStringList{"loop", "one", "shuffle"}.value(i)}}); });
    connect(m_sleep, &QComboBox::activated, this,
            [this](int i) { act("sleep", {{"minutes", QList<int>{0, 15, 30, 60}.value(i)}}); });
}
void BoardLinkPlugin::refresh()
{
    if (!m_page)
        return;
    const auto& s = m_link.state();
    const bool ready = m_link.online() && !s.isEmpty();
    const bool remote = s.value("mode") == "pc";
    const bool volumeOnly = m_pageAction == "volume";
    m_controls->setEnabled(ready && (m_pageAction.isEmpty() || volumeOnly));
    if (m_volumeForPc != remote)
        m_volumeCommit->stop();
    m_face->info = s;
    m_face->update();
    m_status->setText(
        ready ? tr("%1 已连接   ·   %2")
                    .arg(m_link.portName(), s.value("tf").toInt() ? tr("已插卡") : tr("未插 TF 卡"))
              : tr("等待连接"));
    m_face->setAccessibleDescription(s.value("title").toString());
    m_mode->setText(remote ? tr("独立播放") : tr("遥控电脑"));
    m_play->setText(s.value("playing").toInt() ? tr("暂停") : tr("播放"));
    if (!m_volume->isSliderDown() && !m_volumeCommit->isActive() && !volumeOnly)
        m_volume->setValue(s.value("volume").toInt());
    m_value->setText(QString::number(m_volume->value()));
    m_sleep->setEnabled(!remote);
    int seconds = s.value("sleep").toInt();
    m_sleep->setCurrentIndex(!seconds ? 0 : seconds <= 900 ? 1 : seconds <= 1800 ? 2 : 3);
    m_led->setCurrentIndex(s.value("led").toInt());
    m_loops->setCurrentIndex(s.value("repeat").toInt());
    m_sources->setCurrentIndex(QStringList{"tf", "flash", "demo"}.indexOf(s.value("source").toString()));
    m_fetch->setEnabled(!remote && !s.value("id").toString().isEmpty());
    m_transfer->setEnabled(!remote || s.value("playing").toInt());
    m_volume->setAccessibleName(remote ? tr("电脑音量") : tr("音箱音量"));
    m_volume->setToolTip(m_volume->accessibleName());
    if (m_tracks->count() > m_titles.size())
        m_tracks->clear();
    while (m_tracks->count() < m_titles.size())
    {
        const auto v = m_titles.at(m_tracks->count()).toObject();
        m_tracks->addItem(v.value("playlist").toString() + "   /   " + v.value("title").toString());
    }
    m_tracks->setCurrentIndex(s.value("track").toInt() - 1);
}
void BoardLinkPlugin::act(const QString& op, const QJsonObject& args, bool automatic)
{
    if (!m_started || !m_page)
        return;
    if (m_link.busy() || !m_pageAction.isEmpty())
    {
        if (!automatic)
            m_feedback->setText(tr("正在等待音箱确认，请稍后再试。"));
        refresh();
        return;
    }
    m_pageAction = op;
    if (op != "volume")
    {
        m_controls->setEnabled(false);
        if (!automatic)
            m_feedback->setText(op == "handoff" ? tr("正在接力播放…") : tr("正在等待音箱确认…"));
    }
    execute(Delivery::Deferred, op, args, [this, op, args, automatic](const QJsonObject& result) {
        m_pageAction.clear();
        if (!m_page || !m_started)
            return;
        if (!automatic)
        {
            QString error;
            const auto reply = describe(op, args, result, &error);
            m_feedback->setText(error.isEmpty() ? reply.value("message").toString()
                                                : musicCommandErrorText(error));
        }
        refresh();
        readTitles();
    });
}
void BoardLinkPlugin::exportList()
{
    if (m_export->busy())
    {
        m_export->cancel();
        m_feedback->setText(tr("已取消，原歌单没有变化。"));
        m_exportButton->setText(tr("导出歌单到 TF 卡"));
        return;
    }
    auto* lib = qobject_cast<IPlaylistLibrary*>(m_library.data());
    const auto lists = lib ? lib->allPlaylists() : QList<PlaylistInfo>{};
    QStringList choices{tr("选择本地音乐文件")};
    for (const auto& list : lists)
        choices << list.name + QStringLiteral("   #%1").arg(list.id);
    bool ok = false;
    auto selected =
        MusicFeedback::choose(m_page, tr("导出离线歌单"), tr("曲目来源"), choices, &ok);
    if (!ok)
        return;
    QList<CardExport::Entry> files;
    QString name;
    const int k = choices.indexOf(selected) - 1;
    if (k >= 0 && m_library)
    {
        name = lists.at(k).name;
        for (const auto& s : lib->songsOfPlaylist(lists.at(k).id))
        {
            QUrl url(s.sourceUrl);
            if (QFileInfo(s.sourceUrl).isAbsolute())
                url = QUrl::fromLocalFile(s.sourceUrl);
            if (!url.isLocalFile() || !url.host().isEmpty() || !QFileInfo::exists(url.toLocalFile()))
            {
                m_feedback->setText(tr("歌单含未下载的曲目，请先下载后再导出。"));
                return;
            }
            files.append({url, s.title,
                          QUrl(s.lyricUrl).isLocalFile() ? QUrl(s.lyricUrl).toLocalFile() : s.lyricUrl});
        }
    }
    else
    {
        auto songs = QFileDialog::getOpenFileNames(
            m_page, tr("选择音乐"), {}, tr("音频 (%1)").arg(AudioFormats::nameFilters().join(' ')));
        if (songs.isEmpty())
            return;
        name = MusicFeedback::text(m_page, tr("新歌单"), tr("歌单名称"), tr("随身听"),
                                     &ok);
        if (!ok || name.trimmed().isEmpty())
            return;
        for (const auto& song : songs)
            files.append({QUrl::fromLocalFile(song), QFileInfo(song).completeBaseName(), {}});
    }
    auto root = QFileDialog::getExistingDirectory(m_page, tr("选择 TF 卡根目录或导出目录"));
    if (!root.isEmpty())
        m_export->start(root, name, files);
}
