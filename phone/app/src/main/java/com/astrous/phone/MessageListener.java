package com.astrous.phone;

import android.app.Notification;
import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.os.Bundle;
import android.os.Parcelable;
import android.service.notification.NotificationListenerService;
import android.service.notification.StatusBarNotification;
import android.text.TextUtils;
import org.json.*;
import java.util.LinkedHashMap;
import java.util.concurrent.ThreadLocalRandom;


public final class MessageListener extends NotificationListenerService {
    private static final String PREF="messages", SYNC="all";
    private final Notices notices=new Notices();

    static boolean syncEnabled(Context context) {
        return context.getSharedPreferences(PREF,MODE_PRIVATE).getBoolean(SYNC,true);
    }
    static void setSyncEnabled(Context context,boolean enabled) {
        context.getSharedPreferences(PREF,MODE_PRIVATE).edit().putBoolean(SYNC,enabled).apply();
    }

    private String source(StatusBarNotification event) {
        String pkg=event.getPackageName();
        PackageManager pm=getPackageManager();
        try {
            
            
            Bundle extras=event.getNotification().extras;
            ApplicationInfo app=extras==null ? null : extras.getParcelable("android.appInfo");
            if (app==null || !pkg.equals(app.packageName)) app=pm.getApplicationInfo(pkg,0);
            String label=clean(pm.getApplicationLabel(app),40);
            if (!label.isEmpty()) return label;
        } catch (PackageManager.NameNotFoundException | RuntimeException ignored) {}
        return clean(pkg,40);
    }

    @Override public void onNotificationPosted(StatusBarNotification event) {
        if (event==null || event.getNotification()==null || !RelayService.canNotifyWatch() || !syncEnabled(this)) return;
        
        if (getPackageName().equals(event.getPackageName()) && "watch-link".equals(event.getNotification().getChannelId())) return;
        String frame=notices.format(event.getKey(),source(event),event.getNotification(),event.getPostTime());
        if (frame!=null) RelayService.notifyWatch(frame);
    }
    @Override public void onNotificationRemoved(StatusBarNotification event) {
        if (event!=null) notices.removed(event.getKey());
    }
    @Override public void onListenerDisconnected() { notices.active.clear(); }

    private static String clean(CharSequence value,int limit) {
        if (value==null) return "";
        String s=value.toString().replaceAll("[\\p{Cntrl}\\s]+"," ").trim();
        if (s.codePointCount(0,s.length())<=limit) return s;
        return s.substring(0,s.offsetByCodePoints(0,limit))+"…";
    }
    private static String first(Bundle extras,int limit,String... keys) {
        for (String key:keys) {
            String value=clean(extras.getCharSequence(key),limit);
            if (!value.isEmpty()) return value;
        }
        return "";
    }

    static final class Notices {
        private static final class Entry {
            int id, fingerprint;
            long time;
        }
        private final LinkedHashMap<String,Entry> active=new LinkedHashMap<>(64,.75f,true);
        void removed(String key) { active.remove(key); }

        String format(String key,String app,Notification n,long time) {
            boolean secret=n.visibility==Notification.VISIBILITY_SECRET;
            Bundle extras=secret || n.extras==null ? Bundle.EMPTY : n.extras;
            String title=first(extras,40,Notification.EXTRA_TITLE,Notification.EXTRA_TITLE_BIG,
                    Notification.EXTRA_CONVERSATION_TITLE);
            String text=first(extras,320,Notification.EXTRA_BIG_TEXT,Notification.EXTRA_TEXT);
            if (text.isEmpty()) {
                Parcelable[] messages=extras.getParcelableArray(Notification.EXTRA_MESSAGES);
                if (messages!=null && messages.length>0 && messages[messages.length-1] instanceof Bundle last) {
                    text=first(last,320,"text");
                    if (title.isEmpty()) title=first(last,40,"sender");
                }
            }
            if (text.isEmpty()) {
                CharSequence[] lines=extras.getCharSequenceArray(Notification.EXTRA_TEXT_LINES);
                if (lines!=null) text=clean(TextUtils.join(" · ",lines),320);
            }
            if (text.isEmpty()) text=first(extras,320,Notification.EXTRA_SUB_TEXT,
                    Notification.EXTRA_SUMMARY_TEXT,Notification.EXTRA_INFO_TEXT);
            int max=extras.getInt(Notification.EXTRA_PROGRESS_MAX);
            if (max>0 && !extras.getBoolean(Notification.EXTRA_PROGRESS_INDETERMINATE) && !text.contains("%")) {
                long percent=Math.min(100,Math.max(0,100L*extras.getInt(Notification.EXTRA_PROGRESS)/max));
                text=clean(text+" "+percent+"%",320);
            }
            if (title.isEmpty()) title=app;
            if (text.isEmpty()) text=secret ? "通知内容已隐藏" : "请在手机上查看";
            boolean persistent=(n.flags & (Notification.FLAG_ONGOING_EVENT | Notification.FLAG_FOREGROUND_SERVICE))!=0
                    || max>0 || extras.getBoolean(Notification.EXTRA_PROGRESS_INDETERMINATE)
                    || extras.containsKey(Notification.EXTRA_MEDIA_SESSION);
            int fingerprint=java.util.Objects.hash(app,title,text);
            Entry prior=active.get(key);
            if (prior!=null && prior.fingerprint==fingerprint && (prior.id!=0 || prior.time==time)) return null;
            Entry entry=new Entry();
            if (persistent) entry.id=prior!=null && prior.id!=0 ? prior.id :
                    ThreadLocalRandom.current().nextInt(1,Integer.MAX_VALUE);
            entry.fingerprint=fingerprint;
            entry.time=time;
            active.put(key,entry);
            if (active.size()>128) active.remove(active.keySet().iterator().next());
            try {
                JSONObject frame=new JSONObject().put("type","notice").put("app",app)
                        .put("time",new java.text.SimpleDateFormat("HH:mm",java.util.Locale.ROOT)
                                .format(new java.util.Date(time)))
                        .put("title",title).put("text",text);
                if (entry.id!=0) {
                    frame.put("ongoing",entry.id);
                    if (prior!=null && prior.id==entry.id) frame.put("refresh",true);
                }
                return frame.toString();
            } catch (JSONException ignored) { return null; }
        }
    }
}
