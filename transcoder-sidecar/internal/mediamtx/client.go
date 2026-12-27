// Package mediamtx 提供 MediaMTX v3 API 的最小只读客户端。
//
// 边车只调用 GET /v3/paths/list（按需分页），不修改 MediaMTX 的任何配置或路径。
package mediamtx

import (
	"context"
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"strconv"
	"strings"
	"time"
)

const (
	// pathsListPath 是 MediaMTX v3 API 的路径列表端点。
	pathsListPath = "/v3/paths/list"
	// defaultPageSize 是每页请求的条数；服务端可能限制更小，分页以响应的 pageCount 为准。
	defaultPageSize = 500
	// maxPages 是分页保护上限，防止异常响应导致无限循环。
	maxPages = 100
	// maxResponseBytes 是单页响应体上限。
	maxResponseBytes = 4 << 20
	// maxErrorSnippetBytes 是错误信息里响应体的最大长度。
	maxErrorSnippetBytes = 240
)

// Path 是 /v3/paths/list 返回的一条路径状态（只保留边车需要的字段）。
//
// MediaMTX v1.23.0 实际还会返回 available/online/tracks2/source/readers 等字段；
// Go 的 json 解码会忽略它们。边车只信任 name / ready / tracks。
type Path struct {
	// Name 是路径名，例如 room_s2sidecar 或 webrtc_s2sidecar。
	Name string `json:"name"`
	// Ready 表示路径是否已经就绪可读。
	Ready bool `json:"ready"`
	// Tracks 是轨道编码名列表，例如 ["H264", "MPEG-4 Audio"]。
	Tracks []string `json:"tracks"`
}

// Response 是 /v3/paths/list 的单页响应。
type Response struct {
	ItemCount int    `json:"itemCount"`
	PageCount int    `json:"pageCount"`
	Items     []Path `json:"items"`
}

// Client 是 MediaMTX API 客户端。
type Client struct {
	baseURL  string
	http     *http.Client
	pageSize int
}

// NewClient 创建客户端。baseURL 应形如 http://127.0.0.1:9997（不带 /v3）；
// timeout 覆盖单次 HTTP 请求（每一页）。
func NewClient(baseURL string, timeout time.Duration) *Client {
	return &Client{
		baseURL:  strings.TrimRight(baseURL, "/"),
		http:     &http.Client{Timeout: timeout},
		pageSize: defaultPageSize,
	}
}

// List 返回 MediaMTX 当前所有路径（包括 ready=false 的路径）。
// 一页装不下时会继续请求后续页，直到取完 pageCount 或遇到空页。
func (c *Client) List(ctx context.Context) ([]Path, error) {
	all := make([]Path, 0, 16)
	for page := 0; ; page++ {
		if page >= maxPages {
			return nil, fmt.Errorf("paths/list 分页超过 %d 页，已中止（避免无限循环）", maxPages)
		}
		resp, err := c.listPage(ctx, page)
		if err != nil {
			return nil, err
		}
		all = append(all, resp.Items...)
		// 已取完所有页，或服务端返回空页（即使 pageCount 声称还有更多）时停止。
		if page+1 >= resp.PageCount || len(resp.Items) == 0 {
			break
		}
	}
	return all, nil
}

// listPage 请求一页路径列表。
func (c *Client) listPage(ctx context.Context, page int) (*Response, error) {
	endpoint := c.baseURL + pathsListPath + "?page=" + strconv.Itoa(page) + "&itemsPerPage=" + strconv.Itoa(c.pageSize)
	req, err := http.NewRequestWithContext(ctx, http.MethodGet, endpoint, nil)
	if err != nil {
		return nil, fmt.Errorf("构造 MediaMTX API 请求失败: %w", err)
	}
	req.Header.Set("Accept", "application/json")
	req.Header.Set("User-Agent", "labbeam-sidecar")

	resp, err := c.http.Do(req)
	if err != nil {
		return nil, fmt.Errorf("请求 MediaMTX API 失败: %w", err)
	}
	defer resp.Body.Close()

	body, err := io.ReadAll(io.LimitReader(resp.Body, maxResponseBytes))
	if err != nil {
		return nil, fmt.Errorf("读取 MediaMTX API 响应失败: %w", err)
	}
	if resp.StatusCode != http.StatusOK {
		return nil, fmt.Errorf("MediaMTX API 返回 %s: %s", resp.Status, snippet(body))
	}
	var out Response
	if err := json.Unmarshal(body, &out); err != nil {
		return nil, fmt.Errorf("解析 MediaMTX API 响应失败: %w", err)
	}
	return &out, nil
}

// snippet 把响应体压成单行短文本，便于放进错误日志。
func snippet(body []byte) string {
	text := strings.Join(strings.Fields(string(body)), " ")
	if len(text) > maxErrorSnippetBytes {
		text = text[:maxErrorSnippetBytes] + "…"
	}
	if text == "" {
		return "(空响应体)"
	}
	return text
}
