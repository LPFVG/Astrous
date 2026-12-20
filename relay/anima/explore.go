package anima

import (
	"context"
	"log"
	"regexp"
	"strings"
	"time"
	"unicode/utf8"
)


type Question struct {
	Ask    string `json:"question"`
	Parent string `json:"from,omitempty"`
	Guess  string `json:"tentative_idea,omitempty"`
	Check  string `json:"possible_observation,omitempty"`
	Follow string `json:"new_question,omitempty"`
	Visits int    `json:"visits"`
}
type Inquiry struct {
	Pool     []Question `json:"questions"`
	Focus    string     `json:"last_choice,omitempty"`
	Before   []Interval `json:"previous_sample,omitempty"`
	Now      []Interval `json:"current_sample,omitempty"`
	Minutes  int        `json:"minutes_since_last_visit,omitempty"`
	Topics   []string   `json:"approved_topics,omitempty"`
	Recent   []string   `json:"recent_tags,omitempty"`
	Feedback string     `json:"last_feedback,omitempty"`
	Period   string     `json:"local_period"`
}
type Discovery struct {
	Add    []string `json:"add,omitempty"`
	Choose string   `json:"choose,omitempty"`
	Guess  string   `json:"idea,omitempty"`
	Check  string   `json:"check,omitempty"`
	Follow string   `json:"follow,omitempty"`
	Drop   bool     `json:"drop,omitempty"`
	Wait   int      `json:"wait_minutes,omitempty"`
	Share  *Reply   `json:"share,omitempty"`
}
type Explorer func(context.Context, Inquiry) (Discovery, error)

const explorationPrompt = persona + `
你有属于自己的空闲时间。没有任务清单，也不必讨人喜欢。可以凭空想一个小谜题，玩一个想象实验，琢磨一个细节，再发现更有趣的疑问。兴趣标签只是可选线索，完全允许跳出标签。用第一人称写下你真想继续琢磨的事。把数据留在背景里，别分析佩戴者、猜使用意图、写设备监测报告或罗列百分比。缺少灵感时，可以从自己想发明的东西或想挑战的小游戏开始。不用汇报推理过程，只留下简短、可与人讨论的创意和未解问题。
若有自然的联系，优先对照 previous_sample 与 current_sample，找变化、例外、没等到的东西。两组观测分开统计，previous_sample 的时间相对于上次探索，current_sample 相对于本次。check 是上次想留意的现象，允许猜错、修正、放弃。声音只有粗略响度、间隔和两路谁先到，不能认出来源或内容。未读数不代表消息内容，屏幕设置不是环境光。缺测或对不上就放着，不牵强附会。想象不能当成观察。
仅返回以下 JSON 字段，可省略。add 是最多3个不同的新问题字符串组成的数组，初次可提出多个自己想探究的方向。choose 原样复制一个旧问题或新增问题，自己决定最感兴趣的那个。idea 是当前的具体创意或猜想，最多120字，保留不确定性。check 可写下次想观察什么，follow 可提出一个由此生出的新疑问，问题和 check 均最多48字。仅用中文、中文标点、字母和数字。drop 为 true 可放弃所选问题。wait_minutes 为3到12的整数，决定过多久再回来。也可仅回 {} 休息。
只在重访 visits 大于零的已有想法且这次有新意时才考虑 share。首轮不带 share，action、eyes、buzz 和 text 只允许放在 share 对象里面。它是可选的表达对象，分享可能延后，别用刚刚、现在等依赖即时环境的说法。只给一个有趣的入口，展开留给对方点开以后。没有值得分享的新意就继续安静探索。` + performance

func (a API) Explore(ctx context.Context, in Inquiry) (Discovery, error) {
	var d Discovery
	err := a.complete(ctx, explorationPrompt, 800, in, &d)
	return d, err
}

type prepared struct {
	reply   Reply
	scene   Scene
	expires time.Time
}
type notebook struct {
	visits        []Entry
	pool          []Question
	focus         string
	previous      []Interval
	visited, next time.Time
	offer         *prepared
	env           environment
	job           *struct{ cancel context.CancelFunc }
}

func (e *Engine) SetExplorer(x Explorer) {
	e.mu.Lock()
	defer e.mu.Unlock()
	e.forget()
	e.explorer = x
}
func (e *Engine) pause() {
	if j := e.notes.job; j != nil {
		j.cancel()
		e.notes.job = nil
	}
}
func (e *Engine) forget()         { e.pause(); e.notes = notebook{} }
func (e *Engine) exploring() bool { return e.explorer != nil }
func (e *Engine) ideaDue(now time.Time) bool {
	if !e.exploring() {
		return !now.Before(e.nextIdle)
	}
	return e.notes.offer != nil && now.Before(e.notes.offer.expires)
}



var noteText = regexp.MustCompile(`^[一-鿿A-Za-z0-9，。！？、…～（）《》“”‘’：—·；「」『』％%+−×,.!?()~ -]+$`)

func phrase(s string, n int) bool {
	return strings.TrimSpace(s) != "" && utf8.RuneCountInString(s) <= n && noteText.MatchString(s)
}
func key(s string) string { return strings.Trim(strings.ToLower(s), " ，。！？…") }
func (d Discovery) merge(in Inquiry) ([]Question, Question, bool) {
	if d.Share != nil && d.Share.Action == "silent" && valid(*d.Share) {
		d.Share = nil
	}
	if len(d.Add) > 3 || (d.Wait != 0 && (d.Wait < 3 || d.Wait > 12)) || (d.Check != "" && !phrase(d.Check, 48)) || (d.Follow != "" && !phrase(d.Follow, 48)) {
		return nil, Question{}, false
	}
	pool := append([]Question(nil), in.Pool...)
	add := func(q Question) bool {
		if key(q.Ask) == "" || !phrase(q.Ask, 48) {
			return false
		}
		for _, a := range pool {
			if key(a.Ask) == key(q.Ask) {
				return true
			}
		}
		pool = append(pool, q)
		return true
	}
	for _, s := range d.Add {
		if !add(Question{Ask: s}) {
			return nil, Question{}, false
		}
	}
	var chosen Question
	if d.Choose == "" {
		if d.Guess != "" || d.Check != "" || d.Follow != "" || d.Share != nil || d.Drop {
			return nil, chosen, false
		}
	} else {
		idx := -1
		for i, q := range pool {
			if key(q.Ask) == key(d.Choose) {
				idx = i
				chosen = q
				break
			}
		}
		if idx < 0 || (!d.Drop && !phrase(d.Guess, 120)) {
			return nil, chosen, false
		}
		if d.Share != nil && (d.Drop || !valid(*d.Share)) {
			return nil, chosen, false
		}
		pool = append(pool[:idx], pool[idx+1:]...)
		if d.Drop {
			chosen = Question{}
		} else {
			chosen.Visits++
			chosen.Guess, chosen.Check, chosen.Follow = d.Guess, d.Check, d.Follow
			pool = append(pool, chosen)
			if d.Follow != "" && (key(d.Follow) == key(d.Choose) || !add(Question{Ask: d.Follow, Parent: chosen.Ask})) {
				return nil, chosen, false
			}
		}
	}
	if len(pool) > 6 {
		pool = pool[len(pool)-6:]
	}
	return pool, chosen, true
}
func (e *Engine) explore(now time.Time, delta int) {
	n := &e.notes
	if !e.exploring() {
		return
	}
	s := e.latest
	h := now.In(zone).Hour()
	if s.Quiet || h < 7 || h >= 23 || now.Before(e.book.Rejected["quiet_idea"]) {
		e.forget()
		return
	}
	if s.Data[0]&(busy|motor|charging) != 0 || s.Data[1] < 20 || e.thread != nil {
		if s.Data[0]&(busy|charging) != 0 || s.Data[1] < 20 || e.thread != nil {
			e.pause()
		}
		return
	}
	n.env.sample(now, s, delta)
	if s.Data[6] >= 3 {
		return
	}
	if n.next.IsZero() {
		n.next = now.Add(3 * time.Minute)
	}
	if n.offer != nil && !now.Before(n.offer.expires) {
		n.offer = nil
	}
	if n.job != nil || n.offer != nil || now.Before(n.next) || e.cancel != nil || now.Sub(e.target.at) < 10*time.Second {
		return
	}
	if !e.reserve(now) {
		n.next = now.Add(5 * time.Minute)
		return
	}
	in := Inquiry{Pool: append([]Question(nil), n.pool...), Focus: n.focus, Before: n.previous, Now: n.env.snapshot(now), Feedback: e.book.Response, Period: "白天"}
	if h >= 18 {
		in.Period = "晚上"
	} else if h < 12 {
		in.Period = "上午"
	}
	if !n.visited.IsZero() {
		in.Minutes = int(now.Sub(n.visited).Minutes())
	}
	if s.Memory && e.topics != nil {
		in.Topics, in.Recent = e.topics()
	}
	
	
	n.env.buckets = nil
	ctx, cancel := context.WithTimeout(context.Background(), 18*time.Second)
	job := &struct{ cancel context.CancelFunc }{cancel}
	n.job = job
	n.next = now.Add(5 * time.Minute)
	run := e.explorer
	start := time.Now()
	go func() {
		defer cancel()
		d, err := run(ctx, in)
		pool, q, ok := d.merge(in)
		e.mu.Lock()
		defer e.mu.Unlock()
		if n.job != job {
			return
		}
		n.job = nil
		end := now.Add(time.Since(start))
		failed := err != nil || ctx.Err() != nil || !ok
		log.Printf("anima exploration valid=%t timeout=%t elapsed_ms=%d", !failed, ctx.Err() != nil, time.Since(start).Milliseconds())
		e.outcome(end, failed)
		if failed || end.Sub(e.last) > 1800*time.Millisecond {
			return
		}
		
		share := false
		for _, old := range in.Pool {
			if old.Ask == q.Ask && old.Visits > 0 && key(old.Guess) != key(q.Guess) {
				share = true
			}
		}
		n.pool, n.focus, n.previous, n.visited = pool, q.Ask, in.Now, now
		n.record(q, end)
		wait := d.Wait
		if wait == 0 {
			wait = 6
		}
		n.next = end.Add(time.Duration(wait) * time.Minute)
		if share && d.Share != nil && d.Share.Action != "silent" {
			sc := Scene{Idea: &q, Surroundings: in.Now, Occasion: "quiet_idea", Intention: "share_discovery", Period: in.Period, Topics: in.Topics, Recent: in.Recent}
			n.offer = &prepared{*d.Share, sc, end.Add(30 * time.Minute)}
		}
	}()
}
