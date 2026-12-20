package com.astrous.phone;

import android.app.*;
import android.content.*;
import android.content.pm.ServiceInfo;
import android.os.*;
import android.util.Base64;
import org.json.*;
import java.io.IOException;
import java.util.concurrent.TimeUnit;
import okhttp3.*;


public final class RelayService extends Service {
    private static final String CHANNEL="watch-link", STOP="stop", PREF="watch";
    private static final int ID=1201;
    private final Handler main=new Handler(Looper.getMainLooper());
    private final OkHttpClient client=new OkHttpClient.Builder()
            .pingInterval(20, TimeUnit.SECONDS).readTimeout(35,TimeUnit.SECONDS).build();
    private final LocalBinder binder=new LocalBinder();
    final class LocalBinder extends Binder { RelayService get(){return RelayService.this;} }
    private static RelayService current;
    private WatchLink link;
    CompanionRelay companion;
    private SharedPreferences prefs;
    private boolean running, online, handshake, wasLinked, reconnect;
    private WebSocket socket;
    private WatchAudio recording;
    private boolean follow;
    private Call recognition;
    private String lastStatus="";
    Runnable changed;
    private final Runnable retrySocket=this::connectServer;
    private final Runnable retryWatch=()->{
        if (running && !link.active() && !address().isEmpty()) link.restore(address());
    };
    private final Runnable heartbeat=new Runnable() {
        @Override public void run() {
            if (!running) return;
            if (online && socket!=null) socket.send("{\"type\":\"ping\"}");
            main.postDelayed(this,60000);
        }
    };

    @Override public void onCreate() {
        super.onCreate();
        current=this;
        prefs=getSharedPreferences(PREF,MODE_PRIVATE);
        link=new WatchLink(this,this::stateChanged,this::fromWatch);
        
        
        companion=new CompanionRelay(this,new Handler(Looper.getMainLooper()),prefs,client,link::forward,()->{
            if(changed!=null)changed.run();
        });
        NotificationChannel channel=new NotificationChannel(CHANNEL,"手表中继",NotificationManager.IMPORTANCE_LOW);
        channel.setShowBadge(false);
        getSystemService(NotificationManager.class).createNotificationChannel(channel);
    }
    @Override public IBinder onBind(Intent i) {return binder;}
    private String address(){ return prefs.getString("address",""); }
    String status(){
        if (!running) return lastStatus.isEmpty() ? "未连接" : lastStatus;
        if (handshake) return online ? "中继已连接" : "服务器重连中";
        return link.linked() ? "正在验证手表" : link.state();
    }
    boolean active(){return running;}
    boolean scanning(){return link.scanning();}
    boolean linked(){return handshake;}
    boolean canReconnect(){return !running && !link.needsScan() && !address().isEmpty();}

    private Notification ongoing() {
        int flags=PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT;
        PendingIntent open=PendingIntent.getActivity(this,0,new Intent(this,MainActivity.class)
                .addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP),flags);
        PendingIntent stop=PendingIntent.getService(this,1,new Intent(this,RelayService.class).setAction(STOP),flags);
        return new Notification.Builder(this,CHANNEL)
                .setSmallIcon(android.R.drawable.stat_sys_data_bluetooth)
                .setContentTitle("Astrous W1").setContentText(status()).setContentIntent(open)
                .setOngoing(true).setOnlyAlertOnce(true).setCategory(Notification.CATEGORY_SERVICE)
                .addAction(new Notification.Action.Builder(null,"断开",stop).build()).build();
    }
    @Override public int onStartCommand(Intent intent,int flags,int id) {
        if (intent!=null && STOP.equals(intent.getAction())) { shutdown("已断开"); return START_NOT_STICKY; }
        if (running) return START_STICKY;
        reconnect=intent==null || intent.getBooleanExtra("reconnect",false);
        if (intent==null && (!prefs.getBoolean("resume",false) || address().isEmpty())) {
            stopSelf(); return START_NOT_STICKY;
        }
        running=true;
        try {
            if (Build.VERSION.SDK_INT>=29) startForeground(ID,ongoing(),ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE);
            else startForeground(ID,ongoing());
        } catch (SecurityException | IllegalStateException e) {
            shutdown("需要蓝牙和后台运行权限");
            return START_NOT_STICKY;
        }
        if (reconnect && !address().isEmpty()) link.restore(address());
        else link.start(false);
        main.post(heartbeat);
        return START_STICKY;
    }
    void shutdown(String reason) {
        running=false;
        prefs.edit().putBoolean("resume",false).apply();
        lastStatus=reason;
        release();
        stopForeground(STOP_FOREGROUND_REMOVE);
        stopSelf();
    }
    private void release() {
        main.removeCallbacksAndMessages(null);
        closeServer();
        link.disconnect("未连接");
    }
    @Override public void onDestroy() {
        current=null;
        running=false;
        changed=null;
        release();
        companion.destroy();
        super.onDestroy();
    }
    private void stateChanged() {
        if (wasLinked && !link.linked()) closeServer();
        if (!wasLinked && link.linked()) main.postDelayed(helloTimeout,12000);
        wasLinked=link.linked();
        if (running) {
            main.removeCallbacks(retryWatch);
            if (!link.active()) {
                
                
                main.post(()->{
                    if (!running || link.active()) return;
                    if (reconnect && !link.needsScan() && !address().isEmpty()) {
                        main.removeCallbacks(retryWatch);
                        main.postDelayed(retryWatch,15000);
                    }
                    else shutdown(link.state());
                });
            }
            String state=status();
            if (!state.equals(lastStatus)) {
                lastStatus=state;
                try { getSystemService(NotificationManager.class).notify(ID,ongoing()); }
                catch (SecurityException ignored) {  }
            }
        }
        if (changed!=null) changed.run();
    }
    private void closeServer() {
        companion.linked(false);
        handshake=false;
        online=false;
        main.removeCallbacks(retrySocket);
        main.removeCallbacks(helloTimeout);
        if (socket!=null) socket.cancel();
        socket=null;
        if (recognition!=null) recognition.cancel();
        recognition=null;
        recording=null;
    }
    private final Runnable helloTimeout=()->{
        if (running && link.linked() && !handshake) link.disconnect("未收到手表握手，请检查固件");
    };
    private void connectServer() {
        if (!running || !handshake || socket!=null) return;
        socket=client.newWebSocket(new Request.Builder().url(MainActivity.WS).build(),new WebSocketListener(){
            @Override public void onOpen(WebSocket ws, Response response){
                main.post(()->{
                    if (socket!=ws) return;
                    online=true;
                    link.forward("{\"type\":\"link\",\"online\":true}");
                    companion.linked(true);
                    stateChanged();
                });
            }
            @Override public void onMessage(WebSocket ws,String json) {
                main.post(()->{
                    if (socket!=ws || !handshake) return;
                    try {
                        JSONObject frame=new JSONObject(json);
                        switch (frame.optString("type")) {
                            case "start","delta","done","error","status","scripts","partial","asr_final" -> {
                                String data=frame.toString();
                                if (data.getBytes(java.nio.charset.StandardCharsets.UTF_8).length<=65535)
                                    link.forward(data);
                                else error("回复过长");
                            }
                        }
                    } catch (JSONException ignored) {}
                });
            }
            @Override public void onClosing(WebSocket ws,int code,String reason) {
                ws.close(1000,"bye"); main.post(()->offline(ws));
            }
            @Override public void onFailure(WebSocket ws,Throwable e,Response response){main.post(()->offline(ws));}
        });
    }
    private void offline(WebSocket ws) {
        if (ws!=socket) return;
        companion.linked(false);
        socket=null;
        online=false;
        recording=null;
        if (recognition!=null) recognition.cancel();
        recognition=null;
        link.forward("{\"type\":\"link\",\"online\":false}");
        stateChanged();
        main.postDelayed(retrySocket,3000);
    }
    private void error(String message) {
        if (handshake) link.forward("{\"type\":\"error\",\"message\":"+JSONObject.quote(message)+"}");
    }
    private void fromWatch(String json) {
        if (!running || !link.linked()) return;
        try {
            JSONObject frame=new JSONObject(json);
            String type=frame.getString("type");
            if ("hello".equals(type) && frame.optInt("v")==1) {
                handshake=true;
                reconnect=true;
                main.removeCallbacks(helloTimeout);
                prefs.edit().putString("address",link.address()).putBoolean("resume",true).apply();
                link.forward("{\"type\":\"link\",\"online\":"+online+"}");
                connectServer();
                stateChanged();
                return;
            }
            if (!handshake || !online || socket==null) return;
            switch (type) {
                case "aw_set","aw_more","aw_seen","aw_cancel","aw_reply" -> {
                    try { companion.conversation(frame); } catch (JSONException ignored) {}
                }
                case "aw" -> {
                    try { companion.sample(frame); } catch (JSONException ignored) {}
                }
                case "mic_begin" -> {follow=frame.optBoolean("follow");recording=new WatchAudio();}
                case "mic" -> {
                    if (recording!=null) recording.append(frame.getInt("offset"),frame.getInt("samples"),
                            Base64.decode(frame.getString("data"),Base64.NO_WRAP));
                }
                case "mic_end" -> {
                    if (recording!=null) recognize(recording.finish(frame.getInt("samples")));
                    recording=null;
                }
                case "scripts","mouse","user","proximity","audio_start","audio","audio_end" -> {
                    if (!socket.send(json)) error("服务器未连接");
                }
            }
        } catch (IllegalArgumentException | JSONException e) {
            recording=null;
            error("传输中断，请重试");
        }
    }
    private void recognize(byte[] wave) {
        if (recognition!=null) recognition.cancel();
        String endpoint=MainActivity.WS.replaceFirst("^ws","http").replace("/ws?","/asr?");
        if(follow){
            HttpUrl target=new Request.Builder().url(endpoint).build().url();
            endpoint=target.newBuilder().scheme("https").host("astrous.ltd").port(443).build().toString();
        }
        Request request=new Request.Builder().url(endpoint)
                .post(RequestBody.create(wave,MediaType.get("audio/wav"))).build();
        recognition=client.newCall(request);
        recognition.enqueue(new Callback(){
            @Override public void onFailure(Call call,IOException e){finish(call,null);}
            @Override public void onResponse(Call call,Response response) {
                String text=null;
                try (response) {
                    if (response.isSuccessful() && response.body()!=null)
                        text=new JSONObject(response.body().string()).optString("text","");
                } catch (IOException | JSONException ignored) {}
                finish(call,text);
            }
            private void finish(Call call,String text) {
                main.post(()->{
                    if (recognition!=call) return;
                    recognition=null;
                    if (text==null) error("语音识别失败");
                    else link.forward("{\"type\":\"asr_final\",\"content\":"+JSONObject.quote(text)+"}");
                });
            }
        });
    }
    void mirror(String type,String text) {
        if (!handshake) return;
        try { link.forward(new JSONObject().put("type","mirror").put("event",type).put("content",text).toString()); }
        catch (JSONException ignored) {}
    }

    
    static boolean canNotifyWatch() {
        RelayService service=current;
        return service!=null && service.handshake && service.link.linked();
    }
    static void notifyWatch(String frame) {
        if (canNotifyWatch()) current.link.forward(frame);
    }
}
