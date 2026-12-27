package sidecar

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"log/slog"
	"os"
	"os/exec"
	"strings"
	"sync"
)

// ExecLauncher 是 Launcher 的生产实现：用 os/exec 直接启动 FFmpeg。
//
// 参数以数组形式传给 CreateProcess，不经过 cmd.exe / PowerShell / sh，
// 因此 URL 或路径中的任何字符都不会被解释成 shell 语法；房间路径在更早的
// 阶段已按白名单校验。子进程不继承 stdin（FFmpeg 参数也带 -nostdin），
// Windows 上不创建控制台窗口。
type ExecLauncher struct {
	bin string
	log *slog.Logger
}

// NewExecLauncher 创建启动器；bin 应是已解析的 FFmpeg 可执行文件路径。
func NewExecLauncher(bin string, logger *slog.Logger) *ExecLauncher {
	if logger == nil {
		logger = slog.Default()
	}
	return &ExecLauncher{bin: bin, log: logger}
}

// Start 启动 FFmpeg 并异步读取 stderr（逐行写入结构化日志，保留末尾几行作为失败原因）。
func (l *ExecLauncher) Start(spec StartSpec) (Child, error) {
	cmd := exec.Command(l.bin, spec.Args...)
	cmd.Stdin = nil
	cmd.Stdout = nil
	stderr, err := cmd.StderrPipe()
	if err != nil {
		return nil, fmt.Errorf("创建 FFmpeg stderr 管道失败: %w", err)
	}
	configureChildProcess(cmd)
	if err := cmd.Start(); err != nil {
		_ = stderr.Close()
		return nil, fmt.Errorf("启动 FFmpeg 失败（%s）: %w", l.bin, err)
	}
	child := &execChild{
		cmd:      cmd,
		pid:      cmd.Process.Pid,
		room:     spec.Room,
		log:      l.log,
		pumpDone: make(chan struct{}),
	}
	go child.pumpStderr(stderr)
	return child, nil
}

// execChild 是运行中的 FFmpeg 子进程。
type execChild struct {
	cmd      *exec.Cmd
	pid      int
	room     string
	log      *slog.Logger
	pumpDone chan struct{}

	mu   sync.Mutex
	tail []string // 最近几行非空 stderr
}

// PID 返回子进程号。
func (c *execChild) PID() int { return c.pid }

// pumpStderr 逐行读取子进程 stderr：每行写入日志，并保留最近几行用于退出原因。
// 使用 ReadString 而不是固定缓冲的 Scanner，避免超长日志行导致读取提前结束。
func (c *execChild) pumpStderr(r io.Reader) {
	defer close(c.pumpDone)
	reader := bufio.NewReaderSize(r, 64*1024)
	for {
		line, err := reader.ReadString('\n')
		if text := strings.TrimSpace(line); text != "" {
			c.record(text)
			c.log.Warn("FFmpeg 输出",
				"event", "ffmpeg_stderr",
				"room", c.room,
				"pid", c.pid,
				"line", truncateRunes(text, stderrTailLineLimit))
		}
		if err != nil {
			if !errors.Is(err, io.EOF) {
				c.log.Warn("读取 FFmpeg stderr 失败",
					"event", "ffmpeg_stderr_read_error",
					"room", c.room,
					"pid", c.pid,
					"error", err.Error())
			}
			return
		}
	}
}

// record 把一行 stderr 追加到末尾摘要中。
func (c *execChild) record(line string) {
	line = truncateRunes(line, stderrTailLineLimit)
	c.mu.Lock()
	defer c.mu.Unlock()
	c.tail = append(c.tail, line)
	if len(c.tail) > stderrTailLines {
		c.tail = c.tail[len(c.tail)-stderrTailLines:]
	}
}

// StderrTail 返回最近几行 stderr 的摘要（以 " | " 连接），无输出时返回空串。
func (c *execChild) StderrTail() string {
	c.mu.Lock()
	defer c.mu.Unlock()
	return strings.Join(c.tail, " | ")
}

// Wait 先等待 stderr 读取结束（进程退出/被终止后管道关闭），再调用 cmd.Wait 回收进程。
// 这样既不会截断失败原因，也不会在 Kill 后留下僵尸进程。
func (c *execChild) Wait() ExitResult {
	<-c.pumpDone
	err := c.cmd.Wait()
	if err == nil {
		return ExitResult{Code: 0}
	}
	var exitErr *exec.ExitError
	if errors.As(err, &exitErr) {
		return ExitResult{Code: exitErr.ExitCode()}
	}
	return ExitResult{Code: -1, Err: err.Error()}
}

// Kill 强制终止子进程；对已经退出的进程返回 nil 或可忽略的错误。
// Windows 没有可送达控制台子进程的 SIGTERM：FFmpeg 以 TerminateProcess 结束，
// 其 RTSP 连接随之断开，MediaMTX 会移除派生路径。等待回收统一由 Wait 完成。
func (c *execChild) Kill() error {
	if c.cmd.Process == nil {
		return nil
	}
	err := c.cmd.Process.Kill()
	if errors.Is(err, os.ErrProcessDone) {
		return nil
	}
	return err
}

// truncateRunes 按字符（而非字节）截断，避免截断中文或 UTF-8 序列。
func truncateRunes(s string, limit int) string {
	if limit <= 0 {
		return ""
	}
	runes := []rune(s)
	if len(runes) <= limit {
		return s
	}
	return string(runes[:limit]) + "…"
}
