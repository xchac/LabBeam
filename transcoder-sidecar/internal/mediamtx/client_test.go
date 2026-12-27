package mediamtx

import (
	"context"
	"encoding/json"
	"fmt"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync/atomic"
	"testing"
	"time"
)

func TestListSinglePage(t *testing.T) {
	var requests atomic.Int32
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		requests.Add(1)
		if r.Method != http.MethodGet {
			t.Errorf("方法 = %s，期望 GET", r.Method)
		}
		if r.URL.Path != "/v3/paths/list" {
			t.Errorf("路径 = %s，期望 /v3/paths/list", r.URL.Path)
		}
		if got := r.URL.Query().Get("page"); got != "0" {
			t.Errorf("page = %q，期望 0", got)
		}
		if got := r.URL.Query().Get("itemsPerPage"); got == "" {
			t.Error("缺少 itemsPerPage 参数")
		}
		w.Header().Set("Content-Type", "application/json")
		// 同时包含真实 API 的额外字段（tracks2 / available / online 等），确认解码会忽略未知字段。
		fmt.Fprint(w, `{
			"itemCount": 2,
			"pageCount": 1,
			"items": [
				{"name":"room_s2sidecar","confName":"all_others","available":true,"online":true,"ready":true,
				 "tracks":["H264","MPEG-4 Audio"],
				 "tracks2":[{"codec":"H264"},{"codec":"MPEG-4 Audio"}],
				 "source":{"type":"rtmpConn","id":"abc"},"readers":[]},
				{"name":"webrtc_s2sidecar","ready":false,"tracks":["H264","Opus"]}
			]
		}`)
	}))
	defer srv.Close()

	client := NewClient(srv.URL+"/", 2*time.Second)
	paths, err := client.List(context.Background())
	if err != nil {
		t.Fatalf("List 失败: %v", err)
	}
	if len(paths) != 2 {
		t.Fatalf("len(paths) = %d，期望 2", len(paths))
	}
	if paths[0].Name != "room_s2sidecar" || !paths[0].Ready || len(paths[0].Tracks) != 2 || paths[0].Tracks[1] != "MPEG-4 Audio" {
		t.Errorf("第一项解析错误: %+v", paths[0])
	}
	if paths[1].Name != "webrtc_s2sidecar" || paths[1].Ready || paths[1].Tracks[1] != "Opus" {
		t.Errorf("第二项解析错误: %+v", paths[1])
	}
	if requests.Load() != 1 {
		t.Errorf("请求次数 = %d，期望 1", requests.Load())
	}
}

func TestListPagination(t *testing.T) {
	var pages []string
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		page := r.URL.Query().Get("page")
		pages = append(pages, page)
		w.Header().Set("Content-Type", "application/json")
		switch page {
		case "0":
			fmt.Fprint(w, `{"itemCount":3,"pageCount":2,"items":[{"name":"room_a","ready":true,"tracks":["H264","MPEG-4 Audio"]},{"name":"room_b","ready":true,"tracks":["H264"]}]}`)
		case "1":
			fmt.Fprint(w, `{"itemCount":3,"pageCount":2,"items":[{"name":"room_c","ready":true,"tracks":["H264","Opus"]}]}`)
		default:
			t.Errorf("出现了意外的 page 请求: %q", page)
			http.Error(w, "unexpected", http.StatusBadRequest)
		}
	}))
	defer srv.Close()

	client := NewClient(srv.URL, 2*time.Second)
	paths, err := client.List(context.Background())
	if err != nil {
		t.Fatalf("List 失败: %v", err)
	}
	if len(paths) != 3 {
		t.Fatalf("len(paths) = %d，期望 3", len(paths))
	}
	if len(pages) != 2 || pages[0] != "0" || pages[1] != "1" {
		t.Errorf("分页请求序列 = %v，期望 [0 1]", pages)
	}
	if paths[2].Name != "room_c" {
		t.Errorf("第三项 = %+v", paths[2])
	}
}

func TestListStopsOnEmptyPage(t *testing.T) {
	var requests atomic.Int32
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		requests.Add(1)
		w.Header().Set("Content-Type", "application/json")
		// pageCount 声称还有更多页，但第二页为空：客户端应停止，避免无限循环。
		if r.URL.Query().Get("page") == "0" {
			fmt.Fprint(w, `{"itemCount":12,"pageCount":12,"items":[{"name":"room_a","ready":true,"tracks":[]}]}`)
			return
		}
		fmt.Fprint(w, `{"itemCount":12,"pageCount":12,"items":[]}`)
	}))
	defer srv.Close()

	client := NewClient(srv.URL, 2*time.Second)
	paths, err := client.List(context.Background())
	if err != nil {
		t.Fatalf("List 失败: %v", err)
	}
	if len(paths) != 1 {
		t.Errorf("len(paths) = %d，期望 1", len(paths))
	}
	if requests.Load() != 2 {
		t.Errorf("请求次数 = %d，期望 2（空页后停止）", requests.Load())
	}
}

func TestListHTTPError(t *testing.T) {
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		http.Error(w, `{"error":"authentication required"}`, http.StatusUnauthorized)
	}))
	defer srv.Close()

	client := NewClient(srv.URL, 2*time.Second)
	_, err := client.List(context.Background())
	if err == nil {
		t.Fatal("期望 401 返回错误")
	}
	for _, want := range []string{"401", "authentication required"} {
		if !strings.Contains(err.Error(), want) {
			t.Errorf("错误信息应包含 %q，实际: %v", want, err)
		}
	}
}

func TestListMalformedJSON(t *testing.T) {
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		fmt.Fprint(w, `{"items": [`)
	}))
	defer srv.Close()

	client := NewClient(srv.URL, 2*time.Second)
	if _, err := client.List(context.Background()); err == nil {
		t.Fatal("期望 JSON 解析失败")
	}
}

func TestListContextCanceled(t *testing.T) {
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		<-r.Context().Done()
	}))
	defer srv.Close()

	client := NewClient(srv.URL, 5*time.Second)
	ctx, cancel := context.WithTimeout(context.Background(), 50*time.Millisecond)
	defer cancel()
	start := time.Now()
	if _, err := client.List(ctx); err == nil {
		t.Fatal("期望 ctx 超时返回错误")
	}
	if elapsed := time.Since(start); elapsed > 2*time.Second {
		t.Errorf("ctx 取消后应立即返回，实际耗时 %s", elapsed)
	}
}

func TestListClientTimeout(t *testing.T) {
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		select {
		case <-r.Context().Done():
		case <-time.After(2 * time.Second):
		}
	}))
	defer srv.Close()

	client := NewClient(srv.URL, 50*time.Millisecond)
	start := time.Now()
	if _, err := client.List(context.Background()); err == nil {
		t.Fatal("期望客户端超时返回错误")
	}
	if elapsed := time.Since(start); elapsed > 1500*time.Millisecond {
		t.Errorf("客户端超时未生效，耗时 %s", elapsed)
	}
}

func TestListZeroValues(t *testing.T) {
	// 空列表与缺省字段：不 panic，ready 默认为 false，tracks 为 nil。
	payload, _ := json.Marshal(map[string]any{"itemCount": 0, "pageCount": 0, "items": []any{}})
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		_, _ = w.Write(payload)
	}))
	defer srv.Close()

	client := NewClient(srv.URL, 2*time.Second)
	paths, err := client.List(context.Background())
	if err != nil {
		t.Fatalf("List 失败: %v", err)
	}
	if len(paths) != 0 {
		t.Errorf("len(paths) = %d，期望 0", len(paths))
	}
}

func TestSnippet(t *testing.T) {
	if got := snippet([]byte("  a\n\tb  ")); got != "a b" {
		t.Errorf("snippet = %q", got)
	}
	if got := snippet(nil); got == "" {
		t.Error("空响应体应返回可读占位")
	}
	long := strings.Repeat("x", maxErrorSnippetBytes+50)
	if got := snippet([]byte(long)); len([]rune(got)) > maxErrorSnippetBytes+1 {
		t.Errorf("snippet 未截断: 长度 %d", len([]rune(got)))
	}
}
