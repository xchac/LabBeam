// LabBeam 阶段 2 转码边车入口。
//
// 边车轮询 MediaMTX API，发现就绪且带音频的 room_<id> 源路径后启动 FFmpeg：
// RTSP 拉流 → 视频 -c:v copy（不重编码）→ 音频 AAC 转 Opus（48 kHz、立体声、lowdelay）
// → RTSP 发布到 webrtc_<id>。源路径下线时终止子进程并清状态；异常退出按指数退避重试；
// 收到 Ctrl+C / SIGTERM 时终止并回收全部子进程后退出。
//
// 运行参数全部来自环境变量（见 internal/config 与 README.md）；命令行只保留
// -max-runtime（用于冒烟/验证优雅退出）和 -version 两个诊断开关。
package main

import (
	"context"
	"flag"
	"fmt"
	"log/slog"
	"os"
	"os/exec"
	"os/signal"
	"path/filepath"
	"syscall"
	"time"

	"labbeam/transcoder-sidecar/internal/config"
	"labbeam/transcoder-sidecar/internal/mediamtx"
	"labbeam/transcoder-sidecar/internal/sidecar"
)

// version 可在构建时通过 -ldflags "-X main.version=..." 注入；未注入时为 dev。
var version = "dev"

func main() {
	maxRuntime := flag.Duration("max-runtime", 0, "运行指定时长后优雅退出（如 30s；用于冒烟/验证；0 表示持续运行直到 Ctrl+C）")
	showVersion := flag.Bool("version", false, "打印版本后退出")
	flag.Usage = func() {
		fmt.Fprintf(flag.CommandLine.Output(), "用法: labbeam-sidecar [参数]\n\n"+
			"所有运行配置均来自环境变量（MEDIAMTX_API_URL、MEDIAMTX_RTSP_URL、FFMPEG_BIN、SIDECAR_*），见 README.md。\n\n参数:\n")
		flag.PrintDefaults()
	}
	flag.Parse()
	if *showVersion {
		fmt.Printf("labbeam-sidecar %s\n", version)
		return
	}
	if flag.NArg() > 0 {
		fmt.Fprintf(os.Stderr, "不支持的参数: %v\n", flag.Args())
		flag.Usage()
		os.Exit(2)
	}
	if *maxRuntime < 0 {
		fmt.Fprintln(os.Stderr, "-max-runtime 不能为负数")
		os.Exit(2)
	}
	if err := run(*maxRuntime); err != nil {
		fmt.Fprintf(os.Stderr, "边车启动失败: %v\n", err)
		os.Exit(1)
	}
}

// run 加载配置、创建组件并运行事件循环，直到收到退出信号或达到 -max-runtime。
func run(maxRuntime time.Duration) error {
	cfg, err := config.Load()
	if err != nil {
		return err
	}
	logger := newLogger(cfg)
	slog.SetDefault(logger)

	ffmpegPath, err := resolveFFmpeg(cfg.FFmpegBin)
	if err != nil {
		return err
	}

	client := mediamtx.NewClient(cfg.APIBaseURL, cfg.APITimeout)
	launcher := sidecar.NewExecLauncher(ffmpegPath, logger)
	manager := sidecar.NewManager(client, launcher, logger, sidecar.Options{
		RTSPBaseURL:  cfg.RTSPBaseURL,
		OpusBitrate:  cfg.OpusBitrate,
		PollInterval: cfg.PollInterval,
		Retry:        cfg.Retry,
		MaxAttempts:  cfg.MaxAttempts,
		Allowlist:    cfg.AllowedRooms,
	})

	ctx, stopSignals := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer stopSignals()
	if maxRuntime > 0 {
		// 与 Ctrl+C 走同一条 ctx 取消路径：都是先取消上下文，再由 Manager 终止并回收子进程。
		var cancel context.CancelFunc
		ctx, cancel = context.WithCancel(ctx)
		timer := time.AfterFunc(maxRuntime, func() {
			logger.Info("达到 -max-runtime 时长，触发优雅退出",
				"event", "max_runtime_reached",
				"max_runtime", maxRuntime.String())
			cancel()
		})
		defer func() {
			timer.Stop()
			cancel()
		}()
	}

	logger.Info("转码边车启动",
		"event", "sidecar_started",
		"version", version,
		"pid", os.Getpid(),
		"api", cfg.APIBaseURL,
		"rtsp", cfg.RTSPBaseURL,
		"ffmpeg", ffmpegPath,
		"poll_interval", cfg.PollInterval.String(),
		"api_timeout", cfg.APITimeout.String(),
		"opus_bitrate", cfg.OpusBitrate,
		"retry_initial", cfg.Retry.Initial.String(),
		"retry_max", cfg.Retry.Max.String(),
		"retry_multiplier", cfg.Retry.Multiplier,
		"max_attempts", cfg.MaxAttempts,
		"allowlist", cfg.AllowedRooms,
		"allowlist_restricted", len(cfg.AllowedRooms) > 0,
		"log_level", cfg.LogLevel,
		"log_format", cfg.LogFormat)

	return manager.Run(ctx)
}

// newLogger 按配置创建结构化日志器（输出到 stderr，UTF-8）。
func newLogger(cfg config.Config) *slog.Logger {
	var level slog.Level
	switch cfg.LogLevel {
	case "debug":
		level = slog.LevelDebug
	case "warn":
		level = slog.LevelWarn
	case "error":
		level = slog.LevelError
	default:
		level = slog.LevelInfo
	}
	opts := &slog.HandlerOptions{Level: level}
	var handler slog.Handler
	if cfg.LogFormat == "json" {
		handler = slog.NewJSONHandler(os.Stderr, opts)
	} else {
		handler = slog.NewTextHandler(os.Stderr, opts)
	}
	return slog.New(handler)
}

// resolveFFmpeg 解析 FFMPEG_BIN（文件名走 PATH，或直接使用完整路径）。
// 启动时立即解析并报错，避免边车空转却永远拉不起 FFmpeg。
func resolveFFmpeg(bin string) (string, error) {
	path, err := exec.LookPath(bin)
	if err != nil {
		return "", fmt.Errorf("找不到 FFMPEG_BIN=%q：%v（请把 FFmpeg 加入 PATH，或把 FFMPEG_BIN 设为 ffmpeg.exe 的完整路径）", bin, err)
	}
	if abs, absErr := filepath.Abs(path); absErr == nil {
		path = abs
	}
	return path, nil
}
