#include "aboutpage.h"

#include "icons.h"
#include "theme.h"

#include <QCoreApplication>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QVBoxLayout>

#include <libavutil/avutil.h>

namespace labbeam::ui {

namespace {

QLabel* makeHeading(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setProperty("role", QStringLiteral("aboutHeading"));
    return label;
}

QLabel* makeBody(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setProperty("role", QStringLiteral("aboutBody"));
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    return label;
}

QFrame* makeCard(QWidget* parent)
{
    auto* card = new QFrame(parent);
    card->setObjectName(QStringLiteral("card"));
    return card;
}

} // 匿名命名空间

AboutPage::AboutPage(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("aboutPage"));
    buildUi();
}

QLabel* AboutPage::makeValueLabel(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setProperty("role", QStringLiteral("aboutValue"));
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    return label;
}

void AboutPage::buildUi()
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 12, 20, 12);
    root->setSpacing(0);

    auto* scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("aboutScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(QStringLiteral(
        "QScrollArea#aboutScroll { background: transparent; border: none; }"
        "QScrollArea#aboutScroll > QWidget > QWidget { background: transparent; }"));

    auto* content = new QWidget();
    content->setObjectName(QStringLiteral("aboutContent"));
    auto* layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 6, 0);
    layout->setSpacing(12);

    // ---- 品牌头卡。
    auto* hero = makeCard(content);
    auto* heroLayout = new QHBoxLayout(hero);
    heroLayout->setContentsMargins(22, 18, 22, 18);
    heroLayout->setSpacing(14);

    auto* mark = new QLabel(hero);
    mark->setPixmap(iconPixmap(Icon::Brand, color::Accent, 46));
    mark->setFixedSize(46, 46);
    mark->setStyleSheet(QStringLiteral("background:transparent;"));
    mark->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    auto* heroText = new QVBoxLayout();
    heroText->setContentsMargins(0, 0, 0, 0);
    heroText->setSpacing(3);
    auto* nameRow = new QHBoxLayout();
    nameRow->setContentsMargins(0, 0, 0, 0);
    nameRow->setSpacing(10);
    auto* name = new QLabel(QStringLiteral("LabBeam"), hero);
    name->setProperty("role", QStringLiteral("aboutName"));
    nameRow->addWidget(name, 0, Qt::AlignBaseline);
    const QString version = QCoreApplication::applicationVersion().isEmpty()
                                ? QStringLiteral("0.4.0")
                                : QCoreApplication::applicationVersion();
    auto* versionLabel = new QLabel(QStringLiteral("版本 %1").arg(version), hero);
    versionLabel->setProperty("role", QStringLiteral("aboutVersion"));
    nameRow->addWidget(versionLabel, 0, Qt::AlignBaseline);
    nameRow->addStretch(1);
    heroText->addLayout(nameRow);

    auto* stage = new QLabel(QStringLiteral("阶段 1D · 多页工作台"), hero);
    stage->setProperty("role", QStringLiteral("aboutStage"));
    heroText->addWidget(stage);
    auto* tagline = new QLabel(QStringLiteral("屏幕采集 · 本地 FLV 录制 · RTMP 推流 · 实时性能与日志 · 输出历史"), hero);
    tagline->setProperty("role", QStringLiteral("aboutBody"));
    heroText->addWidget(tagline);
    heroLayout->addWidget(mark, 0, Qt::AlignTop);
    heroLayout->addLayout(heroText, 1);
    layout->addWidget(hero);

    // ---- 自研 / 集成边界。
    auto* boundaryRow = new QHBoxLayout();
    boundaryRow->setContentsMargins(0, 0, 0, 0);
    boundaryRow->setSpacing(12);

    auto* ownCard = makeCard(content);
    auto* ownLayout = new QVBoxLayout(ownCard);
    ownLayout->setContentsMargins(20, 16, 20, 16);
    ownLayout->setSpacing(6);
    ownLayout->addWidget(makeHeading(QStringLiteral("自研部分"), ownCard));
    ownLayout->addWidget(makeBody(QStringLiteral("• 采集线程、帧槽与有界队列；1 Hz 指标口径与自绘控件"), ownCard));
    ownLayout->addWidget(makeBody(QStringLiteral("• 编码/封装编排、时间轴、丢帧与失败处理（MediaPipeline）"), ownCard));
    ownLayout->addWidget(makeBody(QStringLiteral("• 日志尾随（LogTailReader）与输出历史（OutputHistoryStore）"), ownCard));
    ownLayout->addWidget(makeBody(QStringLiteral("• 多页工作台：页面导航、性能页滑动动画与自定义排序（拖拽 / 上移 / 下移 / 置顶）、INI 持久化"), ownCard));
    ownLayout->addStretch(1);
    boundaryRow->addWidget(ownCard, 1);

    auto* integrationCard = makeCard(content);
    auto* integrationLayout = new QVBoxLayout(integrationCard);
    integrationLayout->setContentsMargins(20, 16, 20, 16);
    integrationLayout->setSpacing(6);
    integrationLayout->addWidget(makeHeading(QStringLiteral("集成部分"), integrationCard));
    integrationLayout->addWidget(makeBody(QStringLiteral("• Qt 6 Widgets / Qt Multimedia（麦克风采集）"), integrationCard));
    integrationLayout->addWidget(makeBody(QStringLiteral("• FFmpeg：libx264 视频编码、AAC 音频编码、FLV 封装与 RTMP 输出"), integrationCard));
    integrationLayout->addWidget(makeBody(QStringLiteral("• MediaMTX：外部媒体服务器（默认 RTMP 1935 / RTSP 8554）"), integrationCard));
    integrationLayout->addWidget(makeBody(QStringLiteral("• Windows GDI 主屏/区域抓取；界面不使用 QML / WebEngine / 第三方 UI 库"), integrationCard));
    integrationLayout->addStretch(1);
    boundaryRow->addWidget(integrationCard, 1);
    layout->addLayout(boundaryRow);

    // ---- 运行环境。
    auto* envCard = makeCard(content);
    auto* envLayout = new QVBoxLayout(envCard);
    envLayout->setContentsMargins(20, 16, 20, 16);
    envLayout->setSpacing(8);
    envLayout->addWidget(makeHeading(QStringLiteral("运行环境"), envCard));

    auto* envGrid = new QGridLayout();
    envGrid->setContentsMargins(0, 2, 0, 0);
    envGrid->setHorizontalSpacing(16);
    envGrid->setVerticalSpacing(6);
    envGrid->setColumnMinimumWidth(0, 88);
    envGrid->setColumnStretch(1, 1);

    // 用编译期库版本号展示 FFmpeg，不额外依赖运行时符号。
    const QString ffmpegVersion = QStringLiteral("avutil %1.%2.%3")
                                      .arg(LIBAVUTIL_VERSION_MAJOR)
                                      .arg(LIBAVUTIL_VERSION_MINOR)
                                      .arg(LIBAVUTIL_VERSION_MICRO);
    QString compiler = QStringLiteral("C++17");
#if defined(__MINGW64__)
    compiler = QStringLiteral("C++17 · MinGW-w64（Windows x64）");
#elif defined(_MSC_VER)
    compiler = QStringLiteral("C++17 · MSVC（Windows x64）");
#else
    compiler = QStringLiteral("C++17 · Windows x64");
#endif

    const QVector<QPair<QString, QString>> envRows = {
        {QStringLiteral("应用"), QStringLiteral("LabBeam Capture %1（阶段 1D · 多页工作台）").arg(version)},
        {QStringLiteral("Qt"), QStringLiteral("Qt %1（Widgets 自绘 + Fusion 基础风格；原生窗口框架）").arg(QString::fromLatin1(qVersion()))},
        {QStringLiteral("FFmpeg"), QStringLiteral("%1（libx264 / AAC / FLV / RTMP）").arg(ffmpegVersion)},
        {QStringLiteral("MediaMTX"), QStringLiteral("v1.23.0（外部集成；RTMP 1935 / RTSP 8554 / HLS 8888 / WHEP 8889）")},
        {QStringLiteral("构建"), compiler},
    };
    int row = 0;
    for (const auto& pair : envRows) {
        auto* label = new QLabel(pair.first, envCard);
        label->setProperty("role", QStringLiteral("aboutMuted"));
        envGrid->addWidget(label, row, 0, Qt::AlignTop);
        envGrid->addWidget(makeValueLabel(pair.second, envCard), row, 1);
        ++row;
    }
    envLayout->addLayout(envGrid);
    layout->addWidget(envCard);

    // ---- 路径与配置。
    auto* pathCard = makeCard(content);
    auto* pathLayout = new QVBoxLayout(pathCard);
    pathLayout->setContentsMargins(20, 16, 20, 16);
    pathLayout->setSpacing(8);
    pathLayout->addWidget(makeHeading(QStringLiteral("路径与配置"), pathCard));

    auto* pathGrid = new QGridLayout();
    pathGrid->setContentsMargins(0, 2, 0, 0);
    pathGrid->setHorizontalSpacing(16);
    pathGrid->setVerticalSpacing(6);
    pathGrid->setColumnMinimumWidth(0, 88);
    pathGrid->setColumnStretch(1, 1);

    auto addPathRow = [&](int r, const QString& name, QLabel** valueOut) {
        auto* label = new QLabel(name, pathCard);
        label->setProperty("role", QStringLiteral("aboutMuted"));
        QLabel* value = makeValueLabel(QStringLiteral("—"), pathCard);
        if (valueOut) {
            *valueOut = value;
        }
        pathGrid->addWidget(label, r, 0, Qt::AlignTop);
        pathGrid->addWidget(value, r, 1);
    };
    addPathRow(0, QStringLiteral("日志文件"), &logPathValue_);
    addPathRow(1, QStringLiteral("界面配置"), &iniPathValue_);
    addPathRow(2, QStringLiteral("输出历史"), &historyPathValue_);
    addPathRow(3, QStringLiteral("默认录制目录"), &recordingsValue_);
    pathLayout->addLayout(pathGrid);
    auto* pathHint = new QLabel(QStringLiteral("界面配置（ui.ini）仅保存性能页排序等界面偏好；日志、输出历史与录制文件都位于本机用户数据目录。"), pathCard);
    pathHint->setProperty("role", QStringLiteral("aboutMuted"));
    pathHint->setWordWrap(true);
    pathLayout->addWidget(pathHint);
    layout->addWidget(pathCard);

    // ---- 常用命令行。
    auto* cliCard = makeCard(content);
    auto* cliLayout = new QVBoxLayout(cliCard);
    cliLayout->setContentsMargins(20, 16, 20, 16);
    cliLayout->setSpacing(8);
    cliLayout->addWidget(makeHeading(QStringLiteral("常用命令行"), cliCard));
    auto* cliText = new QLabel(
        QStringLiteral(
            "LabBeamCapture.exe --no-activate\n"
            "    显示窗口但不抢前台焦点（自动化 / 预览）\n"
            "LabBeamCapture.exe --no-autostart --region 1220,200,1280,720 --fps 30\n"
            "    预填采集区域与目标帧率，不自动开始预览\n"
            "LabBeamCapture.exe --record D:\\videos\\demo.flv\n"
            "    预填本地 FLV 输出路径\n"
            "LabBeamCapture.exe --no-audio\n"
            "    关闭麦克风采集（仅视频）\n"
            "LabBeamCapture.exe --headless --record D:\\videos\\out.flv --duration 10\n"
            "    无窗口录制 10 秒（需要 --record 或 --rtmp）\n"
            "LabBeamCapture.exe --headless --rtmp room_demo --duration 10\n"
            "    无窗口推流到 MediaMTX（房间号或完整 RTMP 地址）"),
        cliCard);
    cliText->setProperty("role", QStringLiteral("codeText"));
    cliText->setTextFormat(Qt::PlainText);
    cliText->setTextInteractionFlags(Qt::TextSelectableByMouse);
    cliLayout->addWidget(cliText);
    auto* cliHint = new QLabel(QStringLiteral("--region 使用主屏物理像素；--fps 支持 30 / 60 / 120；--rtmp 仅用于 --headless，GUI 推流请在“输出”中使用 RTMP 目标。"), cliCard);
    cliHint->setProperty("role", QStringLiteral("aboutMuted"));
    cliHint->setWordWrap(true);
    cliLayout->addWidget(cliHint);
    layout->addWidget(cliCard);

    auto* footer = new QLabel(QStringLiteral("本页信息来自程序当前运行环境与工程配置，仅作只读展示，不会修改任何设置。"), content);
    footer->setProperty("role", QStringLiteral("aboutMuted"));
    footer->setAlignment(Qt::AlignCenter);
    layout->addWidget(footer);
    layout->addStretch(1);

    scroll->setWidget(content);
    root->addWidget(scroll);
}

void AboutPage::setPaths(const QString& logPath, const QString& uiIniPath, const QString& historyPath, const QString& recordingsDir)
{
    auto setValue = [](QLabel* label, const QString& text) {
        if (label) {
            label->setText(text.isEmpty() ? QStringLiteral("—") : text);
        }
    };
    setValue(logPathValue_, logPath);
    setValue(iniPathValue_, uiIniPath);
    setValue(historyPathValue_, historyPath);
    setValue(recordingsValue_, recordingsDir);
}

} // 命名空间 labbeam::ui
