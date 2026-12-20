package com.astrous.phone;

import android.content.Context;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.view.Gravity;
import android.view.View;
import android.widget.*;
import org.json.JSONArray;
import org.json.JSONObject;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;


final class MindPage extends ScrollView {
    private final LinearLayout column;
    private final int ink, paper, muted, sand;
    private CompanionRelay relay;
    private String last, lastEntries;
    private TextView status;
    private boolean polling;
    private final Runnable timeout=()->render("timeout",null);
    private final Runnable poll=new Runnable(){
        public void run(){
            if(!polling)return;
            postDelayed(this,8000);
            postDelayed(timeout,5500);
            relay.readMind(view->{
                removeCallbacks(timeout);
                render(view.optString("state"),view);
            });
        }
    };

    MindPage(Context context){
        super(context);
        ink=context.getColor(R.color.ink);
        paper=context.getColor(R.color.paper);
        muted=context.getColor(R.color.muted);
        sand=context.getColor(R.color.sand);
        setVerticalScrollBarEnabled(false);
        column=stack();
        addView(column,new FrameLayout.LayoutParams(-1,-2,Gravity.CENTER_HORIZONTAL));
        column.setPadding(0,dp(18),0,dp(26));
        setImportantForAutofill(IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS);
    }
    void bind(CompanionRelay next){
        String wait=next==null?"connecting":!next.enabled()?"off":
                !next.synced()?"connecting":next.mode()==1?"quiet":null;
        if(next==relay && polling && wait==null)return;
        stop();
        if(wait!=null){render(wait,null);return;}
        relay=next;
        polling=true;
        render("loading",null);
        poll.run();
    }
    void stop(){
        removeCallbacks(poll);
        removeCallbacks(timeout);
        if(relay!=null)relay.readMind(null);
        relay=null;
        polling=false;
        last=lastEntries=null;
        status=null;
        column.removeAllViews();
    }
    private int dp(int n){return Math.round(n*getResources().getDisplayMetrics().density);}
    private LinearLayout stack(){
        LinearLayout box=new LinearLayout(getContext());
        box.setOrientation(LinearLayout.VERTICAL);
        return box;
    }
    private TextView line(LinearLayout parent,String s,int sp,int color,int top,boolean strong){
        TextView t=new TextView(getContext());
        t.setText(s);
        t.setTextSize(sp);
        t.setTextColor(color);
        t.setIncludeFontPadding(false);
        t.setLineSpacing(dp(sp>=17?6:4),1);
        if(strong)t.setTypeface(Typeface.create("sans-serif-medium",Typeface.NORMAL),Typeface.BOLD);
        LinearLayout.LayoutParams p=new LinearLayout.LayoutParams(-1,-2);
        p.topMargin=dp(top);
        parent.addView(t,p);
        return t;
    }
    private void rule(LinearLayout parent,int margin){
        View line=new View(getContext());
        line.setBackgroundColor(sand);
        LinearLayout.LayoutParams p=new LinearLayout.LayoutParams(-1,dp(1));
        p.topMargin=dp(margin);
        parent.addView(line,p);
    }
    private String stamp(JSONObject item){
        String time=new SimpleDateFormat("HH:mm",Locale.CHINA).format(new Date(item.optLong("at")*1000L));
        int visit=item.optInt("visits");
        return time+(visit>1?"   ·   第 "+visit+" 次探索":"   ·   初次探索");
    }
    private void detail(LinearLayout parent,JSONObject item,String key,String label){
        String s=item.optString(key);
        if(s.isEmpty())return;
        line(parent,label,13,muted,23,true);
        line(parent,s,17,ink,7,false);
    }
    private void details(LinearLayout parent,JSONObject item){
        detail(parent,item,"tentative_idea","猜想");
        detail(parent,item,"possible_observation","接下来想观察");
        detail(parent,item,"new_question","又想到一个问题");
        detail(parent,item,"from","最初的灵感");
    }
    private void previous(JSONObject item){
        LinearLayout row=stack(), extra=stack();
        column.addView(row);
        row.setBackgroundResource(android.R.drawable.list_selector_background);
        line(row,stamp(item),13,muted,18,false);
        TextView question=line(row,item.optString("question"),17,ink,6,true);
        question.setCompoundDrawablePadding(dp(14));
        question.setCompoundDrawablesRelativeWithIntrinsicBounds(0,0,R.drawable.down,0);
        row.setPadding(0,0,0,dp(18));
        column.addView(extra);
        extra.setVisibility(GONE);
        row.setOnClickListener(v->{
            boolean open=extra.getVisibility()==GONE;
            if(open && extra.getChildCount()==0){
                details(extra,item);
                extra.setPadding(dp(14),0,0,dp(22));
            }
            extra.setVisibility(open?VISIBLE:GONE);
            question.setCompoundDrawablesRelativeWithIntrinsicBounds(0,0,open?R.drawable.mind_up:R.drawable.down,0);
            row.setContentDescription(item.optString("question")+(open?"，收起":"，展开"));
        });
        rule(column,0);
    }
    private void render(String state,JSONObject view){
        String key=view==null?state:view.toString();
        if(key.equals(last))return;
        last=key;
        JSONObject current=view==null?null:view.optJSONObject("current");
        JSONArray previous=view==null?null:view.optJSONArray("previous");
        String label="正在观察", title="还在找一件好奇的事", hint="有了想探究的问题，第一份猜想就会出现在这里。";
        switch(state){
            case "connecting": label="等待连接"; title="正在连接陪伴服务"; hint="连接恢复后，这里会自动更新。"; break;
            case "loading": label="正在同步"; title="看看它在想什么"; hint=""; break;
            case "timeout": label="同步超时"; title="暂时读不到想法"; hint="稍后会自动重试。"; break;
            case "off": label="陪伴已关闭";title="暂时歇一会儿";hint="在首页轻点 W1，打开表盘陪伴。";break;
            case "offline":label="等待手表";title="还没收到表盘的信号";hint="W1 可通过手机中继或 Wi-Fi 直连。手表恢复连接后，这里会自动更新。";break;
            case "quiet":label="勿扰";title="安静一会儿";hint="探索已暂停，之前的草稿已清除。";break;
            case "night":label="夜间休息";title="明早再见";hint="早上七点后继续探索。";break;
            case "resting":label="休息中";title="让这个话题歇一歇";hint="过些时候再看看。";break;
            case "retry":label="稍后再试";title="这一轮还没想好";hint="服务恢复后会继续探索。";break;
            case "charging":label="手表充电中";title="充完电再想";hint="断开充电后会自动恢复探索。";break;
            case "battery":label="手表电量较低";title="先省点电";hint="电量恢复后会继续探索。";break;
            case "paused":label="探索暂停";title="稍后再想";hint="等手表空下来，探索会自动继续。";break;
            case "thinking":label="正在琢磨";title="一个念头正在成形";hint="想好了就会写在这里。";break;
            case "ready":label="想与你分享";break;
            case "curious":label="正在好奇";break;
        }
        
        
        String entries=current==null?null:current.toString()+previous;
        if(entries!=null && entries.equals(lastEntries)){
            status.setText(label);
            return;
        }
        lastEntries=entries;
        column.removeAllViews();
        LinearLayout card=stack();
        GradientDrawable shape=new GradientDrawable();
        shape.setColor(ink);
        shape.setCornerRadius(dp(28));
        card.setBackground(shape);
        card.setPadding(dp(23),dp(22),dp(23),dp(24));
        column.addView(card);
        status=line(card,label,14,sand,0,false);
        status.setGravity(Gravity.CENTER_VERTICAL);
        status.setCompoundDrawablesRelativeWithIntrinsicBounds(0,0,R.drawable.mind_eyes,0);
        line(card,current==null?title:current.optString("question"),23,paper,24,true);
        if(current!=null){
            line(card,stamp(current),13,sand,16,false);
            details(column,current);
        }else if(!hint.isEmpty())line(card,hint,15,sand,12,false);
        if(previous!=null && previous.length()>0){
            line(column,"之前的探索",19,ink,34,true);
            rule(column,16);
            for(int i=0;i<previous.length();i++){
                JSONObject item=previous.optJSONObject(i);
                if(item!=null)previous(item);
            }
        }
        if(view!=null && (current!=null || previous!=null || state.equals("observing")))
            line(column,"仅保留本次连接的最近 12 次探索。手表断连或开启勿扰后清除。",13,muted,26,false);
    }
}
