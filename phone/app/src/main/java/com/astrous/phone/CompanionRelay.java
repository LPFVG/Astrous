package com.astrous.phone;

import android.app.NotificationManager;
import android.app.UiModeManager;
import android.content.Context;
import android.content.SharedPreferences;
import android.content.res.Configuration;
import android.media.AudioManager;
import android.os.Handler;
import android.os.SystemClock;
import org.json.*;
import okhttp3.*;
import java.util.function.Consumer;


final class CompanionRelay {
    private final Context app;
    private final Handler main;
    private final SharedPreferences prefs;
    private final OkHttpClient client;
    private final Consumer<String> watch;
    private final Runnable changed;
    private WebSocket socket;
    private Consumer<JSONObject> mind;
    void readMind(Consumer<JSONObject> reader){
        mind=reader;
        if(reader!=null && enabled() && synced() && mode()!=1 &&
                !socket.send("{\"type\":\"aw_mind\"}"))lost(socket);
    }
    private boolean linked,ready;
    private long allowedUntil;
    private int selected=-1;
    private String state="未开启";
    private final Runnable retry=this::connect;
    private final Runnable ping=new Runnable(){
        @Override public void run(){
            if(!ready||socket==null)return;
            if(!socket.send("{\"type\":\"ping\"}")){lost(socket);return;}
            main.postDelayed(this,60000);
        }
    };
    private final Runnable expire=()->{ selected=0;allowedUntil=0;publish(); };

    CompanionRelay(Context app,Handler handler,SharedPreferences prefs,OkHttpClient client,
                   Consumer<String> watch,Runnable changed){
        this.app=app;main=handler;this.prefs=prefs;this.client=client;this.watch=watch;this.changed=changed;
        main.post(retry);
    }
    boolean enabled(){return prefs.getBoolean("anima",true);}
    boolean memory(){return prefs.getBoolean("anima_memory",false);}
    boolean synced(){return ready&&selected>=0;}
    int mode(){return selected==2&&!free()?0:selected;}
    boolean free(){return enabled()&&selected==2&&SystemClock.elapsedRealtime()<allowedUntil;}
    String state(){return !enabled()?"已关闭":synced()?(linked?"手表已连接":"状态已同步"):state;}
    private void announce(){
        if(ready&&linked){
            watch.accept("{\"type\":\"aw_link\",\"on\":true,\"v2\":true}");
            publish();
        }
    }
    private void publish(){
        if(synced()&&linked){
            long seconds=Math.max(0,(allowedUntil-SystemClock.elapsedRealtime()+999)/1000);
            watch.accept("{\"type\":\"aw_mode\",\"mode\":"+mode()+",\"seconds\":"+seconds+"}");
        }
        refresh();
    }
    void setMode(int mode){
        if(!synced()||mode<0||mode>2)return;
        if(!socket.send("{\"type\":\"aw_set\",\"mode\":"+mode+"}"))lost(socket);
    }
    private void status(JSONObject a)throws JSONException{
        int mode=a.getInt("mode"),seconds=a.getInt("seconds");
        if(mode<0||mode>2||seconds<0||seconds>1800||(mode==2&&seconds==0))return;
        main.removeCallbacks(expire);
        selected=mode;
        allowedUntil=mode==2?SystemClock.elapsedRealtime()+seconds*1000L:0;
        if(mode==2)main.postDelayed(expire,seconds*1000L);
        publish();
    }
    void setEnabled(boolean on){
        if(enabled()==on)return;
        prefs.edit().putBoolean("anima",on).apply();
        if(!on){allowedUntil=0;main.removeCallbacks(expire);close();}
        else connect();
        refresh();
    }
    void setMemory(boolean on){
        if(memory()==on)return;
        prefs.edit().putBoolean("anima_memory",on).apply();
        if(ready&&linked)socket.send("{\"type\":\"aw_off\"}");
    }
    void linked(boolean on){
        if(linked==on)return;
        linked=on;
        if(on){connect();announce();}
        else if(ready)socket.send("{\"type\":\"aw_off\"}");
    }
    void destroy(){close();}
    private void refresh(){changed.run();}
    private void close(){
        main.removeCallbacks(retry);main.removeCallbacks(ping);
        main.removeCallbacks(expire);selected=-1;allowedUntil=0;
        if(ready&&linked)watch.accept("{\"type\":\"aw_link\",\"on\":false}");
        ready=false;
        if(socket!=null){socket.cancel();socket=null;}
    }
    private void lost(WebSocket ws){
        if(ws!=socket)return;
        close();state="陪伴服务未连接";refresh();
        if(enabled())main.postDelayed(retry,15000);
    }
    private void connect(){
        if(!enabled()||socket!=null)return;
        state="正在连接陪伴服务";
        
        HttpUrl configured=new Request.Builder().url(MainActivity.WS).build().url();
        HttpUrl url=new HttpUrl.Builder().scheme("https").host("astrous.ltd").addPathSegment("ws")
                .addQueryParameter("token",configured.queryParameter("token")).build();
        socket=client.newWebSocket(new Request.Builder().url(url).build(),new WebSocketListener(){
            @Override public void onOpen(WebSocket ws,Response response){
                main.post(()->{if(ws==socket)ws.send("{\"type\":\"aw_begin\"}");});
            }
            @Override public void onFailure(WebSocket ws,Throwable t,Response response){main.post(()->lost(ws));}
            @Override public void onClosed(WebSocket ws,int code,String reason){main.post(()->lost(ws));}
            @Override public void onClosing(WebSocket ws,int code,String reason){ws.close(1000,"bye");main.post(()->lost(ws));}
            @Override public void onMessage(WebSocket ws,String text){
                main.post(()->{
                    if(ws!=socket||!enabled()||text.length()>16384)return;
                    try{
                        JSONObject a=new JSONObject(text);
                        if("aw_mind".equals(a.optString("type"))){
                            if(mind!=null && synced() && mode()!=1)mind.accept(a);
                            return;
                        }
                        if(text.length()>1024)return;
                        if("aw_ready".equals(a.optString("type"))){
                            if(!a.optBoolean("on")){lost(ws);return;}
                            ready=true;state="陪伴已连接";refresh();main.postDelayed(ping,60000);
                            announce();
                        }else if(!ready){lost(ws);}
                        else if("aw_mode".equals(a.optString("type"))){status(a);}
                        else if(!linked||!synced()){return;}
                        else if(("aw_story".equals(a.optString("type"))||"aw_failed".equals(a.optString("type")))&&!quiet()){
                            watch.accept(a.toString());
                        }else if("aw_act".equals(a.optString("type"))&&!quiet()
                                &&(!a.optBoolean("active")||free())){
                            watch.accept(a.toString());
                        }
                    }catch(JSONException ignored){}
                });
            }
        });
    }
    private boolean quiet(){
        try{
            return !synced() || mode()==1 || app.getSystemService(NotificationManager.class).getCurrentInterruptionFilter()
                     !=NotificationManager.INTERRUPTION_FILTER_ALL ||
                   app.getSystemService(AudioManager.class).getMode()!=AudioManager.MODE_NORMAL ||
                   app.getSystemService(UiModeManager.class).getCurrentModeType()==Configuration.UI_MODE_TYPE_CAR;
        }catch(RuntimeException unavailable){return true;}
    }
    void conversation(JSONObject raw)throws JSONException{
        if(!ready||!enabled()||!linked||socket==null)return;
        String type=raw.getString("type");
        if("aw_set".equals(type)){setMode(raw.getInt("mode"));return;}
        if("aw_more".equals(type)&&(!free()||quiet()))return;
        JSONObject frame=new JSONObject().put("type",type).put("t",raw.getLong("t")).put("n",raw.optInt("n",0));
        if("aw_reply".equals(type)){
            if(quiet())return;
            String text=raw.getString("text");
            if(text.length()>450)return;
            frame.put("text",text);
        }
        socket.send(frame.toString());
    }
    void sample(JSONObject raw)throws JSONException{
        if(!ready||!enabled()||!linked||socket==null||socket.queueSize()>256)return;
        boolean muted=quiet();
        long tick;
        JSONArray out=new JSONArray();
        JSONObject frame=new JSONObject().put("type","aw").put("q",muted)
                .put("ok",free()).put("mem",memory());
        if(raw.has("b")){
            byte[] bytes=WatchSample.unpack(raw.getString("b"));
            if(bytes==null)return;
            tick=WatchSample.time(bytes);
            for(int i=4;i<11;i++)out.put(bytes[i]&255);
            if(!muted&&(out.getInt(0)&8)!=0){
                JSONArray c=new JSONArray();
                for(int i=11;i<20;i++)c.put(bytes[i]&255);
                frame.put("c",c);
            }
            if(!muted){
                JSONArray x=new JSONArray();
                for(int i=20;i<30;i++)x.put(bytes[i]&255);
                frame.put("x",x);
            }
        }else{
            JSONArray data=raw.getJSONArray("d");
            if(data.length()!=7)return;
            tick=raw.getLong("t");
            for(int i=0;i<data.length();i++){
                int n=data.getInt(i);
                if(n<0||n>255)return;
                out.put(n);
            }
        }
        if(muted){out=new JSONArray().put(2).put(0).put(0).put(0).put(255).put(0).put(0);}
        socket.send(frame.put("t",tick).put("d",out).toString());
    }
}
