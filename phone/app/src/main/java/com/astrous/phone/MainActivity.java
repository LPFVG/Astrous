package com.astrous.phone;

import android.Manifest;
import android.app.Activity;
import android.app.Dialog;
import android.app.NotificationManager;
import android.content.*;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.SystemClock;
import android.provider.Settings;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.os.Build;
import android.os.Bundle;
import android.speech.SpeechRecognizer;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.inputmethod.InputMethodManager;
import android.widget.*;

import org.json.JSONException;
import org.json.JSONObject;

import java.util.UUID;
import java.util.concurrent.TimeUnit;

import okhttp3.OkHttpClient;
import okhttp3.Request;
import okhttp3.Response;
import okhttp3.WebSocket;
import okhttp3.WebSocketListener;

public class MainActivity extends Activity {
    static final String WS = "ws://YOUR_SERVER_HOST/ws?token=YOUR_RELAY_TOKEN";
    private static final int AUDIO = 1, BLUETOOTH = 2;
    private final OkHttpClient client = new OkHttpClient.Builder()
            .pingInterval(20, TimeUnit.SECONDS).readTimeout(0, TimeUnit.MILLISECONDS).build();
    private WebSocket socket;
    private String deviceId;
    private boolean online, reconnectRequested, inConversation, split;
    private RelayService watch;
    private boolean bound;
    private final ServiceConnection service=new ServiceConnection(){
        @Override public void onServiceConnected(ComponentName name,IBinder binder) {
            watch=((RelayService.LocalBinder)binder).get();
            watch.changed=MainActivity.this::refreshDevices;
            refreshDevices();
        }
        @Override public void onServiceDisconnected(ComponentName name) {
            watch=null;
            refreshDevices();
        }
    };
    private Dictation speech;
    private Dialog connections;
    private LinearLayout root, messages;
    private ScrollView conversation;
    private View home;
    private EyeView orb;
    private final ExpressionStream cues=new ExpressionStream();
    private TextView playing;
    private final Handler playback=new Handler(Looper.getMainLooper());
    private long cueAt;
    private EditText input;
    private TextView devices, title, reply;
    private ImageButton history, mindButton;
    private MindPage mind;
    private boolean resumed;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        setContentView(R.layout.main);
        root = findViewById(R.id.root);
        home = findViewById(R.id.home);
        title = findViewById(R.id.title);
        devices = findViewById(R.id.devices);
        history = findViewById(R.id.history);
        conversation = findViewById(R.id.conversation);
        messages = findViewById(R.id.messages);
        orb = findViewById(R.id.orb);
        input = findViewById(R.id.input);
        speech = new Dictation(orb, findViewById(R.id.status), findViewById(R.id.hint), input);
        bound=bindService(new Intent(this,RelayService.class),service,BIND_AUTO_CREATE);
        deviceId = getPreferences(MODE_PRIVATE).getString("deviceId", null);
        if (deviceId == null) {
            deviceId = UUID.randomUUID().toString();
            getPreferences(MODE_PRIVATE).edit().putString("deviceId", deviceId).apply();
        }
        configureLayout();
        mindButton=findViewById(R.id.mind);
        mindButton.setOnClickListener(v -> showMind(mind==null));
        history.setOnClickListener(v -> showConversation(!inConversation));
        devices.setOnClickListener(v -> showConnections());
        input.setOnFocusChangeListener((v, focused) -> { if (focused) speech.cancel(); });
        findViewById(R.id.status).setOnClickListener(v -> dictate());
        findViewById(R.id.send).setOnClickListener(v -> sendText());
        connectServer();
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private void configureLayout() {
        Window window = getWindow();
        if (Build.VERSION.SDK_INT >= 30) window.setDecorFitsSystemWindows(false);
        else window.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR
                | View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR);
        root.setOnApplyWindowInsetsListener((v, bars) -> {
            int top, bottom, left, right;
            boolean keyboard;
            if (Build.VERSION.SDK_INT >= 30) {
                var safe = bars.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout()
                        | WindowInsets.Type.ime());
                top = safe.top;
                bottom = safe.bottom;
                left = safe.left;
                right = safe.right;
                keyboard = bars.isVisible(WindowInsets.Type.ime());
            } else {
                top = bars.getSystemWindowInsetTop();
                bottom = bars.getSystemWindowInsetBottom();
                left = bars.getSystemWindowInsetLeft();
                right = bars.getSystemWindowInsetRight();
                keyboard = bottom > dp(100);
            }
            int height = v.getRootView().getHeight() - top - bottom;
            int width=v.getRootView().getWidth()-left-right;
            boolean wide=width>dp(580) && width>height*1.35f;
            if(wide!=split){split=wide;arrangeFace();}
            int margin = Math.max(dp(22), (width - dp(split ? 880 : 500)) / 2);
            boolean compact = keyboard || height < dp(540);
            v.setPadding(left + margin, top + dp(compact ? 0 : 14),
                    right + margin, bottom + dp(compact ? 6 : 20));
            findViewById(R.id.header).setVisibility(height < dp(220) ? View.GONE : View.VISIBLE);
            devices.setVisibility(mind!=null || height < dp(350) || keyboard ? View.GONE : View.VISIBLE);
            home.setPadding(0,0,0,dp(compact ? 8 : 36));
            input.setMaxLines(height < dp(220) ? 1 : 3);
            findViewById(R.id.hint).setVisibility(compact ? View.GONE : View.VISIBLE);
            findViewById(R.id.status).setVisibility(height < dp(290) ? View.GONE : View.VISIBLE);
            return bars;
        });
        root.addOnLayoutChangeListener((v, l,t,r,b, ol,ot,or,ob) -> {
            if (r - l != or - ol || b - t != ob - ot) v.requestApplyInsets();
        });
    }

    @Override public boolean dispatchTouchEvent(MotionEvent event) {
        if (orb!=null && mind==null) orb.follow(event);
        return super.dispatchTouchEvent(event);
    }

    private void hideKeyboard() {
        input.clearFocus();
        getSystemService(InputMethodManager.class).hideSoftInputFromWindow(input.getWindowToken(), 0);
    }

    private void arrangeFace(){
        LinearLayout body=findViewById(R.id.body);
        View panel=findViewById(R.id.panel);
        body.setOrientation(split ? LinearLayout.HORIZONTAL : LinearLayout.VERTICAL);
        if(split){
            orb.setLayoutParams(new LinearLayout.LayoutParams(0,-1,.85f));
            LinearLayout.LayoutParams right=new LinearLayout.LayoutParams(0,-1,1);
            right.setMarginStart(dp(16));
            panel.setLayoutParams(right);
        } else {
            orb.setLayoutParams(new LinearLayout.LayoutParams(-1,0,inConversation ? .25f : 1));
            panel.setLayoutParams(new LinearLayout.LayoutParams(-1,inConversation ? 0 : -2,inConversation ? 1 : 0));
        }
    }

    private void showMind(boolean open) {
        speech.cancel();
        hideKeyboard();
        if(open){
            mind=new MindPage(this);
            root.addView(mind,new LinearLayout.LayoutParams(-1,0,1));
            mind.setAlpha(0);
            mind.setTranslationY(dp(12));
            mind.animate().alpha(1).translationY(0).setDuration(240).start();
            refreshMind();
        }else{
            mind.stop();
            root.removeView(mind);
            mind=null;
        }
        findViewById(R.id.body).setVisibility(open?View.GONE:View.VISIBLE);
        devices.setVisibility(open?View.GONE:View.VISIBLE);
        history.setVisibility(open?View.GONE:View.VISIBLE);
        mindButton.setImageResource(open?R.drawable.back:R.drawable.mind);
        mindButton.setContentDescription(open?"返回语音首页":"内心世界");
        title.setText(open?"内心世界":getString(R.string.brand));
        root.requestApplyInsets();
    }
    private void refreshMind(){
        if(mind!=null && resumed)mind.bind(watch==null?null:watch.companion);
    }
    private void showConversation(boolean show) {
        mindButton.setVisibility(show?View.GONE:View.VISIBLE);
        speech.cancel();
        hideKeyboard();
        if(!split) orb.moveWithLayout();
        inConversation = show;
        home.setVisibility(show ? View.GONE : View.VISIBLE);
        conversation.setVisibility(show ? View.VISIBLE : View.GONE);
        arrangeFace();
        FrameLayout.LayoutParams position = (FrameLayout.LayoutParams) history.getLayoutParams();
        position.gravity = Gravity.CENTER_VERTICAL | (show ? Gravity.START : Gravity.END);
        history.setLayoutParams(position);
        history.setImageResource(show ? R.drawable.back : R.drawable.history);
        history.setContentDescription(show ? "返回语音首页" : "本次对话");
        title.setText(show ? R.string.history : R.string.brand);
        View page = show ? conversation : home;
        page.setAlpha(0);
        page.setTranslationY(dp(12));
        page.animate().alpha(1).translationY(0).setDuration(260).start();
        if (show) scrollToLast();
    }

    @Override public void onBackPressed() {
        if (speech.active()) speech.cancel();
        else if (mind!=null) showMind(false);
        else if (inConversation) showConversation(false);
        else super.onBackPressed();
    }

    private void dictate() {
        hideKeyboard();
        if (!SpeechRecognizer.isRecognitionAvailable(this)) {
            speech.finish("未安装语音识别服务，请键盘输入");
        } else if (checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[]{Manifest.permission.RECORD_AUDIO}, AUDIO);
        } else speech.toggle();
    }

    private void startWatch(boolean reconnect) {
        startForegroundService(new Intent(this,RelayService.class).putExtra("reconnect",reconnect));
        if (Build.VERSION.SDK_INT>=33 && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS)!=PackageManager.PERMISSION_GRANTED)
            requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS},3);
    }

    private void requestWatch(boolean reconnect) {
        if (watch==null) return;
        if (watch.active()) {
            watch.shutdown("未连接");
            return;
        }
        String[] permissions = Build.VERSION.SDK_INT >= 31
                ? new String[]{Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT}
                : new String[]{Manifest.permission.ACCESS_FINE_LOCATION};
        for (String permission : permissions) {
            if (checkSelfPermission(permission) != PackageManager.PERMISSION_GRANTED) {
                reconnectRequested = reconnect;
                requestPermissions(permissions, BLUETOOTH);
                return;
            }
        }
        startWatch(reconnect);
    }

    @Override public void onRequestPermissionsResult(int code, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(code, permissions, results);
        boolean granted = results.length > 0;
        for (int result : results) granted &= result == PackageManager.PERMISSION_GRANTED;
        if (code == AUDIO) {
            if (granted) speech.toggle();
            else speech.finish("请在设置中允许使用麦克风，或键盘输入");
        } else if (code == BLUETOOTH) {
            if (granted) startWatch(reconnectRequested);
            else Toast.makeText(this,Build.VERSION.SDK_INT >= 31 ? "需要附近设备权限" : "需要位置权限",Toast.LENGTH_SHORT).show();
        }
    }

    private void showConnections() {
        speech.cancel();
        hideKeyboard();
        if (connections == null) {
            connections = new Dialog(this);
            connections.requestWindowFeature(Window.FEATURE_NO_TITLE);
            connections.setContentView(R.layout.connections);
            connections.setCanceledOnTouchOutside(true);
            Window window = connections.getWindow();
            window.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
            window.setLayout(-1, -2);
            window.setGravity(Gravity.BOTTOM);
            window.setDimAmount(.24f);
            window.setWindowAnimations(android.R.style.Animation_InputMethod);
            connections.findViewById(R.id.access).setOnClickListener(v ->
                    startActivity(new Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS)));
            CompoundButton sync=connections.findViewById(R.id.syncAll);
            sync.setOnCheckedChangeListener((button,on)->{
                if (button.isEnabled()) MessageListener.setSyncEnabled(this,on);
            });
            connections.findViewById(R.id.scan).setOnClickListener(v -> requestWatch(false));
            connections.findViewById(R.id.reconnect).setOnClickListener(v -> requestWatch(true));
            connections.findViewById(R.id.retry).setOnClickListener(v -> connectServer());
            connections.findViewById(R.id.close).setOnClickListener(v -> connections.dismiss());
        }
        refreshDevices();
        connections.show();
    }

    private void refreshDevices() {
        refreshMind();
        String label = "W1  ·  " + (watch==null ? "未连接" : watch.status());
        devices.setText(label);
        devices.setContentDescription(label + "，管理设备连接");
        if (connections == null) return;
        TextView detail = connections.findViewById(R.id.watchState);
        detail.setText(label);
        Button scan = connections.findViewById(R.id.scan);
        ComponentName listener=new ComponentName(this,MessageListener.class);
        boolean access;
        if (Build.VERSION.SDK_INT>=27) {
            access=getSystemService(NotificationManager.class).isNotificationListenerAccessGranted(listener);
        } else {
            String granted=Settings.Secure.getString(getContentResolver(),"enabled_notification_listeners");
            access=granted!=null && java.util.Arrays.asList(granted.split(":")).contains(listener.flattenToString());
        }
        ((Button)connections.findViewById(R.id.access)).setText(access ? "管理通知访问" : "授权通知访问");
        CompoundButton sync=connections.findViewById(R.id.syncAll);
        sync.setEnabled(access);
        sync.setChecked(access && MessageListener.syncEnabled(this));
        CompoundButton anima=connections.findViewById(R.id.anima);
        CompoundButton memory=connections.findViewById(R.id.animaMemory);
        RadioGroup modes=connections.findViewById(R.id.animaMode);
        CompanionRelay c=watch==null?null:watch.companion;
        anima.setOnCheckedChangeListener(null);
        memory.setOnCheckedChangeListener(null);
        modes.setOnCheckedChangeListener(null);
        anima.setEnabled(c!=null);anima.setChecked(c!=null&&c.enabled());
        memory.setEnabled(anima.isChecked());memory.setChecked(c!=null&&c.memory());
        boolean synced=c!=null&&c.synced();
        for(int i=0;i<modes.getChildCount();i++)modes.getChildAt(i).setEnabled(synced);
        if(synced)modes.check(c.mode()==2?R.id.animaFree:c.mode()==1?R.id.animaQuiet:R.id.animaNormal);
        else modes.clearCheck();
        TextView hint=connections.findViewById(R.id.animaModeHint);
        hint.setText(!synced?"连接陪伴服务后可同步状态":c.mode()==1?"暂停云端探索和提醒。表盘仍可看向声源。":
                c.mode()==2?"允许主动提醒，30 分钟后回到日常。系统勿扰优先。":
                "日常可安静探索。仅空闲时可主动提醒，每次 30 分钟。");
        anima.setText("表盘陪伴  ·  "+(c==null?"等待连接":c.state()));
        if(c!=null){
            anima.setOnCheckedChangeListener((b,on)->c.setEnabled(on));
            memory.setOnCheckedChangeListener((b,on)->c.setMemory(on));
            modes.setOnCheckedChangeListener((group,id)->{
                if(id!=-1)c.setMode(id==R.id.animaFree?2:id==R.id.animaQuiet?1:0);
            });
        }
        scan.setEnabled(watch!=null);
        scan.setText(watch==null ? "准备中" : watch.scanning() ? "停止扫描" : watch.linked() ? "断开连接" :
                watch.active() ? "取消连接" : "扫描手表");
        connections.findViewById(R.id.reconnect).setVisibility(watch!=null && watch.canReconnect() ? View.VISIBLE : View.GONE);
        TextView server = connections.findViewById(R.id.serverState);
        server.setText(getString(R.string.server_state, online ? "已连接" : socket == null ? "未连接" : "连接中…"));
        connections.findViewById(R.id.retry).setVisibility(socket == null ? View.VISIBLE : View.GONE);
    }

    private void connectServer() {
        if (socket != null) return;
        socket = client.newWebSocket(new Request.Builder().url(WS).build(), new WebSocketListener() {
            @Override public void onOpen(WebSocket ws, Response response) {
                runOnUiThread(() -> {
                    if (socket != ws) return;
                    online = true;
                    refreshDevices();
                });
            }
            @Override public void onMessage(WebSocket ws, String text) {
                runOnUiThread(() -> { if (socket == ws) receive(text); });
            }
            @Override public void onClosing(WebSocket ws, int code, String reason) {
                ws.close(1000, null);
                runOnUiThread(() -> disconnected(ws));
            }
            @Override public void onFailure(WebSocket ws, Throwable error, Response response) {
                runOnUiThread(() -> disconnected(ws));
            }
        });
        refreshDevices();
    }

    private void disconnected(WebSocket ws) {
        if (socket != ws) return;
        socket = null;
        if (online) message("连接提示", "服务器连接已断开，可在设备连接中重试。");
        online = false;
        finishReply();
        refreshDevices();
    }

    
    
    private void reveal(int id,String text) {
        TextView target=reply;
        long now=SystemClock.uptimeMillis();
        if(id>=0) cueAt=Math.max(now,cueAt+430);
        Runnable display=()->{
            boolean follow=!conversation.canScrollVertically(1);
            if(playing==target){
                orb.stream();
                if(id>=0) orb.expression(id);
            }
            target.append(text);
            if(follow) scrollToLast();
        };
        if(cueAt>now) playback.postAtTime(display,cueAt);
        else display.run();
    }

    private void finishReply() {
        String pending=cues.finish();
        if(reply==null) {
            if(playing==null) orb.finishReply();
            return;
        }
        if(!pending.isEmpty()) reveal(-1,pending);
        TextView target=reply;
        Runnable end=()->{
            if(playing==target){playing=null;orb.finishReply();}
        };
        if(cueAt>SystemClock.uptimeMillis()) playback.postAtTime(end,cueAt);
        else end.run();
        if(watch!=null) watch.mirror("done", "");
        reply=null;
    }

    private void receive(String json) {
        try {
            JSONObject data = new JSONObject(json);
            switch (data.optString("type")) {
                case "delta" -> {
                    String text = data.optString("content");
                    if (text.isEmpty()) return;
                    if (reply == null) {
                        playing=reply=message("ASTROUS", "");
                        cueAt=0;
                        orb.stream();
                    }
                    cues.feed(text,this::reveal);
                    if (watch!=null) watch.mirror("delta",text);
                }
                case "done" -> finishReply();
                case "error" -> {
                    finishReply();
                    message("服务器提示", data.optString("message", "请稍后重试"));
                }
            }
        } catch (JSONException ignored) {}
    }

    private boolean submit(String text) {
        if (!online || socket == null) return false;
        try {
            JSONObject device = new JSONObject().put("mac", "android-" + deviceId).put("model", "Astrous Phone");
            return socket.send(new JSONObject().put("type", "user").put("text", text)
                    .put("device", device).toString());
        } catch (JSONException e) { return false; }
    }

    private void sendText() {
        speech.cancel();
        String text = input.getText().toString().trim();
        if (text.isEmpty()) {
            input.requestFocus();
            getSystemService(InputMethodManager.class).showSoftInput(input, 0);
        } else if (!submit(text)) {
            Toast.makeText(this, "服务器未连接，消息已保留", Toast.LENGTH_SHORT).show();
            showConnections();
        } else {
            input.setText("");
            message("我", text);
            if (inConversation) hideKeyboard();
            else showConversation(true);
            playing=null;
            orb.waitForReply();
        }
    }

    private TextView message(String sender, String text) {
        findViewById(R.id.empty).setVisibility(View.GONE);
        boolean mine = sender.equals("我");
        TextView label = new TextView(this);
        label.setText(sender);
        label.setTextColor(getColor(R.color.muted));
        label.setTextSize(13);
        label.setLetterSpacing(.06f);
        label.setPadding(0, dp(14), 0, dp(6));
        label.setGravity(mine ? Gravity.END : Gravity.START);
        messages.addView(label, -1, -2);
        TextView body = new TextView(this);
        body.setText(text);
        body.setTextIsSelectable(true);
        body.setTextSize(17);
        body.setLineSpacing(dp(3), 1);
        body.setTextColor(getColor(R.color.ink));
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-2, -2);
        params.bottomMargin = dp(12);
        if (mine) {
            params.gravity = Gravity.END;
            body.setBackgroundResource(R.drawable.message);
            body.setPadding(dp(18), dp(12), dp(18), dp(12));
        }
        messages.addView(body, params);
        scrollToLast();
        return body;
    }

    private void scrollToLast() {
        if (inConversation) conversation.post(() ->
                conversation.scrollTo(0, Math.max(0, messages.getHeight() - conversation.getHeight())));
    }

    @Override protected void onResume() {
        super.onResume();
        resumed=true;
        refreshDevices();
        connectServer();
    }

    @Override protected void onPause() {
        resumed=false;
        if(mind!=null)mind.stop();
        super.onPause();
    }
    @Override protected void onStop() {
        speech.cancel();
        super.onStop();
    }

    @Override protected void onDestroy() {
        if (connections != null) connections.dismiss();
        finishReply();
        playback.removeCallbacksAndMessages(null);
        if (watch!=null) watch.changed=null;
        if (bound) unbindService(service);
        if (socket != null) socket.close(1000, "bye");
        socket = null;
        super.onDestroy();
    }
}
