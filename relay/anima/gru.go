package anima

import (
	"math"
	"time"
)




type Features [8]float64 
type Weights [3][33]float64
type scores struct {
	signal, accept, quiet float64
	hidden                [33]float64
}
type recurrent struct {
	h  [32]float64
	at time.Time
}

func sigmoid(x float64) float64 { return 1 / (1 + math.Exp(-x)) }
func (g *recurrent) step(now time.Time, x Features) {
	dt := now.Sub(g.at).Seconds()
	if g.at.IsZero() || dt > 2.2 || dt < 0 {
		g.h = [32]float64{}
		dt = 1
	}
	g.at = now
	old := g.h
	for j, h := range old {
		i := j % 8
		
		
		reset := sigmoid(1.5 + .25*h - 3*x[7])
		retain := sigmoid([4]float64{-5, .3, 2.1, 3.5}[j/8] - .6*x[i] + .15*h)
		candidate := math.Tanh(1.6*x[i] + .18*reset*h)
		g.h[j] = candidate + math.Pow(retain, dt)*(h-candidate)
	}
}
func prior() Weights {
	var w Weights
	
	w[0][0], w[0][2], w[0][7], w[0][9], w[0][18] = -2.3, 4.4, 4.4, .4, .4
	w[1][0], w[1][3], w[1][11], w[1][20], w[1][30] = -1, 2, .45, .45, -.65
	w[1][5], w[1][13], w[1][21], w[1][32] = -1.5, -1, -.8, -.7
	w[2][0], w[2][5], w[2][13], w[2][21], w[2][8], w[2][16], w[2][25] = -1.8, 3, 1.5, 1, 3, 1.3, .7
	return w
}
func (w Weights) infer(g recurrent) scores {
	var s scores
	s.hidden[0] = 1
	copy(s.hidden[1:], g.h[:])
	out := [3]*float64{&s.signal, &s.accept, &s.quiet}
	for i, row := range w {
		var v float64
		for j, a := range row {
			v += a * s.hidden[j]
		}
		*out[i] = sigmoid(v)
	}
	return s
}
func (w *Weights) learn(s scores, yes bool) {
	y := 0.
	if yes {
		y = 1
	}
	base := prior()
	for j, h := range s.hidden {
		b := base[1][j]
		w[1][j] = math.Max(b-.65, math.Min(b+.65, w[1][j]+.07*(y-s.accept)*h))
	}
}

func (e *Engine) observe(now time.Time) {
	d := e.latest.Data
	var x Features
	if d[0]&mic != 0 && max(d[2], d[3]) > max(10, int(e.w.baseline*3.6)) {
		x[0] = 1
	}
	if now.Before(e.pending.expires) && e.pending.kind != "quiet_idea" {
		x[1] = 1
	}
	x[4] = float64(d[4]) / 255
	x[2] = 1 - x[4]
	if now.Sub(e.w.tapAt) < 30*time.Second || now.Sub(e.w.strokeAt) < 30*time.Second {
		x[3] = 1
	}
	if now.Sub(e.book.Last) < 4*time.Hour && e.book.Response == "less" {
		x[5] = 1
	}
	if e.ideaDue(now) || e.pending.kind == "quiet_idea" {
		x[6] = 1
	}
	if e.latest.Quiet || d[0]&(busy|motor|charging|contact) != 0 || d[1] < 20 || now.Sub(e.w.stepAt) < 15*time.Second {
		x[7] = 1
	}
	e.gate.step(now, x)
}
