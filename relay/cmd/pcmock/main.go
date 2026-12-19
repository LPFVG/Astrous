package main
import (
 "fmt"; "log"; "os"; "time"
 "github.com/gorilla/websocket"
)
func main(){
 token:=os.Getenv("PC_TOKEN")
 u:="ws://127.0.0.1:8080/pc?token="+token+"&id=default"
 c,_,err:=websocket.DefaultDialer.Dial(u,nil); if err!=nil{log.Fatal(err)}; defer c.Close()
 fmt.Println("mock connected")
 for { var f map[string]any; if err:=c.ReadJSON(&f); err!=nil{log.Fatal(err)}; fmt.Println("CMD",f)
  if f["type"]=="command" { _=c.WriteJSON(map[string]any{"type":"result","id":f["id"],"ok":true,"message":"mock PC executed "+fmt.Sprint(f["action"])}) }
  time.Sleep(10*time.Millisecond)
 }
}
