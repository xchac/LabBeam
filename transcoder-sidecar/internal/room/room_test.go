package room

import (
	"strings"
	"testing"
)

func TestParse(t *testing.T) {
	valid := []struct {
		path string
		id   string
	}{
		{"room_a", "a"},
		{"room_s2sidecar", "s2sidecar"},
		{"room_s2sidecar_b", "s2sidecar_b"},
		{"room_A-z_09", "A-z_09"},
		{"room_" + strings.Repeat("x", MaxIDLen), strings.Repeat("x", MaxIDLen)},
	}
	for _, tc := range valid {
		id, ok := Parse(tc.path)
		if !ok || id != tc.id {
			t.Errorf("Parse(%q) = (%q, %v)，期望 (%q, true)", tc.path, id, ok, tc.id)
		}
	}

	invalid := []string{
		"",
		"room_",
		"room_" + strings.Repeat("x", MaxIDLen+1),
		"webrtc_abc",      // 派生路径必须排除，避免自激
		"webrtc_room_abc", // 不能把派生路径误当源路径
		"room_abc/def",    // 带斜杠
		"room_abc?x=1",    // 带查询串
		"room_abc ",       // 带空格
		" room_abc",       // 带空格
		"Room_abc",        // 大小写敏感
		"room_bad.id",     // 点号不在白名单
		"room_bad:id",     // 冒号不在白名单
		"room_中文",         // 非 ASCII
		"room_*",          // 通配符
		"xroom_abc",       // 前缀不对
		"room_abc\n",      // 换行
		"room_abc;whoami", // shell 元字符
		"room_abc&calc",   // shell 元字符
		"room_abc$(id)",   // shell 元字符
		"rtsp://127.0.0.1/room_abc",
	}
	for _, path := range invalid {
		if id, ok := Parse(path); ok {
			t.Errorf("Parse(%q) = (%q, true)，期望被拒绝", path, id)
		}
	}
}

func TestPathAndURL(t *testing.T) {
	if got := SourcePath("abc"); got != "room_abc" {
		t.Errorf("SourcePath = %q", got)
	}
	if got := DerivedPath("abc"); got != "webrtc_abc" {
		t.Errorf("DerivedPath = %q", got)
	}
	if got := SourceURL("rtsp://127.0.0.1:8554", "abc"); got != "rtsp://127.0.0.1:8554/room_abc" {
		t.Errorf("SourceURL = %q", got)
	}
	if got := SourceURL("rtsp://127.0.0.1:8554/", "abc"); got != "rtsp://127.0.0.1:8554/room_abc" {
		t.Errorf("SourceURL 去掉重复斜杠失败: %q", got)
	}
	if got := DerivedURL("rtsps://mediamtx.example:8554/", "abc"); got != "rtsps://mediamtx.example:8554/webrtc_abc" {
		t.Errorf("DerivedURL = %q", got)
	}
}

func TestHasAudioTrack(t *testing.T) {
	cases := []struct {
		name   string
		tracks []string
		want   bool
	}{
		{"AAC via MPEG-4 Audio", []string{"H264", "MPEG-4 Audio"}, true},
		{"Opus", []string{"H264", "Opus"}, true},
		{"裸 AAC", []string{"H264", "AAC"}, true},
		{"G711", []string{"G711"}, true},
		{"小写 audio", []string{"h264", "mpeg-4 audio"}, true},
		{"带空格", []string{" MPEG-4 Audio "}, true},
		{"仅视频 H264", []string{"H264"}, false},
		{"仅视频 H265+VP9", []string{"H265", "VP9"}, false},
		{"空列表", nil, false},
		{"空字符串", []string{"", "  "}, false},
		{"未知轨道", []string{"H264", "SomeFutureCodec"}, false},
		{"AV1 不能被误判为 AAC", []string{"AV1"}, false},
		{"MPEG-4 Video 不是音频", []string{"MPEG-4 Video"}, false},
	}
	for _, tc := range cases {
		if got := HasAudioTrack(tc.tracks); got != tc.want {
			t.Errorf("%s: HasAudioTrack(%v) = %v，期望 %v", tc.name, tc.tracks, got, tc.want)
		}
	}
}
