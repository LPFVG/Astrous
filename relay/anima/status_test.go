package anima

import (
	"path/filepath"
	"testing"
	"time"
)

func TestModeAuthority(t *testing.T) {
	r := setup(nil)
	r.path = filepath.Join(t.TempDir(), "status.json")
	updates := r.Subscribe(r.peer, r.now)
	if next(t, updates).Mode != Normal {
		t.Fatal("initial state")
	}
	r.advance(4520)
	if r.book.Calls != 0 || len(r.out) != 0 {
		t.Fatal("client ok bypassed normal mode")
	}
	if r.SetMode(&Peer{}, Free, r.now) || r.SetMode(r.peer, 4, r.now) {
		t.Fatal("bad selection accepted")
	}
	if !r.SetMode(r.peer, Free, r.now) || next(t, updates).Seconds != 1800 {
		t.Fatal("setting free")
	}
	resumed := New(r.path, nil, nil)
	if st := resumed.status(r.now.Add(14 * time.Minute)); st.Mode != Free || st.Seconds != 960 {
		t.Fatal(st)
	}
	if st := resumed.status(r.now.Add(30 * time.Minute)); st.Mode != Normal || st.Seconds != 0 {
		t.Fatal(st)
	}
	r.resetDay(r.now)
	r.book.Delivered = 4
	r.book.Calls = 7
	r.advance(14)
	if a := next(t, r.out); !a.Active || r.book.Delivered != 5 || r.book.Calls != 8 {
		t.Fatal(a, r.book)
	}
	if !r.SetMode(r.peer, Quiet, r.now) || next(t, updates).Mode != Quiet {
		t.Fatal("setting quiet")
	}
	r.vote(1)
	r.knock()
	if len(r.out) > 0 || r.target.id != 0 {
		t.Fatal("quiet mode was bypassed")
	}
	r.Unsubscribe(r.peer)
}
func TestPackedWatchSample(t *testing.T) {
	s := WatchSample("6AMAAAlXDg4AaACNeXiAd0v/S3WAgMAFEAwDRgAA")
	if !s.valid() || s.T != 1000 || s.Data[1] != 87 || s.Extra[4]*256+s.Data[5] != 4200 || s.Corr[6] != 255 || s.Memory {
		t.Fatal(s)
	}
	if WatchSample("bad").valid() {
		t.Fatal("invalid payload")
	}
}
func TestOnlyOneSidedOnsetTurnsEyes(t *testing.T) {
	for _, test := range []struct{ a, b, dir int }{{80, 75, 0}, {80, 80, 0}, {60, 2, -1}, {4, 95, 1}, {92, 30, 0}, {255, 4, 0}} {
		r := setup(nil)
		r.sample.Available = false
		r.advance(12)
		r.sample.Data[2] = test.a
		r.sample.Data[3] = test.b
		r.advance(1)
		action := next(t, r.out)
		seen := false
		for _, p := range action.P {
			if test.dir == 0 && (p[2] != 0 || p[3] != 0) {
				t.Fatal(test, p)
			}
			if p[2]*test.dir > 0 {
				seen = true
			}
		}
		if seen != (test.dir != 0) {
			t.Fatal(test, action)
		}
		r.advance(10)
		if len(r.out) > 0 {
			t.Fatal("steady sound retriggered")
		}
	}
	var gate stereoOnset
	s := Sample{Data: []int{mic, 80, 35, 1, 1, 0, 0}}
	gate.update(s)
	s.Data[3] = 28
	if gate.update(s) != 0 {
		t.Fatal("quieter channel won")
	}
}
