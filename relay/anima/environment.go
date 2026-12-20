package anima

import (
	"math"
	"time"
)



func bearing(s Sample) int {
	if len(s.Corr) != 9 || s.Data[0]&(mic|motor|busy) != mic || min(s.Data[2], s.Data[3]) < 4 || max(s.Data[2], s.Data[3]) >= 255 {
		return 0
	}
	c := s.Corr
	k := 0
	for i, v := range c {
		if v > c[k] {
			k = i
		}
	}
	if k == 0 || k == 8 || c[k] < 195 {
		return 0
	}
	for i, v := range c {
		if (i < k-1 || i > k+1) && c[k]-v < 12 {
			return 0
		}
	}
	curve := 2*c[k] - c[k-1] - c[k+1]
	if curve < 6 {
		return 0
	}
	delay := float64(k-4) + .5*float64(c[k+1]-c[k-1])/float64(curve)
	if math.Abs(delay) < .45 || math.Abs(delay) > 3.1 {
		return 0
	}
	return -int(math.Round(delay * 6))
}



type Interval struct {
	Age    int         `json:"start_seconds_ago"`
	Span   int         `json:"observed_seconds"`
	Screen int         `json:"screen_on_pct"`
	Motion *int        `json:"wrist_motion_pct,omitempty"`
	Steps  int         `json:"step_delta"`
	Touch  int         `json:"taps"`
	Stroke int         `json:"strokes"`
	Sound  *Acoustic   `json:"sound,omitempty"`
	Watch  *WatchState `json:"dial,omitempty"`
}
type Acoustic struct {
	Peak   int   `json:"max_level"`
	Bursts int   `json:"rises"`
	Gaps   []int `json:"recent_gap_ms,omitempty"`
	Left   int   `json:"mic1_led"`
	Right  int   `json:"mic2_led"`
}
type WatchState struct {
	Steps      int     `json:"steps_today"`
	Rest       int     `json:"minutes_since_movement_capped255"`
	Unread     int     `json:"unread_count"`
	Brightness int     `json:"screen_setting_pct"`
	Alert      bool    `json:"watch_alert_or_timer_ui"`
	Gravity    *[3]int `json:"last_accel_percent_g,omitempty"`
	Spin       *int    `json:"peak_rotation_dps,omitempty"`
}
type bucket struct {
	start, last               time.Time
	total, lit, moving, known int
	data                      Interval
}
type environment struct {
	buckets []bucket
	base    float64
	high    bool
	rise    time.Time
}

func (v *environment) sample(now time.Time, s Sample, delta int) {
	d := s.Data
	if len(v.buckets) == 0 || now.Sub(v.buckets[len(v.buckets)-1].start) >= 2*time.Minute {
		v.buckets = append(v.buckets, bucket{start: now})
		if len(v.buckets) > 6 {
			v.buckets = v.buckets[1:]
		}
	}
	b := &v.buckets[len(v.buckets)-1]
	b.last = now
	b.total++
	if d[0]&awake != 0 {
		b.lit++
	}
	if d[4] != 255 {
		b.known++
		if d[4] > 24 {
			b.moving++
		}
	}
	if delta < 10 {
		b.data.Steps += delta
	}
	if d[6] == 1 {
		b.data.Touch++
	}
	if d[6] == 2 {
		b.data.Stroke++
	}
	if x := s.Extra; len(x) == 10 {
		if b.data.Watch == nil {
			b.data.Watch = &WatchState{}
		}
		w := b.data.Watch
		w.Steps = d[5] + 256*x[4] + 65536*x[9]
		w.Rest, w.Unread, w.Brightness, w.Alert = x[5], x[6], x[7], x[8] != 0
		if d[4] != 255 {
			w.Gravity = &[3]int{(x[0] - 128) * 100 / 64, (x[1] - 128) * 100 / 64, (x[2] - 128) * 100 / 64}
		}
		if a := x[3] * 2; x[3] != 255 && (w.Spin == nil || *w.Spin < a) {
			w.Spin = &a
		}
	}
	if d[0]&(mic|busy|motor) != mic {
		v.high = false
		v.rise = time.Time{}
		return
	}
	if b.data.Sound == nil {
		b.data.Sound = &Acoustic{}
	}
	a := b.data.Sound
	level := max(d[2], d[3])
	a.Peak = max(a.Peak, level)
	if v.base == 0 {
		v.base = math.Max(2, float64(level))
	}
	high := float64(level) > math.Max(10, 3.6*v.base)
	if high && !v.high && now.Sub(v.rise) > 300*time.Millisecond {
		a.Bursts++
		if gap := now.Sub(v.rise); gap < 10*time.Second {
			a.Gaps = append(a.Gaps, int(gap.Milliseconds()))
			if len(a.Gaps) > 5 {
				a.Gaps = a.Gaps[1:]
			}
		}
		v.rise = now
		if dir := bearing(s); dir < 0 {
			a.Left++
		} else if dir > 0 {
			a.Right++
		}
	}
	v.high = high
	if !high {
		v.base += .08 * (float64(level) - v.base)
	}
}
func (v *environment) snapshot(now time.Time) []Interval {
	var out []Interval
	for _, b := range v.buckets {
		if now.Sub(b.last) > 12*time.Minute {
			continue
		}
		d := b.data
		d.Age = int(now.Sub(b.start).Seconds())
		d.Span = int(b.last.Sub(b.start).Seconds())
		d.Screen = b.lit * 100 / b.total
		if b.known > 0 {
			m := b.moving * 100 / b.known
			d.Motion = &m
		}
		if d.Sound != nil {
			a := *d.Sound
			a.Gaps = append([]int(nil), a.Gaps...)
			d.Sound = &a
		}
		if d.Watch != nil {
			w := *d.Watch
			d.Watch = &w
		}
		out = append(out, d)
	}
	return out
}




type stereoOnset struct {
	floor  [2]float64
	prev   [2]int
	primed bool
}

func (o *stereoOnset) update(s Sample) int {
	var jump [2]bool
	a, b := s.Data[2], s.Data[3]
	for i, v := range []int{a, b} {
		if !o.primed {
			o.floor[i] = math.Max(2, float64(v))
		}
		jump[i] = float64(v) > math.Max(10, o.floor[i]*3.6) && v > 2*o.prev[i]+3
		if !jump[i] {
			o.floor[i] += .08 * (float64(v) - o.floor[i])
		}
		o.prev[i] = v
	}
	o.primed = true
	if jump[0] == jump[1] || max(a, b) >= 255 {
		return 0
	}
	side := -1
	if jump[1] {
		side = 1
		a, b = b, a
	}
	if a <= b+3 || 4*a < 5*b {
		return 0
	}
	if lag := bearing(s); lag != 0 {
		if lag*side < 0 {
			return 0
		}
		return lag
	}
	return side * min(16, 6+(a-b)/6)
}
