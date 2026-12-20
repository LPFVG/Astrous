package main

import (
	"context"
	"dsrelay/anima"
	"encoding/base64"
	"fmt"
	"github.com/gorilla/websocket"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
	"time"
)


func TestCompanionSocket(t *testing.T) {
	prev, prevToken := companion, relayToken
	relayToken = "test"
	companion = anima.New("", func(_ context.Context, sc anima.Scene) (anima.Reply, error) {
		if sc.Invitation == "轮到我了？" && sc.User == "愿意了解" {
			return anima.Reply{Action: "caption", Face: "curious", Text: "你敲两下，我能不能用眨眼把它接下去？"}, nil
		}
		return anima.Reply{Action: "caption", Face: "wink", Text: "轮到我了？"}, nil
	}, nil)
	done := make(chan struct{})
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		defer close(done)
		wsHandler(w, r)
	}))
	defer func() { server.Close(); <-done; companion = prev; relayToken = prevToken }()
	c, _, err := websocket.DefaultDialer.Dial("ws"+strings.TrimPrefix(server.URL, "http")+"/ws?token=test", nil)
	if err != nil {
		t.Fatal(err)
	}
	defer c.Close()
	_ = c.SetReadDeadline(time.Now().Add(8 * time.Second))
	write := func(s string) {
		if err := c.WriteMessage(websocket.TextMessage, []byte(s)); err != nil {
			t.Fatal(err)
		}
	}
	write(`{"type":"aw_begin"}`)
	var ready struct {
		Type string
		On   bool
	}
	if err := c.ReadJSON(&ready); err != nil || ready.Type != "aw_ready" || !ready.On {
		t.Fatal(ready, err)
	}
	var mode anima.Status
	if err := c.ReadJSON(&mode); err != nil || mode.Type != "aw_mode" || mode.Mode != anima.Normal {
		t.Fatal(mode, err)
	}
	write(`{"type":"aw_set","mode":2}`)
	if err := c.ReadJSON(&mode); err != nil || mode.Mode != anima.Free {
		t.Fatal(mode, err)
	}
	hour := time.Now().In(time.FixedZone("CST", 8*3600)).Hour()
	night := hour >= 23 || hour < 7
	for i := 0; i < 24; i++ {
		level := 2
		if i == 3 || i == 6 {
			level = 100
		}
		write(fmt.Sprintf(`{"type":"aw","t":%d,"d":[9,90,%d,2,0,0,0],"ok":true,"q":false,"mem":false}`, 3000+i*200, level))
		if i == 3 || i == 6 {
			var a anima.Action
			if err := c.ReadJSON(&a); err != nil || a.Type != "aw_act" || a.Active || len(a.P) < 2 {
				t.Fatal(a, err)
			}
		}
		time.Sleep(200 * time.Millisecond)
	}
	write(`{"type":"ping"}`)
	var reply anima.Action
	if err := c.ReadJSON(&reply); err != nil {
		t.Fatal(err)
	}
	if night {
		if reply.Type != "pong" {
			t.Fatal("night interruption")
		}
	} else if !reply.Active || reply.Text != "轮到我了？" || reply.P[0][0] != 11 {
		t.Fatal(reply)
	}
	if !night {
		var pong anima.Action
		if err := c.ReadJSON(&pong); err != nil || pong.Type != "pong" {
			t.Fatal(err, pong)
		}
		write(fmt.Sprintf(`{"type":"aw_more","t":%d,"n":0}`, reply.T))
		var story anima.Action
		if err := c.ReadJSON(&story); err != nil || story.Type != "aw_story" || story.T != reply.T || story.Round != 0 || story.Text != "你敲两下，我能不能用眨眼把它接下去？" {
			t.Fatal(err, story)
		}
		write(fmt.Sprintf(`{"type":"aw_cancel","t":%d}`, reply.T))
	}
	write(`{"type":"aw_off"}`)
}

func TestSharedHistory(t *testing.T) {
	s := &Session{History: []map[string]any{{"role": "system", "content": "existing"}}}
	appendCompanion(s, "听听我的猜想？", anima.Turn{User: "愿意了解", Answer: "是不是在打拍子？"})
	appendCompanion(s, "", anima.Turn{User: "其实在修键盘", Answer: "哪个键呀？"})
	expected := []string{"system", "assistant", "user", "assistant", "user", "assistant"}
	if len(s.History) != len(expected) {
		t.Fatal(s.History)
	}
	for i, role := range expected {
		if s.History[i]["role"] != role {
			t.Fatal(i)
		}
	}
	if s.History[4]["content"] != "其实在修键盘" {
		t.Fatal(s.History)
	}
}

func TestDirectWatchAndPhoneSync(t *testing.T) {
	prev, token := companion, relayToken
	relayToken = "test"
	companion = anima.New("", nil, nil)
	done := make(chan bool, 3)
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		defer func() { done <- true }()
		wsHandler(w, r)
	}))
	var clients []*websocket.Conn
	defer func() {
		for _, c := range clients {
			c.Close()
		}
		server.Close()
		for range clients {
			<-done
		}
		companion = prev
		relayToken = token
	}()
	write := func(c *websocket.Conn, s string) {
		if err := c.WriteMessage(websocket.TextMessage, []byte(s)); err != nil {
			t.Fatal(err)
		}
	}
	check := func(c *websocket.Conn, want int) {
		t.Helper()
		var st anima.Status
		if err := c.ReadJSON(&st); err != nil || st.Type != "aw_mode" || st.Mode != want || (want == 2 && (st.Seconds < 1790 || st.Seconds > 1800)) {
			t.Fatal(st, err)
		}
	}
	open := func(kind string, want int) *websocket.Conn {
		t.Helper()
		c, _, err := websocket.DefaultDialer.Dial("ws"+strings.TrimPrefix(server.URL, "http")+"/ws?token=test", nil)
		if err != nil {
			t.Fatal(err)
		}
		clients = append(clients, c)
		c.SetReadDeadline(time.Now().Add(5 * time.Second))
		write(c, `{"type":"`+kind+`"}`)
		var ready struct {
			Type string
			On   bool
		}
		if err := c.ReadJSON(&ready); err != nil || ready.Type != "aw_ready" || !ready.On {
			t.Fatal(err, ready)
		}
		check(c, want)
		return c
	}
	phone := open("aw_begin", anima.Normal)
	write(phone, `{"type":"aw_mind"}`)
	var journal anima.Journal
	if err := phone.ReadJSON(&journal); err != nil || journal.Type != "aw_mind" || journal.State != "offline" {
		t.Fatal(journal, err)
	}
	write(phone, `{"type":"aw_off"}`) 
	watch := open("aw_watch", anima.Normal)
	write(watch, `{"type":"aw_mind"}`) 
	write(phone, `{"type":"aw_set","mode":2}`)
	check(watch, anima.Free)
	check(phone, anima.Free)
	
	raw := make([]byte, 30)
	raw[0] = 22
	raw[4] = 1
	raw[5] = 80
	raw[10] = 1
	write(watch, `{"type":"aw","b":"`+base64.StdEncoding.EncodeToString(raw)+`"}`)
	var a anima.Action
	if err := watch.ReadJSON(&a); err != nil || a.Type != "aw_act" || a.T != 22 || a.Active {
		t.Fatal(a, err)
	}
	write(watch, `{"type":"aw_set","mode":1}`)
	check(phone, anima.Quiet)
	check(watch, anima.Quiet)
	write(watch, `{"type":"ping"}`)
	if err := watch.ReadJSON(&a); err != nil || a.Type != "pong" {
		t.Fatal(a, err)
	}
	phone.Close()
	reconnected := open("aw_begin", anima.Quiet)
	write(reconnected, `{"type":"aw_set","mode":0}`)
	check(reconnected, anima.Normal)
	check(watch, anima.Normal)
}
