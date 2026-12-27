// Package sidecar 实现转码边车的核心状态机：
// 轮询 MediaMTX 路径 → 发现就绪且有音频的 room_<id> → 启动 FFmpeg
// （RTSP 拉流、视频 copy、AAC→Opus、RTSP 发布到 webrtc_<id>）→
// 源下线时回收子进程、异常退出时指数退避重试、退出时回收全部子进程。
//
// 状态机细节见 README.md。核心方法（pollOnce / handleExit / shutdown）都由
// Run 在单个 goroutine 中调用；子进程的 Wait 在独立 goroutine 中完成，只通过
// exitCh 把退出结果送回事件循环，因此房间状态不需要额外加锁。
package sidecar

import (
	"context"
	"errors"
	"log/slog"
	"os"
	"sort"
	"sync"
	"time"

	"labbeam/transcoder-sidecar/internal/backoff"
	"labbeam/transcoder-sidecar/internal/ffmpeg"
	"labbeam/transcoder-sidecar/internal/mediamtx"
	"labbeam/transcoder-sidecar/internal/room"
)

const (
	// apiErrorLogInterval 限制 API 持续失败时的日志频率（首次失败立即记录）。
	apiErrorLogInterval = 10 * time.Second
	// exitEventBuffer 是退出事件队列容量；正常情况下事件循环会立即消费。
	exitEventBuffer = 256
	// shutdownWait 是优雅退出时等待子进程被回收的上限。
	shutdownWait = 5 * time.Second
	// stderrTailLines 是保留的 FFmpeg 最近 stderr 行数（用于失败原因）。
	stderrTailLines = 3
	// stderrTailLineLimit 是单行 stderr 保留的最大字符数。
	stderrTailLineLimit = 400
)

// Lister 列出 MediaMTX 当前所有路径（含 ready=false）。*mediamtx.Client 实现该接口。
type Lister interface {
	List(ctx context.Context) ([]mediamtx.Path, error)
}

// Launcher 启动一个 FFmpeg 子进程。生产实现是 ExecLauncher（runner.go），测试可替换。
type Launcher interface {
	Start(spec StartSpec) (Child, error)
}

// StartSpec 描述一次 FFmpeg 启动：房间、输入输出 URL 与参数数组（不含可执行文件）。
type StartSpec struct {
	Room      string // 源路径名 room_<id>
	RoomID    string // 房间号 <id>
	InputURL  string // rtsp://.../room_<id>
	OutputURL string // rtsp://.../webrtc_<id>
	Args      []string
}

// Child 是一个已经启动的 FFmpeg 子进程。
type Child interface {
	// PID 返回进程号。
	PID() int
	// Wait 阻塞直到进程退出并完成回收，返回退出结果。
	Wait() ExitResult
	// Kill 终止进程；对已退出的进程应返回 nil 或可忽略的错误。
	Kill() error
	// StderrTail 返回最近的 stderr 摘要，用于记录失败原因。
	StderrTail() string
}

// ExitResult 是子进程的等待结果。
type ExitResult struct {
	// Code 是进程退出码；-1 表示未能取得（例如 Wait 自身出错）。
	Code int
	// Err 是 Wait 返回的非 ExitError 错误文本（通常为空）。
	Err string
}

// Options 是 Manager 的全部可调参数，由 config 校验后转换而来。
type Options struct {
	RTSPBaseURL  string
	OpusBitrate  string
	PollInterval time.Duration
	Retry        backoff.Policy
	// MaxAttempts 是同一源路径会话内最大连续失败次数；0 表示不限制。
	MaxAttempts int
	// Allowlist 是可选源路径允许列表；为空表示按 room_<id> 白名单处理所有就绪路径。
	Allowlist []string
}

// phase 是单个房间的状态机阶段。
type phase int

const (
	// phaseStarting：正在启动子进程（同步瞬时状态，启动成功即转 running）。
	phaseStarting phase = iota
	// phaseRunning：FFmpeg 子进程运行中。
	phaseRunning
	// phaseBackoff：子进程异常退出/启动失败后等待下一次重试。
	phaseBackoff
	// phaseNoAudio：源路径就绪但没有可识别的音频轨道，跳过发布（不拉起 FFmpeg）。
	phaseNoAudio
	// phaseExhausted：连续失败达到 MaxAttempts，暂停重试，直到源路径变化。
	phaseExhausted
)

func (p phase) String() string {
	switch p {
	case phaseStarting:
		return "starting"
	case phaseRunning:
		return "running"
	case phaseBackoff:
		return "backoff"
	case phaseNoAudio:
		return "no_audio"
	case phaseExhausted:
		return "exhausted"
	default:
		return "unknown"
	}
}

// roomState 是边车为一个大房间维护的全部状态。
type roomState struct {
	name      string    // 源路径名 room_<id>
	phase     phase     // 当前阶段
	gen       uint64    // 启动代数：用于忽略已被主动终止的旧子进程退出事件
	child     Child     // 当前子进程；非 running 阶段为 nil
	pid       int       // 当前子进程 PID；无进程时为 0
	startedAt time.Time // 当前子进程启动成功的时间
	failures  int       // 当前源路径会话内的连续失败次数
	nextRetry time.Time // backoff 阶段的下一次重试时间
}

// exitEvent 是 Wait goroutine 送回事件循环的子进程退出结果。
type exitEvent struct {
	room  string
	gen   uint64
	child Child
	exit  ExitResult
}

// Manager 是边车的核心状态机。使用前请调用 NewManager，并保证 Run 只被调用一次。
type Manager struct {
	lister   Lister
	launcher Launcher
	log      *slog.Logger
	opt      Options
	allowed  map[string]struct{}

	rooms    map[string]*roomState
	exitCh   chan exitEvent
	stopCh   chan struct{}
	stopOnce sync.Once
	wg       sync.WaitGroup

	// 仅由事件循环（以及测试直接调用 pollOnce/handleExit 的同一 goroutine）读写。
	apiFailures      int
	lastAPIErrorLog  time.Time
	processesStarted int
	failuresTotal    int
}

// NewManager 创建状态机。opt 必须已由 config 校验（PollInterval > 0、Retry 合法等）。
func NewManager(lister Lister, launcher Launcher, logger *slog.Logger, opt Options) *Manager {
	if logger == nil {
		logger = slog.Default()
	}
	allowed := make(map[string]struct{}, len(opt.Allowlist))
	for _, name := range opt.Allowlist {
		allowed[name] = struct{}{}
	}
	return &Manager{
		lister:   lister,
		launcher: launcher,
		log:      logger,
		opt:      opt,
		allowed:  allowed,
		rooms:    make(map[string]*roomState),
		exitCh:   make(chan exitEvent, exitEventBuffer),
		stopCh:   make(chan struct{}),
	}
}

// Run 运行轮询与退出事件循环，直到 ctx 被取消。
// 取消后会先终止所有 FFmpeg 子进程并等待它们被回收，然后才返回。
func (m *Manager) Run(ctx context.Context) error {
	ticker := time.NewTicker(m.opt.PollInterval)
	defer ticker.Stop()

	// 启动后立即轮询一次，避免首个轮询间隔的额外等待。
	m.pollOnce(ctx, time.Now())
	for {
		select {
		case <-ctx.Done():
			m.shutdown(time.Now())
			return nil
		case ev := <-m.exitCh:
			m.handleExit(ev, time.Now())
		case <-ticker.C:
			m.pollOnce(ctx, time.Now())
		}
	}
}

// pollOnce 拉取一次路径列表并推进状态机。
// API 失败时保留现有子进程与状态，只记录日志并在下一次轮询继续尝试；
// 不会因为 MediaMTX 暂时不可达就杀掉仍在工作的 FFmpeg。
func (m *Manager) pollOnce(ctx context.Context, now time.Time) {
	paths, err := m.lister.List(ctx)
	if err != nil {
		if ctx.Err() != nil {
			// 边车正在退出，调用被取消是预期行为，不当作 API 故障。
			return
		}
		m.apiFailures++
		if m.apiFailures == 1 || now.Sub(m.lastAPIErrorLog) >= apiErrorLogInterval {
			m.log.Warn("轮询 MediaMTX API 失败，保留现有子进程并继续重试",
				"event", "api_poll_failed",
				"consecutive_failures", m.apiFailures,
				"retry_in", m.opt.PollInterval.String(),
				"error", err.Error())
			m.lastAPIErrorLog = now
		}
		return
	}
	if m.apiFailures > 0 {
		m.log.Info("MediaMTX API 已恢复",
			"event", "api_recovered",
			"consecutive_failures", m.apiFailures)
		m.apiFailures = 0
	}
	m.reconcile(paths, now)
}

// reconcile 根据一次成功的路径列表推进所有房间的状态机。
//
// 分类只保留允许列表内、名字匹配 ^room_[A-Za-z0-9_-]{1,32}$ 的路径：
//   - active：ready 且有可识别音频轨道 → 需要 FFmpeg 运行；
//   - noAudio：ready 但没有可识别音频 → 不发布，必要时终止已在运行的 FFmpeg；
//   - notReady：room_* 但 ready=false；
//   - 不在列表中的已跟踪房间视为源已下线。
//
// webrtc_* 与其他名字在分类阶段即被排除，不会触发任何状态变化。
func (m *Manager) reconcile(paths []mediamtx.Path, now time.Time) {
	active, noAudio, notReady := classify(paths, m.allowed)

	activeSet := make(map[string]struct{}, len(active))
	for _, p := range active {
		activeSet[p.Name] = struct{}{}
	}
	noAudioSet := make(map[string]struct{}, len(noAudio))
	for _, p := range noAudio {
		noAudioSet[p.Name] = struct{}{}
	}
	notReadySet := make(map[string]struct{}, len(notReady))
	for _, p := range notReady {
		notReadySet[p.Name] = struct{}{}
	}

	// 1) 就绪且有音频的源：按需启动、重试或从“无音频”恢复。
	for _, p := range active {
		id, ok := room.Parse(p.Name)
		if !ok {
			continue
		}
		st := m.rooms[p.Name]
		switch {
		case st == nil:
			m.startRoom(p, id, p.Tracks, now)
		case st.phase == phaseNoAudio:
			// 音频轨道恢复：视为新的源会话，清零失败计数。
			st.failures = 0
			m.startRoom(p, id, p.Tracks, now)
		case st.phase == phaseBackoff && !now.Before(st.nextRetry):
			m.startRoom(p, id, p.Tracks, now)
		default:
			// running：等待退出事件；
			// backoff 且未到时间：继续等待；
			// exhausted：暂停重试，直到源路径变化（下线/无音频/音频恢复）。
		}
	}

	// 2) 就绪但没有音频的源：不发布；若此前在运行/退避，终止并清状态。
	//    每个无音频会话只记录一次 source_no_audio，避免每轮轮询刷屏。
	for _, p := range noAudio {
		st := m.rooms[p.Name]
		if st == nil {
			m.rooms[p.Name] = &roomState{name: p.Name, phase: phaseNoAudio}
			m.log.Warn("源路径没有可识别的音频轨道，跳过发布（不会为 webrtc_ 路径补造音频）",
				"event", "source_no_audio",
				"room", p.Name,
				"tracks", p.Tracks,
				"action", "skip")
			continue
		}
		switch st.phase {
		case phaseNoAudio:
			// 已记录过，不重复刷屏。
		case phaseRunning:
			m.killChild(st, "source_no_audio", now)
			st.phase = phaseNoAudio
			st.failures = 0
			st.nextRetry = time.Time{}
			m.log.Warn("源路径失去音频轨道，已终止 FFmpeg 并跳过发布（不会为 webrtc_ 路径补造音频）",
				"event", "source_no_audio",
				"room", p.Name,
				"tracks", p.Tracks,
				"action", "stop_existing")
		default: // backoff / exhausted / starting
			st.phase = phaseNoAudio
			st.failures = 0
			st.nextRetry = time.Time{}
			m.log.Warn("源路径没有可识别的音频轨道，取消重试并跳过发布（不会为 webrtc_ 路径补造音频）",
				"event", "source_no_audio",
				"room", p.Name,
				"tracks", p.Tracks,
				"action", "stop_existing")
		}
	}

	// 3) 已跟踪但源不再就绪/已消失：终止子进程、清理状态；源恢复后重新开始。
	tracked := make([]string, 0, len(m.rooms))
	for name := range m.rooms {
		tracked = append(tracked, name)
	}
	sort.Strings(tracked)
	for _, name := range tracked {
		if _, ok := activeSet[name]; ok {
			continue
		}
		if _, ok := noAudioSet[name]; ok {
			continue
		}
		st := m.rooms[name]
		reason := "source_gone"
		if _, ok := notReadySet[name]; ok {
			reason = "source_not_ready"
		}
		killed := false
		if st.child != nil {
			m.killChild(st, reason, now)
			killed = true
		}
		m.log.Info("源路径已下线或不再就绪，清理房间状态",
			"event", "source_down",
			"room", name,
			"reason", reason,
			"phase", st.phase.String(),
			"killed", killed,
			"cancelled_retry", st.phase == phaseBackoff,
			"failures", st.failures)
		delete(m.rooms, name)
	}
}

// classify 按白名单与就绪/音频状态给路径分类；结果按路径名排序，保证启动与日志顺序稳定。
func classify(paths []mediamtx.Path, allowed map[string]struct{}) (active, noAudio, notReady []mediamtx.Path) {
	for _, p := range paths {
		if _, ok := room.Parse(p.Name); !ok {
			continue // 排除 webrtc_* 与所有不符合 room_<id> 的名字
		}
		if len(allowed) > 0 {
			if _, ok := allowed[p.Name]; !ok {
				continue // 可选允许列表：不处理列表之外的房间
			}
		}
		switch {
		case !p.Ready:
			notReady = append(notReady, p)
		case room.HasAudioTrack(p.Tracks):
			active = append(active, p)
		default:
			noAudio = append(noAudio, p)
		}
	}
	sort.Slice(active, func(i, j int) bool { return active[i].Name < active[j].Name })
	sort.Slice(noAudio, func(i, j int) bool { return noAudio[i].Name < noAudio[j].Name })
	sort.Slice(notReady, func(i, j int) bool { return notReady[i].Name < notReady[j].Name })
	return active, noAudio, notReady
}

// startRoom 启动（或重试启动）某个房间的 FFmpeg。
//
// 调用前 st.failures 表示此前的连续失败次数：
//   - 新会话为 0；
//   - 从 backoff 重试时保留失败次数。
//
// 启动成功后进入 running（failures 保留到源会话结束或音频恢复时清零）；
// 启动失败则 failures+1，并按 MaxAttempts/退避策略进入 exhausted 或 backoff。
func (m *Manager) startRoom(p mediamtx.Path, id string, tracks []string, now time.Time) {
	st := m.rooms[p.Name]
	if st == nil {
		st = &roomState{name: p.Name}
		m.rooms[p.Name] = st
	}
	st.name = p.Name
	st.phase = phaseStarting
	st.nextRetry = time.Time{}
	st.gen++ // 使任何仍可能到达的旧子进程退出事件失效
	gen := st.gen
	attempt := st.failures + 1

	inputURL := room.SourceURL(m.opt.RTSPBaseURL, id)
	outputURL := room.DerivedURL(m.opt.RTSPBaseURL, id)
	args := ffmpeg.BuildArgs(inputURL, outputURL, m.opt.OpusBitrate)
	spec := StartSpec{Room: p.Name, RoomID: id, InputURL: inputURL, OutputURL: outputURL, Args: args}

	child, err := m.launcher.Start(spec)
	if err != nil {
		st.child = nil
		st.pid = 0
		st.startedAt = time.Time{}
		st.failures++
		m.failuresTotal++
		failures := st.failures
		attrs := []any{
			"event", "ffmpeg_start_failed",
			"room", p.Name,
			"attempt", failures,
			"failures", failures,
			"error", err.Error(),
		}
		if m.opt.MaxAttempts > 0 && failures >= m.opt.MaxAttempts {
			st.phase = phaseExhausted
			attrs = append(attrs, "max_attempts", m.opt.MaxAttempts, "retry_exhausted", true)
			m.log.Error("FFmpeg 启动失败，已达最大重试次数，暂停重试直到源路径变化", attrs...)
			return
		}
		delay := m.opt.Retry.Delay(failures)
		st.phase = phaseBackoff
		st.nextRetry = now.Add(delay)
		attrs = append(attrs, "next_retry_in", delay.String())
		m.log.Warn("FFmpeg 启动失败，将按指数退避重试", attrs...)
		return
	}

	pid := child.PID()
	st.child = child
	st.pid = pid
	st.startedAt = now
	st.phase = phaseRunning
	m.processesStarted++
	m.log.Info("FFmpeg 已启动（RTSP 拉流 → 视频 copy → AAC 转 Opus → RTSP 发布）",
		"event", "ffmpeg_started",
		"room", p.Name,
		"pid", pid,
		"attempt", attempt,
		"failures", st.failures,
		"tracks", tracks,
		"input", inputURL,
		"output", outputURL)

	// Wait 在独立 goroutine 中阻塞；退出结果通过 exitCh 交回事件循环，
	// 避免在子进程 Wait 时阻塞轮询。stopCh 关闭后不再送事件（退出流程不依赖事件）。
	m.wg.Add(1)
	go func() {
		defer m.wg.Done()
		exit := child.Wait()
		select {
		case m.exitCh <- exitEvent{room: p.Name, gen: gen, child: child, exit: exit}:
		case <-m.stopCh:
		}
	}()
}

// handleExit 处理子进程退出事件。
//
// 只有“当前代数、当前子进程”的退出才算异常退出：
//   - 已被边车主动终止（源下线/无音频/退出）的旧子进程事件直接忽略；
//   - 否则 failures+1，达到 MaxAttempts 进 exhausted，否则按退避进 backoff。
//
// 源路径是否仍然就绪由下一轮 reconcile 判断：若源已下线，会记录 source_down 并清除
// backoff（cancelled_retry=true），不会真的重试。
func (m *Manager) handleExit(ev exitEvent, now time.Time) {
	st := m.rooms[ev.room]
	if st == nil || st.gen != ev.gen || st.child != ev.child {
		m.log.Debug("忽略已失效的 FFmpeg 退出事件",
			"event", "exit_event_ignored",
			"room", ev.room,
			"exit_code", ev.exit.Code)
		return
	}

	pid := st.pid
	st.child = nil
	st.pid = 0
	st.startedAt = time.Time{}
	st.failures++
	m.failuresTotal++
	failures := st.failures

	attrs := []any{
		"event", "ffmpeg_exited",
		"room", ev.room,
		"pid", pid,
		"exit_code", ev.exit.Code,
		"attempt", failures,
		"failures", failures,
	}
	if ev.exit.Err != "" {
		attrs = append(attrs, "wait_error", ev.exit.Err)
	}
	if tail := ev.child.StderrTail(); tail != "" {
		attrs = append(attrs, "stderr_tail", tail)
	}

	if m.opt.MaxAttempts > 0 && failures >= m.opt.MaxAttempts {
		st.phase = phaseExhausted
		st.nextRetry = time.Time{}
		attrs = append(attrs, "max_attempts", m.opt.MaxAttempts, "retry_exhausted", true)
		m.log.Error("FFmpeg 异常退出，已达最大重试次数，暂停重试直到源路径变化", attrs...)
		return
	}

	delay := m.opt.Retry.Delay(failures)
	st.phase = phaseBackoff
	st.nextRetry = now.Add(delay)
	attrs = append(attrs, "next_retry_in", delay.String())
	m.log.Warn("FFmpeg 异常退出，将按指数退避重试", attrs...)
}

// killChild 主动终止当前子进程并使其退出事件失效。
// 这里只发起终止；实际的 Wait 回收由启动时创建的 goroutine 完成。
func (m *Manager) killChild(st *roomState, reason string, now time.Time) {
	child := st.child
	if child == nil {
		return
	}
	pid := st.pid
	uptime := time.Duration(0)
	if !st.startedAt.IsZero() && now.After(st.startedAt) {
		uptime = now.Sub(st.startedAt)
	}
	st.gen++ // 使该子进程稍后送回的退出事件被忽略
	st.child = nil
	st.pid = 0
	st.startedAt = time.Time{}

	if err := child.Kill(); err != nil && !errors.Is(err, os.ErrProcessDone) {
		m.log.Warn("终止 FFmpeg 子进程时返回错误（继续等待其被回收）",
			"event", "ffmpeg_kill_error",
			"room", st.name,
			"pid", pid,
			"reason", reason,
			"error", err.Error())
	}
	m.log.Info("已终止 FFmpeg 子进程",
		"event", "ffmpeg_killed",
		"room", st.name,
		"pid", pid,
		"reason", reason,
		"uptime", uptime.Round(time.Millisecond).String())
}

// shutdown 终止并回收全部子进程，然后清空状态。只在 Run 退出时调用一次。
func (m *Manager) shutdown(now time.Time) {
	// 先通知 Wait goroutine 不再投递退出事件，避免它们阻塞在已满的 exitCh 上导致无法回收。
	m.stopOnce.Do(func() { close(m.stopCh) })

	names := make([]string, 0, len(m.rooms))
	for name := range m.rooms {
		names = append(names, name)
	}
	sort.Strings(names)
	killed := 0
	for _, name := range names {
		st := m.rooms[name]
		if st.child != nil {
			m.killChild(st, "shutdown", now)
			killed++
		}
	}
	m.rooms = make(map[string]*roomState)

	// 等待所有 Wait goroutine 结束：每个子进程都已被 Kill 且 Wait 返回（进程已回收）。
	done := make(chan struct{})
	go func() {
		m.wg.Wait()
		close(done)
	}()
	reaped := true
	select {
	case <-done:
	case <-time.After(shutdownWait):
		reaped = false
		m.log.Error("等待 FFmpeg 子进程回收超时",
			"event", "shutdown_wait_timeout",
			"timeout", shutdownWait.String())
	}
	m.log.Info("边车已退出",
		"event", "sidecar_stopped",
		"killed_processes", killed,
		"processes_started", m.processesStarted,
		"failures_total", m.failuresTotal,
		"all_reaped", reaped)
}
