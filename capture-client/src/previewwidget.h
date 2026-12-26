#pragma once

#include <QImage>
#include <QWidget>

namespace labbeam {

// Paints the newest preview frame, scaled with aspect ratio preserved.
// It never owns capture or encoding work; the GUI only feeds it the latest
// frame from LatestFrameSlot.
class PreviewWidget : public QWidget {
public:
    explicit PreviewWidget(QWidget* parent = nullptr);

    void setFrame(const QImage& image);
    void clear();

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QImage image_;
};

} // namespace labbeam
