#include "logspage.h"

#include "elidedlabel.h"
#include "icons.h"
#include "segmentedcontrol.h"
#include "theme.h"
#include "toggleswitch.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPalette>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace labbeam::ui {

namespace {
constexpr int kInitialLines = 400;
constexpr int kMaxEntries = 2000;
constexpr int kPollMs = 400;

QColor levelColor(LogLevel level)
{
    switch (level) {
    case LogLevel::Debug:
        return QColor(QStringLiteral("#94A3B8"));
    case LogLevel::Info:
        return QColor(QStringLiteral("#2563EB"));
    case LogLevel::Warning:
        return QColor(QStringLiteral("#B45309"));
    case LogLevel::Critical:
        return QColor(QStringLiteral("#B91C1C"));
    }
    return QColor(QStringLiteral("#64748B"));
}
} // 匿名命名空间

LogsPage::LogsPage(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("logsPage"));
    buildUi();

    pollTimer_ = new QTimer(this);
    pollTimer_->setInterval(kPollMs);
    connect(pollTimer_, &QTimer::timeout, this, &LogsPage::poll);
    pollTimer_->start();
}

void LogsPage::buildUi()
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 12, 20, 12);
    root->setSpacing(10);

    // ---- 标题 + 路径 + 操作按钮。
    auto* header = new QHBoxLayout();
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(8);

    auto* titleBox = new QVBoxLayout();
    titleBox->setContentsMargins(0, 0, 0, 0);
    titleBox->setSpacing(2);
    auto* title = new QLabel(QStringLiteral("日志"), this);
    title->setProperty("role", QStringLiteral("pageTitle"));
    pathLabel_ = new ElidedLabel(this);
    pathLabel_->setObjectName(QStringLiteral("logPathLabel"));
    pathLabel_->applyFont(11, 400, false);
    pathLabel_->setTextColor(color::Text3);
    pathLabel_->setText(QStringLiteral("日志文件：—"));
    pathLabel_->setWidthCap(560);
    pathLabel_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    titleBox->addWidget(title);
    titleBox->addWidget(pathLabel_);
    header->addLayout(titleBox, 1);

    auto makeButton = [this](const QString& text, Icon iconKind, const QString& tip) {
        auto* button = new QPushButton(text, this);
        button->setProperty("small", true);
        button->setIcon(labbeam::ui::icon(iconKind, color::Text2, 16));
        button->setIconSize(QSize(16, 16));
        button->setFixedHeight(32);
        button->setCursor(Qt::PointingHandCursor);
        button->setToolTip(tip);
        return button;
    };

    openFileButton_ = makeButton(QStringLiteral("打开文件"), Icon::FileText, QStringLiteral("用系统默认程序打开 capture.log"));
    openFolderButton_ = makeButton(QStringLiteral("打开文件夹"), Icon::Folder, QStringLiteral("在文件资源管理器中打开日志所在目录"));
    reloadButton_ = makeButton(QStringLiteral("重新加载"), Icon::Refresh, QStringLiteral("重新读取日志末尾 400 行"));
    clearButton_ = makeButton(QStringLiteral("清空视图"), Icon::Close, QStringLiteral("只清空当前显示，不修改或删除日志文件"));
    header->addWidget(openFileButton_, 0, Qt::AlignVCenter);
    header->addWidget(openFolderButton_, 0, Qt::AlignVCenter);
    header->addWidget(reloadButton_, 0, Qt::AlignVCenter);
    header->addWidget(clearButton_, 0, Qt::AlignVCenter);
    root->addLayout(header);

    // ---- 筛选工具条。
    auto* toolbar = new QHBoxLayout();
    toolbar->setContentsMargins(0, 0, 0, 0);
    toolbar->setSpacing(10);

    levelControl_ = new SegmentedControl({QStringLiteral("全部"), QStringLiteral("信息"), QStringLiteral("警告"), QStringLiteral("错误")}, this, 30);
    levelControl_->setObjectName(QStringLiteral("logLevelControl"));
    levelControl_->setAccessibleName(QStringLiteral("日志级别筛选"));
    levelControl_->setToolTip(QStringLiteral("级别筛选：全部 / 信息（含调试） / 警告 / 错误"));
    toolbar->addWidget(levelControl_, 0, Qt::AlignVCenter);

    searchEdit_ = new QLineEdit(this);
    searchEdit_->setObjectName(QStringLiteral("logSearchEdit"));
    searchEdit_->setPlaceholderText(QStringLiteral("搜索日志内容…"));
    searchEdit_->setClearButtonEnabled(true);
    searchEdit_->setFixedHeight(32);
    searchEdit_->setFixedWidth(260);
    searchEdit_->setToolTip(QStringLiteral("按内容过滤当前显示的日志（不区分大小写）"));
    searchEdit_->addAction(icon(Icon::Search, color::Text3, 16), QLineEdit::LeadingPosition);
    toolbar->addWidget(searchEdit_, 0, Qt::AlignVCenter);

    auto* followLabel = new QLabel(QStringLiteral("自动跟随"), this);
    followLabel->setProperty("role", QStringLiteral("leftHint"));
    followSwitch_ = new ToggleSwitch(this);
    followSwitch_->setObjectName(QStringLiteral("logFollowSwitch"));
    followSwitch_->setChecked(true);
    followSwitch_->setToolTip(QStringLiteral("开启后新日志到达时自动滚动到末尾"));
    followSwitch_->setAccessibleName(QStringLiteral("自动跟随日志"));
    toolbar->addSpacing(4);
    toolbar->addWidget(followLabel, 0, Qt::AlignVCenter);
    toolbar->addWidget(followSwitch_, 0, Qt::AlignVCenter);
    toolbar->addStretch(1);

    countLabel_ = new QLabel(QStringLiteral("显示 0 / 共 0 条"), this);
    countLabel_->setObjectName(QStringLiteral("logCountLabel"));
    countLabel_->setProperty("role", QStringLiteral("leftHint"));
    countLabel_->setToolTip(QStringLiteral("启动加载最近 400 行；实时尾随每 400ms 轮询；内存中最多保留最近 2000 条"));
    countLabel_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    toolbar->addWidget(countLabel_, 0, Qt::AlignVCenter);
    root->addLayout(toolbar);

    // ---- 内联提示（读取错误/打开失败等）。
    noticeLabel_ = new QLabel(this);
    noticeLabel_->setObjectName(QStringLiteral("logNotice"));
    noticeLabel_->setWordWrap(true);
    noticeLabel_->setVisible(false);
    noticeLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    root->addWidget(noticeLabel_);

    // ---- 日志视图。
    view_ = new QPlainTextEdit(this);
    view_->setObjectName(QStringLiteral("logView"));
    view_->setReadOnly(true);
    view_->setUndoRedoEnabled(false);
    view_->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    view_->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    view_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    view_->setAccessibleName(QStringLiteral("日志内容"));
    QFont logFont;
    logFont.setFamilies({QStringLiteral("Cascadia Mono"), QStringLiteral("Consolas"), QStringLiteral("Microsoft YaHei UI")});
    logFont.setPixelSize(12);
    logFont.setStyleHint(QFont::Monospace);
    view_->setFont(logFont);
    QPalette pal = view_->palette();
    pal.setColor(QPalette::PlaceholderText, QColor(QStringLiteral("#94A3B8")));
    view_->setPalette(pal);
    root->addWidget(view_, 1);

    connect(openFileButton_, &QPushButton::clicked, this, &LogsPage::openFile);
    connect(openFolderButton_, &QPushButton::clicked, this, &LogsPage::openFolder);
    connect(reloadButton_, &QPushButton::clicked, this, &LogsPage::reload);
    connect(clearButton_, &QPushButton::clicked, this, &LogsPage::clearView);
    connect(levelControl_, &SegmentedControl::currentChanged, this, [this](int index) {
        level_ = index;
        applyFilterAndRender();
    });
    connect(searchEdit_, &QLineEdit::textChanged, this, [this](const QString&) { applyFilterAndRender(); });
    connect(followSwitch_, &QCheckBox::toggled, this, [this](bool checked) {
        if (checked && view_) {
            view_->verticalScrollBar()->setValue(view_->verticalScrollBar()->maximum());
        }
    });

    applyFilterAndRender();
}

void LogsPage::setLogFilePath(const QString& path)
{
    const bool same = path == logPath_;
    logPath_ = path;
    reader_.setFilePath(path);
    if (path.isEmpty()) {
        pathLabel_->setText(QStringLiteral("日志文件：不可用"));
        pathLabel_->setToolTip(QStringLiteral("日志文件不可用"));
    } else {
        const QString nativePath = QDir::toNativeSeparators(path);
        pathLabel_->setText(QStringLiteral("日志文件：%1").arg(nativePath));
        pathLabel_->setToolTip(QStringLiteral("实时日志文件：%1").arg(nativePath));
    }
    if (!same) {
        reload();
    }
}

void LogsPage::reload()
{
    entries_.clear();
    cleared_ = false;
    readError_.clear();
    reader_.setFilePath(logPath_);
    reader_.reset();
    readError_.clear();
    entries_ = reader_.loadRecent(kInitialLines, &readError_);
    lastFileSize_ = logPath_.isEmpty() ? 0 : (QFileInfo::exists(logPath_) ? QFileInfo(logPath_).size() : 0);
    if (!readError_.isEmpty()) {
        setNotice(QStringLiteral("日志读取失败：%1").arg(readError_), true);
    } else {
        setNotice(QString(), false);
    }
    applyFilterAndRender();
}

void LogsPage::poll()
{
    if (logPath_.isEmpty()) {
        return;
    }
    const QFileInfo info(logPath_);
    const qint64 size = info.exists() ? info.size() : 0;
    if (info.exists() && size < lastFileSize_) {
        // 文件被截断或替换：丢弃旧显示，由 reader 从头读取新内容。
        entries_.clear();
        cleared_ = false;
    }
    QString error;
    const QVector<LogEntry> fresh = reader_.readNew(&error);
    lastFileSize_ = size;
    if (!error.isEmpty()) {
        if (error != readError_) {
            readError_ = error;
            setNotice(QStringLiteral("日志读取失败：%1").arg(error), true);
            applyFilterAndRender();
        }
        return;
    }
    if (!readError_.isEmpty()) {
        readError_.clear();
        setNotice(QString(), false);
    }
    if (!fresh.isEmpty()) {
        appendEntries(fresh);
        applyFilterAndRender();
    }
}

void LogsPage::appendEntries(const QVector<LogEntry>& fresh)
{
    entries_.append(fresh);
    if (entries_.size() > kMaxEntries) {
        entries_.erase(entries_.begin(), entries_.begin() + (entries_.size() - kMaxEntries));
    }
    cleared_ = false;
}

bool LogsPage::levelMatches(const LogEntry& entry) const
{
    switch (level_) {
    case 1: // 信息（含调试）
        return entry.level == LogLevel::Info || entry.level == LogLevel::Debug;
    case 2:
        return entry.level == LogLevel::Warning;
    case 3:
        return entry.level == LogLevel::Critical;
    default:
        return true;
    }
}

void LogsPage::applyFilterAndRender()
{
    renderView();
    updateCounts();
}

void LogsPage::updateCounts()
{
    if (!countLabel_) {
        return;
    }
    const QString search = searchEdit_ ? searchEdit_->text().trimmed() : QString();
    int visible = 0;
    for (const LogEntry& entry : entries_) {
        if (levelMatches(entry) && (search.isEmpty() || entry.message.contains(search, Qt::CaseInsensitive))) {
            ++visible;
        }
    }
    countLabel_->setText(QStringLiteral("显示 %1 / 共 %2 条").arg(visible).arg(entries_.size()));
    if (clearButton_) {
        clearButton_->setEnabled(!entries_.isEmpty());
    }
}

void LogsPage::renderView()
{
    if (!view_) {
        return;
    }
    const QString search = searchEdit_ ? searchEdit_->text().trimmed() : QString();
    QVector<LogEntry> visible;
    visible.reserve(entries_.size());
    for (const LogEntry& entry : entries_) {
        if (levelMatches(entry) && (search.isEmpty() || entry.message.contains(search, Qt::CaseInsensitive))) {
            visible.append(entry);
        }
    }

    const bool follow = followSwitch_ && followSwitch_->isChecked();
    const int oldValue = view_->verticalScrollBar()->value();

    view_->clear();
    QTextCharFormat timestampFormat;
    timestampFormat.setForeground(QColor(QStringLiteral("#94A3B8")));
    QTextCharFormat messageFormat;
    messageFormat.setForeground(QColor(QStringLiteral("#1E293B")));
    QTextCharFormat continuationFormat;
    continuationFormat.setForeground(QColor(QStringLiteral("#64748B")));

    QTextCursor cursor(view_->document());
    cursor.beginEditBlock();
    for (const LogEntry& entry : visible) {
        if (entry.timestampValid) {
            cursor.insertText(entry.timestamp.toLocalTime().toString(QStringLiteral("HH:mm:ss.zzz")) + QStringLiteral(" "), timestampFormat);
            QTextCharFormat levelFormat;
            levelFormat.setForeground(levelColor(entry.level));
            levelFormat.setFontWeight(QFont::DemiBold);
            cursor.insertText(logLevelLabel(entry.level), levelFormat);
            cursor.insertText(QStringLiteral("  "), messageFormat);
            cursor.insertText(entry.message, messageFormat);
            cursor.insertText(QStringLiteral("\n"), messageFormat);
        } else {
            // 续行或无法解析的行：按原文显示，不伪造时间戳/级别。
            cursor.insertText(QStringLiteral("    "), continuationFormat);
            cursor.insertText(entry.message, continuationFormat);
            cursor.insertText(QStringLiteral("\n"), continuationFormat);
        }
    }
    cursor.endEditBlock();

    // 空态/错误提示。
    QString placeholder;
    if (!readError_.isEmpty()) {
        placeholder = QStringLiteral("无法读取日志：%1").arg(readError_);
    } else if (logPath_.isEmpty()) {
        placeholder = QStringLiteral("日志文件不可用");
    } else if (!QFileInfo::exists(logPath_)) {
        placeholder = QStringLiteral("日志文件尚未生成：%1").arg(QDir::toNativeSeparators(logPath_));
    } else if (entries_.isEmpty()) {
        placeholder = cleared_ ? QStringLiteral("视图已清空；新的日志会继续显示") : QStringLiteral("暂无日志记录");
    } else if (visible.isEmpty()) {
        placeholder = QStringLiteral("没有匹配当前筛选的日志");
    }
    view_->setPlaceholderText(placeholder);

    QTimer::singleShot(0, view_, [this, follow, oldValue]() {
        if (!view_) {
            return;
        }
        QScrollBar* bar = view_->verticalScrollBar();
        bar->setValue(follow ? bar->maximum() : qMin(oldValue, bar->maximum()));
    });
}

void LogsPage::setNotice(const QString& text, bool error)
{
    if (!noticeLabel_) {
        return;
    }
    noticeLabel_->setText(text);
    noticeLabel_->setStyleSheet(error ? QStringLiteral("color:#B91C1C;font-size:11px;background:transparent;")
                                      : QStringLiteral("color:#B45309;font-size:11px;background:transparent;"));
    noticeLabel_->setVisible(!text.isEmpty());
}

void LogsPage::openFile()
{
    if (logPath_.isEmpty() || !QFileInfo::exists(logPath_)) {
        const QString message = logPath_.isEmpty()
                                    ? QStringLiteral("日志文件路径不可用。")
                                    : QStringLiteral("日志文件不存在：%1。请先运行一次采集以生成日志。").arg(QDir::toNativeSeparators(logPath_));
        setNotice(message, true);
        emit errorOccurred(QStringLiteral("无法打开日志文件"), message);
        return;
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(logPath_))) {
        const QString message = QStringLiteral("系统未能打开日志文件：%1").arg(QDir::toNativeSeparators(logPath_));
        setNotice(message, true);
        emit errorOccurred(QStringLiteral("无法打开日志文件"), message);
    }
}

void LogsPage::openFolder()
{
    const QString folder = logPath_.isEmpty() ? QString() : QFileInfo(logPath_).absolutePath();
    if (folder.isEmpty() || !QDir(folder).exists()) {
        const QString message = folder.isEmpty() ? QStringLiteral("日志所在目录不可用。")
                                                  : QStringLiteral("日志所在目录不存在：%1。").arg(QDir::toNativeSeparators(folder));
        setNotice(message, true);
        emit errorOccurred(QStringLiteral("无法打开日志文件夹"), message);
        return;
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(folder))) {
        const QString message = QStringLiteral("系统未能打开日志文件夹：%1").arg(QDir::toNativeSeparators(folder));
        setNotice(message, true);
        emit errorOccurred(QStringLiteral("无法打开日志文件夹"), message);
    }
}

void LogsPage::clearView()
{
    entries_.clear();
    cleared_ = true;
    if (!readError_.isEmpty()) {
        readError_.clear();
    }
    setNotice(QString(), false);
    applyFilterAndRender();
    emit statusMessage(QStringLiteral("已清空日志视图（未修改日志文件）"));
}

} // 命名空间 labbeam::ui
