package config

import (
	"strings"
	"testing"
	"time"
)

// envFrom 把 map 包装成 getenv；未设置的键返回空串（与 os.Getenv 行为一致）。
func envFrom(values map[string]string) func(string) string {
	return func(key string) string { return values[key] }
}

func TestDefaults(t *testing.T) {
	cfg, err := LoadFrom(envFrom(nil))
	if err != nil {
		t.Fatalf("默认配置应有效: %v", err)
	}
	if cfg.APIBaseURL != DefaultAPIURL {
		t.Errorf("APIBaseURL = %q", cfg.APIBaseURL)
	}
	if cfg.RTSPBaseURL != DefaultRTSPURL {
		t.Errorf("RTSPBaseURL = %q", cfg.RTSPBaseURL)
	}
	if cfg.FFmpegBin != DefaultFFmpegBin {
		t.Errorf("FFmpegBin = %q", cfg.FFmpegBin)
	}
	if cfg.PollInterval != time.Second {
		t.Errorf("PollInterval = %s，期望 1s", cfg.PollInterval)
	}
	if cfg.APITimeout != 2*time.Second {
		t.Errorf("APITimeout = %s，期望 2s", cfg.APITimeout)
	}
	if cfg.OpusBitrate != "96k" {
		t.Errorf("OpusBitrate = %q，期望 96k", cfg.OpusBitrate)
	}
	if cfg.Retry.Initial != 2*time.Second || cfg.Retry.Max != 30*time.Second || cfg.Retry.Multiplier != 2 {
		t.Errorf("Retry = %+v，期望 2s/30s/2", cfg.Retry)
	}
	if cfg.MaxAttempts != 0 {
		t.Errorf("MaxAttempts = %d，期望 0（不限制）", cfg.MaxAttempts)
	}
	if len(cfg.AllowedRooms) != 0 {
		t.Errorf("AllowedRooms = %v，默认为空（不限制）", cfg.AllowedRooms)
	}
	if !cfg.AllowsRoom("room_anyone") {
		t.Error("默认应允许任意 room_<id>")
	}
	if cfg.LogLevel != "info" || cfg.LogFormat != "text" {
		t.Errorf("日志默认值 = %s/%s，期望 info/text", cfg.LogLevel, cfg.LogFormat)
	}
}

func TestLoadCustomValues(t *testing.T) {
	cfg, err := LoadFrom(envFrom(map[string]string{
		EnvAPIURL:          "http://127.0.0.1:9997/",
		EnvRTSPURL:         "rtsp://127.0.0.1:8554/",
		EnvFFmpegBin:       `C:\Tools\ffmpeg\bin\ffmpeg.exe`,
		EnvPollInterval:    "500ms",
		EnvAPITimeout:      "3s",
		EnvOpusBitrate:     "96K",
		EnvRetryInitial:    "1s",
		EnvRetryMax:        "10s",
		EnvRetryMultiplier: "1.5",
		EnvMaxAttempts:     "5",
		EnvRoomAllowlist:   " room_s2sidecar_b , room_s2sidecar,room_s2sidecar ,, ",
		EnvLogLevel:        "DEBUG",
		EnvLogFormat:       "JSON",
	}))
	if err != nil {
		t.Fatalf("自定义配置应有效: %v", err)
	}
	if cfg.APIBaseURL != "http://127.0.0.1:9997" {
		t.Errorf("APIBaseURL = %q（应去掉末尾斜杠）", cfg.APIBaseURL)
	}
	if cfg.RTSPBaseURL != "rtsp://127.0.0.1:8554" {
		t.Errorf("RTSPBaseURL = %q", cfg.RTSPBaseURL)
	}
	if cfg.FFmpegBin != `C:\Tools\ffmpeg\bin\ffmpeg.exe` {
		t.Errorf("FFmpegBin = %q", cfg.FFmpegBin)
	}
	if cfg.PollInterval != 500*time.Millisecond || cfg.APITimeout != 3*time.Second {
		t.Errorf("时长解析错误: poll=%s api=%s", cfg.PollInterval, cfg.APITimeout)
	}
	if cfg.OpusBitrate != "96k" {
		t.Errorf("OpusBitrate = %q，期望规范化为 96k", cfg.OpusBitrate)
	}
	if cfg.Retry.Initial != time.Second || cfg.Retry.Max != 10*time.Second || cfg.Retry.Multiplier != 1.5 {
		t.Errorf("Retry = %+v", cfg.Retry)
	}
	if cfg.MaxAttempts != 5 {
		t.Errorf("MaxAttempts = %d", cfg.MaxAttempts)
	}
	wantRooms := []string{"room_s2sidecar", "room_s2sidecar_b"}
	if len(cfg.AllowedRooms) != len(wantRooms) {
		t.Fatalf("AllowedRooms = %v，期望去重并排序", cfg.AllowedRooms)
	}
	for i, want := range wantRooms {
		if cfg.AllowedRooms[i] != want {
			t.Errorf("AllowedRooms[%d] = %q，期望 %q", i, cfg.AllowedRooms[i], want)
		}
	}
	if !cfg.AllowsRoom("room_s2sidecar") || cfg.AllowsRoom("room_whepcheck") {
		t.Error("AllowsRoom 未按允许列表过滤")
	}
	if cfg.LogLevel != "debug" || cfg.LogFormat != "json" {
		t.Errorf("日志配置 = %s/%s，期望 debug/json", cfg.LogLevel, cfg.LogFormat)
	}
}

func TestBitrateValidation(t *testing.T) {
	valid := map[string]string{
		"96k":    "96k",
		"96K":    "96k",
		"64k":    "64k",
		"6k":     "6k",
		"510k":   "510k",
		"96000":  "96000",
		"6000":   "6000",
		"510000": "510000",
	}
	for input, want := range valid {
		cfg, err := LoadFrom(envFrom(map[string]string{EnvOpusBitrate: input}))
		if err != nil {
			t.Errorf("Opus 码率 %q 应合法: %v", input, err)
			continue
		}
		if cfg.OpusBitrate != want {
			t.Errorf("Opus 码率 %q 规范化为 %q，期望 %q", input, cfg.OpusBitrate, want)
		}
	}
	invalid := []string{"0", "5k", "511k", "999999", "96.5k", "96kb", "96 k", "-96k", "k", "96kk", "096k", "abc", "0.096m", "1m"}
	for _, input := range invalid {
		if _, err := LoadFrom(envFrom(map[string]string{EnvOpusBitrate: input})); err == nil {
			t.Errorf("Opus 码率 %q 应被拒绝", input)
		}
	}
}

func TestInvalidEnvironment(t *testing.T) {
	cases := []struct {
		name string
		env  map[string]string
		want string // 错误信息中应包含的环境变量名
	}{
		{"API 协议错误", map[string]string{EnvAPIURL: "ftp://127.0.0.1:9997"}, EnvAPIURL},
		{"API 带 /v3", map[string]string{EnvAPIURL: "http://127.0.0.1:9997/v3"}, EnvAPIURL},
		{"API 无主机", map[string]string{EnvAPIURL: "http:///v3"}, EnvAPIURL},
		{"API 带查询串", map[string]string{EnvAPIURL: "http://127.0.0.1:9997/?x=1"}, EnvAPIURL},
		{"RTSP 协议错误", map[string]string{EnvRTSPURL: "http://127.0.0.1:8554"}, EnvRTSPURL},
		{"RTSP 带路径", map[string]string{EnvRTSPURL: "rtsp://127.0.0.1:8554/live"}, EnvRTSPURL},
		{"轮询间隔非法", map[string]string{EnvPollInterval: "abc"}, EnvPollInterval},
		{"轮询间隔为零", map[string]string{EnvPollInterval: "0s"}, EnvPollInterval},
		{"轮询间隔为负", map[string]string{EnvPollInterval: "-1s"}, EnvPollInterval},
		{"API 超时非法", map[string]string{EnvAPITimeout: "soon"}, EnvAPITimeout},
		{"初始退避非法", map[string]string{EnvRetryInitial: "x"}, EnvRetryInitial},
		{"最大退避小于初始", map[string]string{EnvRetryInitial: "10s", EnvRetryMax: "2s"}, EnvRetryMax},
		{"倍数为零", map[string]string{EnvRetryMultiplier: "0"}, EnvRetryMultiplier},
		{"倍数不是数字", map[string]string{EnvRetryMultiplier: "two"}, EnvRetryMultiplier},
		{"倍数 NaN", map[string]string{EnvRetryMultiplier: "NaN"}, EnvRetryMultiplier},
		{"最大尝试次数为负", map[string]string{EnvMaxAttempts: "-1"}, EnvMaxAttempts},
		{"最大尝试次数非数字", map[string]string{EnvMaxAttempts: "many"}, EnvMaxAttempts},
		{"允许列表含派生路径", map[string]string{EnvRoomAllowlist: "webrtc_s2sidecar"}, EnvRoomAllowlist},
		{"允许列表含非法房间", map[string]string{EnvRoomAllowlist: "room_bad.id"}, EnvRoomAllowlist},
		{"允许列表含通配符", map[string]string{EnvRoomAllowlist: "room_*"}, EnvRoomAllowlist},
		{"允许列表含过长房间号", map[string]string{EnvRoomAllowlist: "room_" + strings.Repeat("x", 33)}, EnvRoomAllowlist},
		{"日志级别非法", map[string]string{EnvLogLevel: "verbose"}, EnvLogLevel},
		{"日志格式非法", map[string]string{EnvLogFormat: "yaml"}, EnvLogFormat},
	}
	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			_, err := LoadFrom(envFrom(tc.env))
			if err == nil {
				t.Fatalf("期望配置校验失败: %v", tc.env)
			}
			if !strings.Contains(err.Error(), tc.want) {
				t.Errorf("错误信息应包含 %q，实际: %v", tc.want, err)
			}
		})
	}
}

func TestErrorsAreAggregated(t *testing.T) {
	_, err := LoadFrom(envFrom(map[string]string{
		EnvPollInterval: "abc",
		EnvLogLevel:     "verbose",
	}))
	if err == nil {
		t.Fatal("期望配置校验失败")
	}
	for _, want := range []string{EnvPollInterval, EnvLogLevel} {
		if !strings.Contains(err.Error(), want) {
			t.Errorf("聚合错误应包含 %q，实际: %v", want, err)
		}
	}
}

func TestAllowlistEmptyAndLimit(t *testing.T) {
	cfg, err := LoadFrom(envFrom(map[string]string{EnvRoomAllowlist: " , ,"}))
	if err != nil {
		t.Fatalf("空白允许列表应视为未设置: %v", err)
	}
	if len(cfg.AllowedRooms) != 0 {
		t.Errorf("AllowedRooms = %v，期望为空", cfg.AllowedRooms)
	}

	unique := make([]string, 0, MaxAllowlistRoomCount+1)
	for i := 0; i <= MaxAllowlistRoomCount; i++ {
		unique = append(unique, "room_"+itoa(i))
	}
	if _, err := LoadFrom(envFrom(map[string]string{EnvRoomAllowlist: strings.Join(unique, ",")})); err == nil {
		t.Error("超过允许列表数量上限应报错")
	}
}

func itoa(n int) string {
	if n == 0 {
		return "0"
	}
	var digits []byte
	for n > 0 {
		digits = append([]byte{byte('0' + n%10)}, digits...)
		n /= 10
	}
	return string(digits)
}
