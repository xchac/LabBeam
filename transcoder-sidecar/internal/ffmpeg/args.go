// Package ffmpeg 构造边车使用的 FFmpeg 命令行参数。
//
// 参数始终以 []string 返回并直接传给 exec.Command，不经过 cmd.exe / sh，
// 从结构上避免 shell 拼接与路径注入；房间路径在进入本包前已按 room 白名单校验。
package ffmpeg

// 固定音频转码参数：AAC → Opus，48 kHz、立体声、lowdelay。
// 视频只做 -c:v copy，不重编码。
const (
	OpusSampleRate  = "48000"
	OpusChannels    = "2"
	OpusApplication = "lowdelay"
	LogLevel        = "warning"
)

// BuildArgs 返回从 inputURL 拉流并发布到 outputURL 的 FFmpeg 参数（不含可执行文件本身）。
//
// 对应 docs/architecture.md §8 的“计划命令”：
//
//	-nostdin -hide_banner -loglevel warning
//	-rtsp_transport tcp -i <input>
//	-map 0:v:0 -map 0:a:0?
//	-c:v copy -c:a libopus -ar 48000 -ac 2 -b:a <opusBitrate> -application lowdelay
//	-f rtsp -rtsp_transport tcp <output>
//
// 输入与输出都使用 RTSP over TCP；音频 map 带 "?"，但边车只会在 MediaMTX API
// 确认源路径有音频轨道后才启动进程（见 internal/sidecar），因此不会用无音频源
// 去“补”出视频-only 的 webrtc_ 路径。
func BuildArgs(inputURL, outputURL, opusBitrate string) []string {
	return []string{
		"-nostdin",
		"-hide_banner",
		"-loglevel", LogLevel,
		"-rtsp_transport", "tcp",
		"-i", inputURL,
		"-map", "0:v:0",
		"-map", "0:a:0?",
		"-c:v", "copy",
		"-c:a", "libopus",
		"-ar", OpusSampleRate,
		"-ac", OpusChannels,
		"-b:a", opusBitrate,
		"-application", OpusApplication,
		"-f", "rtsp",
		"-rtsp_transport", "tcp",
		outputURL,
	}
}
