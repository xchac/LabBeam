// Package room 定义 LabBeam 房间路径的命名与白名单规则。
//
// 媒体链路只使用扁平路径：
//   - 原始路径 room_<id>：采集端 RTMP 推流进入 MediaMTX，HLS 回退读取，边车 RTSP 拉流；
//   - 派生路径 webrtc_<id>：边车发布 H.264(直通)+Opus，WHEP 读取。
//
// webrtc_ 前缀用于排除边车自己发布的路径，避免边车把派生路径再次当成源路径（自激）。
package room

import (
	"regexp"
	"strings"
)

const (
	// SourcePrefix 是原始房间路径前缀。
	SourcePrefix = "room_"
	// DerivedPrefix 是派生路径前缀。
	DerivedPrefix = "webrtc_"
	// MaxIDLen 是房间号最大长度。
	MaxIDLen = 32
)

var (
	// idPattern 是房间号白名单：只允许 ASCII 字母、数字、下划线和连字符。
	idPattern = regexp.MustCompile(`^[A-Za-z0-9_-]{1,32}$`)
	// sourcePattern 是源路径白名单：^room_[A-Za-z0-9_-]{1,32}$。
	sourcePattern = regexp.MustCompile(`^room_[A-Za-z0-9_-]{1,32}$`)
)

// ValidID 判断房间号是否满足白名单。
func ValidID(id string) bool {
	return idPattern.MatchString(id)
}

// Parse 从源路径名解析房间号。
// 只有完整的 room_<id> 路径才返回 true；webrtc_*、带斜杠、空格、点号或超长的名字一律拒绝。
func Parse(path string) (string, bool) {
	if !sourcePattern.MatchString(path) {
		return "", false
	}
	return strings.TrimPrefix(path, SourcePrefix), true
}

// SourcePath 返回原始路径名 room_<id>。
func SourcePath(id string) string {
	return SourcePrefix + id
}

// DerivedPath 返回派生路径名 webrtc_<id>。
func DerivedPath(id string) string {
	return DerivedPrefix + id
}

// SourceURL 返回 MediaMTX 上的 RTSP 拉流地址。
// id 必须先经过 Parse/ValidID 校验；这里不做 URL 转义，也不拼接任何来自 API 的任意字符串。
func SourceURL(rtspBase, id string) string {
	return strings.TrimRight(rtspBase, "/") + "/" + SourcePath(id)
}

// DerivedURL 返回 MediaMTX 上的 RTSP 发布地址。
func DerivedURL(rtspBase, id string) string {
	return strings.TrimRight(rtspBase, "/") + "/" + DerivedPath(id)
}

// audioCodecs 是 MediaMTX paths/list 的 tracks 字段中可能出现的音频编码名。
// 先按 “audio” 子串判断（例如 “MPEG-4 Audio”），再按去分隔符后的编码名前缀兜底
// （例如 “Opus”“AAC”“G711”）。
var audioCodecs = []string{
	"opus", "aac", "mp3", "mp2", "ac3", "eac3", "vorbis", "flac", "pcm",
	"g711", "g722", "g726", "g729", "speex", "amr", "mp4a",
}

var trackSeparators = strings.NewReplacer(" ", "", "-", "", "_", "", "/", "")

// HasAudioTrack 判断 MediaMTX 报告的 tracks 中是否有可识别的音频轨道。
// 无法识别或 tracks 为空时返回 false；调用方必须按“无音频”处理，不能假设音频存在。
func HasAudioTrack(tracks []string) bool {
	for _, track := range tracks {
		lower := strings.ToLower(strings.TrimSpace(track))
		if lower == "" {
			continue
		}
		if strings.Contains(lower, "audio") {
			return true
		}
		compact := trackSeparators.Replace(lower)
		for _, codec := range audioCodecs {
			if strings.HasPrefix(compact, codec) {
				return true
			}
		}
	}
	return false
}
