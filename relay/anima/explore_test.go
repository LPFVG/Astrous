package anima

import (
	"context"
	"encoding/json"
	"fmt"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
	"time"
)

func (r *rig) settled(t *testing.T) {
	t.Helper()
	deadline := time.Now().Add(time.Second)
	for time.Now().Before(deadline) {
		r.mu.Lock()
		done := r.notes.job == nil
		r.mu.Unlock()
		if done {
			return
		}
		time.Sleep(time.Millisecond)
	}
	t.Fatal("exploration still running")
}

func TestCloudNotebookToConversation(t *testing.T) {
	const question = "眨眼时，时间也闭眼吗？"
	const child = "两次眨眼之间能藏下一场雨吗？"
	const intro = "我想把一场雨藏起来"
	const revision = "如果把两次眨眼之间当作一扇门，雨可以落在门背后。"
	snapshots := make(chan Inquiry, 4)
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		var body struct {
			Messages []struct{ Content string }
			Tools    json.RawMessage
		}
		if json.NewDecoder(r.Body).Decode(&body) != nil || len(body.Messages) != 2 || len(body.Tools) > 0 || r.URL.Path != "/chat/completions" {
			t.Error("bad model request")
			return
		}
		var in Inquiry
		if json.Unmarshal([]byte(body.Messages[1].Content), &in) != nil {
			t.Error("expected inquiry")
			return
		}
		snapshots <- in
		d := Discovery{Add: []string{"影子会怕黑吗？", question}, Choose: question, Guess: "也许眨眼能藏起短短一瞬。", Check: "下一会儿会不会多几次亮屏？", Follow: child, Wait: 3}
		if in.Focus != "" {
			d = Discovery{Choose: question, Guess: revision, Follow: child, Share: &Reply{Action: "perform", Text: intro, Buzz: true, Eyes: []Beat{{"thinking", 700, -8, -3}, {"wink", 400, 3, 0}}}}
		}
		content, _ := json.Marshal(d)
		fmt.Fprintf(w, `{"choices":[{"message":{"content":%q}}]}`, string(content))
	}))
	defer server.Close()
	r := setup(nil)
	r.SetExplorer(API{server.URL, "test", "test"}.Explore)
	r.sample.Available = false
	r.sample.Data[0] = 0
	r.sample.Extra = []int{128, 128, 192, 255, 16, 12, 2, 70, 0, 0}
	r.advance(900)
	if r.book.Calls != 0 {
		t.Fatal("too soon")
	}
	r.advance(1)
	first := next(t, snapshots)
	r.settled(t)
	if len(first.Pool) != 0 || len(first.Now) != 2 || len(first.Topics) != 0 || first.Now[0].Sound != nil || first.Now[0].Watch.Steps != 4096 || first.Now[0].Watch.Spin != nil {
		t.Fatal(first)
	}
	r.sample.Data[0] = awake
	r.sample.Extra[6] = 4
	r.advance(905)
	second := next(t, snapshots)
	r.settled(t)
	if second.Now[0].Age > 181 || second.Focus != question || len(second.Pool) != 3 || second.Pool[2].Parent != question || second.Before[1].Watch.Unread != 2 || second.Now[len(second.Now)-1].Watch.Unread != 4 || second.Minutes < 3 {
		t.Fatal(second)
	}
	phone := &Peer{}
	r.Subscribe(phone, r.now)
	journal := r.Journal(phone, r.now)
	if journal.Current == nil || journal.Current.Guess != revision || journal.Current.Follow != child || journal.Current.Visits != 2 || len(journal.Previous) != 1 || journal.Previous[0].Visits != 1 {
		t.Fatal(journal)
	}
	if r.notes.offer == nil || len(r.out) > 0 || len(r.requests) > 0 || r.book.Calls != 2 {
		t.Fatal("no private incubation")
	}
	r.sample.Available = true
	r.advance(12)
	a := next(t, r.out)
	if a.Text != intro || !a.Buzz || !a.Active || len(a.P) != 2 || a.P[0][2] != -8 || r.book.Calls != 2 || r.book.Delivered != 1 {
		t.Fatal(a)
	}
	r.Discuss(r.peer, a.T, 0, "", r.now)
	sc := next(t, r.requests)
	if sc.Idea == nil || sc.Idea.Guess != revision || sc.Idea.Follow != child || sc.Idea.Visits != 2 || sc.Invitation != intro {
		t.Fatal(sc)
	}
	next(t, r.out)
	r.Seen(r.peer, a.T, 0, r.now)
	r.Discuss(r.peer, a.T, 1, "可我想藏的是雪。", r.now)
	follow := next(t, r.requests)
	if follow.Idea == nil || follow.Idea.Guess != revision || len(follow.Turns) != 1 {
		t.Fatal(follow)
	}
	next(t, r.out)
	r.Close(r.peer)
	if len(r.notes.pool) != 0 || r.notes.offer != nil {
		t.Fatal("disconnect retained a draft")
	}
}
func TestAutomaticExplorationBeyondThreeCalls(t *testing.T) {
	r := setup(nil)
	r.sample.Available = false
	runs := make(chan Inquiry, 4)
	r.SetExplorer(func(ctx context.Context, in Inquiry) (Discovery, error) {
		runs <- in
		return Discovery{Wait: 3}, nil
	})
	r.sample.Memory = true
	for i := 0; i < 6; i++ {
		r.advance(905)
		q := next(t, runs)
		r.settled(t)
		if len(q.Topics) == 0 {
			t.Fatal(q)
		}
	}
	if r.book.Calls != 6 || len(r.out) > 0 || len(runs) != 0 {
		t.Fatal("unexpected daily cap or interruption")
	}
}
func TestCancelExplorer(t *testing.T) {
	for _, why := range []string{"memory", "quiet", "close", "interrupt", "gap"} {
		t.Run(why, func(t *testing.T) {
			r := setup(nil)
			r.sample.Memory = true
			started, stopped := make(chan bool, 1), make(chan bool, 1)
			r.SetExplorer(func(ctx context.Context, in Inquiry) (Discovery, error) {
				started <- true
				<-ctx.Done()
				stopped <- true
				return Discovery{Add: []string{"过期问题"}}, nil
			})
			r.advance(901)
			next(t, started)
			switch why {
			case "memory":
				r.sample.Memory = false
				r.advance(1)
			case "quiet":
				r.sample.Quiet = true
				r.advance(1)
			case "close":
				r.Close(r.peer)
			case "interrupt":
				r.Interrupt()
			case "gap":
				r.now = r.now.Add(3 * time.Second)
				r.advance(1)
			}
			next(t, stopped)
			r.settled(t)
			if len(r.notes.pool) > 0 || len(r.out) > 0 {
				t.Fatal("stale exploration")
			}
		})
	}
}
func TestChooseChildAndDrop(t *testing.T) {
	in := Inquiry{Pool: []Question{{Ask: "前一个问题", Visits: 1}, {Ask: "新的疑问", Parent: "前一个问题"}}}
	pool, q, ok := (Discovery{Choose: "新的疑问", Guess: "这只是一个猜想", Add: []string{"新的疑问？"}}).merge(in)
	if !ok || q.Parent != "前一个问题" || len(pool) != 2 || pool[1].Visits != 1 {
		t.Fatal(pool)
	}
	pool, _, ok = (Discovery{Choose: q.Ask, Drop: true}).merge(Inquiry{Pool: pool})
	if !ok || len(pool) != 1 || pool[0].Ask != "前一个问题" {
		t.Fatal(pool)
	}
	for _, d := range []Discovery{{Choose: "未知", Guess: "猜想"}, {Wait: 1}, {Add: []string{"<tool>"}}, {Choose: "前一个问题", Guess: strings.Repeat("啊", 121)}} {
		if _, _, ok := d.merge(in); ok {
			t.Fatal(d)
		}
	}
}
func TestPerformanceLimits(t *testing.T) {
	for _, r := range []Reply{{Action: "perform", Buzz: true}, {Action: "perform", Text: "听听我的猜想？"}, {Action: "perform", Eyes: []Beat{{"happy", 200, 0, 0}}}} {
		if !valid(r) {
			t.Fatal(r)
		}
	}
	for _, r := range []Reply{{Action: "perform"}, {Action: "silent", Buzz: true}, {Action: "perform", Eyes: []Beat{{"happy", 1200, 0, 0}, {"happy", 900, 0, 0}}}, {Action: "perform", Eyes: []Beat{{"happy", 200, -30, 0}}}, {Action: "perform", Eyes: []Beat{{"bogus", 200, 0, 0}}}} {
		if valid(r) {
			t.Fatal(r)
		}
	}
}
func TestDirectionalHearing(t *testing.T) {
	r := setup(nil)
	r.sample.Available = false
	r.advance(10)
	
	r.sample.Corr = []int{141, 121, 120, 128, 119, 75, 255, 75, 117}
	r.sample.Data[2], r.sample.Data[3] = 60, 5
	if bearing(r.sample) != -12 {
		t.Fatal("wrong peak")
	}
	r.advance(1)
	if a := next(t, r.out); a.P[1][2] != -12 {
		t.Fatal(a)
	}
	r.sample.Corr = []int{117, 75, 255, 75, 119, 128, 120, 121, 141}
	if bearing(r.sample) != 12 {
		t.Fatal("reversed lag")
	}
	r.sample.Corr[6] = 250
	if bearing(r.sample) != 0 {
		t.Fatal("ambiguous peak")
	}
	r.sample.Corr[6] = 0
	r.sample.Data[0] |= motor
	if bearing(r.sample) != 0 {
		t.Fatal("motor noise")
	}
	r.sample.Corr = append(r.sample.Corr, 5)
	if r.sample.valid() {
		t.Fatal("bad frame")
	}
}
func TestGRUHistory(t *testing.T) {
	now := time.Now()
	a, b := recurrent{}, recurrent{}
	for i := 0; i < 30; i++ {
		now = now.Add(time.Second)
		a.step(now, Features{0, 0, 1, 0, 0, 0, 1, 0})
		b.step(now, Features{0, 0, 0, 0, 1, 0, 1, 1})
	}
	now = now.Add(time.Second)
	x := Features{0, 0, 1, 0, 0, 0, 1, 0}
	a.step(now, x)
	b.step(now, x)
	calm, noisy := prior().infer(a), prior().infer(b)
	if calm.accept-noisy.accept < .2 || calm.quiet >= noisy.quiet {
		t.Fatal(calm, noisy)
	}
	now = now.Add(3 * time.Second)
	a.step(now, x)
	b.step(now, x)
	if a.h != b.h {
		t.Fatal("stale state")
	}
}

func TestNoFirstVisitOrExpiredInvitation(t *testing.T) {
	r := setup(nil)
	r.sample.Available = false
	r.SetExplorer(func(ctx context.Context, in Inquiry) (Discovery, error) {
		d := Discovery{Choose: "云朵能打结吗？", Guess: "先试试想象一根云做的绳子", Wait: 3, Share: &Reply{Action: "perform", Buzz: true}}
		if len(in.Pool) == 0 {
			d.Add = []string{d.Choose}
		} else {
			d.Guess = "两端被风吹散时，结会不会留在中间？"
		}
		return d, nil
	})
	r.advance(901)
	r.settled(t)
	if r.notes.offer != nil || len(r.notes.pool) != 1 {
		t.Fatal("lost question or premature sharing")
	}
	r.advance(902)
	r.settled(t)
	if r.notes.offer == nil {
		t.Fatal("missing second visit")
	}
	r.book.BreakUntil = r.now.Add(time.Hour)
	r.advance(9005)
	r.sample.Available = true
	r.advance(20)
	if r.notes.offer != nil || len(r.out) > 0 {
		t.Fatal("stale invitation")
	}
}

func TestPrivateNotePunctuation(t *testing.T) {
	q := "一场雨只下了5%，剩下的去哪了？"
	d := Discovery{Add: []string{q}, Choose: q, Guess: "会不会躲在云里；也可能在「等风」。"}
	if _, _, ok := d.merge(Inquiry{}); !ok {
		t.Fatal("ordinary note punctuation rejected")
	}
	if valid(Reply{Action: "perform", Text: "5%"}) || phrase("<run>执行</run>", 48) || phrase("第一行\n第二行", 48) {
		t.Fatal("relaxed wire validation")
	}
}
