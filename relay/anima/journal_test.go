package anima

import (
	"encoding/json"
	"strings"
	"testing"
	"time"
)

func TestJournalOnlySelectedAndReadOnly(t *testing.T) {
	r := setup(nil)
	r.advance(3)
	phone := &Peer{}
	r.Subscribe(phone, r.now)
	r.notes.env.sample(r.now, r.sample, 0)
	r.notes.pool = []Question{{Ask: "未选中的候选"}}
	r.notes.record(Question{Ask: "原来想的问题", Guess: "第一次猜想", Visits: 1}, r.now)
	r.notes.focus = "早晨的云会打哈欠吗？"
	r.notes.record(Question{Ask: r.notes.focus, Guess: "也许会", Parent: "原来想的问题", Follow: "它困吗？", Check: "看看风", Visits: 2}, r.now)
	r.notes.next = r.now.Add(time.Minute)
	first := r.Journal(phone, r.now)
	if first.Current == nil || first.Current.Ask != r.notes.focus || first.Current.Visits != 2 || len(first.Previous) != 1 || first.Previous[0].Guess != "第一次猜想" {
		t.Fatal(first)
	}
	first.Current.Guess = "修改副本"
	data, _ := json.Marshal(r.Journal(phone, r.now))
	for _, hidden := range []string{"未选中的候选", "修改副本", "step_delta", "screen_on", "recent_tags", "invitation"} {
		if strings.Contains(string(data), hidden) {
			t.Fatal("leak", hidden)
		}
	}
	if len(r.requests) != 0 || len(r.out) != 0 || r.book.Calls != 0 || r.notes.next != r.now.Add(time.Minute) {
		t.Fatal("reading changed state")
	}
	if r.Journal(&Peer{}, r.now).Current != nil || r.Journal(phone, r.now.Add(3*time.Second)).Current != nil {
		t.Fatal("unauthorized or stale")
	}
	for i := 0; i < 15; i++ {
		r.notes.record(Question{Ask: "问题", Visits: i + 1}, r.now)
	}
	r.notes.focus = ""
	history := r.Journal(phone, r.now)
	if history.Current != nil || len(history.Previous) != 12 || history.Previous[0].Visits != 15 {
		t.Fatal(history)
	}
	r.SetMode(phone, Quiet, r.now)
	if view := r.Journal(phone, r.now); view.State != "quiet" || len(view.Previous) > 0 || len(r.notes.visits) != 0 {
		t.Fatal(view)
	}
}
