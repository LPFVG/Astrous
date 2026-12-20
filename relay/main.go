package main

import (
	"dsrelay/anima"
	"bytes"
	"crypto/rand"
	"crypto/sha256"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"html"
	"image"
	_ "image/jpeg"
	_ "image/png"
	"io"
	"log"
	"math"
	"net"
	"net/http"
	"net/url"
	"os/exec"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"sync"
	"time"

	"github.com/gorilla/websocket"
)

type message struct {
	Role    string `json:"role"`
	Content string `json:"content"`
}

type toolCall struct {
	ID       string `json:"id"`
	Type     string `json:"type"`
	Function struct {
		Name      string `json:"name"`
		Arguments string `json:"arguments"`
	} `json:"function"`
}

type apiMessage struct {
	Role             string     `json:"role"`
	Content          any        `json:"content,omitempty"`
	ReasoningContent string     `json:"reasoning_content,omitempty"`
	ToolCalls        []toolCall `json:"tool_calls,omitempty"`
}

type usage struct {
	PromptTokens          int `json:"prompt_tokens"`
	CompletionTokens      int `json:"completion_tokens"`
	PromptCacheHitTokens  int `json:"prompt_cache_hit_tokens"`
	PromptCacheMissTokens int `json:"prompt_cache_miss_tokens"`
	TotalTokens           int `json:"total_tokens"`
}

type apRssi struct {
	SSID string `json:"ssid"`
	RSSI int    `json:"rssi"`
}

type clientFrame struct {
	Packed string `json:"b,omitempty"`
	Mode   *int   `json:"mode,omitempty"`
	anima.Sample
	Round    int             `json:"n,omitempty"`
	Type     string          `json:"type"`
	MAC      string          `json:"mac,omitempty"`
	APs      []apRssi        `json:"aps,omitempty"`
	PCM      string          `json:"pcm,omitempty"`
	Text     string          `json:"text"`
	Action   string          `json:"action"`
	DX       int             `json:"dx"`
	DY       int             `json:"dy"`
	Wheel    int             `json:"wheel"`
	Button   int             `json:"button"`
	Messages []message       `json:"messages,omitempty"`
	Device   json.RawMessage `json:"device,omitempty"`
}

type serverFrame struct {
	Type    string        `json:"type"`
	Content string        `json:"content,omitempty"`
	Message string        `json:"message,omitempty"`
	Scripts []ScriptEntry `json:"scripts,omitempty"`
}

type ScriptEntry struct {
	ID   int    `json:"id"`
	Name string `json:"name"`
	Body string `json:"body"`
}

type pcFrame struct {
	Type    string         `json:"type"`
	ID      string         `json:"id,omitempty"`
	Action  string         `json:"action,omitempty"`
	App     string         `json:"app,omitempty"`
	Args    map[string]any `json:"args,omitempty"`
	OK      bool           `json:"ok,omitempty"`
	Message string         `json:"message,omitempty"`
	Image   string         `json:"image,omitempty"`
}

type pcClient struct {
	id       string
	alias    string
	conn     *websocket.Conn
	mu       sync.Mutex
	lastSeen int64
	rssi     int
	host     string
	version  string
	remote   string
	hotspot  string
}

type pcSavedInfo struct {
	Alias    string `json:"alias"`
	LastSeen int64  `json:"last_seen"`
	Host     string `json:"host,omitempty"`
	Version  string `json:"version,omitempty"`
	RSSI     int    `json:"rssi,omitempty"`
	Hotspot  string `json:"hotspot,omitempty"`
}

type logEntry struct {
	Time int64          `json:"time"`
	Kind string         `json:"kind"`
	Msg  string         `json:"msg"`
	Data map[string]any `json:"data,omitempty"`
}

type pcResult struct {
	OK      bool
	Message string
	Image   string
}

var (
	pcMu      sync.Mutex
	pcClients = map[string]*pcClient{}
	pcWait    = map[string]chan pcResult{}
)

type Session struct {
	mu      sync.Mutex
	History []map[string]any `json:"history"`
	Updated int64            `json:"updated"`
}

var (
	apiKey       = os.Getenv("DEEPSEEK_API_KEY")
	relayToken   = os.Getenv("RELAY_TOKEN")
	pcToken      = os.Getenv("PC_TOKEN")
	baseURL      = envOr("DEEPSEEK_BASE", "https://api.deepseek.com")
	model        = envOr("DEEPSEEK_MODEL", "deepseek-chat")
	visionModel  = envOr("VISION_MODEL", envOr("DEEPSEEK_VISION_MODEL", envOr("DEEPSEEK_MODEL", "deepseek-chat")))
	visionBase   = envOr("VISION_BASE", baseURL)
	visionKey    = envOr("VISION_API_KEY", apiKey)
	listen       = envOr("LISTEN", "127.0.0.1:8080")
	compactAt    = envInt("COMPACT_AT_TOKENS", 42000)
	contextLimit = envInt("CONTEXT_LIMIT_TOKENS", 60000)
	httpClient   = &http.Client{Timeout: 60 * time.Second}
	upgrader     = websocket.Upgrader{ReadBufferSize: 4096, WriteBufferSize: 4096,
		CheckOrigin: func(*http.Request) bool { return true }}

	sessionMu sync.Mutex
	sessions  = map[string]*Session{}
)

const sessionDir = "/var/lib/ds-relay/sessions"
const memoryFile = "/var/lib/ds-relay/memory.json"
const scriptFile = "/var/lib/ds-relay/scripts.json"
const pcsFile = "/var/lib/ds-relay/pcs.json"
const eventsFile = "/var/lib/ds-relay/events.jsonl"

type memoryStore map[string]map[string]string
type scriptStore map[string]map[string]ScriptEntry

var (
	storeMu    sync.Mutex
	memories   = memoryStore{}
	cloudScripts = scriptStore{}
	scriptTests = map[string]map[string]bool{}
	pcSaved     = map[string]pcSavedInfo{}
	watchSeen   = map[string]int64{}
	watchProx   = map[string]map[string]int{}
	watchProxAt = map[string]int64{}
	logs        []logEntry
	logMu       sync.Mutex
	serverStart = time.Now()
	pcCommands  = 0
	pcErrors    = 0
)

var systemPrompt = envOr("SYSTEM_PROMPT",
	"You are a concise assistant on a small smartwatch. Reply in the user's language, at most 90 Chinese characters or 60 English words. Never output emoji, emoticons, or decorative Unicode symbols. Use the tools for weather, web search, web pages or watch status. For weather, omit city unless the user explicitly names one. Do not mention tools or JSON.")

var (
	designSkill   = ""
	eyeSkill      = ""
	designRefs    = map[string]string{}
)

const checkpointPreamble = "This is an automatically generated checkpoint condensing an earlier span of the conversation to free up context. Treat the captured context as established background and build on it without restating it. Continue the task directly from the messages that follow, without acknowledging this checkpoint."

const compactInstruction = `You are now acting as a compaction engine for this AI coding assistant. Condense the conversation ABOVE into a structured checkpoint that lets another model resume the work with no loss of essential context.

Output EXACTLY the Markdown structure below: keep every section, in order. Use terse bullets, not prose paragraphs. Write "(none)" for an empty section — never drop a section.

## Primary Request and Intent
- [the user's original and evolving goals; quote verbatim where the exact wording matters]

## Key Technical Concepts
- [technologies, frameworks, patterns, and conventions in play]

## Files and Code
- [exact path: why it matters, key changes or snippets]

## Errors and Fixes
- [error: how it was resolved, plus any related user feedback]

## Pending Jobs
- [explicitly requested work not yet completed]

## Current Work
- [precisely what was in progress at this checkpoint]

## Next Step
- [the single next action, directly in line with the most recent request, or "(none)"]

## Critical Context
- [decisions and their rationale, constraints, user preferences, open questions, data needed to continue]

Rules:
- Write concise English engineering prose. Preserve exact file paths, commands, error strings, identifiers, numeric values, function signatures, and syntax fragments.
- Capture user feedback and explicit instructions faithfully, especially corrections.
- Do NOT mention this summarization request or that the context was compacted.
- Output only the checkpoint text: do not call any tool or take any other action.
- If the conversation already contains a <compacted-summary> block, it is a PRIOR checkpoint. Do not copy it forward verbatim: preserve still-true facts, drop stale ones, and merge newer information into a single consolidated summary under the same structure.`

func envOr(k, d string) string {
	if v := os.Getenv(k); v != "" {
		return v
	}
	return d
}
func envInt(k string, d int) int {
	if v := os.Getenv(k); v != "" {
		var n int
		if _, err := fmt.Sscanf(v, "%d", &n); err == nil && n > 0 {
			return n
		}
	}
	return d
}

func health(w http.ResponseWriter, r *http.Request) {
	w.Header().Set("Content-Type", "application/json")
	_ = json.NewEncoder(w).Encode(map[string]any{
		"ok": true, "model": model, "api_key_configured": apiKey != "",
		"token_required": relayToken != "", "tools": []string{"get_watch_status", "get_weather"},
		"compact_at_tokens": compactAt, "context_limit_tokens": contextLimit,
	})
}

func writeJSON(conn *websocket.Conn, mu *sync.Mutex, v any) error {
	mu.Lock()
	defer mu.Unlock()
	_ = conn.SetWriteDeadline(time.Now().Add(20 * time.Second))
	return conn.WriteJSON(v)
}

func stripEmoji(s string) string {
	
	
	
	var b strings.Builder
	for _, r := range s {
		keep := r == '\n' || r == '\r' || r == '\t' ||
			(r >= 0x20 && r <= 0x7E) ||
			(r >= 0xA0 && r <= 0xFF) ||
			(r >= 0x2000 && r <= 0x206F) ||
			(r >= 0x3000 && r <= 0x303F) ||
			(r >= 0x4E00 && r <= 0x9FFF) ||
			(r >= 0xFF00 && r <= 0xFFEF)
		if keep {
			b.WriteRune(r)
		}
	}
	return b.String()
}

func estimateTokens(history []map[string]any) int {
	total := 0
	for _, m := range history {
		total += 4
		switch v := m["content"].(type) {
		case string:
			for _, r := range v {
				if r >= 0x4E00 && r <= 0x9FFF {
					total += 1
				} else {
					total += 1 
				}
			}
		}
		if tc, ok := m["tool_calls"].([]toolCall); ok {
			total += len(tc) * 40
		} else if tc, ok := m["tool_calls"].([]any); ok {
			total += len(tc) * 40
		}
	}
	return total
}

func tools() []map[string]any {
	return []map[string]any{
		{"type": "function", "function": map[string]any{
			"name":        "get_watch_status",
			"description": "Read the latest telemetry reported by this watch: local time, uptime, free heap, PSRAM, WiFi SSID and RSSI.",
			"parameters":  map[string]any{"type": "object", "properties": map[string]any{}, "additionalProperties": false},
		}},
		{"type": "function", "function": map[string]any{
			"name":        "web_search",
			"description": "Search the public web for current information. Returns result titles, URLs and snippets.",
			"parameters": map[string]any{
				"type":       "object",
				"properties": map[string]any{"query": map[string]any{"type": "string", "description": "Search query"}},
				"required":   []string{"query"}, "additionalProperties": false,
			},
		}},
		{"type": "function", "function": map[string]any{
			"name":        "fetch_url",
			"description": "Fetch a public http/https page and return its readable text. Use after web_search when a snippet is insufficient.",
			"parameters": map[string]any{
				"type":       "object",
				"properties": map[string]any{"url": map[string]any{"type": "string", "description": "Public http/https URL"}},
				"required":   []string{"url"}, "additionalProperties": false,
			},
		}},
		{"type": "function", "function": map[string]any{
			"name":        "pc_command",
			"description": "Control ONE paired Windows PC. Supports: open_app, media_*, volume_*, mute, lock_screen, screenshot; and full ClawSeewo tools run_command (PowerShell), ui_scan, ui_click, ui_type, win_list, win_activate, win_close, type_text, press_keys, mouse, wait, ai_click (x,y). pc may be a stable id, permanent alias, or nearest (watch's latest WiFi hotspot scan picks strongest PC hotspot). Use run_command for file/desktop tasks, UIA tools for GUI, and ai_click after pc_look.",
			"parameters": map[string]any{
				"type": "object",
				"properties": map[string]any{
					"action": map[string]any{"type": "string", "description": "Action/tool name, e.g. run_command, ui_scan, ui_click, open_app, media_next, screenshot"},
					"app":    map[string]any{"type": "string", "description": "Only for open_app: browser, edge, chrome, vscode, explorer, notepad, calculator, spotify"},
					"args":   map[string]any{"type": "object", "description": "Tool arguments. run_command: {command,timeoutMs}; ui_click: {text|name|id|x,y}; ui_type: {text}; type_text: {text}; press_keys: {keys:[...]}; mouse: {op, x,y, button, direction,clicks}; wait: {ms}"},
					"pc":     map[string]any{"type": "string", "description": "Optional PC id, defaults to default."},
				},
				"required": []string{"action"}, "additionalProperties": true,
			},
		}},
		{"type": "function", "function": map[string]any{
			"name":        "memory_set",
			"description": "Save or update one permanent memory field for this user. Use it to remember durable facts: name, location, preferences, work, people, devices, routines. Stored in the cloud and injected into every future prompt. Do not store transient details.",
			"parameters": map[string]any{
				"type": "object",
				"properties": map[string]any{
					"field": map[string]any{"type": "string", "description": "Short field name, e.g. name, location, preferences, work, notes"},
					"value": map[string]any{"type": "string", "description": "What to remember, concise and factual."},
				},
				"required": []string{"field", "value"}, "additionalProperties": false,
			},
		}},
		{"type": "function", "function": map[string]any{
			"name":        "memory_delete",
			"description": "Delete one permanent memory field for this user.",
			"parameters": map[string]any{
				"type": "object",
				"properties": map[string]any{"field": map[string]any{"type": "string"}},
				"required": []string{"field"}, "additionalProperties": false,
			},
		}},
		{"type": "function", "function": map[string]any{
			"name":        "memory_list",
			"description": "Read all permanent memory fields for this user.",
			"parameters":  map[string]any{"type": "object", "properties": map[string]any{}, "additionalProperties": false},
		}},
		{"type": "function", "function": map[string]any{
			"name":        "script_save",
			"description": "Save or update a watch script in the cloud script library. The watch downloads it via its Scripts tab. Script lines: vibrate ms; delay ms; eye neutral/happy/sad/surprised/wink/sleep; say text; aod; wake.",
			"parameters": map[string]any{
				"type": "object",
				"properties": map[string]any{
					"id":   map[string]any{"type": "integer", "description": "Optional script number; server assigns next if omitted."},
					"name": map[string]any{"type": "string", "description": "Short script name shown on the watch."},
					"body": map[string]any{"type": "string", "description": "One command per line. Call script_test first."},
					"requirement": map[string]any{"type": "string", "description": "The user's original requirement; used if script_save auto-tests the body."},
				},
				"required": []string{"name", "body"}, "additionalProperties": false,
			},
		}},
		{"type": "function", "function": map[string]any{
			"name":        "script_test",
			"description": "Dry-run a watch script in the server simulator. Validates syntax/commands/UI/button bindings, returns the simulated timeline. Always call this before script_save when writing or changing a script.",
			"parameters": map[string]any{
				"type": "object",
				"properties": map[string]any{
					"name":        map[string]any{"type": "string"},
					"body":        map[string]any{"type": "string"},
					"requirement": map[string]any{"type": "string", "description": "The user's original requirement, used by the reviewer to check the simulated UI/actions match the intent."},
				},
				"required": []string{"body", "requirement"}, "additionalProperties": false,
			},
		}},
		{"type": "function", "function": map[string]any{
			"name":        "script_list",
			"description": "List the user's cloud watch scripts.",
			"parameters":  map[string]any{"type": "object", "properties": map[string]any{}, "additionalProperties": false},
		}},
		{"type": "function", "function": map[string]any{
			"name":        "script_delete",
			"description": "Delete a cloud watch script by name.",
			"parameters": map[string]any{
				"type": "object",
				"properties": map[string]any{"name": map[string]any{"type": "string"}},
				"required": []string{"name"}, "additionalProperties": false,
			},
		}},
		{"type": "function", "function": map[string]any{
			"name":        "pc_look",
			"description": "Capture the paired PC's current screen and inspect it visually with a vision model. Use this whenever the user asks you to look at the screen or click something by sight. Returns a description of visible windows, text and clickable controls. Follow up with pc_command ui_click (by text/name) or ai_click (x,y).",
			"parameters": map[string]any{
				"type": "object",
				"properties": map[string]any{
					"question": map[string]any{"type": "string", "description": "What to look for on screen, e.g. find the Save button"},
					"pc":       map[string]any{"type": "string", "description": "PC id, alias, or nearest."},
				},
				"additionalProperties": false,
			},
		}},
		{"type": "function", "function": map[string]any{
			"name":        "pc_list",
			"description": "List all known PCs with stable id, permanent alias, online state, last seen, reported WiFi RSSI and host. Use this before controlling a multi-PC setup or when asked which computers are connected.",
			"parameters":  map[string]any{"type": "object", "properties": map[string]any{}, "additionalProperties": false},
		}},
		{"type": "function", "function": map[string]any{
			"name":        "pc_rename",
			"description": "Give a PC a permanent alias. The PC keeps its stable id across reconnects; after this, pc_command can target the alias. Use when the user says a newly connected PC should be remembered as a name.",
			"parameters": map[string]any{
				"type": "object",
				"properties": map[string]any{
					"pc":   map[string]any{"type": "string", "description": "PC id or current alias"},
					"name": map[string]any{"type": "string", "description": "Permanent alias, e.g. 书房电脑"},
				},
				"required": []string{"pc", "name"}, "additionalProperties": false,
			},
		}},
		{"type": "function", "function": map[string]any{
			"name":        "get_logs",
			"description": "Read recent relay/server connection and command logs. Use to diagnose PC connections, disconnects, command failures and recent actions.",
			"parameters": map[string]any{
				"type": "object",
				"properties": map[string]any{
					"limit": map[string]any{"type": "integer", "description": "Max entries, default 30, max 200"},
					"kind":  map[string]any{"type": "string", "description": "Optional filter: pc_connect, pc_disconnect, pc_command, pc_result, ws_connect, ws_disconnect, tool, error"},
				},
				"additionalProperties": false,
			},
		}},
		{"type": "function", "function": map[string]any{
			"name":        "get_diagnostics",
			"description": "Get server uptime, online PC count, watch session count, command/error counters and nearest PC estimate.",
			"parameters":  map[string]any{"type": "object", "properties": map[string]any{}, "additionalProperties": false},
		}},
		{"type": "function", "function": map[string]any{
			"name":        "pc_status",
			"description": "Check whether the user's PC agent is online.",
			"parameters":  map[string]any{"type": "object", "properties": map[string]any{}, "additionalProperties": false},
		}},
		{"type": "function", "function": map[string]any{
			"name":        "design_reference",
			"description": "Read one reference of the apple-interface-design skill (foundations, platforms, resources, or full skill). Use when designing or reviewing watch script UI.",
			"parameters": map[string]any{
				"type": "object",
				"properties": map[string]any{
					"name": map[string]any{"type": "string", "enum": []string{"skill", "foundations", "platforms", "resources"}},
				},
				"required": []string{"name"}, "additionalProperties": false,
			},
		}},
		{"type": "function", "function": map[string]any{
			"name":        "get_weather",
			"description": "Get current weather and today's temperature range for a city. Omit city to use the watch's current IP-based location.",
			"parameters": map[string]any{
				"type":                 "object",
				"properties":           map[string]any{"city": map[string]any{"type": "string", "description": "Optional Chinese city name. Omit for the current location."}},
				"additionalProperties": false,
			},
		}},
	}
}

func callModel(history []map[string]any, useTools bool, toolChoice string) (apiMessage, usage, error) {
	return callModelName(history, useTools, toolChoice, model)
}

func callModelName(history []map[string]any, useTools bool, toolChoice string, modelName string) (apiMessage, usage, error) {
	return callModelAt(baseURL, apiKey, history, useTools, toolChoice, modelName)
}

func callVisionModel(history []map[string]any) (apiMessage, usage, error) {
	return callModelAt(visionBase, visionKey, history, false, "", visionModel)
}

func callModelAt(endpointBase, endpointKey string, history []map[string]any, useTools bool, toolChoice string, modelName string) (apiMessage, usage, error) {
	var u usage
	if endpointKey == "" {
		return apiMessage{}, u, errors.New("server missing model API key")
	}
	payload := map[string]any{
		"model": modelName, "messages": history, "stream": false,
		"thinking":         map[string]any{"type": "enabled"},
		"reasoning_effort": "high",
	}
	if useTools {
		payload["tools"] = tools()
		if toolChoice != "" {
			payload["tool_choice"] = toolChoice
		}
	}
	body, _ := json.Marshal(payload)
	req, err := http.NewRequest(http.MethodPost, strings.TrimRight(endpointBase, "/")+"/chat/completions", bytes.NewReader(body))
	if err != nil {
		return apiMessage{}, u, err
	}
	req.Header.Set("Authorization", "Bearer "+endpointKey)
	req.Header.Set("Content-Type", "application/json")
	resp, err := httpClient.Do(req)
	if err != nil {
		return apiMessage{}, u, err
	}
	defer resp.Body.Close()
	b, _ := io.ReadAll(io.LimitReader(resp.Body, 1<<20))
	if resp.StatusCode != http.StatusOK {
		return apiMessage{}, u, fmt.Errorf("deepseek http %d: %s", resp.StatusCode, strings.TrimSpace(string(b)))
	}
	var r struct {
		Choices []struct {
			Message apiMessage `json:"message"`
		} `json:"choices"`
		Usage usage `json:"usage"`
	}
	if err := json.Unmarshal(b, &r); err != nil {
		return apiMessage{}, u, err
	}
	if len(r.Choices) == 0 {
		return apiMessage{}, r.Usage, errors.New("deepseek returned no choices")
	}
	return r.Choices[0].Message, r.Usage, nil
}

func imageDims(dataURL string) (int, int) {
	if i := strings.Index(dataURL, ","); i >= 0 {
		dataURL = dataURL[i+1:]
	}
	raw, err := base64.StdEncoding.DecodeString(dataURL)
	if err != nil {
		return 0, 0
	}
	cfg, _, err := image.DecodeConfig(bytes.NewReader(raw))
	if err != nil {
		return 0, 0
	}
	return cfg.Width, cfg.Height
}

func describeImage(dataURL, question string) (string, error) {
	if dataURL == "" {
		return "", errors.New("empty screenshot")
	}
	if !strings.HasPrefix(dataURL, "data:") {
		dataURL = "data:image/jpeg;base64," + dataURL
	}
	q := strings.TrimSpace(question)
	if q == "" {
		q = "Describe what is currently visible on this Windows desktop. List windows, important text, and any clickable controls."
	}
	q += " The image is the full desktop screenshot at original resolution; give clickable targets with their visible text labels first, and give coordinates in original screenshot pixels when asked to click. Be concise."
	msgs := []map[string]any{{"role": "user", "content": []map[string]any{
		{"type": "text", "text": q},
		{"type": "image_url", "image_url": map[string]any{"url": dataURL}},
	}}}
	msg, u, err := callVisionModel(msgs)
	if err != nil {
		return "", err
	}
	content, _ := msg.Content.(string)
	log.Printf("vision model=%s prompt=%d completion=%d", visionModel, u.PromptTokens, u.CompletionTokens)
	return strings.TrimSpace(stripEmoji(content)), nil
}

func getJSON(u string, out any) error {
	resp, err := httpClient.Get(u)
	if err != nil {
		return err
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return fmt.Errorf("http %d", resp.StatusCode)
	}
	return json.NewDecoder(io.LimitReader(resp.Body, 1<<20)).Decode(out)
}

func weatherCode(code int) string {
	switch code {
	case 0:
		return "晴"
	case 1:
		return "大部晴朗"
	case 2:
		return "局部多云"
	case 3:
		return "阴"
	case 45, 48:
		return "雾"
	case 51, 53, 55, 56, 57:
		return "毛毛雨"
	case 61, 63, 65, 66, 67:
		return "雨"
	case 71, 73, 75, 77:
		return "雪"
	case 80, 81, 82:
		return "阵雨"
	case 85, 86:
		return "阵雪"
	case 95, 96, 99:
		return "雷雨"
	default:
		return "未知"
	}
}

type ipGeo struct {
	City string
	Lat  float64
	Lon  float64
	At   time.Time
}

var geoMu sync.Mutex
var geoCache = map[string]ipGeo{}

func isPrivateIP(ip net.IP) bool {
	return ip == nil || ip.IsLoopback() || ip.IsPrivate() || ip.IsLinkLocalUnicast() ||
		ip.IsLinkLocalMulticast() || ip.IsUnspecified()
}

func geoCity(clientIP string) (string, float64, float64) {
	ip := net.ParseIP(strings.TrimSpace(clientIP))
	if isPrivateIP(ip) {
		return "", 0, 0
	}
	geoMu.Lock()
	if g, ok := geoCache[clientIP]; ok && time.Since(g.At) < time.Hour {
		geoMu.Unlock()
		return g.City, g.Lat, g.Lon
	}
	geoMu.Unlock()
	u := "http://ip-api.com/json/" + url.PathEscape(clientIP) + "?fields=status,country,regionName,city,lat,lon&lang=zh-CN"
	req, _ := http.NewRequest(http.MethodGet, u, nil)
	req.Header.Set("User-Agent", "Astrous/1.0")
	resp, err := httpClient.Do(req)
	if err != nil {
		return "", 0, 0
	}
	defer resp.Body.Close()
	var r struct {
		Status string  `json:"status"`
		City   string  `json:"city"`
		Region string  `json:"regionName"`
		Lat    float64 `json:"lat"`
		Lon    float64 `json:"lon"`
	}
	if json.NewDecoder(resp.Body).Decode(&r) != nil || r.Status != "success" || r.City == "" {
		return "", 0, 0
	}
	g := ipGeo{City: r.City, Lat: r.Lat, Lon: r.Lon, At: time.Now()}
	geoMu.Lock()
	geoCache[clientIP] = g
	geoMu.Unlock()
	return g.City, g.Lat, g.Lon
}

func getWeather(city string, clientIP string) string {
	city = strings.TrimSpace(city)
	var lat, lon float64
	if city == "" {
		city, lat, lon = geoCity(clientIP)
		if city == "" {
			return "无法根据当前网络 IP 定位城市，请说出城市名。"
		}
	}
	if lat == 0 && lon == 0 {
		var geo struct {
			Results []struct {
				Name      string  `json:"name"`
				Country   string  `json:"country"`
				Latitude  float64 `json:"latitude"`
				Longitude float64 `json:"longitude"`
			} `json:"results"`
		}
		gu := "https://geocoding-api.open-meteo.com/v1/search?count=1&language=zh&format=json&name=" + url.QueryEscape(city)
		if err := getJSON(gu, &geo); err != nil || len(geo.Results) == 0 {
			return "没有找到这个城市"
		}
		lat = geo.Results[0].Latitude
		lon = geo.Results[0].Longitude
		if geo.Results[0].Name != "" {
			city = geo.Results[0].Name
		}
	}
	var fc struct {
		Current struct {
			Temperature float64 `json:"temperature_2m"`
			Humidity    float64 `json:"relative_humidity_2m"`
			Code        int     `json:"weather_code"`
			Wind        float64 `json:"wind_speed_10m"`
		} `json:"current"`
		Daily struct {
			Max []float64 `json:"temperature_2m_max"`
			Min []float64 `json:"temperature_2m_min"`
		} `json:"daily"`
	}
	fu := fmt.Sprintf("https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f&current=temperature_2m,relative_humidity_2m,weather_code,wind_speed_10m&daily=temperature_2m_max,temperature_2m_min&timezone=auto&forecast_days=1", lat, lon)
	if err := getJSON(fu, &fc); err != nil {
		return "天气服务暂时不可用"
	}
	hi, lo := math.NaN(), math.NaN()
	if len(fc.Daily.Max) > 0 {
		hi = fc.Daily.Max[0]
	}
	if len(fc.Daily.Min) > 0 {
		lo = fc.Daily.Min[0]
	}
	return fmt.Sprintf("%s现在%s，%.1f°C，湿度%.0f%%，风速%.1f km/h；今天 %.1f~%.1f°C。", city, weatherCode(fc.Current.Code), fc.Current.Temperature, fc.Current.Humidity, fc.Current.Wind, lo, hi)
}

func watchStatus(device map[string]any) string {
	if device == nil {
		return "还没有收到手表状态。"
	}
	b, _ := json.Marshal(device)
	return "手表最新状态：" + string(b)
}

func textOnly(s string) string {
	reScript := regexp.MustCompile(`(?is)<script.*?</script>|<style.*?</style>`)
	s = reScript.ReplaceAllString(s, " ")
	reTag := regexp.MustCompile(`(?s)<[^>]+>`)
	s = reTag.ReplaceAllString(s, " ")
	s = html.UnescapeString(s)
	s = regexp.MustCompile(`[ \t\r\f\v]+`).ReplaceAllString(s, " ")
	s = regexp.MustCompile(`\n[ \t]*`).ReplaceAllString(s, "\n")
	s = regexp.MustCompile(`\n{3,}`).ReplaceAllString(s, "\n\n")
	return strings.TrimSpace(s)
}

func webSearch(query string) string {
	query = strings.TrimSpace(query)
	if query == "" {
		return "搜索词为空"
	}
	u := "https://html.duckduckgo.com/html/?q=" + url.QueryEscape(query)
	req, err := http.NewRequest(http.MethodGet, u, nil)
	if err != nil {
		return "搜索服务不可用"
	}
	req.Header.Set("User-Agent", "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 Chrome/125 Safari/537.36")
	resp, err := httpClient.Do(req)
	if err != nil {
		return "搜索服务不可用"
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return "搜索服务不可用"
	}
	b, _ := io.ReadAll(io.LimitReader(resp.Body, 1<<20))
	body := string(b)
	reA := regexp.MustCompile(`(?is)<a[^>]+class="result__a"[^>]+href="([^"]+)"[^>]*>(.*?)</a>`)
	reS := regexp.MustCompile(`(?is)<a[^>]+class="result__snippet"[^>]*>(.*?)</a>`)
	links := reA.FindAllStringSubmatch(body, 6)
	snips := reS.FindAllStringSubmatch(body, 6)
	var out strings.Builder
	for i, m := range links {
		href := html.UnescapeString(m[1])
		if strings.Contains(href, "uddg=") {
			if pu, err := url.Parse(href); err == nil {
				if q := pu.Query().Get("uddg"); q != "" {
					href = q
				}
			}
		}
		title := textOnly(m[2])
		snippet := ""
		if i < len(snips) {
			snippet = textOnly(snips[i][1])
		}
		fmt.Fprintf(&out, "%d. %s\n%s\n%s\n", i+1, title, href, snippet)
	}
	if out.Len() == 0 {
		return "没有找到网页结果"
	}
	return stripEmoji(out.String())
}

func safePublicURL(raw string) (*url.URL, error) {
	u, err := url.Parse(strings.TrimSpace(raw))
	if err != nil || (u.Scheme != "http" && u.Scheme != "https") || u.Hostname() == "" {
		return nil, errors.New("only public http/https URLs are allowed")
	}
	ips, err := net.LookupIP(u.Hostname())
	if err != nil || len(ips) == 0 {
		return nil, errors.New("cannot resolve host")
	}
	for _, ip := range ips {
		if ip.IsLoopback() || ip.IsPrivate() || ip.IsLinkLocalUnicast() || ip.IsLinkLocalMulticast() || ip.IsUnspecified() {
			return nil, errors.New("private addresses are blocked")
		}
	}
	return u, nil
}

func fetchURL(raw string) string {
	u, err := safePublicURL(raw)
	if err != nil {
		return "URL 不允许：" + err.Error()
	}
	req, _ := http.NewRequest(http.MethodGet, u.String(), nil)
	req.Header.Set("User-Agent", "Mozilla/5.0 (compatible; Astrous/1.0)")
	resp, err := httpClient.Do(req)
	if err != nil {
		return "网页抓取失败"
	}
	defer resp.Body.Close()
	if resp.StatusCode < 200 || resp.StatusCode >= 300 {
		return fmt.Sprintf("网页返回 HTTP %d", resp.StatusCode)
	}
	b, _ := io.ReadAll(io.LimitReader(resp.Body, 2<<20))
	txt := textOnly(string(b))
	if len(txt) > 6000 {
		txt = txt[:6000] + "…"
	}
	if txt == "" {
		return "网页没有可读文本"
	}
	return stripEmoji(txt)
}

func getLogs(limit int, kind string) string {
	if limit <= 0 { limit = 30 }
	if limit > 200 { limit = 200 }
	logMu.Lock()
	defer logMu.Unlock()
	out := []logEntry{}
	for i := len(logs) - 1; i >= 0 && len(out) < limit; i-- {
		if kind != "" && logs[i].Kind != kind { continue }
		out = append(out, logs[i])
	}
	
	for i, j := 0, len(out)-1; i < j; i, j = i+1, j-1 { out[i], out[j] = out[j], out[i] }
	b, _ := json.MarshalIndent(out, "", "  ")
	return string(b)
}

func diagnosticsText() string {
	pcMu.Lock()
	online := len(pcClients)
	nearest := ""
	best := -999
	for id, c := range pcClients {
		if c.rssi > best { best = c.rssi; nearest = c.alias + "(" + id + ")" }
	}
	pcMu.Unlock()
	watchOnline := 0
	now := time.Now().Unix()
	for _, t := range watchSeen { if now-t < 120 { watchOnline++ } }
	logMu.Lock(); nlogs := len(logs); logMu.Unlock()
	b, _ := json.MarshalIndent(map[string]any{
		"uptime_s": int(time.Since(serverStart).Seconds()), "online_pcs": online,
		"online_watches": watchOnline, "pc_commands": pcCommands, "pc_errors": pcErrors,
		"log_entries": nlogs, "nearest_pc_estimate": nearest, "nearest_rssi": best,
	}, "", "  ")
	return string(b)
}

func metrics(w http.ResponseWriter, r *http.Request) {
	pcMu.Lock(); online := len(pcClients); pcMu.Unlock()
	now := time.Now().Unix(); watches := 0
	for _, t := range watchSeen { if now-t < 120 { watches++ } }
	logMu.Lock(); nl := len(logs); logMu.Unlock()
	fmt.Fprintf(w, "# Astrous relay metrics\nuptime_seconds %d\nonline_pcs %d\nonline_watches %d\npc_commands_total %d\npc_errors_total %d\nlog_entries %d\n",
		int(time.Since(serverStart).Seconds()), online, watches, pcCommands, pcErrors, nl)
}

func pcStatus() string {
	pcMu.Lock()
	if len(pcClients) == 0 { pcMu.Unlock(); return "电脑端不在线。请先运行 PC 执行节点。" }
	parts := []string{}
	for id, c := range pcClients {
		a := c.alias; if a == "" { a = id }
		parts = append(parts, a+"("+id+"), rssi="+fmt.Sprint(c.rssi))
	}
	pcMu.Unlock()
	return "电脑端在线：" + strings.Join(parts, "; ") + "\n" + pcListJSON()
}

func runPCCommand(pc, action, app string, args map[string]any, device map[string]any) string {
	allowed := map[string]bool{
		"open_app": true, "media_play_pause": true, "media_next": true, "media_prev": true,
		"volume_up": true, "volume_down": true, "mute": true, "lock_screen": true, "screenshot": true,
		
		"run_command": true, "ui_scan": true, "ui_click": true, "ui_type": true,
		"win_list": true, "win_activate": true, "win_close": true,
		"type_text": true, "press_keys": true, "mouse": true, "wait": true,
		"ai_click": true,
	}
	if !allowed[action] {
		return "不支持的电脑操作：" + action
	}
	if action == "open_app" && app == "" {
		if v, ok := args["app"].(string); ok {
			app = v
		}
	}
	if action == "open_app" && app == "" {
		return "打开应用需要提供 app"
	}
	c := findPCForDevice(pc, device)
	if c == nil {
		if pc == "default" || pc == "" {
			return "没有指定电脑或电脑不在线。有多台电脑时请用名字/编号或 nearest 指定目标。"
		}
		return "找不到电脑：" + pc + "。请调用 pc_list 查看在线设备。"
	}
	pcMu.Lock(); pcCommands++; pcMu.Unlock()
	reqID := fmt.Sprintf("%d", time.Now().UnixNano())
	ch := make(chan pcResult, 1)
	pcMu.Lock(); pcWait[reqID] = ch; pcMu.Unlock()
	if args == nil {
		args = map[string]any{}
	}
	
	
	if app != "" {
		if _, ok := args["app"]; !ok {
			args["app"] = app
		}
	}
	err := writeJSON(c.conn, &c.mu, pcFrame{Type: "command", ID: reqID, Action: action, App: app, Args: args})
	if err != nil {
		pcMu.Lock()
		delete(pcWait, reqID)
		pcMu.Unlock()
		return "指令发送失败"
	}
	timeout := 20 * time.Second
	if action == "run_command" {
		timeout = 35 * time.Second
	}
	select {
	case r := <-ch:
		if r.Message == "" {
			r.Message = "完成"
		}
		if !r.OK {
			return "电脑执行失败：" + r.Message
		}
		return "电脑：" + r.Message
	case <-time.After(timeout):
		pcMu.Lock()
		delete(pcWait, reqID)
		pcMu.Unlock()
		return "电脑端超时未响应"
	}
}
func pcSend(pc, action string, args map[string]any) {
	c := findPC(pc)
	if c == nil {
		return
	}
	_ = writeJSON(c.conn, &c.mu, pcFrame{Type: "command", Action: action, Args: args})
}

func pcCapture(pc string, device map[string]any) (pcResult, string) {
	c := findPCForDevice(pc, device)
	if c == nil {
		return pcResult{}, "找不到电脑：" + pc + "。请先运行 PC 执行节点并用 pc_list 查看。"
	}
	reqID := fmt.Sprintf("%d", time.Now().UnixNano())
	ch := make(chan pcResult, 1)
	pcMu.Lock(); pcWait[reqID] = ch; pcMu.Unlock()
	err := writeJSON(c.conn, &c.mu, pcFrame{Type: "command", ID: reqID, Action: "screenshot",
		Args: map[string]any{"kind": "vision"}})
	if err != nil {
		pcMu.Lock()
		delete(pcWait, reqID)
		pcMu.Unlock()
		return pcResult{}, "截图指令发送失败"
	}
	select {
	case r := <-ch:
		if !r.OK {
			return r, "截图失败：" + r.Message
		}
		return r, ""
	case <-time.After(45 * time.Second):
		pcMu.Lock()
		delete(pcWait, reqID)
		pcMu.Unlock()
		return pcResult{}, "电脑截图超时"
	}
}

func requirementFromArgs(args map[string]any) string {
	if v, ok := args["requirement"].(string); ok { return v }
	return ""
}

func executeTool(tc toolCall, device map[string]any, key string) string {
	var args map[string]any
	_ = json.Unmarshal([]byte(tc.Function.Arguments), &args)
	switch tc.Function.Name {
	case "design_reference":
		name, _ := args["name"].(string)
		if name == "skill" { return designSkill }
		if v, ok := designRefs[name]; ok { return v }
		return "未知设计参考：" + name
	case "get_watch_status":
		return watchStatus(device)
	case "get_weather":
		city := ""
		if v, ok := args["city"].(string); ok {
			city = v
		}
		clientIP := ""
		if v, ok := device["client_ip"].(string); ok {
			clientIP = v
		}
		return getWeather(city, clientIP)
	case "web_search":
		q := ""
		if v, ok := args["query"].(string); ok {
			q = v
		}
		return webSearch(q)
	case "fetch_url":
		u := ""
		if v, ok := args["url"].(string); ok {
			u = v
		}
		return fetchURL(u)
	case "pc_look":
		pc := "default"
		if v, ok := args["pc"].(string); ok && v != "" {
			pc = v
		}
		question, _ := args["question"].(string)
		r, errText := pcCapture(pc, device)
		if errText != "" {
			return errText
		}
		desc, err := describeImage(r.Image, question)
		if err != nil {
			return "截图已拿到，但视觉分析失败：" + err.Error()
		}
		w, h := imageDims(r.Image)
		if w > 0 && h > 0 {
			return fmt.Sprintf("屏幕视觉分析（截图原始分辨率 %dx%d，坐标请用此分辨率）：%s", w, h, desc)
		}
		return "屏幕视觉分析：" + desc
	case "pc_command":
		action := ""
		app := ""
		pc := "default"
		if v, ok := args["action"].(string); ok {
			action = v
		}
		if v, ok := args["app"].(string); ok {
			app = v
		}
		if v, ok := args["pc"].(string); ok && v != "" {
			pc = v
		}
		pcArgs, _ := args["args"].(map[string]any)
		if pcArgs == nil {
			pcArgs = map[string]any{}
		}
		return runPCCommand(pc, action, app, pcArgs, device)
	case "memory_set":
		field, _ := args["field"].(string)
		value, _ := args["value"].(string)
		return memorySet(key, field, value)
	case "memory_delete":
		field, _ := args["field"].(string)
		return memoryDelete(key, field)
	case "memory_list":
		return memoryList(key)
	case "script_save":
		name, _ := args["name"].(string)
		body, _ := args["body"].(string)
		id := 0
		if v, ok := args["id"].(float64); ok { id = int(v) }
		if !scriptTestPassed(key, body) {
			msg, err := simulateScript(body)
			if err != nil { return "脚本未保存（模拟失败）：" + msg }
			uiText, uiErr := simulateUI(body)
			if uiErr != "" { return "脚本未保存（UI 模拟失败）：" + uiErr }
			uiImage, renderErr := renderScriptUI(body)
			if renderErr != "" { return "脚本未保存（" + renderErr + "）" }
			review, pass := reviewSimulation(name, requirementFromArgs(args), msg, uiText, uiImage)
			if !pass { return "脚本未保存（AI 审查未通过）：\n" + review + "\n--- 模拟事件 ---\n" + msg + "\n--- UI ---\n" + uiText }
			scriptMarkPassed(key, body)
			log.Printf("script save auto-tested body_hash=%s", scriptBodyHash(body))
		}
		return scriptSave(key, name, body, id)
	case "script_test":
		name, _ := args["name"].(string)
		body, _ := args["body"].(string)
		requirement, _ := args["requirement"].(string)
		msg, err := simulateScript(body)
		if err != nil { return "模拟失败：" + msg }
		uiText, uiErr := simulateUI(body)
		if uiErr != "" { return "UI 模拟失败：" + uiErr }
		uiImage, renderErr := renderScriptUI(body)
		if renderErr != "" { return renderErr }
		review, pass := reviewSimulation(name, requirement, msg, uiText, uiImage)
		if !pass {
			return "模拟未通过（需要修改后再测）：\n" + review + "\n--- 模拟事件 ---\n" + msg + "\n--- UI ---\n" + uiText
		}
		scriptMarkPassed(key, body)
		return "模拟通过（test_id=" + scriptBodyHash(body) + "，可以调用 script_save 保存）：\n" + review + "\n--- 模拟事件 ---\n" + msg + "\n--- UI ---\n" + uiText
	case "script_list":
		return scriptListJSON(key)
	case "script_delete":
		name, _ := args["name"].(string)
		return scriptDelete(key, name)
	case "pc_list":
		return pcListJSON()
	case "pc_rename":
		pc, _ := args["pc"].(string)
		name, _ := args["name"].(string)
		return pcRename(pc, name)
	case "get_logs":
		limit := 30; if v, ok := args["limit"].(float64); ok { limit = int(v) }
		kind, _ := args["kind"].(string)
		return getLogs(limit, kind)
	case "get_diagnostics":
		return diagnosticsText()
	case "pc_status":
		return pcStatus()
	default:
		return "未知工具"
	}
}


func logEvent(kind, msg string, data map[string]any) {
	e := logEntry{Time: time.Now().Unix(), Kind: kind, Msg: msg, Data: data}
	logMu.Lock()
	logs = append(logs, e)
	if len(logs) > 500 { logs = logs[len(logs)-500:] }
	b, _ := json.Marshal(e)
	f, err := os.OpenFile(eventsFile, os.O_CREATE|os.O_APPEND|os.O_WRONLY, 0600)
	if err == nil { _, _ = f.Write(append(b, '\n')); _ = f.Close() }
	logMu.Unlock()
}

func loadPCs() {
	if b, err := os.ReadFile(pcsFile); err == nil { _ = json.Unmarshal(b, &pcSaved) }
	if pcSaved == nil { pcSaved = map[string]pcSavedInfo{} }
}
func savePCsLocked() { saveStoreLocked(pcsFile, pcSaved) }

func randomPCID() string {
	
	b := make([]byte, 6)
	_, _ = rand.Read(b)
	return "pc-" + hex.EncodeToString(b)
}

func pcAliasFor(id, name string) string {
	pcMu.Lock()
	defer pcMu.Unlock()
	if saved, ok := pcSaved[id]; ok && saved.Alias != "" { return saved.Alias }
	alias := strings.TrimSpace(name)
	if alias == "" {
		alias = "pc-" + strings.TrimPrefix(id, "pc-")
		if len(alias) > 9 { alias = alias[:9] }
	}
	si := pcSaved[id]; si.Alias = alias; pcSaved[id] = si; savePCsLocked()
	return alias
}

func findPC(pc string) *pcClient {
	pc = strings.TrimSpace(pc)
	pcMu.Lock(); defer pcMu.Unlock()
	if pc == "" { pc = "default" }
	if pc == "nearest" {
		var best *pcClient; bestScore := -999
		for _, c := range pcClients {
			if c.rssi > bestScore { best = c; bestScore = c.rssi }
		}
		if best != nil { return best }
	}
	if c := pcClients[pc]; c != nil { return c }
	low := strings.ToLower(pc)
	for _, c := range pcClients {
		if strings.ToLower(c.alias) == low || strings.ToLower(c.id) == low { return c }
	}
	if low == "default" && len(pcClients) == 1 { for _, c := range pcClients { return c } }
	return nil
}

func findPCForDevice(pc string, device map[string]any) *pcClient {
	pc = strings.TrimSpace(pc)
	if pc == "nearest" {
		mac := ""
		if device != nil { if v, ok := device["mac"].(string); ok { mac = v } }
		
		score := map[string]int{}
		storeMu.Lock()
		if p := watchProx[mac]; p != nil { for ssid, r := range p { score[ssid] = r } }
		storeMu.Unlock()
		pcMu.Lock(); defer pcMu.Unlock()
		var best *pcClient; bestR := -999
		for _, c := range pcClients {
			if c.hotspot != "" { if r, ok := score[c.hotspot]; ok && r > bestR { best = c; bestR = r } }
		}
		if best != nil { return best }
		
		for _, c := range pcClients { if c.rssi > bestR { best = c; bestR = c.rssi } }
		return best
	}
	return findPC(pc)
}

func pcListJSON() string {
	pcMu.Lock()
	online := map[string]*pcClient{}
	for id, c := range pcClients { online[id] = c }
	pcMu.Unlock()
	now := time.Now().Unix()
	rows := []map[string]any{}
	seen := map[string]bool{}
	for id, c := range online {
		seen[id] = true
		alias := c.alias; if alias == "" { alias = pcSaved[id].Alias }
		rows = append(rows, map[string]any{"id": id, "alias": alias, "online": true,
			"last_seen": c.lastSeen, "rssi": c.rssi, "hotspot": c.hotspot, "host": c.host, "version": c.version, "remote": c.remote})
	}
	for id, sv := range pcSaved {
		if seen[id] { continue }
		rows = append(rows, map[string]any{"id": id, "alias": sv.Alias, "online": false,
			"last_seen": sv.LastSeen, "rssi": sv.RSSI, "hotspot": sv.Hotspot, "host": sv.Host, "version": sv.Version,
			"offline_for_s": now - sv.LastSeen})
	}
	b, _ := json.MarshalIndent(rows, "", "  ")
	return string(b)
}

func pcRename(target, name string) string {
	name = strings.TrimSpace(name)
	if name == "" { return "设备名称不能为空" }
	pcMu.Lock()
	c := findPCLocked(target)
	if c == nil { pcMu.Unlock(); return "找不到电脑：" + target }
	id := c.id
	c.alias = name
	si := pcSaved[id]; if si.Alias == "" { si = pcSaved[id] }; si.Alias = name; pcSaved[id] = si
	savePCsLocked()
	pcMu.Unlock()
	logEvent("pc_rename", "PC renamed", map[string]any{"id": id, "alias": name})
	return "已命名电脑 " + id + " 为 " + name
}

func findPCLocked(pc string) *pcClient {
	pc = strings.TrimSpace(pc); low := strings.ToLower(pc)
	if c := pcClients[pc]; c != nil { return c }
	for _, c := range pcClients {
		if strings.ToLower(c.alias) == low || strings.ToLower(c.id) == low { return c }
	}
	if (low == "" || low == "default") && len(pcClients) == 1 { for _, c := range pcClients { return c } }
	return nil
}

func loadStores() {
	if b, err := os.ReadFile(memoryFile); err == nil {
		_ = json.Unmarshal(b, &memories)
	}
	if memories == nil {
		memories = memoryStore{}
	}
	if b, err := os.ReadFile(scriptFile); err == nil {
		if json.Unmarshal(b, &cloudScripts) != nil {
			
			var old map[string]map[string]string
			if json.Unmarshal(b, &old) == nil {
				cloudScripts = scriptStore{}
				for k, m := range old {
					cloudScripts[k] = map[string]ScriptEntry{}
					names := make([]string, 0, len(m))
					for n := range m { names = append(names, n) }
					for i := 0; i < len(names); i++ { for j := i + 1; j < len(names); j++ { if names[j] < names[i] { names[i], names[j] = names[j], names[i] } } }
					for i, n := range names { cloudScripts[k][n] = ScriptEntry{ID: i + 1, Name: n, Body: m[n]} }
				}
				saveStoreLocked(scriptFile, cloudScripts)
			}
		}
	}
	if cloudScripts == nil {
		cloudScripts = scriptStore{}
	}
}

func saveStoreLocked(path string, v any) {
	_ = os.MkdirAll(filepath.Dir(path), 0700)
	b, err := json.MarshalIndent(v, "", "  ")
	if err != nil {
		return
	}
	tmp := path + ".tmp"
	if err := os.WriteFile(tmp, b, 0600); err == nil {
		_ = os.Rename(tmp, path)
	}
}

func memoryFields(key string) map[string]string {
	storeMu.Lock()
	defer storeMu.Unlock()
	out := map[string]string{}
	for k, v := range memories[key] {
		out[k] = v
	}
	return out
}

func scriptNames(key string) []string {
	storeMu.Lock()
	defer storeMu.Unlock()
	out := make([]string, 0, len(cloudScripts[key]))
	for name := range cloudScripts[key] {
		out = append(out, name)
	}
	return out
}

func memoryPrompt(key string) string {
	m := memoryFields(key)
	if len(m) == 0 {
		return "[永久记忆]\n(empty — use memory_set to remember durable facts about this user)"
	}
	var b strings.Builder
	b.WriteString("[永久记忆]")
	
	keys := make([]string, 0, len(m))
	for k := range m {
		keys = append(keys, k)
	}
	for i := 0; i < len(keys); i++ {
		for j := i + 1; j < len(keys); j++ {
			if keys[j] < keys[i] {
				keys[i], keys[j] = keys[j], keys[i]
			}
		}
	}
	for _, k := range keys {
		fmt.Fprintf(&b, "\n%s: %s", k, m[k])
	}
	return b.String()
}

func loadDesignSkill() {
	
	
	
	base := "/opt/ds-relay/skills/apple-interface-design"
	if b, err := os.ReadFile(filepath.Join(base, "SKILL.md")); err == nil {
		designSkill = strings.TrimSpace(string(b))
	}
	
	if b, err := os.ReadFile("/opt/ds-relay/skills/astrous-eye/SKILL.md"); err == nil {
		eyeSkill = strings.TrimSpace(string(b))
	}
	refs := map[string]string{
		"foundations": "foundations.md",
		"platforms": "platforms-and-materials.md",
		"resources": "resources.md",
	}
	for k, f := range refs {
		if b, err := os.ReadFile(filepath.Join(base, "references", f)); err == nil {
			designRefs[k] = strings.TrimSpace(string(b))
		}
	}
	log.Printf("design skill loaded: skill=%d refs=%d eye=%d", len(designSkill), len(designRefs), len(eyeSkill))
}

func buildSystemPrompt(key string) string {
	var b strings.Builder
	b.WriteString(systemPrompt)
	b.WriteString("\n\n")
	b.WriteString(memoryPrompt(key))
	b.WriteString("\n[永久记忆规则] 用户要求记住、修改或忘记个人信息时，调用 memory_set/memory_delete；不要只在回答里说已经记住。每次对话都可直接使用上述永久记忆。")
	b.WriteString("\n[手表脚本] 用户要求写/改/删手表脚本时，先写完整脚本调用 script_test 在服务器模拟器测试；测试通过后再调用 script_save。每个脚本有编号和名字（你起名），编号由服务器分配。支持 background/loop、bind pwr double、bind boot double、bind boot long、自定义 ui、wifi/ble/voice/screen/brightness、vibrate/eye/say/aod/wake。")
	b.WriteString("\n[多电脑] 多台 PC 在线时不能默认广播；用 pc_list 查设备，用 pc_rename 记住用户起的名字。用户说操控离我最近的电脑时选择 pc=nearest。nearest 依据手表最近一次 WiFi 扫描到的 PC 热点 RSSI（没有则退回 PC 上报的 WiFi RSSI）。\n")
	b.WriteString("\n[看屏幕] 用户让你看电脑屏幕、看图操作或按画面点击时，先调用 pc_look 获取视觉分析，再用 pc_command（action=ui_click 或 ai_click）执行。")
	if eyeSkill != "" {
		b.WriteString("\n\n[眼睛表情技能]\n")
		b.WriteString(eyeSkill)
		b.WriteString("\n")
	}
	if names := scriptNames(key); len(names) > 0 {
		b.WriteString(" 当前云端脚本: ")
		b.WriteString(strings.Join(names, ", "))
		b.WriteString("。")
	}
	return b.String()
}

func memorySet(key, field, value string) string {
	field = strings.TrimSpace(field)
	value = strings.TrimSpace(value)
	if field == "" || value == "" {
		return "记忆字段和内容不能为空"
	}
	if len([]rune(field)) > 40 || len([]rune(value)) > 1000 {
		return "记忆字段或内容过长"
	}
	storeMu.Lock()
	if memories[key] == nil {
		memories[key] = map[string]string{}
	}
	memories[key][field] = value
	saveStoreLocked(memoryFile, memories)
	storeMu.Unlock()
	return "已永久记住 " + field + "：" + value
}

func memoryDelete(key, field string) string {
	field = strings.TrimSpace(field)
	storeMu.Lock()
	if m := memories[key]; m != nil {
		delete(m, field)
	}
	saveStoreLocked(memoryFile, memories)
	storeMu.Unlock()
	return "已删除记忆字段：" + field
}

func memoryList(key string) string {
	b, _ := json.MarshalIndent(memoryFields(key), "", "  ")
	return string(b)
}

func scriptBodyHash(body string) string {
	sum := sha256.Sum256([]byte(body))
	return hex.EncodeToString(sum[:8])
}

func scriptTestPassed(key, body string) bool {
	storeMu.Lock()
	defer storeMu.Unlock()
	m := scriptTests[key]
	return m != nil && m[scriptBodyHash(body)]
}

func scriptMarkPassed(key, body string) {
	storeMu.Lock()
	defer storeMu.Unlock()
	if scriptTests[key] == nil {
		scriptTests[key] = map[string]bool{}
	}
	scriptTests[key][scriptBodyHash(body)] = true
}

func uiQuoted(line string, pos int) (string, string, bool) {
	a := strings.IndexByte(line[pos:], '"')
	if a < 0 { return "", "", false }
	a += pos
	b := strings.IndexByte(line[a+1:], '"')
	if b < 0 { return "", "", false }
	b += a + 1
	return line[a+1 : b], strings.TrimSpace(line[b+1:]), true
}

func simulateUI(body string) (string, string) {
	var title string
	var labels []string
	var buttons []string
	inUI := false
	for i, raw := range strings.Split(body, "\n") {
		line := strings.TrimSpace(raw)
		if strings.HasPrefix(line, "ui begin") {
			inUI = true
			t, _, ok := uiQuoted(line, len("ui begin"))
			if !ok { return "", fmt.Sprintf("第%d行 ui begin 需要标题引号", i+1) }
			title = t
		} else if line == "ui end" {
			inUI = false
		} else if strings.HasPrefix(line, "ui label") {
			if !inUI { return "", fmt.Sprintf("第%d行 ui label 必须在 UI 块内", i+1) }
			t, _, ok := uiQuoted(line, len("ui label"))
			if !ok { return "", fmt.Sprintf("第%d行 ui label 需要文字引号", i+1) }
			labels = append(labels, t)
		} else if strings.HasPrefix(line, "ui button") {
			if !inUI { return "", fmt.Sprintf("第%d行 ui button 必须在 UI 块内", i+1) }
			t, action, ok := uiQuoted(line, len("ui button"))
			if !ok || action == "" { return "", fmt.Sprintf("第%d行 ui button 需要 文字 + 动作", i+1) }
			fields := strings.Fields(action)
			if len(fields) == 0 { return "", fmt.Sprintf("第%d行 ui button 动作空", i+1) }
			valid := map[string]bool{"close": true, "run": true, "stop": true, "vibrate": true, "eye": true, "say": true, "aod": true, "wake": true, "wifi": true, "ble": true, "voice": true, "screen": true, "brightness": true}
			if !valid[fields[0]] { return "", fmt.Sprintf("第%d行 ui button 动作不支持：%s", i+1, action) }
			buttons = append(buttons, fmt.Sprintf("%s -> %s", t, action))
		}
	}
	if title == "" && len(labels) == 0 && len(buttons) == 0 { return "无自定义 UI（普通脚本）", "" }
	if inUI { return "", "UI begin 没有 ui end" }
	out := fmt.Sprintf("screen=410x502; title=%q; labels=%q; buttons=%q", title, labels, buttons)
	return out, ""
}

func uiPayload(body string) []byte {
	var title string
	var labels []string
	type button struct { Text, Action string `json:"-"` }
	var bs []map[string]string
	for _, raw := range strings.Split(body, "\n") {
		line := strings.TrimSpace(raw)
		if strings.HasPrefix(line, "ui begin") {
			t, _, ok := uiQuoted(line, len("ui begin")); if ok { title = t }
		} else if strings.HasPrefix(line, "ui label") {
			t, _, ok := uiQuoted(line, len("ui label")); if ok { labels = append(labels, t) }
		} else if strings.HasPrefix(line, "ui button") {
			t, action, ok := uiQuoted(line, len("ui button")); if ok { bs = append(bs, map[string]string{"text": t, "action": action}) }
		}
	}
	if title == "" && len(labels) == 0 && len(bs) == 0 { return nil }
	payload, _ := json.Marshal(map[string]any{"title": title, "labels": labels, "buttons": bs})
	return payload
}

func renderScriptUI(body string) (string, string) {
	payload := uiPayload(body)
	if len(payload) == 0 { return "", "" }
	_ = os.MkdirAll("/var/lib/ds-relay/ui_sim", 0700)
	name := scriptBodyHash(body) + ".png"
	out := filepath.Join("/var/lib/ds-relay/ui_sim", name)
	cmd := exec.Command("/opt/ds-asr/venv/bin/python", "/opt/ds-relay/ui_render.py", out)
	cmd.Stdin = bytes.NewReader(payload)
	if raw, err := cmd.CombinedOutput(); err != nil {
		return "", "UI 渲染失败：" + strings.TrimSpace(string(raw))[:400]
	}
	png, err := os.ReadFile(out)
	if err != nil || len(png) == 0 { return "", "UI 渲染结果为空" }
	return "data:image/png;base64," + base64.StdEncoding.EncodeToString(png), ""
}

func reviewSimulation(name, requirement, sim, ui, uiImage string) (string, bool) {
	requirement = strings.TrimSpace(requirement)
	if requirement == "" { return "未提供用户原始要求（requirement），无法核对目标一致性。", false }
	user := fmt.Sprintf("用户原始要求:\n%s\n\n脚本名: %s\n\n服务器沙盒模拟事件:\n%s\n\n模拟界面数据:\n%s\n\n请检查：1) 命令目标是否与用户要求一致；2) UI 标题/文字/按钮动作是否满足目标；3) 是否缺少关键步骤、编号/事件/硬件开关错误；4) 是否有语法或无法执行的命令。如果附带模拟 UI 截图，请同时检查截图中的中文是否可读、按钮/文字是否超出屏幕或重叠。只输出 JSON：{\"pass\":true或false,\"issues\":[\"...\"],\"suggestion\":\"如果需要修改给出简短建议\"}", requirement, name, sim, ui)
	msgs := []map[string]any{
		{"role": "system", "content": "You are a strict smartwatch script simulator reviewer. You never execute commands. Review only the supplied simulation and return JSON. You also have this Apple interface design skill; use it to judge structure, hierarchy, typography, semantic colour, button affordance, Chinese readability and task completion.\n\n" + designSkill},
	}
	if uiImage != "" {
		msgs = append(msgs, map[string]any{"role": "user", "content": []map[string]any{
			{"type": "text", "text": user},
			{"type": "image_url", "image_url": map[string]any{"url": uiImage}},
		}})
	} else {
		msgs = append(msgs, map[string]any{"role": "user", "content": user})
	}
	var msg apiMessage
	var err error
	if uiImage != "" {
		msg, _, err = callVisionModel(msgs)
	} else {
		msg, _, err = callModelName(msgs, false, "", model)
	}
	if err != nil { return "审查模型调用失败：" + err.Error(), false }
	raw, _ := msg.Content.(string)
	raw = strings.TrimSpace(stripEmoji(raw))
	var verdict struct {
		Pass       bool     `json:"pass"`
		Issues     []string `json:"issues"`
		Suggestion string   `json:"suggestion"`
	}
	if i := strings.Index(raw, "{"); i >= 0 { if j := strings.LastIndex(raw, "}"); j > i { _ = json.Unmarshal([]byte(raw[i:j+1]), &verdict) } }
	if !verdict.Pass {
		if len(verdict.Issues) == 0 { verdict.Issues = []string{"审查未返回明确的 pass:true"} }
		out := "审查未通过：\n- " + strings.Join(verdict.Issues, "\n- ")
		if verdict.Suggestion != "" { out += "\n建议：" + verdict.Suggestion }
		return out, false
	}
	out := "审查通过：目标与模拟事件/UI 一致"
	if len(verdict.Issues) > 0 { out += "；备注：" + strings.Join(verdict.Issues, "；") }
	if verdict.Suggestion != "" { out += "；建议：" + verdict.Suggestion }
	return out, true
}




func simulateScript(body string) (string, error) {
	body = strings.TrimSpace(body)
	if body == "" { return "empty body", errors.New("empty") }
	lines := strings.Split(body, "\n")
	if len(lines) > 120 { return "脚本行数超过 120", errors.New("too long") }
	validEye := map[string]bool{"neutral": true, "happy": true, "sad": true, "surprised": true, "wink": true, "sleep": true, "angry": true, "love": true}
	validBind := map[string]bool{"pwr_single": true, "pwr_double": true, "boot_single": true, "boot_double": true, "boot_long": true}
	var timeline []string
	elapsed := 0
	inUI := false
	uiLines := 0
	for i, raw := range lines {
		line := strings.TrimSpace(raw)
		if line == "" || strings.HasPrefix(line, "#") { continue }
		if line == "background" || line == "loop" { timeline = append(timeline, "flag "+line); continue }
		if strings.HasPrefix(line, "bind ") {
			ev := strings.TrimSpace(strings.TrimPrefix(line, "bind "))
			ev = strings.NewReplacer(" ", "_", "-", "_", "\t", "_").Replace(ev)
			if !validBind[ev] { return fmt.Sprintf("第%d行 bind 事件不支持：%s", i+1, ev), errors.New("bad bind") }
			timeline = append(timeline, "bind "+ev); continue
		}
		if strings.HasPrefix(line, "ui ") || line == "ui" {
			uiLines++
			if strings.HasPrefix(line, "ui begin") {
				inUI = true
				timeline = append(timeline, fmt.Sprintf("t=%dms UI begin", elapsed))
			} else if line == "ui end" {
				inUI = false
				timeline = append(timeline, fmt.Sprintf("t=%dms UI end (%d lines)", elapsed, uiLines))
			} else if !inUI {
				return fmt.Sprintf("第%d行 ui 必须位于 ui begin 和 ui end 之间", i+1), errors.New("ui scope")
			} else if strings.HasPrefix(line, "ui label") || strings.HasPrefix(line, "ui button") {
				timeline = append(timeline, fmt.Sprintf("t=%dms %s", elapsed, line))
			} else {
				return fmt.Sprintf("第%d行未知 UI 命令：%s", i+1, line), errors.New("bad ui")
			}
			continue
		}
		if inUI { return fmt.Sprintf("第%d行仍在 UI 块中，先写 ui end", i+1), errors.New("unclosed ui") }
		fields := strings.Fields(line)
		if len(fields) == 0 { continue }
		switch fields[0] {
		case "delay":
			if len(fields) < 2 { return fmt.Sprintf("第%d行 delay 缺少数值", i+1), errors.New("bad delay") }
			var ms int; if _, err := fmt.Sscanf(fields[1], "%d", &ms); err != nil || ms < 10 || ms > 600000 { return fmt.Sprintf("第%d行 delay 超范围", i+1), errors.New("bad delay") }
			elapsed += ms; timeline = append(timeline, fmt.Sprintf("t=%dms delay %d", elapsed, ms))
		case "vibrate":
			if len(fields) < 2 { return fmt.Sprintf("第%d行 vibrate 缺少数值", i+1), errors.New("bad vibrate") }
			var ms int; if _, err := fmt.Sscanf(fields[1], "%d", &ms); err != nil || ms < 10 || ms > 60000 { return fmt.Sprintf("第%d行 vibrate 超范围", i+1), errors.New("bad vibrate") }
			timeline = append(timeline, fmt.Sprintf("t=%dms vibrate %d", elapsed, ms))
		case "eye":
			if len(fields) < 2 || !validEye[fields[1]] { return fmt.Sprintf("第%d行 eye 表情不支持", i+1), errors.New("bad eye") }
			timeline = append(timeline, fmt.Sprintf("t=%dms eye %s", elapsed, fields[1]))
		case "say":
			if len(line) <= 4 { return fmt.Sprintf("第%d行 say 缺少文本", i+1), errors.New("bad say") }
			timeline = append(timeline, fmt.Sprintf("t=%dms say %s", elapsed, line[4:]))
		case "aod", "wake", "reboot":
			timeline = append(timeline, fmt.Sprintf("t=%dms %s", elapsed, line))
		case "wifi", "ble", "voice", "screen":
			if len(fields) < 2 || (fields[1] != "on" && fields[1] != "off") { return fmt.Sprintf("第%d行 %s 需要 on/off", i+1, fields[0]), errors.New("bad hw") }
			timeline = append(timeline, fmt.Sprintf("t=%dms %s %s", elapsed, fields[0], fields[1]))
		case "brightness":
			var v int; if len(fields) < 2 { return fmt.Sprintf("第%d行 brightness 缺少数值", i+1), errors.New("bad brightness") }; fmt.Sscanf(fields[1], "%d", &v)
			if v < 0 || v > 100 { return fmt.Sprintf("第%d行 brightness 0-100", i+1), errors.New("bad brightness") }
			timeline = append(timeline, fmt.Sprintf("t=%dms brightness %d", elapsed, v))
		case "run", "stop":
			if len(fields) < 2 { return fmt.Sprintf("第%d行 %s 缺少目标", i+1, fields[0]), errors.New("bad run") }
			timeline = append(timeline, fmt.Sprintf("t=%dms %s %s", elapsed, fields[0], strings.Join(fields[1:], " ")))
		default:
			return fmt.Sprintf("第%d行未知命令：%s", i+1, fields[0]), errors.New("unknown command")
		}
	}
	if inUI { return "ui begin 没有 ui end", errors.New("unclosed ui") }
	if len(timeline) == 0 { return "脚本没有可执行内容", errors.New("empty") }
	return fmt.Sprintf("总时长约 %dms，%d 个事件\n%s", elapsed, len(timeline), strings.Join(timeline, "\n")), nil
}

func scriptSave(key, name, body string, id int) string {
	name = strings.TrimSpace(name)
	body = strings.TrimSpace(body)
	if name == "" || body == "" {
		return "脚本名和内容不能为空"
	}
	if len([]rune(name)) > 24 || len([]rune(body)) > 3000 {
		return "脚本名或内容过长"
	}
	storeMu.Lock()
	if cloudScripts[key] == nil {
		cloudScripts[key] = map[string]ScriptEntry{}
	}
	if len(cloudScripts[key]) >= 12 { if _, exists := cloudScripts[key][name]; !exists { storeMu.Unlock(); return "云端脚本最多 12 个，请先删除一个" } }
	if id <= 0 { for _, e := range cloudScripts[key] { if e.ID > id { id = e.ID } }; id++ }
	if old, ok := cloudScripts[key][name]; ok && old.ID > 0 { id = old.ID }
	cloudScripts[key][name] = ScriptEntry{ID: id, Name: name, Body: body}
	saveStoreLocked(scriptFile, cloudScripts)
	storeMu.Unlock()
	return fmt.Sprintf("云端脚本已保存：#%d %s", id, name)
}

func scriptDelete(key, name string) string {
	name = strings.TrimSpace(name)
	storeMu.Lock()
	if m := cloudScripts[key]; m != nil {
		delete(m, name)
	}
	saveStoreLocked(scriptFile, cloudScripts)
	storeMu.Unlock()
	return "已删除云端脚本：" + name
}

func scriptListJSON(key string) string {
	storeMu.Lock()
	entries := make([]ScriptEntry, 0, len(cloudScripts[key]))
	for _, e := range cloudScripts[key] {
		entries = append(entries, e)
	}
	storeMu.Unlock()
	b, _ := json.MarshalIndent(entries, "", "  ")
	return string(b)
}

func sessionKey(device map[string]any, remote string) string {
	
	
	
	
	watchMAC := envOr("SHARED_WATCH_MAC", "44:bd:8d:77:7e:a8")
	sum := sha256.Sum256([]byte(watchMAC))
	return fmt.Sprintf("%x", sum[:16])
}

func sessionFile(key string) string { return filepath.Join(sessionDir, key+".json") }

func newSession(key string) *Session {
	return &Session{History: []map[string]any{{"role": "system", "content": buildSystemPrompt(key)}}}
}

func getSession(key string) *Session {
	sessionMu.Lock()
	defer sessionMu.Unlock()
	if s := sessions[key]; s != nil {
		return s
	}
	s := newSession(key)
	if b, err := os.ReadFile(sessionFile(key)); err == nil {
		var loaded Session
		if json.Unmarshal(b, &loaded) == nil && len(loaded.History) > 0 {
			loaded.History[0] = map[string]any{"role": "system", "content": buildSystemPrompt(key)}
			s = &loaded
		}
	}
	sessions[key] = s
	return s
}

func saveSession(key string, s *Session) {
	_ = os.MkdirAll(sessionDir, 0700)
	s.Updated = time.Now().Unix()
	b, err := json.Marshal(s)
	if err != nil {
		return
	}
	tmp := sessionFile(key) + ".tmp"
	if err := os.WriteFile(tmp, b, 0600); err == nil {
		_ = os.Rename(tmp, sessionFile(key))
	}
}

func trimHistory(h []map[string]any) []map[string]any {
	
	
	return h
}

func compactSession(s *Session, key string, device map[string]any) {
	before := estimateTokens(s.History)
	probe := append([]map[string]any{}, s.History...)
	probe = append(probe, map[string]any{"role": "user", "content": compactInstruction})
	msg, u, err := callModel(probe, true, "none")
	if err != nil {
		log.Printf("compaction failed: %v", err)
		return
	}
	content, _ := msg.Content.(string)
	content = strings.TrimSpace(stripEmoji(content))
	if content == "" {
		return
	}
	newHist := []map[string]any{
		{"role": "system", "content": buildSystemPrompt(key)},
		{"role": "user", "content": checkpointPreamble + "\n\n<compacted-summary>\n" + content + "\n</compacted-summary>"},
	}
	
	if len(s.History) >= 2 {
		newHist = append(newHist, s.History[len(s.History)-2:]...)
	}
	s.History = newHist
	after := estimateTokens(s.History)
	log.Printf("compaction prompt=%d->%d usage(hit=%d miss=%d)", before, after, u.PromptCacheHitTokens, u.PromptCacheMissTokens)
}

func answer(s *Session, key string, device map[string]any, status func(string)) (string, error) {
	if len(s.History) == 0 || s.History[0]["role"] != "system" {
		s.History = append([]map[string]any{{"role": "system", "content": buildSystemPrompt(key)}}, s.History...)
	} else {
		
		s.History[0] = map[string]any{"role": "system", "content": buildSystemPrompt(key)}
	}
	if estimateTokens(s.History) > compactAt {
		if status != nil {
			status("COMPACTING CONTEXT...")
		}
		compactSession(s, key, device)
	}
	for i := 0; i < 8000; i++ {
		if status != nil {
			status("THINKING...")
		}
		msg, u, err := callModel(s.History, true, "")
		if err != nil {
			return "", err
		}
		log.Printf("usage prompt=%d completion=%d cache_hit=%d cache_miss=%d est=%d", u.PromptTokens, u.CompletionTokens, u.PromptCacheHitTokens, u.PromptCacheMissTokens, estimateTokens(s.History))
		content, _ := msg.Content.(string)
		if len(msg.ToolCalls) == 0 {
			assistant := map[string]any{"role": "assistant", "content": content}
			if msg.ReasoningContent != "" {
				assistant["reasoning_content"] = msg.ReasoningContent
			}
			s.History = append(s.History, assistant)
			s.History = trimHistory(s.History)
			return stripEmoji(content), nil
		}
		assistant := map[string]any{"role": "assistant", "content": content, "tool_calls": msg.ToolCalls}
		if msg.ReasoningContent != "" {
			assistant["reasoning_content"] = msg.ReasoningContent
		}
		s.History = append(s.History, assistant)
		for _, tc := range msg.ToolCalls {
			if status != nil {
				if strings.Contains(tc.Function.Name, "weather") {
					status("CHECKING WEATHER...")
				} else if strings.Contains(tc.Function.Name, "watch") {
					status("CHECKING WATCH...")
				} else if strings.Contains(tc.Function.Name, "pc_") {
					status("CONTROLLING PC...")
				} else {
					status("CALLING TOOL...")
				}
			}
			result := executeTool(tc, device, key)
			logEvent("tool", "tool call", map[string]any{"name": tc.Function.Name, "result": result})
			s.History = append(s.History, map[string]any{"role": "tool", "tool_call_id": tc.ID, "content": stripEmoji(result)})
		}
	}
	return "", errors.New("too many tool rounds")
}

func realClientIP(r *http.Request) string {
	if v := r.Header.Get("X-Real-IP"); v != "" {
		return strings.TrimSpace(v)
	}
	if v := r.Header.Get("X-Forwarded-For"); v != "" {
		if i := strings.IndexByte(v, ','); i >= 0 {
			v = v[:i]
		}
		return strings.TrimSpace(v)
	}
	if host, _, err := net.SplitHostPort(r.RemoteAddr); err == nil {
		return host
	}
	return r.RemoteAddr
}

func pcHandler(w http.ResponseWriter, r *http.Request) {
	if pcToken != "" && r.URL.Query().Get("token") != pcToken {
		http.Error(w, "unauthorized", http.StatusUnauthorized)
		return
	}
	id := strings.TrimSpace(r.URL.Query().Get("id"))
	name := strings.TrimSpace(r.URL.Query().Get("name"))
	if id == "" { id = randomPCID() }
	alias := pcAliasFor(id, name)
	conn, err := upgrader.Upgrade(w, r, nil)
	if err != nil { return }
	rssi := 0
	if v := r.URL.Query().Get("rssi"); v != "" { fmt.Sscanf(v, "%d", &rssi) }
	hotspot := r.URL.Query().Get("hotspot")
	c := &pcClient{id: id, alias: alias, conn: conn, lastSeen: time.Now().Unix(), rssi: rssi,
		host: r.URL.Query().Get("host"), version: r.URL.Query().Get("version"), remote: r.RemoteAddr, hotspot: hotspot}
	pcMu.Lock()
	old := pcClients[id]
	pcClients[id] = c
	si := pcSaved[id]; si.LastSeen = c.lastSeen; si.Host = c.host; si.Version = c.version; si.RSSI = rssi; si.Alias = alias; si.Hotspot = hotspot; pcSaved[id] = si; savePCsLocked()
	pcMu.Unlock()
	if old != nil { old.conn.Close() }
	logEvent("pc_connect", "PC connected", map[string]any{"id": id, "alias": alias, "rssi": rssi, "host": c.host})
	defer func() {
		pcMu.Lock()
		if pcClients[id] == c {
			delete(pcClients, id)
		}
		pcMu.Unlock()
		conn.Close()
		pcMu.Lock(); si := pcSaved[id]; si.LastSeen = time.Now().Unix(); pcSaved[id] = si; savePCsLocked(); pcMu.Unlock()
		logEvent("pc_disconnect", "PC disconnected", map[string]any{"id": id, "alias": alias})
	}()
	go func() {
		t := time.NewTicker(10 * time.Second)
		defer t.Stop()
		for range t.C {
			pcMu.Lock()
			if pcClients[id] != c { pcMu.Unlock(); return }
			c.lastSeen = time.Now().Unix()
			pcMu.Unlock()
		}
	}()
	for {
		conn.SetReadDeadline(time.Now().Add(120 * time.Second))
		var f pcFrame
		if err := conn.ReadJSON(&f); err != nil {
			log.Printf("ws read error: %v", err)
			logEvent("ws_error", "websocket read error", map[string]any{"error": err.Error()})
			return
		}
		if f.Type == "result" && f.ID != "" {
			pcMu.Lock()
			ch := pcWait[f.ID]
			delete(pcWait, f.ID)
			pcMu.Unlock()
			if ch != nil {
				ch <- pcResult{OK: f.OK, Message: f.Message, Image: f.Image}
				logEvent("pc_result", "PC result", map[string]any{"id": f.ID, "ok": f.OK, "message": f.Message})
			}
		}
	}
}

func pcmToWav(pcm []byte) []byte {
	const sr = 16000
	out := make([]byte, 44+len(pcm))
	copy(out[0:], "RIFF")
	put32 := func(o int, v uint32) { out[o] = byte(v); out[o+1] = byte(v >> 8); out[o+2] = byte(v >> 16); out[o+3] = byte(v >> 24) }
	put16 := func(o int, v uint16) { out[o] = byte(v); out[o+1] = byte(v >> 8) }
	put32(4, uint32(36+len(pcm)))
	copy(out[8:], "WAVEfmt ")
	put32(16, 16); put16(20, 1); put16(22, 1); put32(24, sr); put32(28, sr*2); put16(32, 2); put16(34, 16)
	copy(out[36:], "data"); put32(40, uint32(len(pcm)))
	copy(out[44:], pcm)
	return out
}

func transcribePCM(pcm []byte) (string, error) {
	if len(pcm) < 1600 { return "", nil }
	base := envOr("ASR_URL", "http://127.0.0.1:8090")
	token := envOr("ASR_TOKEN", relayToken)
	req, err := http.NewRequest(http.MethodPost, strings.TrimRight(base, "/")+"/asr?token="+url.QueryEscape(token), bytes.NewReader(pcmToWav(pcm)))
	if err != nil { return "", err }
	req.Header.Set("Content-Type", "audio/wav")
	resp, err := httpClient.Do(req)
	if err != nil { return "", err }
	defer resp.Body.Close()
	b, _ := io.ReadAll(io.LimitReader(resp.Body, 1<<20))
	if resp.StatusCode != 200 { return "", fmt.Errorf("asr http %d: %s", resp.StatusCode, string(b)) }
	var out struct { Text string `json:"text"` }
	if err := json.Unmarshal(b, &out); err != nil { return "", err }
	return strings.TrimSpace(out.Text), nil
}

func asrStreamCall(path, sid string, body []byte) (map[string]any, error) {
	req, err := http.NewRequest(http.MethodPost, "http://127.0.0.1:8091"+path+"?session="+url.QueryEscape(sid), bytes.NewReader(body))
	if err != nil { return nil, err }
	resp, err := (&http.Client{Timeout: 15 * time.Second}).Do(req)
	if err != nil { return nil, err }
	defer resp.Body.Close()
	b, _ := io.ReadAll(io.LimitReader(resp.Body, 1<<20))
	if resp.StatusCode != 200 { return nil, fmt.Errorf("stream asr http %d: %s", resp.StatusCode, string(b)) }
	var out map[string]any
	if err := json.Unmarshal(b, &out); err != nil { return nil, err }
	return out, nil
}



var companion *anima.Engine

func companionTopics() ([]string, []string) {
	key := sessionKey(nil, "")
	fields := memoryFields(key)
	approved := []string{}
	for _, name := range []string{"anima_topics", "interests", "hobbies", "兴趣", "爱好"} {
		approved = append(approved, fields[name])
	}
	s := getSession(key)
	recent := []string{}
	if s.mu.TryLock() {
		defer s.mu.Unlock()
		for i := len(s.History)-1; i >= 0 && len(recent)<4; i-- {
			if s.History[i]["role"] == "user" {
				if text, ok := s.History[i]["content"].(string); ok {
					recent = append(recent, text)
				}
			}
		}
	}
	return anima.Tags(approved), anima.Tags(recent)
}

func appendCompanion(s *Session, intro string, turn anima.Turn) {
	if intro != "" {
		s.History = append(s.History, map[string]any{"role":"assistant","content":intro})
	}
	s.History = append(s.History, map[string]any{"role":"user","content":turn.User},
		map[string]any{"role":"assistant","content":turn.Answer})
}

func wsHandler(w http.ResponseWriter, r *http.Request) {
	if relayToken != "" && r.URL.Query().Get("token") != relayToken {
		http.Error(w, "unauthorized", http.StatusUnauthorized)
		return
	}
	conn, err := upgrader.Upgrade(w, r, nil)
	if err != nil {
		log.Printf("upgrade: %v", err)
		return
	}
	defer conn.Close()
	log.Printf("ws connected from %s", r.RemoteAddr)
	logEvent("ws_connect", "watch/phone websocket connected", map[string]any{"remote": r.RemoteAddr})
	defer logEvent("ws_disconnect", "watch/phone websocket disconnected", map[string]any{"remote": r.RemoteAddr})
	logEvent("ws_connect", "watch/phone websocket connected", map[string]any{"remote": r.RemoteAddr})
	var mu sync.Mutex
	var device map[string]any
	asrSID := ""
	key := sessionKey(nil, r.RemoteAddr)
	conn.SetReadLimit(128 * 1024)
	peer := &anima.Peer{Send: func(a anima.Action) {
		
		if !mu.TryLock() { return }
		defer mu.Unlock()
		_ = conn.SetWriteDeadline(time.Now().Add(350 * time.Millisecond))
		_ = conn.WriteJSON(a)
	}}
	ownerKey := key
	peer.Remember = func(intro string, turn anima.Turn) {
		session := getSession(ownerKey)
		session.mu.Lock()
		defer session.mu.Unlock()
		appendCompanion(session,intro,turn)
		saveSession(ownerKey, session)
	}
	awOnly := false
	watchDirect := false
	if companion != nil {
		defer companion.Unsubscribe(peer)
		defer companion.Close(peer)
	}
	subscribe := func() {
		updates := companion.Subscribe(peer, time.Now())
		go func() {
			for state := range updates {
				if writeJSON(conn, &mu, state) != nil {
					_ = conn.Close()
					return
				}
			}
		}()
	}

	for {
		conn.SetReadDeadline(time.Now().Add(300 * time.Second))
		var f clientFrame
		if err := conn.ReadJSON(&f); err != nil {
			return
		}
		if awOnly || (watchDirect && (f.Type == "aw" || strings.HasPrefix(f.Type, "aw_"))) {
			switch f.Type {
			case "aw_mind":
				if awOnly {
					_ = writeJSON(conn, &mu, companion.Journal(peer, time.Now()))
				}
			case "aw_set":
				if f.Mode != nil {
					companion.SetMode(peer, *f.Mode, time.Now())
				}
			case "aw_more":
				companion.Discuss(peer, f.T, 0, "", time.Now())
			case "aw_reply":
				if f.Round > 0 {
					companion.Discuss(peer, f.T, f.Round, f.Text, time.Now())
				}
			case "aw_seen":
				companion.Seen(peer, f.T, f.Round, time.Now())
			case "aw_cancel":
				companion.Cancel(peer, f.T)
			case "aw":
				if watchDirect {
					f.Sample = anima.WatchSample(f.Packed)
				}
				companion.Feed(peer, f.Sample, time.Now())
			case "aw_off":
				companion.Close(peer)
			case "ping":
				_ = writeJSON(conn, &mu, serverFrame{Type: "pong"})
			}
			continue
		}
		if companion != nil && (f.Type == "audio_start" || f.Type == "user" || f.Type == "chat" || f.Type == "reset") {
			companion.Interrupt()
		}
		switch f.Type {
		case "aw_begin", "aw_watch":
			awOnly = companion != nil && f.Type == "aw_begin"
			watchDirect = companion != nil && f.Type == "aw_watch"
			_ = writeJSON(conn, &mu, map[string]any{"type": "aw_ready", "on": companion != nil})
			if companion != nil {
				log.Printf("anima ready direct=%t", watchDirect)
				subscribe()
			}
		case "ping":
			_ = writeJSON(conn, &mu, serverFrame{Type: "pong"})
		case "mouse":
			if device == nil {
				device = map[string]any{}
			}
			if f.Action == "move" {
				pcSend("default", "mouse_move", map[string]any{"dx": f.DX, "dy": f.DY})
			} else if f.Action == "click" {
				pcSend("default", "mouse_click", map[string]any{"button": f.Button})
			} else if f.Action == "scroll" {
				pcSend("default", "mouse_scroll", map[string]any{"wheel": f.Wheel})
			}
		case "audio_start":
			asrSID = fmt.Sprintf("%d", time.Now().UnixNano())
			if _, err := asrStreamCall("/start", asrSID, nil); err != nil { logEvent("error", "stream ASR start failed", map[string]any{"error": err.Error()}) }
			logEvent("audio", "stream started", map[string]any{"sid": asrSID})
		case "audio":
			if asrSID == "" { continue }
			raw, err := base64.StdEncoding.DecodeString(f.PCM)
			if err != nil || len(raw) == 0 { continue }
			out, err := asrStreamCall("/chunk", asrSID, raw)
			if err != nil { continue }
			partial, _ := out["partial"].(string)
			text, _ := out["text"].(string)
			if text != "" {
				_ = writeJSON(conn, &mu, serverFrame{Type: "partial", Content: text})
			} else if partial != "" {
				_ = writeJSON(conn, &mu, serverFrame{Type: "partial", Content: partial})
			}
		case "audio_end":
			if asrSID == "" { continue }
			out, err := asrStreamCall("/end", asrSID, nil)
			asrSID = ""
			if err != nil { logEvent("error", "stream ASR final failed", map[string]any{"error": err.Error()}); _ = writeJSON(conn, &mu, serverFrame{Type: "error", Message: err.Error()}) } else {
				text, _ := out["text"].(string)
				_ = writeJSON(conn, &mu, serverFrame{Type: "asr_final", Content: strings.TrimSpace(text)})
				logEvent("audio", "stream final", map[string]any{"chars": len([]rune(text))})
			}
		case "proximity":
			mac := f.MAC
			if mac == "" { if device != nil { mac, _ = device["mac"].(string) } }
			if mac != "" {
				m := map[string]int{}
				for _, ap := range f.APs { m[ap.SSID] = ap.RSSI }
				storeMu.Lock(); watchProx[mac] = m; watchProxAt[mac] = time.Now().Unix(); storeMu.Unlock()
				logEvent("proximity", "watch WiFi proximity scan", map[string]any{"mac": mac, "aps": len(m)})
			}
		case "scripts":
			if len(f.Device) > 0 {
				_ = json.Unmarshal(f.Device, &device)
			}
			if device == nil {
				device = map[string]any{}
			}
			sk := sessionKey(device, r.RemoteAddr)
			storeMu.Lock()
			entries := make([]ScriptEntry, 0, len(cloudScripts[sk]))
			for _, e := range cloudScripts[sk] {
				entries = append(entries, e)
			}
			storeMu.Unlock()
			_ = writeJSON(conn, &mu, serverFrame{Type: "scripts", Scripts: entries})
		case "reset":
			s := getSession(key)
			s.mu.Lock()
			s.History = newSession(key).History
			saveSession(key, s)
			s.mu.Unlock()
			_ = writeJSON(conn, &mu, serverFrame{Type: "reset_ok"})
		case "user", "chat", "":
			if len(f.Device) > 0 {
				_ = json.Unmarshal(f.Device, &device)
			}
			if device == nil { device = map[string]any{} }
			device["client_ip"] = realClientIP(r)
			if _, ok := device["mac"].(string); !ok || device["mac"].(string) == "" {
				
				
				
				
				device["mac"] = "client-" + realClientIP(r)
			}
			key = sessionKey(device, r.RemoteAddr)
			if mac, ok := device["mac"].(string); ok && mac != "" { watchSeen[mac] = time.Now().Unix() }
			text := strings.TrimSpace(f.Text)
			if text == "" && len(f.Messages) > 0 { text = strings.TrimSpace(f.Messages[len(f.Messages)-1].Content) }
			if text == "" { continue }
			if len(text) > 4000 { text = text[:4000] }
			devCopy := map[string]any{}
			for k, v := range device { devCopy[k] = v }
			keyCopy := key
			
			
			
			go func() {
				s := getSession(keyCopy)
				s.mu.Lock()
				defer s.mu.Unlock()
				baseLen := len(s.History)
				s.History = append(s.History, map[string]any{"role": "user", "content": text})
				_ = writeJSON(conn, &mu, serverFrame{Type: "start"})
				status := func(t string) { _ = writeJSON(conn, &mu, serverFrame{Type: "status", Content: t}) }
				reply, err := answer(s, keyCopy, devCopy, status)
				if err != nil {
					_ = writeJSON(conn, &mu, serverFrame{Type: "error", Message: err.Error()})
					if baseLen >= 1 && baseLen <= len(s.History) { s.History = s.History[:baseLen] }
				} else {
					if reply != "" { _ = writeJSON(conn, &mu, serverFrame{Type: "delta", Content: reply}) }
					_ = writeJSON(conn, &mu, serverFrame{Type: "done"})
				}
				saveSession(keyCopy, s)
			}()
		default:
			_ = writeJSON(conn, &mu, serverFrame{Type: "error", Message: "unknown type"})
		}
	}
}

func main() {
	log.SetFlags(log.LstdFlags | log.LUTC)
	_ = os.MkdirAll(sessionDir, 0700)
	loadStores()
	loadPCs()
	loadDesignSkill()
	if os.Getenv("ANIMA_ENABLED") != "0" && relayToken != "" {
		api := anima.API{Base: baseURL, Key: apiKey, Model: model}
		companion = anima.New("/var/lib/ds-relay/anima.json", api.Direct, companionTopics)
		companion.SetExplorer(api.Explore)
	}
	http.HandleFunc("/healthz", health)
	http.HandleFunc("/metrics", metrics)
	http.HandleFunc("/ws", wsHandler)
	http.HandleFunc("/pc", pcHandler)
	log.Printf("ds-relay listening on %s model=%s api_key=%v token=%v", listen, model, apiKey != "", relayToken != "")
	if err := http.ListenAndServe(listen, nil); err != nil {
		log.Fatal(err)
	}
}
