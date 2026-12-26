#include "outputspage.h"

#include "elidedlabel.h"
#include "icons.h"
#include "segmentedcontrol.h"
#include "theme.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace labbeam::ui {

namespace {

QString num(quint64 value)
{
    return QLocale(QLocale::English, QLocale::UnitedStates).toString(static_cast<qulonglong>(value));
}

QString formatBytes(quint64 bytes)
{
    if (bytes >= 1000000000ULL) {
        return QStringLiteral("%1 GB").arg(static_cast<double>(bytes) / 1e9, 0, 'f', 2);
    }
    if (bytes >= 1000000ULL) {
        return QStringLiteral("%1 MB").arg(static_cast<double>(bytes) / 1e6, 0, 'f', 2);
    }
    if (bytes >= 1000ULL) {
        return QStringLiteral("%1 KB").arg(static_cast<double>(bytes) / 1e3, 0, 'f', 1);
    }
    return QStringLiteral("%1 B").arg(bytes);
}

QString durationText(double seconds)
{
    const int total = qMax(0, qRound(seconds));
    if (total >= 3600) {
        return QStringLiteral("%1:%2:%3")
            .arg(total / 3600)
            .arg((total % 3600) / 60, 2, 10, QLatin1Char('0'))
            .arg(total % 60, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2").arg(total / 60, 2, 10, QLatin1Char('0')).arg(total % 60, 2, 10, QLatin1Char('0'));
}

QString startedText(const OutputSession& session)
{
    if (!session.startedAt.isValid()) {
        return QStringLiteral("—");
    }
    return session.startedAt.toLocalTime().toString(QStringLiteral("MM-dd HH:mm:ss"));
}

QString statusKey(OutputStatus status)
{
    switch (status) {
    case OutputStatus::Recording:
        return QStringLiteral("recording");
    case OutputStatus::Completed:
        return QStringLiteral("completed");
    case OutputStatus::Failed:
        return QStringLiteral("failed");
    case OutputStatus::Interrupted:
        return QStringLiteral("interrupted");
    }
    return QStringLiteral("completed");
}

QString kindKey(OutputKind kind)
{
    return kind == OutputKind::Rtmp ? QStringLiteral("rtmp") : QStringLiteral("local");
}

QPushButton* makeRowButton(QWidget* parent, const QString& text, Icon iconKind, const QString& tip)
{
    auto* button = new QPushButton(text, parent);
    button->setProperty("small", true);
    button->setProperty("variant", QStringLiteral("ghost"));
    button->setIcon(labbeam::ui::icon(iconKind, color::Text2, 16));
    button->setIconSize(QSize(16, 16));
    button->setFixedHeight(28);
    button->setCursor(Qt::PointingHandCursor);
    button->setToolTip(tip);
    return button;
}

} // 匿名命名空间

OutputsPage::OutputsPage(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("outputsPage"));
    buildUi();
    refresh();
}

void OutputsPage::setStore(OutputHistoryStore* store)
{
    store_ = store;
    refresh();
}

void OutputsPage::buildUi()
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 12, 20, 12);
    root->setSpacing(10);

    // ---- 标题 + 历史路径 + 计数提示。
    auto* header = new QHBoxLayout();
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(8);
    auto* titleBox = new QVBoxLayout();
    titleBox->setContentsMargins(0, 0, 0, 0);
    titleBox->setSpacing(2);
    auto* title = new QLabel(QStringLiteral("输出结果"), this);
    title->setProperty("role", QStringLiteral("pageTitle"));
    subtitleLabel_ = new ElidedLabel(this);
    subtitleLabel_->setObjectName(QStringLiteral("outputsSubtitle"));
    subtitleLabel_->applyFont(11, 400, false);
    subtitleLabel_->setTextColor(color::Text3);
    subtitleLabel_->setWidthCap(760);
    subtitleLabel_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    subtitleLabel_->setText(QStringLiteral("本地录制与 RTMP 推流会话历史"));
    titleBox->addWidget(title);
    titleBox->addWidget(subtitleLabel_);
    header->addLayout(titleBox, 1);
    noticeLabel_ = new QLabel(this);
    noticeLabel_->setObjectName(QStringLiteral("outputsNotice"));
    noticeLabel_->setVisible(false);
    noticeLabel_->setStyleSheet(QStringLiteral("color:#0B7A5A;font-size:11px;font-weight:600;background:transparent;"));
    header->addWidget(noticeLabel_, 0, Qt::AlignVCenter);
    root->addLayout(header);

    // ---- 摘要统计卡。
    auto* summaryCard = new QFrame(this);
    summaryCard->setObjectName(QStringLiteral("card"));
    auto* summaryLayout = new QHBoxLayout(summaryCard);
    summaryLayout->setContentsMargins(18, 12, 18, 12);
    summaryLayout->setSpacing(24);
    const QStringList labels = {
        QStringLiteral("本地录制"),
        QStringLiteral("RTMP 推流"),
        QStringLiteral("累计时长"),
        QStringLiteral("累计写出负载"),
        QStringLiteral("累计文件大小"),
        QStringLiteral("失败 / 中断"),
    };
    for (int i = 0; i < labels.size(); ++i) {
        auto* tile = new QWidget(summaryCard);
        auto* tileLayout = new QVBoxLayout(tile);
        tileLayout->setContentsMargins(0, 0, 0, 0);
        tileLayout->setSpacing(2);
        auto* label = new QLabel(labels.at(i), tile);
        label->setProperty("role", QStringLiteral("statLabel"));
        auto* valueRow = new QHBoxLayout();
        valueRow->setContentsMargins(0, 0, 0, 0);
        valueRow->setSpacing(4);
        auto* value = new QLabel(QStringLiteral("—"), tile);
        value->setProperty("role", QStringLiteral("statValue"));
        auto* suffix = new QLabel(tile);
        suffix->setProperty("role", QStringLiteral("statSuffix"));
        valueRow->addWidget(value, 0, Qt::AlignBaseline);
        valueRow->addWidget(suffix, 0, Qt::AlignBaseline);
        valueRow->addStretch(1);
        tileLayout->addWidget(label);
        tileLayout->addLayout(valueRow);
        summaryLayout->addWidget(tile, 1);
        summaryValues_.append(value);
        summarySuffixes_.append(suffix);
    }
    root->addWidget(summaryCard);

    // ---- 筛选 + 条数。
    auto* toolbar = new QHBoxLayout();
    toolbar->setContentsMargins(0, 0, 0, 0);
    toolbar->setSpacing(10);
    filterControl_ = new SegmentedControl({QStringLiteral("全部"), QStringLiteral("本地 FLV"), QStringLiteral("RTMP")}, this, 30);
    filterControl_->setObjectName(QStringLiteral("outputsFilter"));
    filterControl_->setAccessibleName(QStringLiteral("输出类型筛选"));
    toolbar->addWidget(filterControl_, 0, Qt::AlignVCenter);
    toolbar->addStretch(1);
    countLabel_ = new ElidedLabel(this);
    countLabel_->setObjectName(QStringLiteral("outputsCount"));
    countLabel_->applyFont(11, 400, false);
    countLabel_->setTextColor(color::Text3);
    countLabel_->setWidthCap(420);
    countLabel_->setText(QStringLiteral("共 0 条"));
    countLabel_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    toolbar->addWidget(countLabel_, 0, Qt::AlignVCenter);
    root->addLayout(toolbar);

    // ---- 会话列表。
    scroll_ = new QScrollArea(this);
    scroll_->setObjectName(QStringLiteral("outputsScroll"));
    scroll_->setWidgetResizable(true);
    scroll_->setFrameShape(QFrame::NoFrame);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll_->setStyleSheet(QStringLiteral(
        "QScrollArea#outputsScroll { background: transparent; border: none; }"
        "QScrollArea#outputsScroll > QWidget > QWidget { background: transparent; }"));
    listHost_ = new QWidget();
    listHost_->setObjectName(QStringLiteral("outputsListHost"));
    listLayout_ = new QVBoxLayout(listHost_);
    listLayout_->setContentsMargins(0, 0, 6, 0);
    listLayout_->setSpacing(8);
    listLayout_->addStretch(1);
    scroll_->setWidget(listHost_);
    root->addWidget(scroll_, 1);

    connect(filterControl_, &SegmentedControl::currentChanged, this, [this](int index) {
        filter_ = index;
        rebuildRows();
    });
}

void OutputsPage::refresh()
{
    updateSummary();
    rebuildRows();
}

void OutputsPage::updateSummary()
{
    if (summaryValues_.isEmpty()) {
        return;
    }
    const QVector<OutputSession> sessions = store_ ? store_->sessions() : QVector<OutputSession>();
    int localCount = 0;
    int rtmpCount = 0;
    int failedCount = 0;
    double totalDuration = 0.0;
    quint64 totalBytes = 0;
    quint64 totalFileBytes = 0;
    for (const OutputSession& session : sessions) {
        if (session.kind == OutputKind::LocalFlv) {
            ++localCount;
        } else {
            ++rtmpCount;
        }
        if (session.status == OutputStatus::Failed || session.status == OutputStatus::Interrupted) {
            ++failedCount;
        }
        totalDuration += session.durationSeconds;
        totalBytes += session.bytesWritten;
        totalFileBytes += session.fileBytes;
    }

    auto setSummary = [this](int index, const QString& value, const QString& suffix) {
        if (index < summaryValues_.size()) {
            summaryValues_.at(index)->setText(value);
            summarySuffixes_.at(index)->setText(suffix);
            summarySuffixes_.at(index)->setVisible(!suffix.isEmpty());
        }
    };
    setSummary(0, QString::number(localCount), QStringLiteral("次"));
    setSummary(1, QString::number(rtmpCount), QStringLiteral("次"));
    setSummary(2, durationText(totalDuration), QString());
    setSummary(3, formatBytes(totalBytes), QString());
    setSummary(4, totalFileBytes > 0 ? formatBytes(totalFileBytes) : QStringLiteral("—"), QString());
    setSummary(5, QString::number(failedCount), QStringLiteral("次"));
}

void OutputsPage::rebuildRows()
{
    if (!listLayout_) {
        return;
    }
    const QVector<OutputSession> sessions = store_ ? store_->sessions() : QVector<OutputSession>();
    QVector<OutputSession> visible;
    for (const OutputSession& session : sessions) {
        if (filter_ == 0
            || (filter_ == 1 && session.kind == OutputKind::LocalFlv)
            || (filter_ == 2 && session.kind == OutputKind::Rtmp)) {
            visible.append(session);
        }
    }

    const int scrollValue = scroll_ ? scroll_->verticalScrollBar()->value() : 0;

    while (QLayoutItem* item = listLayout_->takeAt(0)) {
        if (QWidget* widget = item->widget()) {
            delete widget;
        }
        delete item;
    }

    if (visible.isEmpty()) {
        auto* emptyCard = new QFrame(listHost_);
        emptyCard->setObjectName(QStringLiteral("card"));
        emptyCard->setMinimumHeight(260);
        auto* emptyLayout = new QVBoxLayout(emptyCard);
        emptyLayout->setContentsMargins(24, 24, 24, 24);
        emptyLayout->setSpacing(8);
        emptyLayout->addStretch(1);
        auto* iconLabel = new QLabel(emptyCard);
        const bool anySessions = !sessions.isEmpty();
        iconLabel->setPixmap(iconPixmap(anySessions ? Icon::Search : Icon::Broadcast, color::Text4, 36));
        iconLabel->setAlignment(Qt::AlignCenter);
        iconLabel->setStyleSheet(QStringLiteral("background:transparent;"));
        emptyLayout->addWidget(iconLabel);
        auto* title = new QLabel(anySessions ? QStringLiteral("当前筛选没有输出会话") : QStringLiteral("还没有输出会话"), emptyCard);
        title->setAlignment(Qt::AlignCenter);
        title->setStyleSheet(QStringLiteral("color:#475569;font-size:14px;font-weight:600;background:transparent;"));
        emptyLayout->addWidget(title);
        auto* hint = new QLabel(anySessions
                                    ? QStringLiteral("切换到“全部”，或开始一次本地录制 / RTMP 推流。")
                                    : QStringLiteral("开始本地录制或 RTMP 推流后，会话会实时出现在这里；停止后写入输出历史并跨重启保留。"),
                                emptyCard);
        hint->setAlignment(Qt::AlignCenter);
        hint->setWordWrap(true);
        hint->setStyleSheet(QStringLiteral("color:#64748B;font-size:12px;background:transparent;"));
        emptyLayout->addWidget(hint);
        emptyLayout->addStretch(1);
        listLayout_->addWidget(emptyCard);
    } else {
        for (const OutputSession& session : visible) {
            auto* row = new QFrame(listHost_);
            row->setObjectName(QStringLiteral("outputRow"));
            auto* rowLayout = new QHBoxLayout(row);
            rowLayout->setContentsMargins(14, 10, 12, 10);
            rowLayout->setSpacing(12);

            const bool isRtmp = session.kind == OutputKind::Rtmp;
            const QColor tint = isRtmp ? QColor(QStringLiteral("#0891B2")) : QColor(QStringLiteral("#7C3AED"));
            auto* tile = new QLabel(row);
            tile->setFixedSize(36, 36);
            tile->setAlignment(Qt::AlignCenter);
            tile->setPixmap(iconPixmap(isRtmp ? Icon::Broadcast : Icon::FileText, tint, 18));
            tile->setStyleSheet(QStringLiteral("background:rgba(%1,%2,%3,0.10);border-radius:9px;").arg(tint.red()).arg(tint.green()).arg(tint.blue()));
            tile->setAttribute(Qt::WA_TransparentForMouseEvents, true);
            rowLayout->addWidget(tile, 0, Qt::AlignTop);

            auto* middle = new QVBoxLayout();
            middle->setContentsMargins(0, 0, 0, 0);
            middle->setSpacing(3);

            auto* topRow = new QHBoxLayout();
            topRow->setContentsMargins(0, 0, 0, 0);
            topRow->setSpacing(8);
            auto* kindPill = new QLabel(outputKindLabel(session.kind), row);
            kindPill->setProperty("role", QStringLiteral("outputKind"));
            kindPill->setProperty("kind", kindKey(session.kind));
            kindPill->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
            auto* target = new ElidedLabel(row);
            target->setObjectName(QStringLiteral("outputTarget"));
            target->applyFont(13, 600, false);
            target->setTextColor(color::Text);
            target->setText(session.target.isEmpty() ? QStringLiteral("（无目标）") : QDir::toNativeSeparators(session.target));
            target->setToolTip(session.target);
            target->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            target->setWidthCap(480);
            auto* status = new QLabel(outputStatusLabel(session.status), row);
            status->setProperty("role", QStringLiteral("outputStatus"));
            status->setProperty("state", statusKey(session.status));
            status->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
            topRow->addWidget(kindPill, 0, Qt::AlignVCenter);
            topRow->addWidget(target, 1, Qt::AlignVCenter);
            topRow->addWidget(status, 0, Qt::AlignVCenter);
            middle->addLayout(topRow);

            const quint64 drops = session.rawDropped + session.packetDropped + session.audioPcmDropped;
            QString detail = QStringLiteral("开始 %1 · 时长 %2 · 编码 %3 帧 · 写出 %4 包")
                                 .arg(startedText(session))
                                 .arg(durationText(session.durationSeconds))
                                 .arg(num(session.framesEncoded))
                                 .arg(num(session.packetsWritten));
            if (isRtmp) {
                detail += QStringLiteral(" · 负载 %1").arg(formatBytes(session.bytesWritten));
            } else {
                detail += QStringLiteral(" · 文件 %1（负载 %2）").arg(formatBytes(session.fileBytes), formatBytes(session.bytesWritten));
            }
            detail += QStringLiteral(" · 丢帧 %1").arg(num(drops));
            auto* detailLabel = new ElidedLabel(row);
            detailLabel->setObjectName(QStringLiteral("outputDetail"));
            detailLabel->applyFont(11, 400, false);
            detailLabel->setTextColor(color::Text3);
            detailLabel->setText(detail);
            detailLabel->setToolTip(detail);
            detailLabel->setWidthCap(640);
            detailLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            middle->addWidget(detailLabel);

            if (!session.error.isEmpty()) {
                auto* errorLabel = new QLabel(QStringLiteral("错误：%1").arg(session.error), row);
                errorLabel->setWordWrap(true);
                errorLabel->setStyleSheet(QStringLiteral("color:#B91C1C;font-size:11px;background:transparent;"));
                errorLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
                middle->addWidget(errorLabel);
            }
            rowLayout->addLayout(middle, 1);

            auto* actions = new QHBoxLayout();
            actions->setContentsMargins(0, 0, 0, 0);
            actions->setSpacing(2);
            if (!isRtmp) {
                auto* openFile = makeRowButton(row, QStringLiteral("打开文件"), Icon::FileText, QStringLiteral("用系统默认程序打开本地 FLV 文件"));
                openFile->setEnabled(session.status != OutputStatus::Recording);
                if (session.status == OutputStatus::Recording) {
                    openFile->setToolTip(QStringLiteral("会话进行中，停止录制后可打开文件"));
                }
                // 注意：这里只捕获目标路径，不修改任何会话或文件。
                const QString targetPath = session.target;
                connect(openFile, &QPushButton::clicked, this, [this, targetPath]() {
                    OutputSession copy;
                    copy.kind = OutputKind::LocalFlv;
                    copy.target = targetPath;
                    openSessionFile(copy);
                });
                actions->addWidget(openFile);
                auto* openFolder = makeRowButton(row, QStringLiteral("打开文件夹"), Icon::Folder, QStringLiteral("在文件资源管理器中打开输出所在目录"));
                connect(openFolder, &QPushButton::clicked, this, [this, targetPath]() {
                    OutputSession copy;
                    copy.kind = OutputKind::LocalFlv;
                    copy.target = targetPath;
                    openSessionFolder(copy);
                });
                actions->addWidget(openFolder);
                auto* copyButton = makeRowButton(row, QStringLiteral("复制路径"), Icon::Copy, QStringLiteral("复制本地输出路径到剪贴板"));
                connect(copyButton, &QPushButton::clicked, this, [this, targetPath]() {
                    OutputSession copySession;
                    copySession.kind = OutputKind::LocalFlv;
                    copySession.target = targetPath;
                    copyTarget(copySession);
                });
                actions->addWidget(copyButton);
            } else {
                auto* copyButton = makeRowButton(row, QStringLiteral("复制地址"), Icon::Copy, QStringLiteral("复制 RTMP 推流地址到剪贴板"));
                const QString targetUrl = session.target;
                connect(copyButton, &QPushButton::clicked, this, [this, targetUrl]() {
                    OutputSession copySession;
                    copySession.kind = OutputKind::Rtmp;
                    copySession.target = targetUrl;
                    copyTarget(copySession);
                });
                actions->addWidget(copyButton);
            }
            rowLayout->addLayout(actions);
            listLayout_->addWidget(row);
        }
    }
    listLayout_->addStretch(1);

    if (countLabel_) {
        countLabel_->setText(QStringLiteral("显示 %1 / 共 %2 条").arg(visible.size()).arg(sessions.size()));
        const QString historyPath = store_ ? QDir::toNativeSeparators(store_->filePath()) : QString();
        countLabel_->setToolTip(historyPath.isEmpty() ? QStringLiteral("输出历史文件不可用")
                                                       : QStringLiteral("输出历史文件：%1（最多保留 80 条）").arg(historyPath));
    }
    if (subtitleLabel_ && store_) {
        const QString historyPath = QDir::toNativeSeparators(store_->filePath());
        subtitleLabel_->setText(QStringLiteral("本地录制与 RTMP 推流会话历史 · 持久化到 %1").arg(historyPath));
        subtitleLabel_->setToolTip(QStringLiteral("输出历史文件：%1").arg(historyPath));
        subtitleLabel_->setWidthCap(760);
    }

    if (scroll_) {
        QTimer::singleShot(0, this, [this, scrollValue]() {
            if (scroll_) {
                scroll_->verticalScrollBar()->setValue(qMin(scrollValue, scroll_->verticalScrollBar()->maximum()));
            }
        });
    }
}

void OutputsPage::openSessionFile(const OutputSession& session)
{
    const QString target = session.target;
    if (target.isEmpty() || !QFileInfo::exists(target)) {
        const QString message = target.isEmpty() ? QStringLiteral("没有可打开的输出文件路径。")
                                                  : QStringLiteral("文件不存在：%1。可能已被移动或删除，程序不会改动输出文件。").arg(QDir::toNativeSeparators(target));
        emit errorOccurred(QStringLiteral("无法打开输出文件"), message);
        return;
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(target))) {
        emit errorOccurred(QStringLiteral("无法打开输出文件"), QStringLiteral("系统未能打开文件：%1").arg(QDir::toNativeSeparators(target)));
    }
}

void OutputsPage::openSessionFolder(const OutputSession& session)
{
    const QString target = session.target;
    const QString folder = target.isEmpty() ? QString() : QFileInfo(target).absolutePath();
    if (folder.isEmpty() || !QDir(folder).exists()) {
        const QString message = folder.isEmpty() ? QStringLiteral("没有可打开的输出目录。")
                                                  : QStringLiteral("输出目录不存在：%1。").arg(QDir::toNativeSeparators(folder));
        emit errorOccurred(QStringLiteral("无法打开输出文件夹"), message);
        return;
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(folder))) {
        emit errorOccurred(QStringLiteral("无法打开输出文件夹"), QStringLiteral("系统未能打开文件夹：%1").arg(QDir::toNativeSeparators(folder)));
    }
}

void OutputsPage::copyTarget(const OutputSession& session)
{
    const QString text = session.target;
    if (text.isEmpty()) {
        emit errorOccurred(QStringLiteral("无法复制路径"), QStringLiteral("该会话没有可复制的目标。"));
        return;
    }
    if (QClipboard* clipboard = QGuiApplication::clipboard()) {
        clipboard->setText(text);
    }
    const QString label = session.kind == OutputKind::Rtmp ? QStringLiteral("已复制 RTMP 地址到剪贴板") : QStringLiteral("已复制本地路径到剪贴板");
    showNotice(label);
    emit statusMessage(label);
}

void OutputsPage::showNotice(const QString& text)
{
    if (!noticeLabel_) {
        return;
    }
    noticeLabel_->setText(text);
    noticeLabel_->setVisible(true);
    QTimer::singleShot(2400, this, [this]() {
        if (noticeLabel_) {
            noticeLabel_->setVisible(false);
        }
    });
}

void OutputsPage::clearNotice()
{
    if (noticeLabel_) {
        noticeLabel_->setVisible(false);
    }
}

} // 命名空间 labbeam::ui
