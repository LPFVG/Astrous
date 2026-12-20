package anima

import (
	"context"
	"testing"
)

func TestConversationContext(t *testing.T) {
	var log []Turn
	const intro = "第三下去哪了？"
	const first = "刚才两下挨得很近，后来突然就安静了。我还在等第三下呢。是在打拍子吗？"
	const answer = "原来是在修键盘。是哪个键不听话了呀？"
	r := setup(func(ctx context.Context, s Scene) (Reply, error) {
		if s.Invitation == "" {
			return Reply{Action: "caption", Face: "curious", Text: intro}, nil
		}
		if len(s.Turns) == 0 {
			return Reply{Action: "caption", Face: "thinking", Text: first}, nil
		}
		return Reply{Action: "caption", Face: "shy", Text: answer}, nil
	})
	r.peer.Remember = func(i string, turn Turn) {
		if (len(log) == 0) != (i == intro) {
			t.Fatal("intro out of order")
		}
		log = append(log, turn)
	}
	r.advance(10)
	r.knock()
	r.advance(3)
	r.knock()
	r.advance(15)
	next(t, r.requests)
	next(t, r.out)
	next(t, r.out)
	invite := next(t, r.out)
	if invite.Text != intro || len(log) != 0 {
		t.Fatal("premature history")
	}
	r.Discuss(r.peer, invite.T+1, 0, "", r.now)
	r.Discuss(r.peer, invite.T, 0, "", r.now)
	r.Discuss(r.peer, invite.T, 0, "", r.now)
	sc := next(t, r.requests)
	if sc.Invitation != intro || sc.User != "愿意了解" || len(sc.Turns) > 0 {
		t.Fatal(sc)
	}
	story := next(t, r.out)
	if story.Text != first || story.Type != "aw_story" || len(log) > 0 {
		t.Fatal(story)
	}
	r.Seen(r.peer, invite.T, 0, r.now)
	r.Seen(r.peer, invite.T, 0, r.now)
	if len(log) != 1 {
		t.Fatal("receipt duplicated")
	}
	r.advance(7)
	correction := "其实在修键盘。"
	r.Discuss(r.peer, invite.T, 1, correction, r.now)
	sc = next(t, r.requests)
	if len(sc.Turns) != 1 || sc.Turns[0].Answer != first || sc.User != correction || sc.Invitation != intro {
		t.Fatal(sc)
	}
	reply := next(t, r.out)
	if reply.Round != 1 || reply.Text != answer {
		t.Fatal(reply)
	}
	r.Seen(r.peer, invite.T, 1, r.now)
	if len(log) != 2 || log[1].User != correction || log[1].Answer != answer || r.book.Calls != 1 {
		t.Fatal(log)
	}
	r.Cancel(r.peer, invite.T)
	r.Discuss(r.peer, invite.T, 2, "再说一遍", r.now)
	if r.thread != nil || len(r.requests) > 0 {
		t.Fatal("closed conversation revived")
	}
}
func TestConversationRevocation(t *testing.T) {
	stopped := make(chan bool, 1)
	r := setup(func(ctx context.Context, s Scene) (Reply, error) {
		if s.Invitation == "" {
			return Reply{Action: "caption", Face: "curious", Text: "想听个猜想吗？"}, nil
		}
		<-ctx.Done()
		stopped <- true
		return Reply{Action: "caption", Face: "curious", Text: "迟了"}, nil
	})
	r.advance(10)
	r.knock()
	r.advance(3)
	r.knock()
	r.advance(15)
	next(t, r.requests)
	next(t, r.out)
	next(t, r.out)
	invite := next(t, r.out)
	r.Discuss(r.peer, invite.T, 0, "", r.now)
	next(t, r.requests)
	r.sample.Quiet = true
	r.advance(1)
	next(t, stopped)
	if len(r.out) != 0 || r.thread != nil {
		t.Fatal("interrupted answer sent")
	}
	if validStory(Reply{Action: "caption", Face: "happy", Text: "<pc>open</pc>"}) {
		t.Fatal("command accepted")
	}
}
func TestStaleInvitation(t *testing.T) {
	r := setup(nil)
	r.advance(4510)
	a := next(t, r.out)
	next(t, r.requests)
	r.advance(40)
	r.Discuss(r.peer, a.T, 0, "", r.now)
	if r.thread != nil || len(r.requests) > 0 {
		t.Fatal("stale invitation")
	}
}
