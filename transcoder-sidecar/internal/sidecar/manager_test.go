package sidecar

import (
	"bytes"
	"context"
	"errors"
	"fmt"
	"log/slog"
	"reflect"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"labbeam/transcoder-sidecar/internal/backoff"
	"labbeam/transcoder-sidecar/internal/ffmpeg"
	"labbeam/transcoder-sidecar/internal/mediamtx"
)

const (
	testRoom   = "room_s2sidecar"
	testRoomID = "s2sidecar"
	testRoomB  = "room_s2sidecar_b"
	testRTSP   = "rtsp://127.0.0.1:8554"
)

var (
	audioTracks   = []string{"H264", "MPEG-4 Audio"}
	derivedTracks = []string{"H264", "Opus"}
	videoTracks   = []string{"H264"}
)

func readyRoom(name string, tracks []string) mediamtx.Path {
	return mediamtx.Path{Name: name, Ready: true, Tracks: tracks}
}

func testBaseTime() time.Time {
	return time.Date(2026, 12, 27, 14, 0, 0, 0, time.UTC)
}

func testOptions() Options {
	return Options{
		RTSPBaseURL:  testRTSP,
		OpusBitrate:  "96k",
		PollInterval: time.Second,
		Retry:        backoff.Policy{Initial: 2 * time.Second, Max: 30 * time.Second, Multiplier: 2},
	}
}

// syncBuffer 是可并发写入的日志缓冲。
type syncBuffer struct {
	mu  sync.Mutex
	buf bytes.Buffer
}

func (b *syncBuffer) Write(p []byte) (int, error) {
	b.mu.Lock()
	defer b.mu.Unlock()
	return b.buf.Write(p)
}

func (b *syncBuffer) String() string {
	b.mu.Lock()
	defer b.mu.Unlock()
	return b.buf.String()
}

// fakeLister 返回预设的路径列表或错误。
type fakeLister struct {
	mu    sync.Mutex
	paths []mediamtx.Path
	err   error
	calls int
}

func (f *fakeLister) List(ctx context.Context) ([]mediamtx.Path, error) {
	f.mu.Lock()
	defer f.mu.Unlock()
	if err := ctx.Err(); err != nil {
		return nil, err
	}
	f.calls++
	if f.err != nil {
		return nil, f.err
	}
	return append([]mediamtx.Path(nil), f.paths...), nil
}

func (f *fakeLister) set(paths ...mediamtx.Path) {
	f.mu.Lock()
	defer f.mu.Unlock()
	f.paths = paths
}

func (f *fakeLister) setError(err error) {
	f.mu.Lock()
	defer f.mu.Unlock()
	f.err = err
}

func (f *fakeLister) callCount() int {
	f.mu.Lock()
	defer f.mu.Unlock()
	return f.calls
}

// fakeChild 模拟 FFmpeg 子进程：Wait 阻塞直到测试调用 exit 或边车调用 Kill。
type fakeChild struct {
	pid       int
	room      string
	waitCh    chan ExitResult
	killed    chan struct{}
	killOnce  sync.Once
	killCalls atomic.Int32
	mu        sync.Mutex
	tail      string
}

func newFakeChild(pid int, room string) *fakeChild {
	return &fakeChild{
		pid:    pid,
		room:   room,
		waitCh: make(chan ExitResult, 1),
		killed: make(chan struct{}),
	}
}

func (c *fakeChild) PID() int { return c.pid }

func (c *fakeChild) Wait() ExitResult {
	select {
	case result := <-c.waitCh:
		return result
	case <-c.killed:
		return ExitResult{Code: -1}
	}
}

func (c *fakeChild) Kill() error {
	c.killCalls.Add(1)
	c.killOnce.Do(func() { close(c.killed) })
	return nil
}

func (c *fakeChild) StderrTail() string {
	c.mu.Lock()
	defer c.mu.Unlock()
	return c.tail
}

// exit 模拟 FFmpeg 自行退出（异常退出场景）。
func (c *fakeChild) exit(code int, tail string) {
	c.mu.Lock()
	c.tail = tail
	c.mu.Unlock()
	c.waitCh <- ExitResult{Code: code}
}

// setTail 更新 stderr 摘要（用于启动后才有输出、退出前才出现的错误）。
func (c *fakeChild) setTail(tail string) {
	c.mu.Lock()
	defer c.mu.Unlock()
	c.tail = tail
}

// fakeLauncher 记录每次启动请求并返回 fakeChild；可注入启动错误。
type fakeLauncher struct {
	mu       sync.Mutex
	startErr error
	starts   []StartSpec
	children []*fakeChild
	attempts int
	nextPID  int
}

func (f *fakeLauncher) Start(spec StartSpec) (Child, error) {
	f.mu.Lock()
	defer f.mu.Unlock()
	f.attempts++
	if f.startErr != nil {
		return nil, f.startErr
	}
	f.nextPID++
	child := newFakeChild(1000+f.nextPID, spec.Room)
	f.starts = append(f.starts, spec)
	f.children = append(f.children, child)
	return child, nil
}

func (f *fakeLauncher) setStartErr(err error) {
	f.mu.Lock()
	defer f.mu.Unlock()
	f.startErr = err
}

func (f *fakeLauncher) startCount() int {
	f.mu.Lock()
	defer f.mu.Unlock()
	return len(f.children)
}

func (f *fakeLauncher) attemptCount() int {
	f.mu.Lock()
	defer f.mu.Unlock()
	return f.attempts
}

func (f *fakeLauncher) lastChild(t *testing.T) *fakeChild {
	t.Helper()
	f.mu.Lock()
	defer f.mu.Unlock()
	if len(f.children) == 0 {
		t.Fatal("尚未启动任何子进程")
	}
	return f.children[len(f.children)-1]
}

func (f *fakeLauncher) lastSpec(t *testing.T) StartSpec {
	t.Helper()
	f.mu.Lock()
	defer f.mu.Unlock()
	if len(f.starts) == 0 {
		t.Fatal("尚未启动任何子进程")
	}
	return f.starts[len(f.starts)-1]
}

func (f *fakeLauncher) specAt(t *testing.T, i int) StartSpec {
	t.Helper()
	f.mu.Lock()
	defer f.mu.Unlock()
	if i < 0 || i >= len(f.starts) {
		t.Fatalf("第 %d 次启动不存在（共 %d 次）", i, len(f.starts))
	}
	return f.starts[i]
}

func (f *fakeLauncher) childAt(t *testing.T, i int) *fakeChild {
	t.Helper()
	f.mu.Lock()
	defer f.mu.Unlock()
	if i < 0 || i >= len(f.children) {
		t.Fatalf("第 %d 个子进程不存在（共 %d 个）", i, len(f.children))
	}
	return f.children[i]
}

type testEnv struct {
	m        *Manager
	lister   *fakeLister
	launcher *fakeLauncher
	logs     *syncBuffer
}

func newTestEnv(t *testing.T, opt Options) *testEnv {
	t.Helper()
	logs := &syncBuffer{}
	logger := slog.New(slog.NewTextHandler(logs, &slog.HandlerOptions{Level: slog.LevelDebug}))
	lister := &fakeLister{}
	launcher := &fakeLauncher{}
	m := NewManager(lister, launcher, logger, opt)
	return &testEnv{m: m, lister: lister, launcher: launcher, logs: logs}
}

func (e *testEnv) poll(t *testing.T, now time.Time) {
	t.Helper()
	e.m.pollOnce(context.Background(), now)
}

func (e *testEnv) room(t *testing.T, name string) *roomState {
	t.Helper()
	st := e.m.rooms[name]
	if st == nil {
		t.Fatalf("房间 %s 没有状态记录", name)
	}
	return st
}

func waitExitEvent(t *testing.T, m *Manager) exitEvent {
	t.Helper()
	select {
	case ev := <-m.exitCh:
		return ev
	case <-time.After(2 * time.Second):
		t.Fatal("等待 FFmpeg 退出事件超时")
		return exitEvent{}
	}
}

func waitFor(t *testing.T, timeout time.Duration, cond func() bool) {
	t.Helper()
	deadline := time.Now().Add(timeout)
	for time.Now().Before(deadline) {
		if cond() {
			return
		}
		time.Sleep(2 * time.Millisecond)
	}
	t.Fatal("等待条件超时")
}

// logLines 返回包含全部子串的日志行（按出现顺序）。
func logLines(logs string, parts ...string) []string {
	var out []string
	for _, line := range strings.Split(logs, "\n") {
		if line == "" {
			continue
		}
		match := true
		for _, part := range parts {
			if !strings.Contains(line, part) {
				match = false
				break
			}
		}
		if match {
			out = append(out, line)
		}
	}
	return out
}

// requireLog 断言至少存在一行同时包含全部子串的日志。
func requireLog(t *testing.T, logs string, parts ...string) string {
	t.Helper()
	lines := logLines(logs, parts...)
	if len(lines) == 0 {
		t.Fatalf("日志中未找到同时包含 %q 的行：\n%s", parts, logs)
	}
	return lines[len(lines)-1]
}

// lastLog 返回最后一个包含 needle 的日志行。
func lastLog(t *testing.T, logs, needle string) string {
	t.Helper()
	lines := logLines(logs, needle)
	if len(lines) == 0 {
		t.Fatalf("日志中未找到包含 %q 的行：\n%s", needle, logs)
	}
	return lines[len(lines)-1]
}

func requireNoLog(t *testing.T, logs string, needles ...string) {
	t.Helper()
	for _, needle := range needles {
		if strings.Contains(logs, needle) {
			t.Errorf("日志中不应出现 %q：\n%s", needle, logs)
		}
	}
}

func TestStartOnlyEligibleReadyRoomWithAudio(t *testing.T) {
	e := newTestEnv(t, testOptions())
	t0 := testBaseTime()
	e.lister.set(
		readyRoom(testRoom, audioTracks),
		readyRoom("webrtc_s2sidecar", derivedTracks), // 派生路径必须排除
		mediamtx.Path{Name: "room_not_ready", Ready: false, Tracks: audioTracks},
		readyRoom("room_video_only", videoTracks),
		readyRoom("room_bad.id", audioTracks), // 白名单外字符
		readyRoom("room_"+strings.Repeat("x", 33), audioTracks),
		readyRoom("other_path", derivedTracks),
	)

	e.poll(t, t0)

	if got := e.launcher.startCount(); got != 1 {
		t.Fatalf("应只为 1 个符合条件的房间启动 FFmpeg，实际启动 %d 次", got)
	}
	spec := e.launcher.lastSpec(t)
	if spec.Room != testRoom || spec.RoomID != testRoomID {
		t.Errorf("StartSpec 房间信息错误: %+v", spec)
	}
	if spec.InputURL != testRTSP+"/room_s2sidecar" || spec.OutputURL != testRTSP+"/webrtc_s2sidecar" {
		t.Errorf("RTSP 输入/输出地址错误: in=%q out=%q", spec.InputURL, spec.OutputURL)
	}
	wantArgs := ffmpeg.BuildArgs(spec.InputURL, spec.OutputURL, "96k")
	if !reflect.DeepEqual(spec.Args, wantArgs) {
		t.Errorf("传给 FFmpeg 的参数与 BuildArgs 不一致:\n got=%q\nwant=%q", spec.Args, wantArgs)
	}
	child := e.launcher.lastChild(t)
	st := e.room(t, testRoom)
	if st.phase != phaseRunning || st.pid != child.pid || st.failures != 0 {
		t.Errorf("启动后状态错误: phase=%s pid=%d failures=%d（子进程 pid=%d）", st.phase, st.pid, st.failures, child.pid)
	}
	requireLog(t, e.logs.String(), "event=ffmpeg_started", "room=room_s2sidecar", fmt.Sprintf("pid=%d", child.pid), "attempt=1", "failures=0")
	requireLog(t, e.logs.String(), "event=source_no_audio", "room=room_video_only", "action=skip")
	// 未被处理的路径不应出现在任何 room= 字段里。
	requireNoLog(t, e.logs.String(), "room=webrtc_s2sidecar", "room=room_not_ready", "room=room_bad.id", "room=other_path")

	// 同一房间不会因为重复轮询而启动第二个子进程。
	e.poll(t, t0.Add(time.Second))
	e.poll(t, t0.Add(2*time.Second))
	if got := e.launcher.startCount(); got != 1 {
		t.Errorf("同一房间最多一个 FFmpeg 子进程，实际启动 %d 次", got)
	}
	if got := len(logLines(e.logs.String(), "event=ffmpeg_started")); got != 1 {
		t.Errorf("ffmpeg_started 日志应只有 1 条，实际 %d 条", got)
	}
}

func TestAllowlistIsolatesOtherRooms(t *testing.T) {
	opt := testOptions()
	opt.Allowlist = []string{testRoom}
	e := newTestEnv(t, opt)
	e.lister.set(
		readyRoom("room_whepcheck", audioTracks), // 其他队友/用户的路径
		readyRoom("room_s2viewer", audioTracks),
		readyRoom(testRoom, audioTracks),
		readyRoom(testRoomB, audioTracks),
		readyRoom(testRoomB+"_v", videoTracks),
		readyRoom("webrtc_s2sidecar", derivedTracks),
	)

	e.poll(t, testBaseTime())

	if got := e.launcher.startCount(); got != 1 {
		t.Fatalf("允许列表生效时只应启动 1 个子进程，实际 %d 次", got)
	}
	if spec := e.launcher.lastSpec(t); spec.Room != testRoom {
		t.Errorf("启动的房间 = %s，期望 %s", spec.Room, testRoom)
	}
	requireNoLog(t, e.logs.String(), "room=room_whepcheck", "room=room_s2viewer", "room=room_s2sidecar_b", "room=webrtc_s2sidecar")
	if len(e.m.rooms) != 1 {
		t.Errorf("状态表中只应有允许的房间，实际 %d 个", len(e.m.rooms))
	}
}

func TestNoAudioSkipsThenStopsRunningAndRecovers(t *testing.T) {
	e := newTestEnv(t, testOptions())
	t0 := testBaseTime()

	// 1) 仅视频源：不启动 FFmpeg，记录一次 source_no_audio。
	e.lister.set(readyRoom(testRoom, videoTracks))
	e.poll(t, t0)
	if got := e.launcher.attemptCount(); got != 0 {
		t.Fatalf("无音频源不应启动 FFmpeg，实际尝试 %d 次", got)
	}
	requireLog(t, e.logs.String(), "event=source_no_audio", "room=room_s2sidecar", "action=skip")
	if st := e.room(t, testRoom); st.phase != phaseNoAudio || st.child != nil {
		t.Errorf("无音频状态错误: phase=%s child=%v", st.phase, st.child)
	}

	// 2) 重复轮询不重复刷日志。
	e.poll(t, t0.Add(time.Second))
	if got := len(logLines(e.logs.String(), "event=source_no_audio")); got != 1 {
		t.Errorf("无音频日志应只记录 1 次，实际 %d 次", got)
	}

	// 3) 音频出现：启动。
	e.lister.set(readyRoom(testRoom, audioTracks))
	e.poll(t, t0.Add(2*time.Second))
	if got := e.launcher.startCount(); got != 1 {
		t.Fatalf("音频出现后应启动 FFmpeg，实际启动 %d 次", got)
	}
	first := e.launcher.lastChild(t)
	st := e.room(t, testRoom)
	if st.phase != phaseRunning || st.failures != 0 {
		t.Errorf("恢复音频后状态错误: phase=%s failures=%d", st.phase, st.failures)
	}

	// 4) 运行中失去音频：终止 FFmpeg、转 no_audio、不安排重试。
	e.lister.set(readyRoom(testRoom, videoTracks))
	e.poll(t, t0.Add(3*time.Second))
	if first.killCalls.Load() != 1 {
		t.Errorf("失去音频后应终止子进程 1 次，实际 %d 次", first.killCalls.Load())
	}
	requireLog(t, e.logs.String(), "event=ffmpeg_killed", "room=room_s2sidecar", fmt.Sprintf("pid=%d", first.pid), "reason=source_no_audio")
	requireLog(t, e.logs.String(), "event=source_no_audio", "room=room_s2sidecar", "action=stop_existing")
	if st.phase != phaseNoAudio || st.child != nil || st.pid != 0 || st.failures != 0 {
		t.Errorf("失去音频后状态错误: phase=%s child=%v pid=%d failures=%d", st.phase, st.child, st.pid, st.failures)
	}

	// 旧的退出事件必须被忽略（不能因此进入退避或重试）。
	ev := waitExitEvent(t, e.m)
	if ev.child != first {
		t.Fatalf("退出事件应来自被终止的子进程")
	}
	e.m.handleExit(ev, t0.Add(3*time.Second))
	if st.phase != phaseNoAudio || st.failures != 0 || e.launcher.attemptCount() != 1 {
		t.Errorf("被主动终止的子进程不应触发重试: phase=%s failures=%d attempts=%d", st.phase, st.failures, e.launcher.attemptCount())
	}

	// 5) 音频恢复：作为新会话重新启动（新 PID、attempt=1、failures=0）。
	e.lister.set(readyRoom(testRoom, audioTracks))
	e.poll(t, t0.Add(4*time.Second))
	if got := e.launcher.startCount(); got != 2 {
		t.Fatalf("音频恢复后应重新启动 FFmpeg，实际启动 %d 次", got)
	}
	second := e.launcher.lastChild(t)
	if second.pid == first.pid {
		t.Error("音频恢复后应启动新的子进程（新 PID）")
	}
	started := lastLog(t, e.logs.String(), "event=ffmpeg_started")
	if !strings.Contains(started, "attempt=1") || !strings.Contains(started, "failures=0") || !strings.Contains(started, fmt.Sprintf("pid=%d", second.pid)) {
		t.Errorf("恢复启动日志字段错误: %s", started)
	}
	if st.phase != phaseRunning || st.failures != 0 {
		t.Errorf("恢复后状态错误: phase=%s failures=%d", st.phase, st.failures)
	}
}

func TestSourceDownKillsChildAndResetsSession(t *testing.T) {
	e := newTestEnv(t, testOptions())
	t0 := testBaseTime()

	e.lister.set(readyRoom(testRoom, audioTracks))
	e.poll(t, t0)
	first := e.launcher.lastChild(t)

	// 路径从 API 消失 → 终止子进程并清状态。
	e.lister.set()
	e.poll(t, t0.Add(time.Second))
	if first.killCalls.Load() != 1 {
		t.Errorf("源下线后应终止子进程 1 次，实际 %d 次", first.killCalls.Load())
	}
	requireLog(t, e.logs.String(), "event=ffmpeg_killed", "room=room_s2sidecar", fmt.Sprintf("pid=%d", first.pid), "reason=source_gone")
	requireLog(t, e.logs.String(), "event=source_down", "room=room_s2sidecar", "reason=source_gone", "phase=running", "killed=true", "cancelled_retry=false", "failures=0")
	if _, ok := e.m.rooms[testRoom]; ok {
		t.Error("源下线后房间状态应被清除")
	}

	// 被终止子进程的退出事件不得重新建立状态或安排重试。
	ev := waitExitEvent(t, e.m)
	e.m.handleExit(ev, t0.Add(2*time.Second))
	if len(e.m.rooms) != 0 || e.launcher.attemptCount() != 1 {
		t.Errorf("源下线后的旧退出事件不应产生新状态/重试: rooms=%d attempts=%d", len(e.m.rooms), e.launcher.attemptCount())
	}

	// 源恢复 → 作为新会话重新启动。
	e.lister.set(readyRoom(testRoom, audioTracks))
	e.poll(t, t0.Add(3*time.Second))
	if got := e.launcher.startCount(); got != 2 {
		t.Fatalf("源恢复后应重新启动，实际启动 %d 次", got)
	}
	second := e.launcher.lastChild(t)
	if second.pid == first.pid {
		t.Error("源恢复后应使用新的子进程 PID")
	}
	started := lastLog(t, e.logs.String(), "event=ffmpeg_started")
	if !strings.Contains(started, "attempt=1") || !strings.Contains(started, "failures=0") {
		t.Errorf("源恢复后的失败计数应清零: %s", started)
	}

	// 路径仍在列表里但 ready=false → 同样终止，并记录 source_not_ready。
	e.lister.set(mediamtx.Path{Name: testRoom, Ready: false, Tracks: audioTracks})
	e.poll(t, t0.Add(4*time.Second))
	if second.killCalls.Load() != 1 {
		t.Errorf("ready=false 后应终止子进程 1 次，实际 %d 次", second.killCalls.Load())
	}
	requireLog(t, e.logs.String(), "event=source_down", "room=room_s2sidecar", "reason=source_not_ready", "killed=true")
	if _, ok := e.m.rooms[testRoom]; ok {
		t.Error("ready=false 后房间状态应被清除")
	}
}

func TestAbnormalExitExponentialBackoff(t *testing.T) {
	e := newTestEnv(t, testOptions())
	policy := testOptions().Retry
	t0 := testBaseTime()

	e.lister.set(readyRoom(testRoom, audioTracks))
	e.poll(t, t0)
	st := e.room(t, testRoom)
	exitAt := t0.Add(100 * time.Millisecond)

	// 连续 6 次异常退出：等待 2s → 4s → 8s → 16s → 30s → 30s（上限）。
	for round := 1; round <= 6; round++ {
		child := e.launcher.lastChild(t)
		child.exit(round, fmt.Sprintf("boom %d", round))
		ev := waitExitEvent(t, e.m)
		if ev.exit.Code != round {
			t.Fatalf("第 %d 轮退出码 = %d，期望 %d", round, ev.exit.Code, round)
		}
		e.m.handleExit(ev, exitAt)

		wantDelay := policy.Delay(round)
		want := []time.Duration{2 * time.Second, 4 * time.Second, 8 * time.Second, 16 * time.Second, 30 * time.Second, 30 * time.Second}[round-1]
		if wantDelay != want {
			t.Fatalf("退避策略与预期不符: round=%d got=%s want=%s", round, wantDelay, want)
		}
		if st.phase != phaseBackoff {
			t.Fatalf("第 %d 轮退出后应进入 backoff，实际 %s", round, st.phase)
		}
		if st.failures != round {
			t.Errorf("第 %d 轮退出后 failures = %d", round, st.failures)
		}
		if !st.nextRetry.Equal(exitAt.Add(wantDelay)) {
			t.Errorf("第 %d 轮 nextRetry = %s，期望 %s", round, st.nextRetry, exitAt.Add(wantDelay))
		}
		line := lastLog(t, e.logs.String(), "event=ffmpeg_exited")
		for _, part := range []string{
			"room=room_s2sidecar",
			fmt.Sprintf("pid=%d", child.pid),
			fmt.Sprintf("exit_code=%d", round),
			fmt.Sprintf("attempt=%d", round),
			fmt.Sprintf("failures=%d", round),
			fmt.Sprintf("next_retry_in=%s", wantDelay),
			fmt.Sprintf("stderr_tail=%q", fmt.Sprintf("boom %d", round)),
		} {
			if !strings.Contains(line, part) {
				t.Errorf("第 %d 轮退出日志缺少 %q: %s", round, part, line)
			}
		}

		if round == 6 {
			break // 最后一轮只验证退避上限，不再重试
		}

		// 退避时间未到：不重试。
		before := e.launcher.attemptCount()
		e.poll(t, exitAt.Add(wantDelay-time.Second))
		if got := e.launcher.attemptCount(); got != before {
			t.Fatalf("第 %d 轮退避未到就重试了（attempts %d → %d）", round, before, got)
		}
		if st.phase != phaseBackoff {
			t.Fatalf("退避期间阶段应保持 backoff，实际 %s", st.phase)
		}

		// 到点：同一轮询触发重试。
		retryAt := exitAt.Add(wantDelay)
		e.poll(t, retryAt)
		if got := e.launcher.attemptCount(); got != before+1 {
			t.Fatalf("第 %d 轮退避到点后应重试，attempts %d → %d", round, before, got)
		}
		if st.phase != phaseRunning {
			t.Fatalf("第 %d 轮重试后应进入 running，实际 %s", round, st.phase)
		}
		newChild := e.launcher.lastChild(t)
		if newChild.pid == child.pid {
			t.Error("重试应创建新的子进程")
		}
		started := lastLog(t, e.logs.String(), "event=ffmpeg_started")
		for _, part := range []string{
			fmt.Sprintf("pid=%d", newChild.pid),
			fmt.Sprintf("attempt=%d", round+1),
			fmt.Sprintf("failures=%d", round),
		} {
			if !strings.Contains(started, part) {
				t.Errorf("第 %d 轮重试启动日志缺少 %q: %s", round, part, started)
			}
		}
		// 下一轮退出发生在重试成功 1 秒后。
		exitAt = retryAt.Add(time.Second)
	}
}

func TestStartFailureBacksOffThenRetries(t *testing.T) {
	e := newTestEnv(t, testOptions())
	t0 := testBaseTime()
	e.launcher.setStartErr(errors.New("CreateProcess: ffmpeg.exe not found"))
	e.lister.set(readyRoom(testRoom, audioTracks))

	e.poll(t, t0)
	if got := e.launcher.startCount(); got != 0 {
		t.Fatalf("启动失败不应产生子进程，实际 %d 个", got)
	}
	if got := e.launcher.attemptCount(); got != 1 {
		t.Fatalf("应尝试启动 1 次，实际 %d 次", got)
	}
	st := e.room(t, testRoom)
	if st.phase != phaseBackoff || st.failures != 1 || !st.nextRetry.Equal(t0.Add(2*time.Second)) {
		t.Errorf("启动失败后的状态错误: phase=%s failures=%d nextRetry=%s", st.phase, st.failures, st.nextRetry)
	}
	failed := lastLog(t, e.logs.String(), "event=ffmpeg_start_failed")
	for _, part := range []string{"room=room_s2sidecar", "attempt=1", "failures=1", "next_retry_in=2s", "ffmpeg.exe not found"} {
		if !strings.Contains(failed, part) {
			t.Errorf("启动失败日志缺少 %q: %s", part, failed)
		}
	}
	requireNoLog(t, e.logs.String(), "event=ffmpeg_started")

	// 退避未到：不再尝试。
	e.poll(t, t0.Add(time.Second))
	if got := e.launcher.attemptCount(); got != 1 {
		t.Errorf("退避未到不应重试，attempts = %d", got)
	}

	// 退避到点且 FFmpeg 恢复可用 → 第二次尝试成功。
	e.launcher.setStartErr(nil)
	e.poll(t, t0.Add(2*time.Second))
	if got := e.launcher.attemptCount(); got != 2 {
		t.Errorf("退避到点应重试，attempts = %d", got)
	}
	if got := e.launcher.startCount(); got != 1 {
		t.Fatalf("第二次尝试应成功启动，实际 %d 个", got)
	}
	child := e.launcher.lastChild(t)
	if st.phase != phaseRunning || st.pid != child.pid || st.failures != 1 {
		t.Errorf("重试成功后的状态错误: phase=%s pid=%d failures=%d", st.phase, st.pid, st.failures)
	}
	started := lastLog(t, e.logs.String(), "event=ffmpeg_started")
	for _, part := range []string{fmt.Sprintf("pid=%d", child.pid), "attempt=2", "failures=1"} {
		if !strings.Contains(started, part) {
			t.Errorf("重试启动日志缺少 %q: %s", part, started)
		}
	}
}

func TestStartFailureExhaustsAndRearms(t *testing.T) {
	opt := testOptions()
	opt.MaxAttempts = 1
	e := newTestEnv(t, opt)
	t0 := testBaseTime()
	e.launcher.setStartErr(errors.New("spawn failed"))
	e.lister.set(readyRoom(testRoom, audioTracks))

	e.poll(t, t0)
	st := e.room(t, testRoom)
	if st.phase != phaseExhausted || st.failures != 1 {
		t.Fatalf("达到 MaxAttempts 后应进入 exhausted: phase=%s failures=%d", st.phase, st.failures)
	}
	failed := lastLog(t, e.logs.String(), "event=ffmpeg_start_failed")
	for _, part := range []string{"retry_exhausted=true", "max_attempts=1", "failures=1"} {
		if !strings.Contains(failed, part) {
			t.Errorf("耗尽日志缺少 %q: %s", part, failed)
		}
	}
	if strings.Contains(failed, "next_retry_in=") {
		t.Errorf("耗尽后不应再调度重试: %s", failed)
	}

	// 源仍在、FFmpeg 已恢复，也不应自动重试。
	e.launcher.setStartErr(nil)
	e.poll(t, t0.Add(10*time.Minute))
	if got := e.launcher.attemptCount(); got != 1 {
		t.Errorf("exhausted 状态下不应再重试，attempts = %d", got)
	}
	if st.phase != phaseExhausted {
		t.Errorf("exhausted 状态应保持，实际 %s", st.phase)
	}

	// 源下线：清理状态；源恢复后重新开始并清零失败计数。
	e.lister.set()
	e.poll(t, t0.Add(11*time.Minute))
	if _, ok := e.m.rooms[testRoom]; ok {
		t.Error("源下线后应清除 exhausted 状态")
	}
	e.lister.set(readyRoom(testRoom, audioTracks))
	e.poll(t, t0.Add(12*time.Minute))
	if got := e.launcher.startCount(); got != 1 {
		t.Fatalf("源恢复后应重新尝试并成功启动，实际 %d 个", got)
	}
	started := lastLog(t, e.logs.String(), "event=ffmpeg_started")
	if !strings.Contains(started, "attempt=1") || !strings.Contains(started, "failures=0") {
		t.Errorf("源恢复后失败计数应清零: %s", started)
	}
}

func TestMaxAttemptsOnExitExhaustedUntilSourceChanges(t *testing.T) {
	opt := testOptions()
	opt.MaxAttempts = 2
	e := newTestEnv(t, opt)
	t0 := testBaseTime()
	e.lister.set(readyRoom(testRoom, audioTracks))
	e.poll(t, t0)
	st := e.room(t, testRoom)

	// 第 1 次异常退出：failures=1 < 2 → 退避 2s。
	first := e.launcher.lastChild(t)
	first.exit(1, "first crash")
	ev := waitExitEvent(t, e.m)
	e.m.handleExit(ev, t0.Add(time.Second))
	if st.phase != phaseBackoff || st.failures != 1 {
		t.Fatalf("第 1 次退出后应进入 backoff/failures=1: phase=%s failures=%d", st.phase, st.failures)
	}

	// 退避到点重试。
	e.poll(t, t0.Add(3*time.Second))
	second := e.launcher.lastChild(t)
	if second.pid == first.pid || st.phase != phaseRunning {
		t.Fatalf("重试未成功: phase=%s", st.phase)
	}

	// 第 2 次异常退出：failures=2 >= 2 → exhausted，不再安排重试。
	second.exit(1, "second crash")
	ev = waitExitEvent(t, e.m)
	e.m.handleExit(ev, t0.Add(4*time.Second))
	if st.phase != phaseExhausted || st.failures != 2 {
		t.Fatalf("达到 MaxAttempts 后应进入 exhausted: phase=%s failures=%d", st.phase, st.failures)
	}
	line := lastLog(t, e.logs.String(), "event=ffmpeg_exited")
	for _, part := range []string{"retry_exhausted=true", "max_attempts=2", "failures=2", "exit_code=1", "stderr_tail=\"second crash\""} {
		if !strings.Contains(line, part) {
			t.Errorf("耗尽日志缺少 %q: %s", part, line)
		}
	}
	if strings.Contains(line, "next_retry_in=") {
		t.Errorf("耗尽后不应再调度重试: %s", line)
	}

	// 长时间轮询也不重试。
	e.poll(t, t0.Add(time.Hour))
	if got := e.launcher.attemptCount(); got != 2 {
		t.Errorf("exhausted 状态下不应重试，attempts = %d", got)
	}

	// 源失去音频：exhausted 被解除，转 no_audio。
	e.lister.set(readyRoom(testRoom, videoTracks))
	e.poll(t, t0.Add(time.Hour+time.Second))
	if st.phase != phaseNoAudio {
		t.Fatalf("exhausted 遇到无音频源应转为 no_audio，实际 %s", st.phase)
	}
	requireLog(t, e.logs.String(), "event=source_no_audio", "action=stop_existing")

	// 音频恢复：重新尝试，attempt=1、failures=0。
	e.lister.set(readyRoom(testRoom, audioTracks))
	e.poll(t, t0.Add(time.Hour+2*time.Second))
	if got := e.launcher.startCount(); got != 3 {
		t.Fatalf("音频恢复后应重新启动，实际启动 %d 次", got)
	}
	started := lastLog(t, e.logs.String(), "event=ffmpeg_started")
	if !strings.Contains(started, "attempt=1") || !strings.Contains(started, "failures=0") {
		t.Errorf("音频恢复后应清零失败计数: %s", started)
	}
}

func TestAPIErrorKeepsRunningChildAndRateLimitsLogs(t *testing.T) {
	e := newTestEnv(t, testOptions())
	t0 := testBaseTime()
	e.lister.set(readyRoom(testRoom, audioTracks))
	e.poll(t, t0)
	child := e.launcher.lastChild(t)

	// API 连续失败：首次立即记录，之后每 10s 最多一条；子进程必须保留。
	e.lister.setError(errors.New("dial tcp 127.0.0.1:9997: connectex: connection refused"))
	e.poll(t, t0.Add(time.Second))
	if child.killCalls.Load() != 0 {
		t.Error("API 暂时不可达不应终止仍在工作的 FFmpeg")
	}
	st := e.room(t, testRoom)
	if st.phase != phaseRunning || e.launcher.attemptCount() != 1 {
		t.Errorf("API 失败不应改变运行状态: phase=%s attempts=%d", st.phase, e.launcher.attemptCount())
	}
	first := requireLog(t, e.logs.String(), "event=api_poll_failed")
	for _, part := range []string{"consecutive_failures=1", "retry_in=1s", "connection refused"} {
		if !strings.Contains(first, part) {
			t.Errorf("API 失败日志缺少 %q: %s", part, first)
		}
	}

	e.poll(t, t0.Add(5*time.Second))
	if got := len(logLines(e.logs.String(), "event=api_poll_failed")); got != 1 {
		t.Errorf("10s 内重复失败不应重复刷日志，实际 %d 条", got)
	}
	e.poll(t, t0.Add(11*time.Second))
	second := requireLog(t, e.logs.String(), "event=api_poll_failed", "consecutive_failures=3")
	if got := len(logLines(e.logs.String(), "event=api_poll_failed")); got != 2 {
		t.Errorf("距上次失败日志满 10s 应再记录一次，实际 %d 条", got)
	}
	if !strings.Contains(second, "consecutive_failures=3") {
		t.Errorf("第 2 条失败日志次数错误: %s", second)
	}

	// API 恢复：记录恢复日志，不重复启动，不终止子进程。
	e.lister.setError(nil)
	e.lister.set(readyRoom(testRoom, audioTracks))
	e.poll(t, t0.Add(12*time.Second))
	requireLog(t, e.logs.String(), "event=api_recovered", "consecutive_failures=3")
	if e.launcher.startCount() != 1 || child.killCalls.Load() != 0 {
		t.Errorf("API 恢复后不应重复启动或终止子进程: starts=%d kills=%d", e.launcher.startCount(), child.killCalls.Load())
	}
	if st.phase != phaseRunning {
		t.Errorf("API 恢复后应仍在运行，实际 %s", st.phase)
	}

	// 再次失败期间源实际已下线；API 恢复后应正常清理。
	e.lister.setError(errors.New("down again"))
	e.poll(t, t0.Add(13*time.Second))
	e.lister.setError(nil)
	e.lister.set()
	e.poll(t, t0.Add(14*time.Second))
	if child.killCalls.Load() != 1 {
		t.Errorf("API 恢复后发现源已下线应终止子进程，kills = %d", child.killCalls.Load())
	}
	requireLog(t, e.logs.String(), "event=source_down", "reason=source_gone", "killed=true")
}

func TestStaleExitEventIgnoredAfterRestart(t *testing.T) {
	e := newTestEnv(t, testOptions())
	t0 := testBaseTime()
	e.lister.set(readyRoom(testRoom, audioTracks))
	e.poll(t, t0)
	childA := e.launcher.lastChild(t)

	// 源下线 → 终止 A 并清状态。
	e.lister.set()
	e.poll(t, t0.Add(time.Second))
	// 源恢复 → 启动 B。
	e.lister.set(readyRoom(testRoom, audioTracks))
	e.poll(t, t0.Add(2*time.Second))
	childB := e.launcher.lastChild(t)
	if childB.pid == childA.pid {
		t.Fatal("源恢复后应启动新子进程 B")
	}

	// A 的退出事件此刻才被处理：不能影响 B，也不能安排重试。
	ev := waitExitEvent(t, e.m)
	if ev.child != childA {
		t.Fatal("应先收到被终止的子进程 A 的退出事件")
	}
	e.m.handleExit(ev, t0.Add(2*time.Second))
	st := e.room(t, testRoom)
	if st.phase != phaseRunning || st.child != childB || st.failures != 0 {
		t.Errorf("旧子进程退出事件影响了新子进程状态: phase=%s failures=%d child=%v", st.phase, st.failures, st.child)
	}
	e.poll(t, t0.Add(10*time.Second))
	if e.launcher.attemptCount() != 2 || childB.killCalls.Load() != 0 {
		t.Errorf("旧事件不应触发额外重试或终止 B: attempts=%d killsB=%d", e.launcher.attemptCount(), childB.killCalls.Load())
	}
	// 被主动终止的 A 只应产生“忽略退出事件”的 debug 日志，不应被当成异常退出。
	requireNoLog(t, e.logs.String(), "event=ffmpeg_exited")

	// 清理：B 被终止并回收。
	e.m.shutdown(t0.Add(11 * time.Second))
	if childB.killCalls.Load() != 1 {
		t.Errorf("shutdown 应终止 B，kills = %d", childB.killCalls.Load())
	}
}

func TestExitBeforeSourceGoneCancelsRetry(t *testing.T) {
	e := newTestEnv(t, testOptions())
	t0 := testBaseTime()
	e.lister.set(readyRoom(testRoom, audioTracks))
	e.poll(t, t0)
	st := e.room(t, testRoom)

	// 源进程退出导致 FFmpeg 先退出：事件先到，先安排退避。
	child := e.launcher.lastChild(t)
	child.exit(1, "input closed")
	ev := waitExitEvent(t, e.m)
	e.m.handleExit(ev, t0.Add(time.Second))
	if st.phase != phaseBackoff || st.failures != 1 {
		t.Fatalf("退出后应先进入 backoff: phase=%s failures=%d", st.phase, st.failures)
	}
	requireLog(t, e.logs.String(), "event=ffmpeg_exited", "next_retry_in=2s")

	// 下一轮轮询发现源已下线：取消重试并清理。
	e.lister.set()
	e.poll(t, t0.Add(2*time.Second))
	if _, ok := e.m.rooms[testRoom]; ok {
		t.Error("源下线后应清除 backoff 状态")
	}
	line := lastLog(t, e.logs.String(), "event=source_down")
	for _, part := range []string{"room=room_s2sidecar", "reason=source_gone", "phase=backoff", "killed=false", "cancelled_retry=true", "failures=1"} {
		if !strings.Contains(line, part) {
			t.Errorf("source_down 日志缺少 %q: %s", part, line)
		}
	}

	// 退避到点也不会重试。
	e.poll(t, t0.Add(10*time.Second))
	if got := e.launcher.attemptCount(); got != 1 {
		t.Errorf("源已下线，不应再重试，attempts = %d", got)
	}
}

func TestRunStopsAndReapsChildrenOnCancel(t *testing.T) {
	opt := testOptions()
	opt.PollInterval = 5 * time.Millisecond
	e := newTestEnv(t, opt)
	e.lister.set(readyRoom(testRoom, audioTracks))

	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	done := make(chan error, 1)
	go func() { done <- e.m.Run(ctx) }()

	// 启动后应立即轮询一次并拉起子进程。
	waitFor(t, 2*time.Second, func() bool { return e.launcher.startCount() == 1 })
	child := e.launcher.lastChild(t)

	cancel()
	select {
	case err := <-done:
		if err != nil {
			t.Fatalf("Run 返回错误: %v", err)
		}
	case <-time.After(2 * time.Second):
		t.Fatal("ctx 取消后 Run 未及时返回（可能未回收子进程）")
	}

	if got := child.killCalls.Load(); got != 1 {
		t.Errorf("优雅退出应终止子进程 1 次，实际 %d 次", got)
	}
	requireLog(t, e.logs.String(), "event=ffmpeg_killed", "room=room_s2sidecar", "reason=shutdown")
	requireLog(t, e.logs.String(), "event=sidecar_stopped", "killed_processes=1", "all_reaped=true")
	if len(e.m.rooms) != 0 {
		t.Errorf("退出后状态表应为空，实际 %d 个", len(e.m.rooms))
	}
	// 取消后不应再有新的启动尝试。
	time.Sleep(30 * time.Millisecond)
	if got := e.launcher.attemptCount(); got != 1 {
		t.Errorf("退出流程中不应再启动 FFmpeg，attempts = %d", got)
	}
}

func TestRunWithNoRoomsExitsCleanly(t *testing.T) {
	opt := testOptions()
	opt.PollInterval = 5 * time.Millisecond
	e := newTestEnv(t, opt)

	ctx, cancel := context.WithCancel(context.Background())
	done := make(chan error, 1)
	go func() { done <- e.m.Run(ctx) }()
	waitFor(t, 2*time.Second, func() bool { return e.lister.callCount() >= 1 })
	cancel()
	select {
	case err := <-done:
		if err != nil {
			t.Fatalf("Run 返回错误: %v", err)
		}
	case <-time.After(2 * time.Second):
		t.Fatal("ctx 取消后 Run 未及时返回")
	}
	requireLog(t, e.logs.String(), "event=sidecar_stopped", "killed_processes=0", "all_reaped=true")
	if got := e.launcher.attemptCount(); got != 0 {
		t.Errorf("没有房间时不应启动 FFmpeg，attempts = %d", got)
	}
}

func TestMultipleRoomsAreIndependentAndBitrateFlowsToArgs(t *testing.T) {
	opt := testOptions()
	opt.Allowlist = []string{testRoom, testRoomB}
	opt.OpusBitrate = "64k"
	e := newTestEnv(t, opt)
	t0 := testBaseTime()

	e.lister.set(readyRoom(testRoomB, audioTracks), readyRoom(testRoom, audioTracks))
	e.poll(t, t0)
	if got := e.launcher.startCount(); got != 2 {
		t.Fatalf("两个有音频的房间应各自启动一个 FFmpeg，实际 %d 个", got)
	}
	// 启动顺序按路径名排序，保证可复现。
	specA := e.launcher.specAt(t, 0)
	specB := e.launcher.specAt(t, 1)
	if specA.Room != testRoom || specB.Room != testRoomB {
		t.Fatalf("启动顺序/房间错误: %s, %s", specA.Room, specB.Room)
	}
	if specB.InputURL != testRTSP+"/room_s2sidecar_b" || specB.OutputURL != testRTSP+"/webrtc_s2sidecar_b" {
		t.Errorf("房间 B 的 URL 推导错误: in=%q out=%q", specB.InputURL, specB.OutputURL)
	}
	// 自定义 Opus 码率必须进入 FFmpeg 参数。
	bitrateOK := false
	for i := 0; i+1 < len(specB.Args); i++ {
		if specB.Args[i] == "-b:a" && specB.Args[i+1] == "64k" {
			bitrateOK = true
		}
	}
	if !bitrateOK {
		t.Errorf("SIDECAR_OPUS_BITRATE=64k 未进入 FFmpeg 参数: %q", specB.Args)
	}
	childA := e.launcher.childAt(t, 0)
	childB := e.launcher.childAt(t, 1)
	if e.room(t, testRoom).pid != childA.pid || e.room(t, testRoomB).pid != childB.pid {
		t.Fatal("两个房间的状态未分别指向各自的子进程")
	}

	// 只停掉房间 B 的源：只终止 B，A 不受影响。
	e.lister.set(readyRoom(testRoom, audioTracks))
	e.poll(t, t0.Add(time.Second))
	if childB.killCalls.Load() != 1 {
		t.Errorf("房间 B 子进程应被终止 1 次，实际 %d 次", childB.killCalls.Load())
	}
	if childA.killCalls.Load() != 0 {
		t.Errorf("房间 A 的子进程不应被终止，实际 %d 次", childA.killCalls.Load())
	}
	if _, ok := e.m.rooms[testRoomB]; ok {
		t.Error("房间 B 状态应被清除")
	}
	if stA := e.room(t, testRoom); stA.phase != phaseRunning || stA.pid != childA.pid {
		t.Errorf("房间 A 应继续运行: phase=%s pid=%d", stA.phase, stA.pid)
	}
	requireLog(t, e.logs.String(), "event=source_down", "room=room_s2sidecar_b", "reason=source_gone")

	// 处理 B 的旧退出事件（应被忽略），再让 A 异常退出：只有 A 进入退避。
	ev := waitExitEvent(t, e.m)
	if ev.child != childB {
		t.Fatalf("应先收到被终止的房间 B 子进程退出事件")
	}
	e.m.handleExit(ev, t0.Add(time.Second))
	childA.exit(1, "room A crash")
	ev = waitExitEvent(t, e.m)
	if ev.child != childA {
		t.Fatalf("应收到房间 A 子进程的退出事件")
	}
	e.m.handleExit(ev, t0.Add(2*time.Second))
	if stA := e.room(t, testRoom); stA.phase != phaseBackoff || stA.failures != 1 {
		t.Errorf("房间 A 异常退出后应进入 backoff/failures=1: phase=%s failures=%d", stA.phase, stA.failures)
	}
	if _, ok := e.m.rooms[testRoomB]; ok {
		t.Error("房间 B 不应因 A 的退出而重新出现")
	}

	// A 到点重试；B 已下线，不会被重启。
	e.poll(t, t0.Add(4*time.Second))
	if got := e.launcher.startCount(); got != 3 {
		t.Errorf("到点后应只重试房间 A（累计启动 3 次），实际 %d 次", got)
	}
	if e.launcher.lastSpec(t).Room != testRoom {
		t.Errorf("重试的房间 = %s，期望 %s", e.launcher.lastSpec(t).Room, testRoom)
	}
	if e.launcher.startCount() != 3 {
		t.Errorf("房间 B 不应被重启")
	}

	// 清理：终止 A 并回收。
	e.m.shutdown(t0.Add(5 * time.Second))
}

func TestClassify(t *testing.T) {
	paths := []mediamtx.Path{
		readyRoom(testRoom, audioTracks),
		readyRoom("room_b", videoTracks),
		{Name: "room_c", Ready: false, Tracks: audioTracks},
		readyRoom("webrtc_s2sidecar", derivedTracks),
		readyRoom("room_whepcheck", audioTracks),
		readyRoom("room_bad id", audioTracks),
		readyRoom("room_"+strings.Repeat("y", 33), audioTracks),
	}
	allowed := map[string]struct{}{testRoom: {}, "room_b": {}, "room_c": {}}
	active, noAudio, notReady := classify(paths, allowed)
	if len(active) != 1 || active[0].Name != testRoom {
		t.Errorf("active = %+v，期望仅 room_s2sidecar（room_whepcheck 不在允许列表）", active)
	}
	if len(noAudio) != 1 || noAudio[0].Name != "room_b" {
		t.Errorf("noAudio = %+v，期望仅 room_b", noAudio)
	}
	if len(notReady) != 1 || notReady[0].Name != "room_c" {
		t.Errorf("notReady = %+v，期望仅 room_c", notReady)
	}

	// 允许列表为空：只按 room_<id> 白名单 + ready/音频分类，webrtc_* 仍被排除。
	active, noAudio, notReady = classify(paths, nil)
	if len(active) != 2 || active[0].Name != "room_s2sidecar" || active[1].Name != "room_whepcheck" {
		t.Errorf("未设置允许列表时 active = %+v", active)
	}
	if len(noAudio) != 1 || len(notReady) != 1 {
		t.Errorf("未设置允许列表时分类错误: noAudio=%+v notReady=%+v", noAudio, notReady)
	}
}

func TestTruncateRunes(t *testing.T) {
	if got := truncateRunes("abc", 5); got != "abc" {
		t.Errorf("truncateRunes 未超长时应原样返回: %q", got)
	}
	if got := truncateRunes("abcdef", 3); got != "abc…" {
		t.Errorf("truncateRunes 截断错误: %q", got)
	}
	// 按字符截断，不能截断中文 UTF-8 序列。
	if got := truncateRunes("中文测试", 2); got != "中文…" {
		t.Errorf("truncateRunes 中文截断错误: %q", got)
	}
	if got := truncateRunes("anything", 0); got != "" {
		t.Errorf("limit<=0 应返回空串: %q", got)
	}
}
