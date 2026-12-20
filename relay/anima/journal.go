package anima

import "time"



type Entry struct {
	Question
	At int64 `json:"at"`
}

type Journal struct {
	Type     string  `json:"type"`
	State    string  `json:"state"`
	Current  *Entry  `json:"current,omitempty"`
	Previous []Entry `json:"previous,omitempty"`
}

func (n *notebook) record(q Question, now time.Time) {
	if q.Ask == "" {
		return
	}
	n.visits = append(n.visits, Entry{Question: q, At: now.Unix()})
	if len(n.visits) > 12 {
		n.visits = append([]Entry(nil), n.visits[len(n.visits)-12:]...)
	}
}



func (e *Engine) Journal(p *Peer, now time.Time) Journal {
	e.mu.Lock()
	defer e.mu.Unlock()
	view := Journal{Type: "aw_mind", State: "offline"}
	if e.subs[p] == nil {
		return view
	}
	if e.status(now).Mode == Quiet {
		view.State = "quiet"
		return view
	}
	if e.owner == nil || now.Sub(e.last) > 2200*time.Millisecond || !e.latest.valid() {
		return view
	}
	s := e.latest
	switch {
	case s.Quiet:
		view.State = "quiet"
		return view
	case now.In(zone).Hour() < 7 || now.In(zone).Hour() >= 23:
		view.State = "night"
		return view
	case now.Before(e.book.Rejected["quiet_idea"]):
		view.State = "resting"
		return view
	case now.Before(e.book.BreakUntil):
		view.State = "retry"
	case s.Data[0]&charging != 0:
		view.State = "charging"
	case s.Data[1] < 20:
		view.State = "battery"
	case s.Data[0]&busy != 0 || e.thread != nil:
		view.State = "paused"
	case e.notes.job != nil:
		view.State = "thinking"
	case e.notes.offer != nil && now.Before(e.notes.offer.expires):
		view.State = "ready"
	case e.notes.focus != "":
		view.State = "curious"
	default:
		view.State = "observing"
	}
	for i := len(e.notes.visits) - 1; i >= 0; i-- {
		entry := e.notes.visits[i]
		if i == len(e.notes.visits)-1 && entry.Ask == e.notes.focus {
			view.Current = &entry
		} else {
			view.Previous = append(view.Previous, entry)
		}
	}
	return view
}
