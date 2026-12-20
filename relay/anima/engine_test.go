package anima

import (
	"context"
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"net/http/httptest"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

type rig struct {
	*Engine
	peer     *Peer
	now      time.Time
	sample   Sample
	out      chan Action
	requests chan Scene
}

func setup(model Director) *rig {
	r := &rig{now: time.Date(2026, 12, 20, 10, 0, 0, 0, zone), out: make(chan Action, 128), requests: make(chan Scene, 10)}
	r.sample = Sample{T: 1, Data: []int{awake | mic, 80, 2, 2, 1, 0, 0}, Available: true}
	r.peer = &Peer{Send: func(a Action) { r.out <- a }}
	r.Engine = New("", func(ctx context.Context, sc Scene) (Reply, error) {
		r.requests <- sc
		if model != nil {
			return model(ctx, sc)
		}
		return Reply{Action: "caption", Face: "wink", Text: "这回换我来？"}, nil
	}, func() ([]string, []string) { return []string{"音乐"}, []string{"键盘"} })
	return r
}
func (r *rig) advance(n int) {
	for i := 0; i < n; i++ {
		r.now = r.now.Add(200 * time.Millisecond)
		r.sample.T += 200
		s := r.sample
		s.Data = append([]int{}, r.sample.Data...)
		r.Feed(r.peer, s, r.now)
	}
}
func (r *rig) knock()     { r.sample.Data[2] = 100; r.advance(1); r.sample.Data[2] = 2 }
func (r *rig) vote(v int) { r.sample.Data[6] = v; r.advance(1); r.sample.Data[6] = 0 }
func next[T any](t *testing.T, c <-chan T) T {
	t.Helper()
	select {
	case v := <-c:
		return v
	case <-time.After(time.Second):
		t.Fatal("missing event")
	}
	var v T
	return v
}
func TestRhythm(t *testing.T) {
	r := setup(nil)
	r.sample.Available = false
	for round := 0; round < 3; round++ {
		r.advance(25)
		r.knock()
		first := next(t, r.out)
		r.advance(3)
		r.knock()
		second := next(t, r.out)
		if round == 0 && first.P[0][0] != 4 {
			t.Fatal(first)
		}
		if (round == 2) != (second.P[1][0] == 27) {
			t.Fatal(second)
		}
		r.advance(3)
		r.knock()
		if next(t, r.out).P[0][0] != 20 {
			t.Fatal("no recognition")
		}
		for j := 0; j < 5; j++ {
			r.advance(3)
			r.knock()
		}
		if len(r.out) > 0 || len(r.requests) > 0 {
			t.Fatal("background trigger")
		}
	}
	if r.learned != 800*time.Millisecond || r.confidence != 3 {
		t.Fatal("learning")
	}
	r.advance(3100)
	r.knock()
	if r.confidence != 0 {
		t.Fatal("stale rhythm")
	}
}
func TestSoundAndFeedback(t *testing.T) {
	r := setup(nil)
	r.path = filepath.Join(t.TempDir(), "learn.json")
	r.sample.Memory = true
	r.advance(8)
	r.knock()
	r.advance(3)
	r.knock()
	r.advance(14)
	if r.book.Calls != 0 {
		t.Fatal("early delivery")
	}
	r.advance(1)
	sc := next(t, r.requests)
	if len(sc.Topics) != 1 || len(sc.Recent) != 1 || sc.Intention != "wonder_about_pause" {
		t.Fatal(sc)
	}
	next(t, r.out)
	next(t, r.out)
	if a := next(t, r.out); !a.Active || a.Text == "" {
		t.Fatal(a)
	}
	r.vote(5)
	r.vote(4)
	saved := New(r.path, nil, nil)
	if saved.book.Calls != 1 || saved.book.Weights[1][0] >= prior()[1][0] ||
		saved.book.Rejected["repeated_sound"].Sub(r.now) != 24*time.Hour {
		t.Fatal(saved.book)
	}
	r.vote(3)
	if r.book.Response != "less" {
		t.Fatal("double vote")
	}
}
func TestNoStimulus(t *testing.T) {
	r := setup(nil)
	r.sample.Data[0] = awake
	r.advance(4510)
	sc := next(t, r.requests)
	if sc.Occasion != "quiet_idea" || len(sc.Topics) > 0 || len(sc.Recent) > 0 || sc.Noise != "unavailable" {
		t.Fatal(sc)
	}
	if a := next(t, r.out); !a.Active {
		t.Fatal(a)
	}
	r.vote(5)
	r.vote(3)
	if r.book.Weights[1][0] <= prior()[1][0] {
		t.Fatal("positive feedback")
	}
}
func TestSuppression(t *testing.T) {
	for _, block := range []func(*rig){
		func(r *rig) { r.sample.Quiet = true }, func(r *rig) { r.sample.Available = false },
		func(r *rig) { r.sample.Data[0] |= charging }, func(r *rig) { r.sample.Data[0] |= busy },
		func(r *rig) { r.sample.Data[1] = 19 }, func(r *rig) { r.sample.Data[4] = 255 },
		func(r *rig) { r.sample.Data[0] = mic }, func(r *rig) { r.sample.Data[0] |= motor },
		func(r *rig) { r.now = r.now.Add(13 * time.Hour) },
		func(r *rig) { r.book.BreakUntil = r.now.Add(time.Hour) },
		func(r *rig) { r.book.Last = r.now }, func(r *rig) { r.book.Category["repeated_sound"] = r.now.Add(-60 * time.Minute) },
	} {
		r := setup(nil)
		block(r)
		r.advance(12)
		r.knock()
		r.advance(3)
		r.knock()
		r.advance(50)
		if r.cancel != nil || len(r.requests) > 0 {
			t.Fatal("gate bypass")
		}
	}
}
func TestInterruptedGeneration(t *testing.T) {
	canceled := make(chan bool, 1)
	r := setup(func(ctx context.Context, sc Scene) (Reply, error) {
		<-ctx.Done()
		canceled <- true
		return Reply{Action: "caption", Face: "happy", Text: "来玩呀"}, nil
	})
	r.advance(12)
	r.knock()
	r.advance(3)
	r.knock()
	r.advance(16)
	next(t, r.requests)
	r.sample.Quiet = true
	r.advance(1)
	next(t, canceled)
	r.Close(r.peer)
	if len(r.out) != 2 || r.book.Calls != 1 {
		t.Fatal("late delivery")
	}
}
func TestAPI(t *testing.T) {
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		b, _ := io.ReadAll(r.Body)
		if strings.Contains(string(b), "tools") || strings.Contains(string(b), "私密") {
			t.Error("leak")
		}
		fmt.Fprint(w, `{"choices":[{"message":{"content":"{\"action\":\"expression\",\"face\":\"curious\"}"}}]}`)
	}))
	defer server.Close()
	a := API{server.URL, "test", "test"}
	got, err := a.Direct(context.Background(), Scene{Recent: Tags([]string{"私密内容，刚拼了乐高"})})
	if err != nil || got.Face != "curious" {
		t.Fatal(err)
	}
	for _, r := range []Reply{{Action: "caption", Face: "wink", Text: "[smile]你好"}, {Action: "command", Face: "happy", Text: "打开电脑"}, {Action: "caption", Face: "happy", Text: "一二三四五六七八九十一二三四五"}, {Action: "silent", Face: "wink", Text: ""}, {Action: "caption", Face: "happy", Text: "https://test"}} {
		if valid(r) {
			t.Fatal(r)
		}
	}
}
func TestWire(t *testing.T) {
	var s Sample
	if json.Unmarshal([]byte(`{"type":"aw","t":3000,"d":[9,55,12,13,5,99,0],"ok":true,"mem":true}`), &s) != nil || !s.valid() || !s.Memory {
		t.Fatal(s)
	}
	if (Sample{T: 1, Data: []int{1, 2}}).valid() {
		t.Fatal("invalid accepted")
	}
	if (Sample{T: 1, Data: []int{0, 101, 0, 0, 0, 0, 0}}).valid() {
		t.Fatal("battery accepted")
	}
}
