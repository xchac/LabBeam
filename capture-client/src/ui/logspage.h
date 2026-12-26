#pragma once

#include "logtail.h"

#include <QVector>
#include <QWidget>

class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTimer;

namespace labbeam::ui {

class ElidedLabel;
class SegmentedControl;
class ToggleSwitch;

// 日志页：用 LogTailReader 读取真实 capture.log，启动加载最近 400 行后
// 每 400ms 尾随新行；支持级别筛选、内容搜索、自动跟随、重新加载、
// 打开文件/文件夹与"清空视图（仅清显示）"。不会修改或删除日志文件。
class LogsPage : public QWidget {
    Q_OBJECT

public:
    explicit LogsPage(QWidget* parent = nullptr);

    void setLogFilePath(const QString& path);
    QString logFilePath() const { return logPath_; }
    void reload();
    int entryCount() const { return entries_.size(); }

signals:
    void errorOccurred(const QString& title, const QString& message);
    void statusMessage(const QString& message);

private:
    void buildUi();
    void poll();
    void appendEntries(const QVector<LogEntry>& fresh);
    void applyFilterAndRender();
    void renderView();
    void updateCounts();
    void setNotice(const QString& text, bool error);
    bool levelMatches(const LogEntry& entry) const;
    void openFile();
    void openFolder();
    void clearView();

    LogTailReader reader_;
    QVector<LogEntry> entries_;
    QString logPath_;
    qint64 lastFileSize_ = 0;
    int level_ = 0;
    bool cleared_ = false;
    QString readError_;

    SegmentedControl* levelControl_ = nullptr;
    QLineEdit* searchEdit_ = nullptr;
    ToggleSwitch* followSwitch_ = nullptr;
    QPushButton* reloadButton_ = nullptr;
    QPushButton* openFileButton_ = nullptr;
    QPushButton* openFolderButton_ = nullptr;
    QPushButton* clearButton_ = nullptr;
    ElidedLabel* pathLabel_ = nullptr;
    QLabel* countLabel_ = nullptr;
    QLabel* noticeLabel_ = nullptr;
    QPlainTextEdit* view_ = nullptr;
    QTimer* pollTimer_ = nullptr;
};

} // 命名空间 labbeam::ui
