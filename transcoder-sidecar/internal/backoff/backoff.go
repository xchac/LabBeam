// Package backoff 实现带上限的指数退避。
//
// 退避是确定性的（不引入随机抖动），便于单元测试和从日志复现重试节奏：
// 第 n 次连续失败后的等待 = min(Initial × Multiplier^(n-1), Max)。
package backoff

import (
	"fmt"
	"math"
	"time"
)

// Policy 是退避参数。零值不可直接使用，请通过 config 构造并 Validate。
type Policy struct {
	// Initial 是第一次失败后的等待时长。
	Initial time.Duration
	// Max 是等待时长上限。
	Max time.Duration
	// Multiplier 是每次失败后的等待倍数，必须 >= 1。
	Multiplier float64
}

// Validate 校验参数是否可用。
func (p Policy) Validate() error {
	switch {
	case p.Initial <= 0:
		return fmt.Errorf("初始退避必须大于 0（当前 %s）", p.Initial)
	case p.Max < p.Initial:
		return fmt.Errorf("最大退避（%s）不能小于初始退避（%s）", p.Max, p.Initial)
	case math.IsNaN(p.Multiplier) || math.IsInf(p.Multiplier, 0) || p.Multiplier < 1:
		return fmt.Errorf("退避倍数必须是 >= 1 的有限数（当前 %v）", p.Multiplier)
	}
	return nil
}

// Delay 返回第 attempt 次连续失败后的等待时长。
//
// attempt 从 1 开始计数（第 1 次失败 → Initial）；小于 1 时按 1 处理。
// 结果永不超过 Policy.Max，也不会因指数溢出而回绕。
func (p Policy) Delay(attempt int) time.Duration {
	if attempt < 1 {
		attempt = 1
	}
	if p.Max <= 0 || p.Initial <= 0 || p.Multiplier < 1 {
		// 未校验或非法参数：返回 0，由调用方决定如何处理，避免溢出与除零。
		return 0
	}
	delay := float64(p.Initial) * math.Pow(p.Multiplier, float64(attempt-1))
	if math.IsNaN(delay) || math.IsInf(delay, 0) || delay >= float64(p.Max) {
		return p.Max
	}
	if d := time.Duration(delay); d < p.Max {
		return d
	}
	return p.Max
}
