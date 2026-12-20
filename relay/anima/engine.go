package anima

import (
	"context"
	"encoding/json"
	"log"
	"math"
	"os"
	"sync"
	"time"
)

const (
	awake = 1 << iota
	busy
	charging
	mic
	motor
	contact
)

type Sample struct {
	Extra     []int  `json:"x,omitempty"`
	Corr      []int  `json:"c,omitempty"`
	T         uint32 `json:"t"`
	Data      []int  `json:"d"`
	Quiet     bool   `json:"q"`  
	Available bool   `json:"ok"` 
	Memory    bool   `json:"mem"`
}

func (s Sample) valid() bool {
	if len(s.Data) != 7 || s.T == 0 {
		return false
	}
	if len(s.Extra) != 0 && (len(s.Extra) != 10 || s.Extra[7] > 100 || s.Extra[8] > 3) {
		return false
	}
	if len(s.Corr) != 0 && (len(s.Corr) != 9 || s.Data[0]&mic == 0) {
		return false
	}
	for _, field := range [][]int{s.Extra, s.Corr} {
		for _, n := range field {
			if n < 0 || n > 255 {
				return false
			}
		}
	}
	for i, v := range s.Data {
		if v < 0 || v > [7]int{63, 100, 255, 255, 255, 255, 5}[i] {
			return false
		}
	}
	return true
}

type Pose [4]int 
type Action struct {
	Sound  bool   `json:"sound,omitempty"`
	Buzz   bool   `json:"buzz,omitempty"`
	Round  int    `json:"n"`
	Type   string `json:"type"`
	T      uint32 `json:"t"`
	P      []Pose `json:"p,omitempty"`
	Text   string `json:"caption,omitempty"`
	Active bool   `json:"active,omitempty"`
}
type Peer struct {
	Send     func(Action)
	Remember func(string, Turn)
}
type memory struct {
	Mode               int
	Until              time.Time
	Version            int
	Delivered          int
	Weights            Weights
	Date               string
	Calls, Failures    int
	Last, BreakUntil   time.Time
	Category, Rejected map[string]time.Time
	Response           string
}
type episode struct {
	kind           string
	since, expires time.Time
}
type window struct {
	channels                                             stereoOnset
	firstLevel                                           int
	contrast                                             string
	samples                                              [300]point
	index                                                int
	baseline                                             float64
	quiet, beats, taps, warmth                           int
	soundAt, tapAt, strokeAt, stepAt, touchedAt, armedAt time.Time
	step                                                 int
	gap                                                  time.Duration
}
type point struct {
	at     time.Time
	motion float64
	level  int
}
type observation struct {
	id         uint32
	invitation string
	context    Scene
	scene      string
	at         time.Time
	score      scores
	ack        bool
}
type Engine struct {
	subs                       map[*Peer]chan Status
	gate                       recurrent
	notes                      notebook
	explorer                   Explorer
	thread                     *dialogue
	mu                         sync.Mutex
	owner                      *Peer
	last                       time.Time
	latest                     Sample
	w                          window
	pending                    episode
	ready                      int
	first, nextIdle, learnedAt time.Time
	learned                    time.Duration
	confidence                 int
	generation                 uint64
	cancel                     context.CancelFunc
	target                     observation
	book                       memory
	path                       string
	model                      Director
	topics                     func() ([]string, []string)
}

var zone = time.FixedZone("CST", 8*3600)

func New(path string, model Director, topics func() ([]string, []string)) *Engine {
	e := &Engine{path: path, model: model, topics: topics}
	e.book = memory{Version: 1, Weights: prior(), Category: map[string]time.Time{}, Rejected: map[string]time.Time{}}
	if path != "" {
		if b, err := os.ReadFile(path); err == nil {
			var m memory
			if json.Unmarshal(b, &m) == nil && m.Category != nil && m.Rejected != nil {
				if m.Version == 0 {
					
					bias := m.Weights[1][0]
					m.Weights = prior()
					m.Weights[1][0] = bias
					m.Version = 1
				}
				e.book = m
			}
		}
	}
	return e
}
func (e *Engine) save() bool {
	if e.path == "" {
		return true
	}
	b, err := json.Marshal(e.book)
	return err == nil && os.WriteFile(e.path+".new", b, 0600) == nil && os.Rename(e.path+".new", e.path) == nil
}
func (e *Engine) stop() {
	if e.cancel != nil {
		e.cancel()
		e.cancel = nil
	}
	e.generation++
	e.ready = 0
	e.pending = episode{}
}
func (e *Engine) Close(p *Peer) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if e.owner == p {
		e.stop()
		e.clearThread()
		e.forget()
		e.gate = recurrent{}
		e.owner = nil
		e.w = window{}
		e.latest = Sample{}
		e.target = observation{}
		e.learned = 0
		e.confidence = 0
		e.nextIdle = time.Time{}
	}
}
func (e *Engine) Interrupt() {
	e.mu.Lock()
	defer e.mu.Unlock()
	e.stop()
	e.clearThread()
	e.target = observation{}
	e.pause()
	e.notes.offer = nil
	e.w.beats = 0
	e.w.touchedAt = time.Now()
}
func (e *Engine) offer(now time.Time, kind string, ttl time.Duration) {
	e.stop()
	if now.Before(e.book.Rejected[kind]) {
		return
	}
	e.pending = episode{kind, now, now.Add(ttl)}
}
func (e *Engine) allow(now time.Time) bool {
	s := e.latest
	if (e.subs[e.owner] != nil && e.status(now).Mode != Free) || !s.valid() || !s.Available || s.Quiet || now.Sub(e.last) > 1300*time.Millisecond {
		return false
	}
	d := s.Data
	hour := now.In(zone).Hour()
	return hour >= 7 && hour < 23 && d[0]&(awake|busy|charging|motor|contact) == awake && d[1] >= 20 &&
		d[4] < 32 && now.Sub(e.w.stepAt) > 15*time.Second && now.Sub(e.w.touchedAt) > 2*time.Second
}
func (e *Engine) gesture(poses ...Pose) {
	e.owner.Send(Action{Type: "aw_act", T: e.latest.T, P: poses})
}
func (e *Engine) tap(now time.Time, event int) {
	w := &e.w
	e.stop()
	w.beats = 0
	w.touchedAt = now
	if now.Sub(w.strokeAt) > 90*time.Second {
		w.warmth = 0
	}
	if event == 2 {
		w.warmth++
		w.strokeAt = now
		w.taps = 0
		face := 1
		if w.warmth >= 2 {
			face = 10
		}
		e.gesture(Pose{24, 430, 0, 3}, Pose{face, 980, 0, -4})
		return
	}
	if now.Sub(w.tapAt) > 1200*time.Millisecond {
		w.taps = 0
	}
	w.taps++
	w.tapAt = now
	if w.taps == 1 {
		face := 22
		if w.warmth > 0 {
			face = 1
		}
		e.gesture(Pose{14, 440, 0, -5}, Pose{face, 710, 0, 4})
	} else if w.taps == 2 {
		e.gesture(Pose{27, 420, -16, -4}, Pose{11, 690, 0, 0})
	}
}
func (e *Engine) hear(now time.Time, level int) bool {
	w := &e.w
	direction := w.channels.update(e.latest)
	if w.baseline == 0 {
		w.baseline = math.Max(2, float64(level))
		return false
	}
	high := float64(level) > math.Max(10, w.baseline*3.6)
	if !high {
		w.baseline += .08 * (float64(level) - w.baseline)
		w.quiet++
		return false
	}
	ready := w.quiet > 0
	w.quiet = 0
	w.baseline += .012 * (float64(level) - w.baseline)
	gap := now.Sub(w.soundAt)
	if !ready || gap < 300*time.Millisecond || now.Sub(w.touchedAt) < 450*time.Millisecond {
		return false
	}
	if now.Before(e.book.Rejected["repeated_sound"]) || now.Before(e.book.Rejected["matched_rhythm"]) || now.Sub(w.stepAt) < 4*time.Second {
		return true
	}
	if gap > 4*time.Second {
		w.beats = 0
	}
	w.beats++
	w.soundAt = now
	if now.Sub(e.learnedAt) > 10*time.Minute {
		e.confidence = 0
	}
	react := func(poses ...Pose) {
		for i := range poses {
			if direction == 0 {
				poses[i][2] = 0
				poses[i][3] = 0
			}
		}
		if direction != 0 && w.beats > 1 {
			poses[0][2] = direction
		}
		e.owner.Send(Action{Type: "aw_act", T: e.latest.T, P: poses, Sound: true})
	}
	switch w.beats {
	case 1:
		dir := direction
		w.firstLevel = level
		w.contrast = ""
		e.stop()
		
		
		if now.Sub(w.strokeAt) < 15*time.Second {
			react(Pose{14, 460, dir, -6}, Pose{27, 590, 0, 1})
		} else if e.confidence > 1 || float64(level) < w.baseline*7 || gap < 20*time.Second {
			react(Pose{17, 580, dir, -7}, Pose{14, 570, 0, 0})
		} else {
			react(Pose{4, 240, 0, -5}, Pose{17, 650, dir, -9}, Pose{14, 480, dir / 2, 0})
		}
	case 2:
		if level*2 < w.firstLevel {
			w.contrast = "softer"
		} else if level > w.firstLevel*2 {
			w.contrast = "louder"
		}
		w.gap = gap
		e.offer(now, "repeated_sound", 12*time.Second)
		wait := max(400, min(1400, int(gap.Milliseconds())))
		if gap > 1700*time.Millisecond {
			react(Pose{17, 550, 0, -7}, Pose{14, 550, 0, 0})
		} else if e.confidence >= 2 && (gap-e.learned).Abs() < 180*time.Millisecond {
			react(Pose{14, wait - 240, 0, -8}, Pose{27, 410, 0, -3}, Pose{8, 390, 0, 1})
		} else {
			react(Pose{14, wait + 150, 0, -10}, Pose{8, 430, 0, 0})
		}
	case 3:
		if (gap-w.gap).Abs() <= 230*time.Millisecond && gap <= 1500*time.Millisecond && w.gap <= 1500*time.Millisecond {
			target := (gap + w.gap) / 2
			if e.confidence == 0 || (target-e.learned).Abs() > 180*time.Millisecond {
				e.learned = target
				e.confidence = 1
			} else {
				e.learned = (3*e.learned + target) / 4
				e.confidence = min(5, e.confidence+1)
			}
			e.learnedAt = now
			e.offer(now, "matched_rhythm", 10*time.Second)
			react(Pose{20, 660, 0, -3}, Pose{11, 580, 0, 0})
		} else {
			e.stop()
		}
	default:
		e.stop()
	}
	return true
}
func (e *Engine) vote(now time.Time, event int) {
	t := &e.target
	if t.scene == "" || now.Sub(t.at) > 10*time.Minute {
		return
	}
	if event == 5 {
		t.ack = true
		return
	}
	if !t.ack {
		return
	}
	yes := event == 3
	e.book.Weights.learn(t.score, yes)
	e.book.Response = "liked"
	if !yes {
		e.book.Response = "less"
		e.forget()
		e.book.Rejected[t.scene] = now.Add(24 * time.Hour)
	}
	e.target = observation{}
	e.stop()
	e.save()
}
func (e *Engine) Feed(p *Peer, s Sample, now time.Time) {
	if !s.valid() {
		e.Close(p)
		return
	}
	e.mu.Lock()
	defer e.mu.Unlock()
	if e.owner != p {
		if e.owner != nil && now.Sub(e.last) < 3*time.Second {
			return
		}
		e.stop()
		e.clearThread()
		e.forget()
		e.owner = p
		e.latest = Sample{}
		e.nextIdle = now.Add(15 * time.Minute)
		e.target = observation{}
		e.confidence = 0
	}
	dt := now.Sub(e.last)
	if e.latest.T != 0 && int32(s.T-e.latest.T) <= 0 {
		return
	}
	if e.latest.T != 0 && dt > 0 && dt < 2200*time.Millisecond && time.Duration(s.T-e.latest.T)*time.Millisecond > dt+1250*time.Millisecond {
		e.stop()
		e.forget()
		e.latest = Sample{}
		return
	}
	if e.latest.T == 0 || dt > 2200*time.Millisecond {
		e.gate = recurrent{}
		e.pause()
		if dt > 2200*time.Millisecond {
			e.forget()
			e.clearThread()
			e.target = observation{}
		}
		e.w = window{step: s.Data[5]}
		e.stop()
	} else if dt < 100*time.Millisecond {
		return
	}
	if e.subs[p] != nil {
		st := e.status(now)
		s.Available = s.Available && st.Mode == Free
		s.Quiet = s.Quiet || st.Mode == Quiet
	}
	changed := e.latest.Memory != s.Memory
	if changed || s.Quiet {
		e.forget()
	}
	if changed || s.Quiet || (e.thread != nil && now.After(e.thread.expires)) {
		e.clearThread()
		e.target = observation{}
	}
	if changed || e.latest.Available != s.Available {
		e.stop()
	}
	if e.latest.T == 0 {
		log.Print("anima first sample accepted")
	}
	e.latest = s
	e.last = now
	w := &e.w
	d := s.Data
	flags := d[0]
	if s.Quiet || flags&(mic|busy|motor|charging|awake) != mic|awake || dt > 1300*time.Millisecond {
		w.channels = stereoOnset{}
	}
	event := d[6]
	e.explore(now, (d[5]-w.step)&255)
	e.observe(now)
	if e.thread != nil {
		w.step = d[5]
		return
	}
	if !e.target.at.IsZero() && now.Sub(e.target.at) > 10*time.Minute {
		e.target = observation{}
	}
	if event >= 3 {
		e.vote(now, event)
	}
	if d[5] != w.step {
		w.step = d[5]
		w.stepAt = now
	}
	level := max(d[2], d[3])
	w.samples[w.index] = point{now, float64(d[4]) / 255, level}
	w.index = (w.index + 1) % len(w.samples)
	if flags&contact != 0 {
		w.touchedAt = now
	}
	if s.Quiet || flags&(busy|motor|charging) != 0 || d[1] < 20 {
		if flags&motor != 0 {
			w.touchedAt = now
		}
		e.stop()
		w.beats = 0
		w.quiet = 0
		w.armedAt = time.Time{}
		return
	}
	if flags&awake == 0 {
		w.armedAt = time.Time{}
		w.beats = 0
		w.quiet = 0
		e.stop()
		return
	}
	if w.armedAt.IsZero() {
		w.armedAt = now
	}
	if event == 1 || event == 2 {
		e.tap(now, event)
		return
	}
	if (!e.allow(now) || dt > 1300*time.Millisecond) && e.cancel != nil {
		e.stop()
	}
	if flags&contact != 0 {
		e.stop()
		w.quiet = 0
		return
	}
	if flags&mic == 0 {
		w.baseline = 0
		w.beats = 0
		w.quiet = 0
		if e.pending.kind != "quiet_idea" {
			e.stop()
		}
	} else if e.hear(now, level) {
		return
	}
	if e.cancel != nil {
		return
	}
	if !now.Before(e.pending.expires) {
		e.pending = episode{}
	}
	if e.pending.kind == "" && s.Available && e.ideaDue(now) && now.Sub(w.soundAt) > 5*time.Second {
		e.offer(now, "quiet_idea", 20*time.Second)
	}
	k := e.pending.kind
	if k == "" || !e.allow(now) || dt > 1300*time.Millisecond || now.Sub(w.soundAt) < 1600*time.Millisecond {
		e.ready = 0
		return
	}
	var motion float64
	var n, noise int
	for _, v := range w.samples {
		if v.at.IsZero() || now.Sub(v.at) > 30*time.Second {
			continue
		}
		motion += v.motion
		n++
		if v.level > max(10, int(w.baseline*3.6)) {
			noise++
		}
	}
	if n < 3 || now.Sub(w.armedAt) < 400*time.Millisecond {
		return
	}
	motion /= float64(n)
	if motion > .22 || noise*2 > n {
		e.ready = 0
		return
	}
	score := e.book.Weights.infer(e.gate)
	if score.signal < .75 || score.accept < .6 || score.quiet >= .55 {
		e.ready = 0
		return
	}
	if e.ready == 0 {
		e.first = now
	}
	e.ready++
	if e.ready < 3 || now.Sub(e.first) < 1400*time.Millisecond {
		return
	}
	e.start(now, k, score)
}
func (e *Engine) resetDay(now time.Time) {
	b := &e.book
	day := now.In(zone).Format("2006-01-02")
	if day != b.Date {
		b.Date = day
		b.Calls = 0
		b.Delivered = 0
	}
}

func (e *Engine) reserve(now time.Time) bool {
	e.resetDay(now)
	if now.Before(e.book.BreakUntil) {
		return false
	}
	e.book.Calls++
	return e.save()
}
func (e *Engine) outcome(now time.Time, failed bool) {
	if failed {
		e.book.Failures++
		if e.book.Failures >= 3 {
			e.book.BreakUntil = now.Add(time.Hour)
			e.book.Failures = 0
		}
	} else {
		e.book.Failures = 0
	}
	e.save()
}
func (e *Engine) deliver(now time.Time, kind string, score scores, sc Scene, r Reply) {
	e.resetDay(now)
	e.book.Last = now
	e.book.Category[kind] = now
	e.book.Delivered++
	if !e.save() {
		return
	}
	e.target = observation{id: e.latest.T, invitation: r.Text, context: sc, scene: kind, at: now, score: score}
	a := Action{Type: "aw_act", T: e.latest.T, Active: true, Text: r.Text, Buzz: r.Buzz}
	for _, b := range r.Eyes {
		a.P = append(a.P, Pose{faces[b.Face], b.MS, b.X, b.Y})
	}
	if r.Face != "" {
		a.P = []Pose{{faces[r.Face], 1900, 0, -3}}
	}
	
	if kind != "quiet_idea" {
		for i := range a.P {
			a.P[i][2] = 0
			a.P[i][3] = 0
		}
	}
	e.owner.Send(a)
}
func (e *Engine) start(now time.Time, kind string, score scores) {
	e.resetDay(now)
	b := &e.book
	if now.Before(b.BreakUntil) || now.Sub(b.Last) < 45*time.Minute || now.Sub(b.Category[kind]) < 90*time.Minute || now.Before(b.Rejected[kind]) {
		return
	}
	if kind == "quiet_idea" && e.exploring() {
		draft := e.notes.offer
		e.stop()
		if draft == nil || !now.Before(draft.expires) {
			return
		}
		e.notes.offer = nil
		e.deliver(now, kind, score, draft.scene, draft.reply)
		return
	}
	if e.notes.job != nil || !e.reserve(now) {
		return
	}
	e.nextIdle = now.Add(30 * time.Minute)
	sc := Scene{Occasion: kind, Noise: "quiet", Movement: "still", Battery: "normal", Response: b.Response, Period: "day"}
	if kind != "quiet_idea" {
		sc.Noise = kind
		sc.Strength = e.w.contrast
	}
	if e.latest.Data[0]&mic == 0 {
		sc.Noise = "unavailable"
	}
	if e.latest.Data[1] < 40 {
		sc.Battery = "low"
	}
	if now.In(zone).Hour() >= 18 {
		sc.Period = "evening"
	}
	if now.Sub(e.w.tapAt) < 30*time.Second || now.Sub(e.w.strokeAt) < 30*time.Second {
		sc.Movement = "recent_touch"
	}
	if e.exploring() {
		sc.Surroundings = e.notes.env.snapshot(now)
	}
	sc.Intention = "notice_change"
	if kind == "quiet_idea" {
		sc.Intention = "start_small_game"
		if e.confidence >= 2 && now.Sub(e.learnedAt) < 10*time.Minute {
			sc.Intention = "revisit_shared_rhythm"
		}
	}
	if kind == "matched_rhythm" {
		sc.Intention = "imitate_rhythm"
	}
	if kind == "repeated_sound" && e.w.gap < 1500*time.Millisecond {
		sc.Intention = "wonder_about_pause"
	}
	if e.confidence >= 2 && now.Sub(e.learnedAt) < 10*time.Minute {
		sc.Familiar = true
	}
	if e.w.warmth > 0 && now.Sub(e.w.strokeAt) < 90*time.Second {
		sc.Gesture = "gentle_stroke"
	}
	if e.w.taps >= 2 && now.Sub(e.w.tapAt) < 30*time.Second {
		sc.Gesture = "playful_taps"
	}
	if e.latest.Memory && e.topics != nil {
		sc.Topics, sc.Recent = e.topics()
		if kind == "quiet_idea" && !sc.Familiar && len(sc.Recent) > 0 {
			sc.Intention = "pick_up_one_detail"
		}
	}
	ctx, cancel := context.WithTimeout(context.Background(), 2500*time.Millisecond)
	e.cancel = cancel
	version := e.generation
	started := time.Now()
	go func() {
		defer cancel()
		r, err := e.model(ctx, sc)
		e.mu.Lock()
		defer e.mu.Unlock()
		if e.generation != version {
			return
		}
		finished := now.Add(time.Since(started))
		fresh := e.allow(finished) && finished.Before(e.pending.expires)
		failed := err != nil || ctx.Err() != nil || !valid(r)
		e.stop()
		e.outcome(finished, failed)
		if !failed && fresh && r.Action != "silent" {
			e.deliver(finished, kind, score, sc, r)
		}
	}()
}
