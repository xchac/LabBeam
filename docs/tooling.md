# 桌面操作辅助与 Cua Driver 保留选项

> 记录时间：2026-12-27。与 LabBeam 运行链路无关；不引入项目依赖。

## 1. 当前（DSH + PowerShell 脚本）

- 我可以通过 `pwsh` 在本机执行命令、写脚本、启动/关闭应用。
- 已实测：用 `System.Drawing` 截屏（2560×1440）并用 `read_image` 读取；可以查看应用窗口（`PrintWindow`）并读取日志。
- 已具备 Win32 键鼠注入接口（`SetCursorPos` / `mouse_event` / `SendInput`）的调用条件，但**尚未对当前桌面做真实键鼠注入**；测试是否抢占焦点、是否受 UAC 限制时要格外小心。
- 阶段 1B 自测采用更低干扰的方式：①`--headless` 无窗口录制（不弹窗、不抢焦点）；②`--no-activate` 启动 GUI，再用 `PostMessage` 向指定窗口发送鼠标按下/抬起消息完成「开始录制/停止」，不移动真实光标、不调用 `SetForegroundWindow`；③`PrintWindow` 抓窗口图。用该方式实测了录制按钮、自动启动预览、停止录制后预览继续、关闭窗口与 FLV 解码。**录制中的窗口图包含你的桌面内容，验收后已删除；只保留停止状态截图。**
- 局限：每一步都走一次工具调用，慢；桌面必须解锁；无法操作用户账户控制（UAC）安全桌面/锁屏；不适合实时游戏或高精度连续操作。`PostMessage` 只适合能确定窗口内坐标的简单交互；真实鼠标手测仍要由用户完成（见 phase-1b 验收 §8）。
- 这足够完成“启动应用、点按钮、查看结果、截图验证”的验收，但**不把它作为用户入口**；入口是独立打包 exe / Qt Creator 工程 / 启动脚本。

## 2. 保留选项：Cua Driver / trycua/cua

- 用户选择：[Cua Driver / trycua/cua](https://github.com/trycua/cua) 作为后续可选的桌面操作方案。
- **当前决定：暂不安装、暂时不接入本会话的 MCP**；作为保留选项，后续需要时再接入。
- 选它的原因（供以后复核）：
  - 支持 Windows 10/11，可通过 MCP 或 CLI 让 agent 在后台驱动原生应用；
  - 开源（MIT），同时提供跨平台沙盒/驱动/基准工具；
  - 适合“需要系统化、可重复的桌面操作”时再引入；当前简单的启动/截图可用 PowerShell 完成。
- 接入前需要做的事（未来）：
  1. 安装 Cua Driver（官方文档给出的 Windows 安装方式），验证 CLI/MCP 能连接；
  2. 评估是否真的需要接入 DSH 的 MCP 客户端（`dsh-mcp-client`），以及工具暴露范围；
  3. 明确权限边界、停止方式、日志与安全策略，再开始使用；
  4. 先在小任务验证，不直接对主工作环境做不可逆操作。
- 参考：[Cua 官网说明](https://cua.ai/)、[Cua Driver Windows 说明](https://cua.ai/blog/inside-windows-computer-use)、[trycua/cua](https://github.com/trycua/cua)。
- 备选项目（当时调研，未采用）：Windows-MCP、Microsoft UFO、Agent-S、Self-Operating Computer、browser-use/Playwright MCP；UI-TARS-desktop、Bytebot 已归档，不建议新上手。

## 3. 安全边界

- 第三方桌面自动化/覆盖层可能与当前应用冲突：本机 GamePP 的 `GPP64.dll` 注入已经导致 LabBeamCapture 偶发 APPCRASH（见 [phase-1a.md](acceptance/phase-1a.md)）。
- 任何会移动真实鼠标/键盘、修改系统设置、结束用户进程的操作，都应先确认；测试时尽量用无害目标，并优先使用 `PrintWindow`/日志等非侵入方式。
- 将来接入 Cua Driver 或类似 MCP 时，默认只读/可撤销操作优先，敏感写操作需先征得同意。
