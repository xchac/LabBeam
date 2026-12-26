#include "capturepage.h"

#include <QHBoxLayout>
#include <QVBoxLayout>

namespace labbeam::ui {

CapturePage::CapturePage(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("capturePage"));

    root_ = new QVBoxLayout(this);
    root_->setContentsMargins(20, 6, 20, 8);
    root_->setSpacing(8);

    bandLayout_ = new QVBoxLayout();
    bandLayout_->setContentsMargins(0, 0, 0, 0);
    bandLayout_->setSpacing(10);

    workspace_ = new QHBoxLayout();
    workspace_->setContentsMargins(0, 0, 0, 0);
    workspace_->setSpacing(16);

    root_->addLayout(bandLayout_);
    root_->addLayout(workspace_, 1);
}

void CapturePage::setMetricsBand(QWidget* band)
{
    bandLayout_->addWidget(band);
}

void CapturePage::setWorkspace(QWidget* previewCard, QWidget* rail)
{
    workspace_->addWidget(previewCard, 1);
    workspace_->addWidget(rail, 0);
}

} // 命名空间 labbeam::ui
