package anima

import (
	"encoding/base64"
	"encoding/binary"
	"time"
)

const (
	Normal = iota
	Quiet
	Free
)

type Status struct {
	Type    string `json:"type"`
	Mode    int    `json:"mode"`
	Seconds int    `json:"seconds"`
}

func (e *Engine) status(now time.Time) Status {
	st := Status{Type: "aw_mode", Mode: e.book.Mode}
	if st.Mode == Free {
		st.Seconds = min(1800, int(e.book.Until.Sub(now)/time.Second))
		if st.Seconds <= 0 {
			st.Mode = Normal
			st.Seconds = 0
		}
	}
	return st
}



func (e *Engine) Subscribe(p *Peer, now time.Time) <-chan Status {
	e.mu.Lock()
	defer e.mu.Unlock()
	if e.subs == nil {
		e.subs = make(map[*Peer]chan Status)
	}
	if old := e.subs[p]; old != nil {
		return old
	}
	c := make(chan Status, 1)
	e.subs[p] = c
	c <- e.status(now)
	return c
}
func (e *Engine) Unsubscribe(p *Peer) {
	e.mu.Lock()
	defer e.mu.Unlock()
	if c := e.subs[p]; c != nil {
		delete(e.subs, p)
		close(c)
	}
}
func (e *Engine) SetMode(p *Peer, mode int, now time.Time) bool {
	e.mu.Lock()
	defer e.mu.Unlock()
	if e.subs[p] == nil || mode < Normal || mode > Free {
		return false
	}
	old, until := e.book.Mode, e.book.Until
	e.book.Mode = mode
	e.book.Until = time.Time{}
	if mode == Free {
		e.book.Until = now.Add(30 * time.Minute)
	}
	if !e.save() {
		e.book.Mode, e.book.Until = old, until
		return false
	}
	if mode != Free {
		e.stop()
		e.latest.Available = false
		e.target = observation{}
	}
	if mode == Quiet {
		e.forget()
		e.clearThread()
		e.w = window{}
		e.gate = recurrent{}
		e.latest.Quiet = true
	}
	st := e.status(now)
	for _, c := range e.subs {
		select {
		case <-c:
		default:
		}
		c <- st
	}
	return true
}


func WatchSample(packed string) Sample {
	if len(packed) != 40 {
		return Sample{}
	}
	raw, err := base64.StdEncoding.DecodeString(packed)
	if err != nil || len(raw) != 30 {
		return Sample{}
	}
	ints := func(b []byte) []int {
		out := make([]int, len(b))
		for i, n := range b {
			out[i] = int(n)
		}
		return out
	}
	s := Sample{T: binary.LittleEndian.Uint32(raw), Data: ints(raw[4:11]), Extra: ints(raw[20:]), Available: true}
	if s.Data[0]&mic != 0 {
		s.Corr = ints(raw[11:20])
	} else {
		s.Data[2] = 0
		s.Data[3] = 0
	}
	return s
}
