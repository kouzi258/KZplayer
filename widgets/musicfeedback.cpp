#include "musicfeedback.h"
#include "musicprogress.h"
#include "uimotion.h"

#include <QAccessible>
#include <QComboBox>
#include <QDialog>
#include <QDynamicPropertyChangeEvent>
#include <QEvent>
#include <QGuiApplication>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QScreen>
#include <QTextDocument>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace MusicFeedback {
namespace {
QColor token(const char* key, QColor fallback)
{
    const QColor value(qApp->property(key).toString());
    return value.isValid() ? value : fallback;
}

QColor alpha(QColor color, int a)
{
    color.setAlpha(a);
    return color;
}

QColor inkFor(Tone tone)
{
    if (tone == Tone::Error) return token("qtMusicTheme.color.dangerText", "#b63025");
    if (tone == Tone::Success) return token("qtMusicTheme.color.accentSecondary", "#35736c");
    return token("qtMusicTheme.color.accent", "#af482c");
}

void card(QPainter& p, QRectF r, QColor base, int corner)
{
    p.setPen(Qt::NoPen);
    for (int i=12; i>0; --i) {
        p.setBrush(QColor(5,12,22,2+(12-i)/3));
        p.drawRoundedRect(r.adjusted(-i,3-i,i,3+i),corner+i,corner+i);
    }
    p.setBrush(base);
    p.setPen(QPen(QColor(126,122,115,62),1));
    p.drawRoundedRect(r,corner,corner);
}

enum class Sign { Status, Import, Edit, List };

// A label pressed into a small record, with a status mark at the spindle.
void badge(QPainter& p, QPointF at, QColor ink, Tone tone, Sign sign = Sign::Status)
{
    p.save();
    p.translate(at);
    p.setBrush(alpha(ink,27));
    p.setPen(Qt::NoPen);
    p.drawEllipse(QPointF(),21,21);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(alpha(ink,135),1.5,Qt::SolidLine,Qt::RoundCap));
    p.drawArc(QRectF(-17,-17,34,34),36*16,105*16);
    p.drawArc(QRectF(-17,-17,34,34),216*16,105*16);
    p.setPen(QPen(ink,2.6,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    if (sign==Sign::Import) {
        p.drawLine(0,-8,0,3);
        p.drawPolyline(QPolygonF{{-5,-1},{0,4},{5,-1}});
        p.drawLine(-7,9,7,9);
    } else if (sign==Sign::Edit) {
        p.setPen(QPen(ink,1.9,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.drawPolygon(QPolygonF{{-8,8},{-7,4},{4,-7},{7,-4},{-4,7}});
        p.drawLine(2,-4,4,-2);
    } else if (sign==Sign::List) {
        for (int y : {-6,0,6}) {p.drawPoint(-7,y);p.drawLine(-2,y,7,y);}
    } else if (tone==Tone::Success) {
        p.drawPolyline(QPolygonF{{-7,0},{-2,5},{7,-5}});
    } else {
        if (tone==Tone::Info) p.rotate(180);
        p.drawLine(QPointF(0,-7),QPointF(0,1));
        p.drawPoint(QPointF(0,7));
    }
    p.restore();
}

class ChoiceBox final : public QComboBox
{
public:
    using QComboBox::QComboBox;
protected:
    void paintEvent(QPaintEvent* e) override
    {
        QComboBox::paintEvent(e);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(palette().color(QPalette::Text),1.7,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.translate(width()-20,height()/2);
        p.drawPolyline(QPolygonF{{-5,-2},{0,3},{5,-2}});
    }
};

// Paint only the owning window. A child keeps the taskbar clean and follows
// the host when it moves across screens with different scaling.
class Scrim final : public QWidget
{
public:
    explicit Scrim(QWidget* host) : QWidget(host)
    {
        setObjectName("musicScrim");
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setGeometry(host->rect());
        host->installEventFilter(this);
        show();
        raise();
        if (!UiMotion::enabled(this)) return;
        auto* enter = new QVariantAnimation(this);
        enter->setStartValue(0);
        enter->setEndValue(m_opacity);
        enter->setDuration(150);
        enter->setEasingCurve(QEasingCurve::OutCubic);
        connect(enter, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
            m_opacity = value.toInt();
            update();
        });
        m_opacity = 0;
        enter->start(QAbstractAnimation::DeleteWhenStopped);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched == parentWidget() && event->type() == QEvent::Resize)
            setGeometry(parentWidget()->rect());
        return QWidget::eventFilter(watched, event);
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(17, 21, 29, m_opacity));
    }

private:
    int m_opacity = 66;
};

class Sheet : public QDialog
{
public:
    Sheet(QWidget* owner, const QString& title, Tone tone, Sign sign = Sign::Status)
        : QDialog(owner,Qt::Dialog | Qt::FramelessWindowHint),
          content(new QVBoxLayout(this)), m_tone(tone), m_sign(sign)
    {
        setObjectName("musicSheet");
        setWindowTitle(title);
        setAccessibleName(title);
        setAttribute(Qt::WA_TranslucentBackground);
        setFixedWidth(qMin(462,screen()->availableGeometry().width()));
        content->setContentsMargins(40,34,40,38);
        content->setSpacing(14);
        auto* heading = label(title);
        heading->setObjectName("sheetHeading");
        heading->setMinimumHeight(44);
        heading->setContentsMargins(55,0,0,0);
        setStyleSheet(QStringLiteral(
            "QLabel {background:transparent;border:none;padding:0;font-size:14px;}"
            "QLabel#sheetHeading {font-size:20px;font-weight:600;}"
            "QPushButton {border-radius:10px;padding:0 19px;min-height:37px;}"
            "QPushButton:focus {border:2px solid %1;}"
            "QPushButton#sheetDanger {background:%2;color:%3;border:1px solid transparent;}"
            "QPushButton#sheetDanger:hover {background:%4;}"
            "QPushButton#sheetDanger:focus {border:2px solid %1;}"
            "QLineEdit, QComboBox, QPlainTextEdit {padding:8px 10px;font-size:14px;border-radius:10px;}")
            .arg(token("qtMusicTheme.color.accentSecondary","#33796f").name(),
                 token("qtMusicTheme.color.danger","#b5332b").name(),
                 token("qtMusicTheme.color.danger","#b5332b").lightness()>156?"#231b1b":"white",
                 token("qtMusicTheme.color.danger","#b5332b").darker(110).name()));
    }

    ~Sheet() override { delete m_scrim.data(); }

    QLabel* label(const QString& text)
    {
        auto* view = new QLabel(text,this);
        view->setTextFormat(Qt::PlainText);
        view->setWordWrap(true);
        content->addWidget(view);
        return view;
    }

    void detail(const QString& text)
    {
        if (text.isEmpty()) return;
        const int available = width()-80;
        const QFontMetrics metrics(font());
        // Never let a long path or diagnostic force a panel beyond the screen.
        const bool longToken = metrics.boundingRect(QRect(0,0,available,2000),
            Qt::TextWordWrap,text).width() > available-24;
        if (!longToken && text.size()<180
            && metrics.boundingRect(QRect(0,0,available-16,2000),
                    Qt::TextWordWrap,text).height()<115) {
            auto* view = label(text);
            view->setTextInteractionFlags(Qt::TextSelectableByMouse);
        } else {
            auto* scroll = new QPlainTextEdit(this);
            scroll->setObjectName("sheetDetails");
            scroll->setReadOnly(true);
            scroll->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
            scroll->setPlainText(text);
            scroll->setFixedHeight(qBound(80,metrics.boundingRect(QRect(0,0,available-50,2000),
                Qt::TextWrapAnywhere,text.left(600)).height()+35,
                qMax(80,qMin(202,screen()->availableGeometry().height()-220))));
            content->addWidget(scroll);
        }
    }

    QPushButton* actions(const QString& action, const QString& cancel = {}, bool danger=false)
    {
        auto* row = new QHBoxLayout;
        row->setSpacing(10);
        row->addStretch();
        if (!cancel.isEmpty()) {
            auto* back = new QPushButton(cancel,this);
            back->setObjectName("sheetCancel");
            connect(back,&QPushButton::clicked,this,&Sheet::reject);
            back->setDefault(danger);
            if (danger) back->setFocus();
            row->addWidget(back);
        }
        auto* go = new QPushButton(action,this);
        go->setObjectName(danger ? "sheetDanger" : "sheetAction");
        go->setProperty("primary",!danger);
        go->setDefault(!danger);
        connect(go,&QPushButton::clicked,this,&QDialog::accept);
        row->addWidget(go);
        content->addSpacing(3);
        content->addLayout(row);
        return go;
    }

    std::function<void()> onCancel;
    QVBoxLayout* content;
    const Tone m_tone;
    const Sign m_sign;

    void reject() override
    {
        if (onCancel) onCancel();
        else QDialog::reject();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QColor panel = token("qtMusicTheme.color.panelBg",palette().color(QPalette::Base));
        const QRectF face = QRectF(rect()).adjusted(13,12,-13,-16);
        card(p,face,panel,21);
        const QColor ink = inkFor(m_tone);
        QPainterPath clip;
        clip.addRoundedRect(face,21,21);
        p.setClipPath(clip);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(alpha(ink,29),1.2));
        for (int i=0; i<8; ++i)
            p.drawEllipse(QPointF(face.right()+4,face.top()-10),25.+8*i,25.+8*i);
        badge(p,QPointF(61,56),ink,m_tone,m_sign);
    }

    void showEvent(QShowEvent* e) override
    {
        QDialog::showEvent(e);
        auto* host = parentWidget() ? parentWidget()->window() : nullptr;
        if (!m_scrim && host && host->isVisible() && host->width() > width())
            m_scrim = new Scrim(host);
        if (!UiMotion::enabled(this) || QGuiApplication::platformName()=="offscreen") return;
        auto* enter = new QPropertyAnimation(this,"windowOpacity",this);
        enter->setStartValue(.18);
        enter->setEndValue(1.);
        enter->setDuration(150);
        enter->setEasingCurve(QEasingCurve::OutCubic);
        enter->start(QAbstractAnimation::DeleteWhenStopped);
    }

    void hideEvent(QHideEvent* e) override
    {
        delete m_scrim.data();
        QDialog::hideEvent(e);
    }

private:
    QPointer<Scrim> m_scrim;
};

// Keep one notice per window. A replacement never steals keyboard focus or
// leaves a transparent top-level window in Alt+Tab.
class Notice final : public QWidget
{
public:
    Notice(QWidget* host, QString title, QString detail, Tone tone)
        : QWidget(host), m_title(std::move(title)), m_detail(std::move(detail)), m_tone(tone)
    {
        setObjectName("musicNotice");
        setAttribute(Qt::WA_NoMousePropagation);
        setAccessibleName(m_title);
        setAccessibleDescription(m_detail);
        if (!m_detail.isEmpty()) setToolTip(m_detail);
        m_close = new QToolButton(this);
        m_close->setObjectName("dismissNotice");
        m_close->setAccessibleName(tr("关闭提示"));
        m_close->setCursor(Qt::PointingHandCursor);
        m_close->setFocusPolicy(Qt::NoFocus);
        m_close->setFixedSize(28,28);
        m_close->setStyleSheet("QToolButton{background:transparent;border:0;border-radius:14px;}"
                              "QToolButton:hover{background:rgba(140,140,140,38);}");
        m_timeout.setSingleShot(true);
        connect(&m_timeout,&QTimer::timeout,this,&Notice::dismiss);
        connect(m_close,&QToolButton::clicked,this,&Notice::dismiss);
        connect(&m_slide,&QVariantAnimation::valueChanged,this,[this](const QVariant& value){
            m_opacity = value.toReal();
            place();
            update();
        });
        connect(&m_slide,&QVariantAnimation::finished,this,[this]{
            if (m_dismissing) hideAndRemove();
        });
        host->installEventFilter(this);
        qApp->installEventFilter(this);
        m_titleFont = font();
        m_titleFont.setPixelSize(15);
        m_titleFont.setWeight(QFont::DemiBold);
        m_bodyFont = font();
        m_bodyFont.setPixelSize(13);
        place();
        show();
        raise();
        if (UiMotion::enabled(this)) {
            m_slide.setStartValue(0.);
            m_slide.setEndValue(1.);
            m_slide.setDuration(300);
            m_slide.setEasingCurve(QEasingCurve::OutCubic);
            m_slide.start();
        }
        m_timeout.start(m_detail.isEmpty()?3000:4700);
        QAccessibleEvent alert(this,QAccessible::Alert);
        QAccessible::updateAccessibility(&alert);
    }
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing|QPainter::TextAntialiasing);
        p.setOpacity(m_opacity);
        const bool night = palette().color(QPalette::Window).lightness()<135;
        const QColor panel = night ? QColor("#fdf6e9") : QColor("#242a2e");
        const QColor text = night ? QColor("#292824") : QColor("#fffcf4");
        const QColor tint = m_tone==Tone::Success ? (night?QColor("#227465"):QColor("#94e0c4"))
                            : (night?QColor("#a84327"):QColor("#ffbd91"));
        const QRectF face = QRectF(rect()).adjusted(13,12,-13,-16);
        card(p,face,panel,18);
        const qreal y = face.center().y();
        p.save();
        p.translate(51,y);
        p.scale(.89,.89);
        badge(p,{},tint,m_tone);
        p.restore();
        const int w = qMax(0,width()-148);
        p.setFont(m_titleFont);
        p.setPen(text);
        p.drawText(QRectF(81,y-(m_detail.isEmpty()?13:23),w,26),Qt::AlignVCenter|Qt::AlignLeft,
                   p.fontMetrics().elidedText(m_title,Qt::ElideRight,w));
        if (!m_detail.isEmpty()) {
            p.setPen(alpha(text,198));
            p.setFont(m_bodyFont);
            p.drawText(QRectF(81,y+1,w,22),Qt::AlignVCenter|Qt::AlignLeft,
                       p.fontMetrics().elidedText(m_detail,Qt::ElideMiddle,w));
        }
        p.setPen(QPen(alpha(text,185),1.65,Qt::SolidLine,Qt::RoundCap));
        p.translate(m_close->geometry().center());
        p.drawLine(-4,-4,4,4);
        p.drawLine(-4,4,4,-4);
    }
    void enterEvent(QEnterEvent*) override { m_timeout.stop(); }
    void leaveEvent(QEvent*) override { if (!m_dismissing) m_timeout.start(2100); }
    bool eventFilter(QObject* watched,QEvent* e) override
    {
        if (watched==parentWidget() && e->type()==QEvent::Resize) place();
        if ((watched==parentWidget() && e->type()==QEvent::Hide)
            || (watched==qApp && e->type()==QEvent::DynamicPropertyChange
                && static_cast<QDynamicPropertyChangeEvent*>(e)->propertyName()=="qtMusicReducedMotion"
                && !UiMotion::enabled(this))) {
            m_slide.stop();
            m_opacity=1.;
            if (m_dismissing || e->type()==QEvent::Hide) hideAndRemove();
            else { place(); update(); }
        }
        return false;
    }
private:
    void place()
    {
        const int span = qMax(QFontMetrics(m_titleFont).horizontalAdvance(m_title),
                              QFontMetrics(m_bodyFont).horizontalAdvance(m_detail));
        const int w = qMin(parentWidget()->width(),qBound(247,span+154,520));
        const int h = m_detail.isEmpty()?86:104;
        setGeometry((parentWidget()->width()-w)/2, qMax(0,qMin(parentWidget()->height()-h,
                    43-qRound(19*(1.-m_opacity)))),w,h);
        m_close->move(w-58,h/2-16);
    }
    void hideAndRemove()
    {
        hide();
        deleteLater();
    }
    void dismiss()
    {
        if (m_dismissing) return;
        m_dismissing=true;
        m_timeout.stop();
        m_slide.stop();
        if (!UiMotion::enabled(this)) return hideAndRemove();
        m_slide.setStartValue(m_opacity);
        m_slide.setEndValue(0.);
        m_slide.setDuration(155);
        m_slide.setEasingCurve(QEasingCurve::InCubic);
        m_slide.start();
    }
    QString m_title, m_detail;
    Tone m_tone;
    QFont m_titleFont, m_bodyFont;
    QToolButton* m_close;
    QTimer m_timeout;
    QVariantAnimation m_slide;
    bool m_dismissing = false;
    qreal m_opacity = 1.;
};

void message(QWidget* owner, const QString& title, const QString& detail, Tone tone)
{
    Sheet sheet(owner,title,tone);
    sheet.detail(detail);
    sheet.actions(QObject::tr("知道了"));
    sheet.exec();
}
} // namespace

void notify(QWidget* owner, const QString& title, const QString& detail, Tone tone)
{
    if (!owner) return;
    QWidget* host = owner->window();
    if (auto* previous = host->findChild<QWidget*>("musicNotice",Qt::FindDirectChildrenOnly)) {
        previous->setObjectName({});
        previous->hide();
        previous->deleteLater();
    }
    new Notice(host,title,detail,tone);
}

void information(QWidget* owner, const QString& title, const QString& detail)
{
    message(owner,title,detail,Tone::Info);
}

void warning(QWidget* owner, const QString& title, const QString& detail)
{
    message(owner,title,detail,Tone::Warning);
}

void critical(QWidget* owner, const QString& title, const QString& detail)
{
    message(owner,title,detail,Tone::Error);
}

bool confirm(QWidget* owner, const QString& title, const QString& detail,
             const QString& action, bool destructive)
{
    Sheet sheet(owner,title,destructive ? Tone::Error : Tone::Info);
    sheet.detail(detail);
    sheet.actions(action,destructive ? QObject::tr("返回") : QObject::tr("取消"),destructive);
    return sheet.exec()==QDialog::Accepted;
}

QString text(QWidget* owner, const QString& title, const QString& caption,
             const QString& initial, bool* accepted, bool multiline)
{
    Sheet sheet(owner,title,Tone::Info,Sign::Edit);
    auto* label = sheet.label(caption);
    auto* line = multiline ? nullptr : new QLineEdit(initial,&sheet);
    auto* area = multiline ? new QPlainTextEdit(initial,&sheet) : nullptr;
    QWidget* editor = area ? static_cast<QWidget*>(area) : line;
    if (area) area->setFixedHeight(106);
    editor->setAccessibleName(caption);
    label->setBuddy(editor);
    sheet.content->addWidget(editor);
    auto* go = sheet.actions(QObject::tr("确定"),QObject::tr("取消"));
    auto value = [=]{return area ? area->toPlainText() : line->text();};
    auto validate = [=]{go->setEnabled(!value().trimmed().isEmpty());};
    if (area) QObject::connect(area,&QPlainTextEdit::textChanged,&sheet,validate);
    else {
        line->selectAll();
        QObject::connect(line,&QLineEdit::textChanged,&sheet,validate);
    }
    validate();
    editor->setFocus();
    const bool ok = sheet.exec()==QDialog::Accepted && !value().trimmed().isEmpty();
    if (accepted) *accepted=ok;
    return ok ? value() : QString{};
}

QString choose(QWidget* owner, const QString& title, const QString& caption,
               const QStringList& choices, bool* accepted)
{
    Sheet sheet(owner,title,Tone::Info,Sign::List);
    auto* label = sheet.label(caption);
    auto* box = new ChoiceBox(&sheet);
    box->setStyleSheet("QComboBox::drop-down{width:28px;border:none;} QComboBox::down-arrow{image:none;}");
    box->setAccessibleName(caption);
    box->setMinimumContentsLength(8);
    box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    box->addItems(choices);
    label->setBuddy(box);
    sheet.content->addWidget(box);
    sheet.actions(QObject::tr("确定"),QObject::tr("取消"))->setEnabled(!choices.isEmpty());
    box->setFocus();
    const bool ok = sheet.exec()==QDialog::Accepted;
    if (accepted) *accepted=ok;
    return ok ? box->currentText() : QString{};
}

ImportStatus::ImportStatus(QWidget* owner, std::function<bool()> requestCancel)
    : QObject(owner), m_delay(new QTimer(this))
{
    auto* sheet = new Sheet(owner,tr("导入本地音乐"),Tone::Info,Sign::Import);
    m_dialog = sheet;
    sheet->setWindowModality(Qt::ApplicationModal);
    m_status = sheet->label(tr("正在收集音频文件…"));
    m_status->setObjectName("importStatus");
    m_bar = new MusicProgress(sheet);
    m_bar->setAccessibleName(tr("导入进度"));
    m_bar->setBusy();
    sheet->content->addWidget(m_bar);
    auto* row = new QHBoxLayout;
    row->addStretch();
    m_cancel = new QPushButton(tr("取消导入"),sheet);
    m_cancel->setObjectName("cancelImport");
    row->addWidget(m_cancel);
    sheet->content->addSpacing(5);
    sheet->content->addLayout(row);
    sheet->onCancel = [this,requestCancel=std::move(requestCancel)] {
        if (m_finished || m_cancelling) return;
        m_cancelling = true;
        m_cancel->setEnabled(false);
        m_status->setText(tr("正在停止导入…"));
        if (!requestCancel() && !m_finished) {
            m_status->setText(tr("暂时无法取消，请稍后重试"));
            m_cancel->setEnabled(true);
            m_cancelling=false;
        }
    };
    connect(m_cancel,&QPushButton::clicked,sheet,&Sheet::reject);
    m_delay->setSingleShot(true);
    connect(m_delay,&QTimer::timeout,sheet,&QWidget::show);
    m_delay->start(270);
}

ImportStatus::~ImportStatus()
{
    delete m_dialog.data();
}

void ImportStatus::updateProgress(int done, int total)
{
    if (m_cancelling || m_finished || !m_dialog) return;
    m_status->setText(total>0 ? tr("正在导入音乐   %1 / %2").arg(done).arg(total)
                              : tr("正在收集音频文件…"));
    m_bar->setProgress(done,total);
}

void ImportStatus::finish()
{
    if (m_finished) return;
    m_finished=true;
    m_delay->stop();
    if (m_dialog) m_dialog->hide();
    deleteLater();
}
} // namespace MusicFeedback
