package backoff

import (
	"math"
	"testing"
	"time"
)

func TestDelay(t *testing.T) {
	p := Policy{Initial: 2 * time.Second, Max: 30 * time.Second, Multiplier: 2}
	want := []time.Duration{
		2 * time.Second,  // 第 1 次失败
		4 * time.Second,  // 第 2 次
		8 * time.Second,  // 第 3 次
		16 * time.Second, // 第 4 次
		30 * time.Second, // 第 5 次：16*2=32 被上限截断
		30 * time.Second, // 之后保持上限
		30 * time.Second,
	}
	for attempt := 1; attempt <= len(want); attempt++ {
		if got := p.Delay(attempt); got != want[attempt-1] {
			t.Errorf("Delay(%d) = %s，期望 %s", attempt, got, want[attempt-1])
		}
	}
}

func TestDelayEdgeCases(t *testing.T) {
	p := Policy{Initial: 2 * time.Second, Max: 30 * time.Second, Multiplier: 2}
	if got := p.Delay(0); got != 2*time.Second {
		t.Errorf("Delay(0) = %s，期望按第 1 次处理为 2s", got)
	}
	if got := p.Delay(-5); got != 2*time.Second {
		t.Errorf("Delay(-5) = %s，期望按第 1 次处理为 2s", got)
	}
	// 极大的 attempt 不能让指数溢出回绕，必须返回上限。
	if got := p.Delay(math.MaxInt32); got != 30*time.Second {
		t.Errorf("Delay(MaxInt32) = %s，期望上限 30s", got)
	}

	// 倍数 1 表示固定间隔（只要不超过上限）。
	fixed := Policy{Initial: 3 * time.Second, Max: 10 * time.Second, Multiplier: 1}
	for attempt := 1; attempt <= 5; attempt++ {
		if got := fixed.Delay(attempt); got != 3*time.Second {
			t.Errorf("固定间隔 Delay(%d) = %s，期望 3s", attempt, got)
		}
	}

	// 1.5 倍：1s → 1.5s → 2.25s → 3.375s → 上限 4s。
	frac := Policy{Initial: time.Second, Max: 4 * time.Second, Multiplier: 1.5}
	wants := []time.Duration{time.Second, 1500 * time.Millisecond, 2250 * time.Millisecond, 3375 * time.Millisecond, 4 * time.Second}
	for i, w := range wants {
		if got := frac.Delay(i + 1); got != w {
			t.Errorf("1.5 倍 Delay(%d) = %s，期望 %s", i+1, got, w)
		}
	}
}

func TestZeroValuePolicyDoesNotPanic(t *testing.T) {
	var p Policy
	if got := p.Delay(3); got != 0 {
		t.Errorf("零值 Policy.Delay = %s，期望 0（未校验参数不产生退避）", got)
	}
	err := p.Validate()
	if err == nil {
		t.Fatal("零值 Policy.Validate 应返回错误")
	}
}

func TestValidate(t *testing.T) {
	valid := []Policy{
		{Initial: time.Second, Max: time.Second, Multiplier: 1},
		{Initial: 2 * time.Second, Max: 30 * time.Second, Multiplier: 2},
		{Initial: 500 * time.Millisecond, Max: 5 * time.Minute, Multiplier: 1.5},
	}
	for _, p := range valid {
		if err := p.Validate(); err != nil {
			t.Errorf("Validate(%+v) 意外失败: %v", p, err)
		}
	}
	invalid := []Policy{
		{Initial: 0, Max: time.Second, Multiplier: 2},
		{Initial: -time.Second, Max: time.Second, Multiplier: 2},
		{Initial: 5 * time.Second, Max: time.Second, Multiplier: 2},
		{Initial: time.Second, Max: time.Second, Multiplier: 0.5},
		{Initial: time.Second, Max: time.Second, Multiplier: math.NaN()},
		{Initial: time.Second, Max: time.Second, Multiplier: math.Inf(1)},
	}
	for _, p := range invalid {
		if err := p.Validate(); err == nil {
			t.Errorf("Validate(%+v) 应返回错误", p)
		}
	}
}
