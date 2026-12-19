package main
import (
 "encoding/json"
 "net/http"; "fmt"; "strings"; "time"; "github.com/gorilla/websocket"
)
func one(c *websocket.Conn, text string, dev map[string]any){
 _=c.WriteJSON(map[string]any{"type":"user","text":text,"device":dev})
 var sb strings.Builder
 for { c.SetReadDeadline(time.Now().Add(60*time.Second)); _,d,e:=c.ReadMessage(); if e!=nil{panic(e)}; var f struct{Type,Content,Message string}; _=json.Unmarshal(d,&f); if f.Type=="delta"{sb.WriteString(f.Content)}; if f.Type=="done"||f.Type=="error"{ if f.Type=="error"{fmt.Println("ERR",f.Message)}; break } }
 fmt.Printf("USER %s\nBOT  %s\n", text, sb.String())
}
func main(){
 dev:=map[string]any{"time":"2026-12-13 15:59:30","model":"CyberEyes-2.06","uptime_s":180,"free_heap":100000,"free_psram":3000000,"ssid":"Yumiao1977","wifi_rssi":-66,"mac":"44:bd:8d:77:7e:77"}
 h:=http.Header{}; h.Set("X-Real-IP","1.1.1.1"); c,_,err:=websocket.DefaultDialer.Dial("ws://127.0.0.1:8080/ws?token=YOUR_RELAY_TOKEN",h); if err!=nil{panic(err)}; defer c.Close()
 one(c,"打开电脑上的浏览器",dev)
}
