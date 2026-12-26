#include "theme.h"

namespace labbeam::ui {

namespace color {
const QColor Page(QStringLiteral("#F3F5FA"));
const QColor Surface(QStringLiteral("#FFFFFF"));
const QColor SurfaceMuted(QStringLiteral("#F1F4F9"));
const QColor Border(QStringLiteral("#E4E9F1"));
const QColor BorderStrong(QStringLiteral("#CBD5E1"));
const QColor BorderFocus(QStringLiteral("#93C5FD"));
const QColor Text(QStringLiteral("#0F172A"));
const QColor Text2(QStringLiteral("#475569"));
const QColor Text3(QStringLiteral("#64748B"));
const QColor Text4(QStringLiteral("#94A3B8"));
const QColor Accent(QStringLiteral("#2563EB"));
const QColor AccentHover(QStringLiteral("#1D4FD8"));
const QColor AccentPressed(QStringLiteral("#1E40AF"));
const QColor AccentSoft(QStringLiteral("#EAF2FF"));
const QColor AccentInk(QStringLiteral("#1D4ED8"));
const QColor Success(QStringLiteral("#0F9D74"));
const QColor SuccessSoft(QStringLiteral("#E7F6F0"));
const QColor SuccessInk(QStringLiteral("#0B7A5A"));
const QColor Warning(QStringLiteral("#D97706"));
const QColor WarningSoft(QStringLiteral("#FFF4E5"));
const QColor WarningInk(QStringLiteral("#B45309"));
const QColor Danger(QStringLiteral("#DC2626"));
const QColor DangerSoft(QStringLiteral("#FDECEC"));
const QColor DangerInk(QStringLiteral("#B91C1C"));
const QColor StageTop(QStringLiteral("#0B1220"));
const QColor StageBottom(QStringLiteral("#0F1A2E"));
const QColor Guide(QStringLiteral("#0F172A"));
} // 命名空间 color

QFont uiFont(int pixelSize, int weight, bool numeric)
{
    QFont result;
    if (numeric) {
        result.setFamilies({QStringLiteral("Segoe UI Variable Display"),
                            QStringLiteral("Segoe UI"),
                            QStringLiteral("Microsoft YaHei UI")});
    } else {
        result.setFamilies({QStringLiteral("Microsoft YaHei UI"), QStringLiteral("Segoe UI")});
    }
    result.setPixelSize(pixelSize);
    result.setWeight(static_cast<QFont::Weight>(weight));
    if (numeric) {
        result.setFeature(QFont::Tag("tnum"), 1);
    }
    return result;
}

QColor hueColor(MetricHue hue)
{
    switch (hue) {
    case MetricHue::Blue:
        return QColor(QStringLiteral("#2563EB"));
    case MetricHue::Violet:
        return QColor(QStringLiteral("#7C62F6"));
    case MetricHue::Amber:
        return QColor(QStringLiteral("#D98A16"));
    case MetricHue::Rose:
        return QColor(QStringLiteral("#E5484D"));
    case MetricHue::Teal:
        return QColor(QStringLiteral("#0D9488"));
    case MetricHue::Sky:
        return QColor(QStringLiteral("#0EA5E9"));
    case MetricHue::Green:
        return QColor(QStringLiteral("#0F9D74"));
    case MetricHue::Slate:
    default:
        return QColor(QStringLiteral("#64748B"));
    }
}

QString appStyleSheet()
{
    return QString::fromLatin1(R"QSS(
QMainWindow {
    background: #F3F5FA;
}
QWidget#centralWidget {
    background: transparent;
}
QLabel {
    background: transparent;
    color: #0F172A;
}
QLabel[role="brand"] {
    font-family: "Segoe UI";
    font-size: 17px;
    font-weight: 700;
    color: #0F172A;
}
QLabel[role="brandSub"] {
    font-size: 12px;
    color: #64748B;
}
QLabel[role="sectionTitle"] {
    font-size: 14px;
    font-weight: 600;
    color: #0F172A;
}
QLabel[role="fieldLabel"] {
    font-size: 12px;
    font-weight: 500;
    color: #475569;
}
QLabel[role="hint"] {
    font-size: 11px;
    color: #64748B;
}
QLabel[role="chip"] {
    background: #F1F4F9;
    color: #475569;
    border-radius: 6px;
    padding: 3px 8px;
    font-size: 11px;
}
QLabel[role="tag"] {
    background: #FFF4E5;
    color: #B45309;
    border-radius: 6px;
    padding: 2px 6px;
    font-size: 11px;
    font-weight: 600;
}
QLabel#recordStatus {
    color: #64748B;
    font-size: 11px;
}
QLabel#recordStatus[live="true"] {
    color: #B91C1C;
    font-weight: 600;
}
QLabel#recordStatus[error="true"] {
    color: #B91C1C;
    font-weight: 600;
}
QLabel#recordStatus[saved="true"] {
    color: #0B7A5A;
    font-weight: 600;
}
QFrame#card {
    background: #FFFFFF;
    border: 1px solid #E4E9F1;
    border-radius: 16px;
}
QFrame#segmentTrack {
    background: #F1F4F9;
    border: none;
    border-radius: 9px;
}
QFrame#divider {
    background: #EDF0F5;
    border: none;
}
QPushButton {
    background: #FFFFFF;
    border: 1px solid #DCE3ED;
    border-radius: 9px;
    padding: 0 12px;
    color: #0F172A;
    font-size: 13px;
    font-weight: 500;
}
QPushButton:hover {
    background: #F7F9FC;
    border-color: #C9D3E0;
}
QPushButton:pressed {
    background: #EEF2F8;
}
QPushButton:focus {
    border-color: #2563EB;
}
QPushButton:disabled {
    background: #F5F7FB;
    border-color: #E8EDF3;
    color: #94A3B8;
}
QPushButton[small="true"] {
    font-size: 12px;
    padding: 0 10px;
}
QPushButton[variant="ghost"] {
    background: transparent;
    border: 1px solid transparent;
    color: #475569;
    padding: 0 10px;
    font-size: 12px;
}
QPushButton[variant="ghost"]:hover {
    background: #EEF2F8;
    border-color: transparent;
    color: #0F172A;
}
QPushButton[variant="ghost"]:pressed {
    background: #E2E8F0;
}
QPushButton[variant="ghost"]:focus {
    border-color: #93C5FD;
}
QPushButton[variant="ghost"]:disabled {
    background: transparent;
    border-color: transparent;
    color: #94A3B8;
}
QPushButton[variant="icon"] {
    background: #FFFFFF;
    border: 1px solid #DCE3ED;
    border-radius: 9px;
    padding: 0;
}
QPushButton[variant="icon"]:hover {
    background: #F7F9FC;
    border-color: #C9D3E0;
}
QPushButton[variant="icon"]:pressed {
    background: #EEF2F8;
}
QPushButton[variant="icon"]:focus {
    border-color: #2563EB;
}
QPushButton[variant="icon"]:disabled {
    background: #F5F7FB;
    border-color: #E8EDF3;
}
QPushButton#primaryButton {
    background: #2563EB;
    border: 1px solid #2563EB;
    border-radius: 9px;
    color: #FFFFFF;
    font-size: 13px;
    font-weight: 600;
    padding: 0 16px;
}
QPushButton#primaryButton:hover {
    background: #1D4FD8;
    border-color: #1D4FD8;
}
QPushButton#primaryButton:pressed {
    background: #1E40AF;
    border-color: #1E40AF;
}
QPushButton#primaryButton:focus {
    border-color: #93C5FD;
}
QPushButton#primaryButton:disabled {
    background: #B9CCF3;
    border-color: #B9CCF3;
    color: #FFFFFF;
}
QPushButton#recordButton {
    background: #FFFFFF;
    border: 1px solid #DCE3ED;
    border-radius: 9px;
    color: #0F172A;
    font-size: 13px;
    font-weight: 600;
    padding: 0 16px;
}
QPushButton#recordButton:hover {
    background: #F7F9FC;
    border-color: #C9D3E0;
}
QPushButton#recordButton:pressed {
    background: #EEF2F8;
}
QPushButton#recordButton:focus {
    border-color: #2563EB;
}
QPushButton#recordButton:disabled {
    background: #F5F7FB;
    border-color: #E8EDF3;
    color: #94A3B8;
}
QPushButton#recordButton[recording="true"] {
    background: #DC2626;
    border-color: #DC2626;
    color: #FFFFFF;
}
QPushButton#recordButton[recording="true"]:hover {
    background: #C81E1E;
    border-color: #C81E1E;
}
QPushButton#recordButton[recording="true"]:pressed {
    background: #B91C1C;
    border-color: #B91C1C;
}
QPushButton#recordButton[recording="true"]:focus {
    border-color: #FCA5A5;
}
QLineEdit {
    background: #FFFFFF;
    border: 1px solid #DCE3ED;
    border-radius: 9px;
    padding: 0 10px;
    color: #0F172A;
    font-size: 12px;
    selection-background-color: #BFDBFE;
    selection-color: #0F172A;
}
QLineEdit:hover {
    border-color: #C9D3E0;
}
QLineEdit:focus {
    border: 1px solid #2563EB;
    background: #FAFCFF;
}
QLineEdit:disabled {
    background: #F5F7FB;
    border-color: #E8EDF3;
    color: #94A3B8;
}
QRadioButton[segment="true"] {
    background: transparent;
    border: 1px solid transparent;
    border-radius: 7px;
    padding: 0 10px;
    color: #475569;
    font-size: 12px;
    font-weight: 500;
    spacing: 0px;
}
QRadioButton[segment="true"]::indicator {
    width: 0px;
    height: 0px;
}
QRadioButton[segment="true"]:hover {
    background: #E9EEF5;
}
QRadioButton[segment="true"]:checked {
    background: #FFFFFF;
    border: 1px solid #E1E7F0;
    color: #0F172A;
    font-weight: 600;
}
QRadioButton[segment="true"]:checked:hover {
    background: #FFFFFF;
}
QRadioButton[segment="true"]:focus {
    border-color: #93C5FD;
}
QRadioButton[segment="true"]:disabled {
    color: #94A3B8;
}
QRadioButton[segment="true"]:checked:disabled {
    background: #F8FAFD;
    border-color: #E8EDF3;
    color: #64748B;
}
QComboBox QAbstractItemView {
    background: #FFFFFF;
    border: 1px solid #E4E9F1;
    outline: 0;
    padding: 4px;
    color: #0F172A;
    font-size: 13px;
    selection-background-color: #EAF2FF;
    selection-color: #1D4ED8;
}
QComboBox QAbstractItemView::item {
    min-height: 28px;
    padding: 0 8px;
    border-radius: 6px;
}
QComboBox QAbstractItemView::item:hover {
    background: #F5F7FB;
}
QComboBox QAbstractItemView::item:selected {
    background: #EAF2FF;
    color: #1D4ED8;
}
QScrollBar:vertical {
    background: transparent;
    width: 6px;
    margin: 2px 0 2px 0;
}
QScrollBar::handle:vertical {
    background: #CBD5E1;
    border-radius: 3px;
    min-height: 28px;
}
QScrollBar::handle:vertical:hover {
    background: #AEBACB;
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
    height: 0px;
    background: transparent;
    border: none;
}
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
    background: transparent;
}
QStatusBar {
    background: transparent;
    color: #5B6675;
    font-size: 11px;
}
QStatusBar::item {
    border: none;
}
QToolTip {
    background: #0F172A;
    color: #F8FAFC;
    border: 1px solid #0F172A;
    padding: 5px 8px;
    font-size: 11px;
}
QMenu {
    background: #FFFFFF;
    border: 1px solid #E4E9F1;
    padding: 4px;
    color: #0F172A;
    font-size: 12px;
}
QMenu::item {
    padding: 6px 18px 6px 12px;
    border-radius: 6px;
}
QMenu::item:selected {
    background: #EAF2FF;
    color: #1D4ED8;
}
QMenu::item:disabled {
    color: #94A3B8;
}
QMenu::separator {
    height: 1px;
    background: #EDF0F5;
    margin: 4px 6px;
}
QPushButton#stopOutputButton {
    background: #FFF7F7;
    border: 1px solid #F3C6C6;
    border-radius: 8px;
    color: #B91C1C;
    font-size: 12px;
    font-weight: 600;
    padding: 0 10px;
}
QPushButton#stopOutputButton:hover {
    background: #FEE9E9;
    border-color: #F0A8A8;
}
QPushButton#stopOutputButton:pressed {
    background: #FCDADA;
}
QPushButton#stopOutputButton:focus {
    border-color: #DC2626;
}
QLabel[role="pageTitle"] {
    color: #0F172A;
    font-size: 22px;
    font-weight: 700;
}
QLabel[role="panelTitle"] {
    color: #0F172A;
    font-size: 20px;
    font-weight: 600;
}
QLabel[role="panelSub"] {
    color: #64748B;
    font-size: 11px;
}
QLabel[role="leftTitle"] {
    color: #0F172A;
    font-size: 13px;
    font-weight: 600;
}
QLabel[role="leftHint"] {
    color: #64748B;
    font-size: 11px;
}
QLabel[role="statLabel"] {
    color: #64748B;
    font-size: 11px;
}
QLabel[role="statValue"] {
    color: #0F172A;
    font-size: 19px;
    font-weight: 600;
}
QLabel[role="statSuffix"] {
    color: #64748B;
    font-size: 11px;
    font-weight: 500;
}
QLabel[role="noteText"] {
    color: #475569;
    font-size: 11px;
}
QLabel[role="detailLabel"] {
    color: #64748B;
    font-size: 12px;
}
QLabel[role="detailValue"] {
    color: #0F172A;
    font-size: 12px;
    font-weight: 500;
}
QFrame#perfPanel {
    background: #FFFFFF;
    border: 1px solid #E4E9F1;
    border-radius: 14px;
}
QFrame#noteStrip {
    background: #F7F9FC;
    border: 1px solid #E9EEF5;
    border-radius: 10px;
}
QFrame#outputRow {
    background: #FFFFFF;
    border: 1px solid #E4E9F1;
    border-radius: 12px;
}
QFrame#outputRow:hover {
    border-color: #CBD5E1;
}
QLabel[role="outputKind"] {
    border-radius: 6px;
    padding: 2px 7px;
    font-size: 11px;
    font-weight: 600;
}
QLabel[role="outputKind"][kind="local"] {
    background: #F5F3FF;
    color: #6D28D9;
}
QLabel[role="outputKind"][kind="rtmp"] {
    background: #ECFEFF;
    color: #0E7490;
}
QLabel[role="outputStatus"] {
    border-radius: 6px;
    padding: 2px 8px;
    font-size: 11px;
    font-weight: 600;
}
QLabel[role="outputStatus"][state="recording"] {
    background: #EFF6FF;
    color: #2563EB;
}
QLabel[role="outputStatus"][state="completed"] {
    background: #ECFDF5;
    color: #0B7A5A;
}
QLabel[role="outputStatus"][state="failed"] {
    background: #FEF2F2;
    color: #B91C1C;
}
QLabel[role="outputStatus"][state="interrupted"] {
    background: #FFF7ED;
    color: #B45309;
}
QPlainTextEdit#logView {
    background: #FFFFFF;
    border: 1px solid #E4E9F1;
    border-radius: 12px;
    padding: 8px 10px;
    color: #1E293B;
    selection-background-color: #BFDBFE;
    selection-color: #0F172A;
    font-size: 12px;
}
QPlainTextEdit#logView:focus {
    border-color: #BFD3F5;
}
QLabel[role="aboutName"] {
    color: #0F172A;
    font-size: 26px;
    font-weight: 700;
}
QLabel[role="aboutVersion"] {
    background: #EAF2FF;
    color: #1D4ED8;
    border-radius: 6px;
    padding: 2px 8px;
    font-size: 11px;
    font-weight: 600;
}
QLabel[role="aboutStage"] {
    color: #2563EB;
    font-size: 12px;
    font-weight: 600;
}
QLabel[role="aboutHeading"] {
    color: #0F172A;
    font-size: 13px;
    font-weight: 600;
}
QLabel[role="aboutBody"] {
    color: #475569;
    font-size: 12px;
}
QLabel[role="aboutMuted"] {
    color: #64748B;
    font-size: 11px;
}
QLabel[role="aboutValue"] {
    color: #0F172A;
    font-size: 12px;
    font-weight: 500;
}
QLabel[role="codeText"] {
    background: #F7F9FC;
    border: 1px solid #E9EEF5;
    border-radius: 8px;
    padding: 10px 12px;
    color: #334155;
    font-family: "Cascadia Mono", "Consolas", "Microsoft YaHei UI";
    font-size: 11px;
}
)QSS");
}

} // 命名空间 labbeam::ui
