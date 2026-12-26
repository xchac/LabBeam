#pragma once

#include <QLabel>

namespace labbeam::ui {

// 小巧的圆角状态胶囊，可带前置圆点。继承 QLabel，使现有
// setText() 调用点继续可用；自行绘制（无需 QSS）。
class StatusPill : public QLabel {
public:
    enum class Tone { Neutral, Live, Rec, Accent };

    explicit StatusPill(QWidget* parent = nullptr);

    void setTone(Tone tone);
    Tone tone() const { return tone_; }
    void setShowDot(bool show);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    struct Palette {
        QColor background;
        QColor dot;
        QColor text;
    };
    Palette paletteFor(Tone tone) const;

    Tone tone_ = Tone::Neutral;
    bool showDot_ = true;
};

} // 命名空间 labbeam::ui
