//go:build !windows

package sidecar

import "os/exec"

// configureChildProcess 在非 Windows 平台不做额外设置。
// 边车当前交付目标为 Windows amd64；保留空实现是为了让 go test 等工具在其他平台也能编译。
func configureChildProcess(cmd *exec.Cmd) {}
