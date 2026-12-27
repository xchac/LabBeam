// Package config 从环境变量加载边车配置，并在启动前完成校验。
//
// 所有运行参数都来自环境变量（不读配置文件、不读命令行）；命令行只保留诊断开关
// （见 main.go 的 -max-runtime / -version）。
package config

import (
	"errors"
	"fmt"
	"math"
	"net/url"
	"os"
	"regexp"
	"sort"
	"strconv"
	"strings"
	"time"

	"labbeam/transcoder-sidecar/internal/backoff"
	"labbeam/transcoder-sidecar/internal/room"
)

// 默认值：与 docs/architecture.md §8、transcoder-sidecar/README.md 保持一致。
const (
	DefaultAPIURL         = "http://127.0.0.1:9997"
	DefaultRTSPURL        = "rtsp://127.0.0.1:8554"
	DefaultFFmpegBin      = "ffmpeg"
	DefaultPollInterval   = time.Second
	DefaultAPITimeout     = 2 * time.Second
	DefaultOpusBitrate    = "96k"
	DefaultRetryInitial   = 2 * time.Second
	DefaultRetryMax       = 30 * time.Second
	DefaultRetryMult      = 2.0
	DefaultMaxAttempts    = 0 // 0 表示不限制重试次数
	DefaultLogLevel       = "info"
	DefaultLogFormat      = "text"
	MinOpusBitrateBps     = 6000
	MaxOpusBitrateBps     = 510000
	MaxAllowlistRoomCount = 64
)

// 环境变量名。日志与 README 都以这里为准。
const (
	EnvAPIURL          = "MEDIAMTX_API_URL"
	EnvRTSPURL         = "MEDIAMTX_RTSP_URL"
	EnvFFmpegBin       = "FFMPEG_BIN"
	EnvPollInterval    = "SIDECAR_POLL_INTERVAL"
	EnvAPITimeout      = "SIDECAR_API_TIMEOUT"
	EnvOpusBitrate     = "SIDECAR_OPUS_BITRATE"
	EnvRetryInitial    = "SIDECAR_RETRY_INITIAL"
	EnvRetryMax        = "SIDECAR_RETRY_MAX"
	EnvRetryMultiplier = "SIDECAR_RETRY_MULTIPLIER"
	EnvMaxAttempts     = "SIDECAR_MAX_ATTEMPTS"
	EnvRoomAllowlist   = "SIDECAR_ROOM_ALLOWLIST"
	EnvLogLevel        = "SIDECAR_LOG_LEVEL"
	EnvLogFormat       = "SIDECAR_LOG_FORMAT"
)

// Config 是校验后的边车配置。
type Config struct {
	// APIBaseURL 是 MediaMTX API 根地址（如 http://127.0.0.1:9997，不带 /v3）。
	APIBaseURL string
	// RTSPBaseURL 是 MediaMTX RTSP 根地址（如 rtsp://127.0.0.1:8554，不带路径）。
	RTSPBaseURL string
	// FFmpegBin 是 FFmpeg 可执行文件名或完整路径；启动时用 exec.LookPath 解析。
	FFmpegBin string
	// PollInterval 是轮询 /v3/paths/list 的间隔。
	PollInterval time.Duration
	// APITimeout 是单次 API HTTP 请求的超时（分页时每页各自计时）。
	APITimeout time.Duration
	// OpusBitrate 是规范化后的 libopus 码率（如 "96k"），同时限定 6k–510k。
	OpusBitrate string
	// Retry 是异常退出/启动失败后的指数退避策略。
	Retry backoff.Policy
	// MaxAttempts 是同一源路径会话内最大连续失败次数；0 表示不限制。
	MaxAttempts int
	// AllowedRooms 是可选的源路径允许列表（room_<id> 全名）。
	// 为空表示按架构规则处理所有就绪的 room_<id>；非空时只处理列表内的路径。
	AllowedRooms []string
	// LogLevel 是 debug / info / warn / error。
	LogLevel string
	// LogFormat 是 text / json。
	LogFormat string
}

// Load 从进程环境变量读取配置。
func Load() (Config, error) {
	return LoadFrom(os.Getenv)
}

// LoadFrom 从给定的 getenv 读取配置，便于单元测试注入环境。
func LoadFrom(getenv func(string) string) (Config, error) {
	var errs []error
	cfg := Config{}

	apiURL, err := normalizeBaseURL(strings.TrimSpace(getenv(EnvAPIURL)), EnvAPIURL, DefaultAPIURL, "http", "https")
	if err != nil {
		errs = append(errs, err)
	}
	cfg.APIBaseURL = apiURL

	rtspURL, err := normalizeBaseURL(strings.TrimSpace(getenv(EnvRTSPURL)), EnvRTSPURL, DefaultRTSPURL, "rtsp", "rtsps")
	if err != nil {
		errs = append(errs, err)
	}
	cfg.RTSPBaseURL = rtspURL

	cfg.FFmpegBin = strings.TrimSpace(getenv(EnvFFmpegBin))
	if cfg.FFmpegBin == "" {
		cfg.FFmpegBin = DefaultFFmpegBin
	}

	cfg.PollInterval, err = durationEnv(getenv, EnvPollInterval, DefaultPollInterval)
	if err != nil {
		errs = append(errs, err)
	}
	cfg.APITimeout, err = durationEnv(getenv, EnvAPITimeout, DefaultAPITimeout)
	if err != nil {
		errs = append(errs, err)
	}

	cfg.OpusBitrate, err = parseBitrateEnv(strings.TrimSpace(getenv(EnvOpusBitrate)))
	if err != nil {
		errs = append(errs, err)
	}

	retryInitial, err := durationEnv(getenv, EnvRetryInitial, DefaultRetryInitial)
	if err != nil {
		errs = append(errs, err)
	}
	retryMax, err := durationEnv(getenv, EnvRetryMax, DefaultRetryMax)
	if err != nil {
		errs = append(errs, err)
	}
	multiplier, err := multiplierEnv(getenv)
	if err != nil {
		errs = append(errs, err)
	}
	cfg.Retry = backoff.Policy{Initial: retryInitial, Max: retryMax, Multiplier: multiplier}
	if retryInitial > 0 && retryMax > 0 && multiplier >= 1 && !math.IsNaN(multiplier) && !math.IsInf(multiplier, 0) {
		if err := cfg.Retry.Validate(); err != nil {
			errs = append(errs, fmt.Errorf("%s / %s / %s: %w", EnvRetryInitial, EnvRetryMax, EnvRetryMultiplier, err))
		}
	}

	cfg.MaxAttempts, err = maxAttemptsEnv(getenv)
	if err != nil {
		errs = append(errs, err)
	}

	cfg.AllowedRooms, err = allowlistEnv(getenv)
	if err != nil {
		errs = append(errs, err)
	}

	cfg.LogLevel, err = logLevelEnv(getenv)
	if err != nil {
		errs = append(errs, err)
	}
	cfg.LogFormat, err = logFormatEnv(getenv)
	if err != nil {
		errs = append(errs, err)
	}

	if len(errs) > 0 {
		return Config{}, fmt.Errorf("配置无效：\n%w", errors.Join(errs...))
	}
	return cfg, nil
}

// AllowsRoom 判断某个源路径是否被允许处理。
// 未设置允许列表时按架构规则放行所有 room_<id>；设置后只放行列表内的路径。
func (c Config) AllowsRoom(sourcePath string) bool {
	if len(c.AllowedRooms) == 0 {
		return true
	}
	for _, name := range c.AllowedRooms {
		if name == sourcePath {
			return true
		}
	}
	return false
}

// normalizeBaseURL 校验并规范化 API/RTSP 根地址。
// 只接受 协议://主机[:端口]（可带末尾 /），拒绝路径、查询参数、片段和缺失主机，
// 以免在拼接 /v3/paths/list 或 /room_<id> 时产生意外地址。
func normalizeBaseURL(raw, envName, fallback string, schemes ...string) (string, error) {
	if raw == "" {
		raw = fallback
	}
	u, err := url.Parse(raw)
	if err != nil {
		return "", fmt.Errorf("%s=%q 不是合法 URL: %v", envName, raw, err)
	}
	allowed := false
	for _, scheme := range schemes {
		if strings.EqualFold(u.Scheme, scheme) {
			allowed = true
			break
		}
	}
	if !allowed {
		return "", fmt.Errorf("%s=%q 的协议必须是 %s 之一", envName, raw, strings.Join(schemes, "/"))
	}
	if u.Host == "" {
		return "", fmt.Errorf("%s=%q 缺少主机名", envName, raw)
	}
	if u.Path != "" && u.Path != "/" {
		return "", fmt.Errorf("%s=%q 只应包含协议、主机与端口（如 %s），不要带路径或 /v3", envName, raw, fallback)
	}
	if u.RawQuery != "" || u.Fragment != "" {
		return "", fmt.Errorf("%s=%q 不能带查询参数或片段", envName, raw)
	}
	u.Path = ""
	u.RawPath = ""
	u.Fragment = ""
	return strings.TrimRight(u.String(), "/"), nil
}

// durationEnv 读取正时长环境变量；空值使用默认值。
func durationEnv(getenv func(string) string, name string, fallback time.Duration) (time.Duration, error) {
	raw := strings.TrimSpace(getenv(name))
	if raw == "" {
		return fallback, nil
	}
	d, err := time.ParseDuration(raw)
	if err != nil {
		return 0, fmt.Errorf("%s=%q 不是合法时长（示例：1s、500ms、2m）", name, raw)
	}
	if d <= 0 {
		return 0, fmt.Errorf("%s=%q 必须大于 0", name, raw)
	}
	return d, nil
}

// multiplierEnv 读取退避倍数（>= 1 的有限数）。
func multiplierEnv(getenv func(string) string) (float64, error) {
	raw := strings.TrimSpace(getenv(EnvRetryMultiplier))
	if raw == "" {
		return DefaultRetryMult, nil
	}
	v, err := strconv.ParseFloat(raw, 64)
	if err != nil || math.IsNaN(v) || math.IsInf(v, 0) {
		return 0, fmt.Errorf("%s=%q 不是合法数字（示例：2）", EnvRetryMultiplier, raw)
	}
	if v < 1 {
		return 0, fmt.Errorf("%s=%q 必须 >= 1", EnvRetryMultiplier, raw)
	}
	return v, nil
}

// maxAttemptsEnv 读取最大连续失败次数；0 表示不限制。
func maxAttemptsEnv(getenv func(string) string) (int, error) {
	raw := strings.TrimSpace(getenv(EnvMaxAttempts))
	if raw == "" {
		return DefaultMaxAttempts, nil
	}
	n, err := strconv.Atoi(raw)
	if err != nil || n < 0 {
		return 0, fmt.Errorf("%s=%q 必须是非负整数（0 表示不限制重试）", EnvMaxAttempts, raw)
	}
	return n, nil
}

// allowlistEnv 读取可选的源路径允许列表（逗号分隔的 room_<id> 全名）。
// 默认空 = 按架构匹配所有 room_<id>；非法条目直接报错，避免因拼写错误静默放行/漏放。
func allowlistEnv(getenv func(string) string) ([]string, error) {
	raw := strings.TrimSpace(getenv(EnvRoomAllowlist))
	allowed := make([]string, 0)
	if raw == "" {
		return allowed, nil
	}
	seen := make(map[string]struct{})
	for _, part := range strings.Split(raw, ",") {
		name := strings.TrimSpace(part)
		if name == "" {
			continue
		}
		if _, ok := room.Parse(name); !ok {
			return nil, fmt.Errorf("%s 中的 %q 不是合法的 room_<id> 源路径（只允许 [A-Za-z0-9_-]{1,32} 的房间号，不能填 webrtc_* 或通配符）", EnvRoomAllowlist, name)
		}
		if _, dup := seen[name]; dup {
			continue
		}
		seen[name] = struct{}{}
		allowed = append(allowed, name)
	}
	if len(allowed) > MaxAllowlistRoomCount {
		return nil, fmt.Errorf("%s 最多允许 %d 个房间（当前 %d 个）", EnvRoomAllowlist, MaxAllowlistRoomCount, len(allowed))
	}
	sort.Strings(allowed)
	return allowed, nil
}

var bitratePattern = regexp.MustCompile(`^([1-9][0-9]{0,5})([kKmM]?)$`)

// parseBitrateEnv 解析并规范化 Opus 码率，如 96k / 96000。
// libopus 支持 6–510 kbps；越界或格式错误会在启动时直接报错，而不是等 FFmpeg 启动后失败。
func parseBitrateEnv(raw string) (string, error) {
	if raw == "" {
		return DefaultOpusBitrate, nil
	}
	m := bitratePattern.FindStringSubmatch(raw)
	if m == nil {
		return "", fmt.Errorf("%s=%q 格式不合法（示例：96k、64k、96000；不要写小数）", EnvOpusBitrate, raw)
	}
	value, err := strconv.Atoi(m[1])
	if err != nil {
		return "", fmt.Errorf("%s=%q 数值不合法", EnvOpusBitrate, raw)
	}
	suffix := strings.ToLower(m[2])
	bps := value
	switch suffix {
	case "k":
		bps = value * 1000
	case "m":
		bps = value * 1000 * 1000
	}
	if bps < MinOpusBitrateBps || bps > MaxOpusBitrateBps {
		return "", fmt.Errorf("%s=%q 超出 libopus 支持范围 %dk–%dk", EnvOpusBitrate, raw, MinOpusBitrateBps/1000, MaxOpusBitrateBps/1000)
	}
	if suffix == "" {
		return strconv.Itoa(value), nil
	}
	return m[1] + suffix, nil
}

// logLevelEnv 读取日志级别。
func logLevelEnv(getenv func(string) string) (string, error) {
	raw := strings.ToLower(strings.TrimSpace(getenv(EnvLogLevel)))
	if raw == "" {
		return DefaultLogLevel, nil
	}
	switch raw {
	case "debug", "info", "warn", "error":
		return raw, nil
	default:
		return "", fmt.Errorf("%s=%q 必须是 debug/info/warn/error 之一", EnvLogLevel, raw)
	}
}

// logFormatEnv 读取日志格式。
func logFormatEnv(getenv func(string) string) (string, error) {
	raw := strings.ToLower(strings.TrimSpace(getenv(EnvLogFormat)))
	if raw == "" {
		return DefaultLogFormat, nil
	}
	switch raw {
	case "text", "json":
		return raw, nil
	default:
		return "", fmt.Errorf("%s=%q 必须是 text/json 之一", EnvLogFormat, raw)
	}
}
