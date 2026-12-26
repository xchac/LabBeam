#pragma once

#include <QWidget>

class QLabel;

namespace labbeam::ui {

// 关于页：品牌与版本、阶段、自研/集成边界、运行环境、路径与常用命令。
// 内容来自程序当前运行环境与工程配置，均为只读展示。
class AboutPage : public QWidget {
    Q_OBJECT

public:
    explicit AboutPage(QWidget* parent = nullptr);

    void setPaths(const QString& logPath, const QString& uiIniPath, const QString& historyPath, const QString& recordingsDir);

private:
    void buildUi();
    QLabel* makeValueLabel(const QString& text, QWidget* parent);

    QLabel* logPathValue_ = nullptr;
    QLabel* iniPathValue_ = nullptr;
    QLabel* historyPathValue_ = nullptr;
    QLabel* recordingsValue_ = nullptr;
};

} // 命名空间 labbeam::ui
