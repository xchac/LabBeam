package ffmpeg

import (
	"reflect"
	"strings"
	"testing"
)

func TestBuildArgs(t *testing.T) {
	in := "rtsp://127.0.0.1:8554/room_s2sidecar"
	out := "rtsp://127.0.0.1:8554/webrtc_s2sidecar"
	got := BuildArgs(in, out, "96k")
	want := []string{
		"-nostdin", "-hide_banner", "-loglevel", "warning",
		"-rtsp_transport", "tcp", "-i", in,
		"-map", "0:v:0", "-map", "0:a:0?",
		"-c:v", "copy",
		"-c:a", "libopus", "-ar", "48000", "-ac", "2", "-b:a", "96k", "-application", "lowdelay",
		"-f", "rtsp", "-rtsp_transport", "tcp", out,
	}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("BuildArgs 参数不符合架构计划命令:\n got = %q\nwant = %q", got, want)
	}
}

func TestBuildArgsKeepsVideoCopyAndOnlyAudioTranscodes(t *testing.T) {
	args := BuildArgs("rtsp://h/room_a", "rtsp://h/webrtc_a", "64k")
	joined := strings.Join(args, " ")

	// 视频必须是 copy，不能出现任何视频编码器。
	mustContain := []string{
		"-c:v copy",
		"-map 0:v:0",
		"-map 0:a:0?",
		"-c:a libopus",
		"-ar 48000",
		"-ac 2",
		"-b:a 64k",
		"-application lowdelay",
		"-f rtsp",
		"-rtsp_transport tcp -i rtsp://h/room_a",
		"-rtsp_transport tcp rtsp://h/webrtc_a",
	}
	for _, s := range mustContain {
		if !strings.Contains(joined, s) {
			t.Errorf("参数缺少 %q：%s", s, joined)
		}
	}
	forbidden := []string{"libx264", "libx265", "-c:v lib", "-re", "-filter", "h264_", "aac_"}
	for _, s := range forbidden {
		if strings.Contains(joined, s) {
			t.Errorf("参数不应包含 %q：%s", s, joined)
		}
	}
}

func TestBuildArgsBitrateOnlyAffectsBitrate(t *testing.T) {
	a := BuildArgs("rtsp://h/room_a", "rtsp://h/webrtc_a", "96k")
	b := BuildArgs("rtsp://h/room_a", "rtsp://h/webrtc_a", "128k")
	if len(a) != len(b) {
		t.Fatalf("参数长度不应随码率变化: %d vs %d", len(a), len(b))
	}
	diff := 0
	for i := range a {
		if a[i] != b[i] {
			diff++
			if a[i] != "96k" || b[i] != "128k" {
				t.Errorf("意外差异位置 %d: %q vs %q", i, a[i], b[i])
			}
		}
	}
	if diff != 1 {
		t.Errorf("码率变化应只影响一个参数，实际差异 %d 处", diff)
	}
}

func TestBuildArgsTreatsURLsAsSingleArguments(t *testing.T) {
	// 即使 URL 带 shell 元字符，也只是数组里的一个元素，不会被拆成多个参数或交给 shell。
	in := "rtsp://127.0.0.1:8554/room_a;calc.exe"
	out := "rtsp://127.0.0.1:8554/webrtc_a&whoami"
	args := BuildArgs(in, out, "96k")
	if count(args, in) != 1 || count(args, out) != 1 {
		t.Fatalf("URL 应各作为一个完整参数出现一次: %q", args)
	}
	for _, a := range args {
		if strings.ContainsAny(a, " \t\n|&;<>") && a != in && a != out {
			t.Errorf("出现疑似拼接后的参数: %q", a)
		}
	}
}

func count(items []string, target string) int {
	n := 0
	for _, item := range items {
		if item == target {
			n++
		}
	}
	return n
}
