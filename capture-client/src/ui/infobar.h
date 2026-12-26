#pragma once

#include <QWidget>

class QLabel;
class QPushButton;

namespace labbeam::ui {

// 非模态内联错误条（Fluent InfoBar 风格），替代 QMessageBox：
// 显示标题与正文，不抢焦点，可手动关闭，新错误覆盖旧错误；
// 没有错误时隐藏。
class InfoBar : public QWidget {
public:
    explicit InfoBar(QWidget* parent = nullptr);

    void showError(const QString& title, const QString& message);
    void clear();
    bool hasError() const { return hasError_; }
    QString errorTitle() const { return title_; }
    QString errorMessage() const { return message_; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QLabel* messageLabel_ = nullptr;
    QPushButton* closeButton_ = nullptr;
    QLabel* iconLabel_ = nullptr;
    QString title_;
    QString message_;
    bool hasError_ = false;
};

} // 命名空间 labbeam::ui
