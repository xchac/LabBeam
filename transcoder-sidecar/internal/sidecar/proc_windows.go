//go:build windows

package sidecar

import (
	"os/exec"
	"syscall"
)

// createNoWindow 对应 Win32 CREATE_NO_WINDOW：子进程不创建控制台窗口。
// 边车可能作为服务或无窗口进程运行；FFmpeg 只通过管道写 stderr，不需要控制台。
const createNoWindow = 0x08000000

// configureChildProcess 设置 Windows 专用的子进程创建属性。
func configureChildProcess(cmd *exec.Cmd) {
	cmd.SysProcAttr = &syscall.SysProcAttr{
		HideWindow:    true,
		CreationFlags: createNoWindow,
	}
}
