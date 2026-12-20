package com.astrous.phone;

import java.util.Random;


final class EyeGaze {
    private final Random rng=new Random();
    private float roll,pitch,baseRoll,basePitch,lockX,lockY,impulseX,impulseY;
    private float prevX,prevY,prevZ,spinX,spinY,spinZ;
    private float lookX,lookY,touchX,touchY,microX,microY;
    private long sampleAt,spinAt,hitAt,shakeUntil,snapAt,snapUntil;
    private long lookAt,microAt,blinkAt,releaseAt,gestureUntil,nextExpression;
    private boolean valid,down,shaking;
    private int hits,gesture;
    private static final int[] IDLE={1,14,11,4,22,10,16,8,21,7,26};
    float x,y;
    boolean blink;

    private static float limit(float v,float max){return Math.max(-max,Math.min(max,v));}
    private static float dead(float v){return Math.copySign(Math.max(0,Math.abs(v)-1.5f),v);}
    private void base(){
        baseRoll=roll; basePitch=pitch;
        lockX=lockY=impulseX=impulseY=0;
    }
    void reset(long now) {
        down=valid=shaking=false;
        sampleAt=spinAt=hitAt=snapAt=snapUntil=shakeUntil=gestureUntil=releaseAt=0;
        hits=0;
        x=y=lookX=lookY=microX=microY=0;
        base();
        lookAt=now+2000+rng.nextInt(1001);
        microAt=now+630;
        blinkAt=now+1650;
        nextExpression=now+5400;
    }
    void sample(long now,float ax,float ay,float az,float gx,float gy,float gz) {
        float dt=sampleAt==0 ? .02f : Math.max(.001f,Math.min(.15f,(now-sampleAt)*.001f));
        float k=1-(float)Math.exp(-dt/.09f);
        impulseX+=(gy*.18f-impulseX)*k;
        
        impulseY+=(-gx*.18f-impulseY)*k;
        float shock=Math.abs((float)Math.sqrt(ax*ax+ay*ay+az*az)-1);
        if(shock<.26f) {
            roll=(float)Math.toDegrees(Math.atan2(ax,Math.sqrt(ay*ay+az*az+.0001)));
            
            pitch=(float)Math.toDegrees(Math.atan2(ay,az));
            if(!valid){valid=true;base();}
            float vertical=(pitch-basePitch+540)%360-180;
            k=1-(float)Math.exp(-dt/.12f);
            lockX+=(limit(dead(roll-baseRoll)*1.05f,30)-lockX)*k;
            lockY+=(limit(dead(-vertical)*1.05f,22)-lockY)*k;
        }
        float spin=Math.max(Math.abs(gx),Math.max(Math.abs(gy),Math.abs(gz)));
        float da=Math.max(Math.abs(ax-prevX),Math.max(Math.abs(ay-prevY),Math.abs(az-prevZ)));
        boolean reverse=now-spinAt<240 && gx*spinX+gy*spinY+gz*spinZ< -9000;
        boolean turn=da>1.1f && (shock>.18f || ax*prevX+ay*prevY+az*prevZ<-.15f);
        boolean hit=sampleAt!=0 && (shock>1.15f || turn || (spin>170 && reverse));
        sampleAt=now;
        prevX=ax; prevY=ay; prevZ=az;
        if(spin>170){spinX=gx;spinY=gy;spinZ=gz;spinAt=now;}
        if(now-hitAt>320) hits=0;
        if(hit && (hits==0 || now-hitAt>=55)){
            hitAt=now;
            hits++;
            if(hits>=3 || (hits>=2 && snapAt!=0)){shaking=true;snapAt=snapUntil=0;}
            else if(shock>3 && hits==1 && now>snapUntil) snapAt=now;
        }
        if(shaking && (hit || shock>.48f || spin>120)) shakeUntil=now+1000;
        if(snapAt!=0 && now-snapAt>=250){
            snapAt=0;
            if(shock<.5f) snapUntil=now+4000;
        }
    }
    void touch(float u,float v) {
        down=true;
        touchX=limit(u*30,30); touchY=limit(v*21,21);
        lookX=lookY=microX=microY=0;
    }
    void release(long now) {
        down=false;
        releaseAt=now+140;
        lookAt=now+2000+rng.nextInt(1001);
        nextExpression=now+5000;
        base();
    }
    void rest(long now) {
        gestureUntil=snapUntil=0;
        nextExpression=now+5200;
        lookX=lookY=microX=microY=0;
        lookAt=now+2000+rng.nextInt(1001);
        base();
    }
    void react(long now) {
        int last=gesture;
        do {gesture=IDLE[rng.nextInt(IDLE.length)];} while(gesture==last);
        gestureUntil=now+(gesture==11 ? 1050 : 2200);
        nextExpression=gestureUntil+5200+rng.nextInt(3500);
    }
    int frame(long now,int state,boolean idle) {
        if(shaking && now>=shakeUntil) {
            shaking=false; hits=0; gestureUntil=0; nextExpression=now+5200;
            base();lookAt=now+2000+rng.nextInt(1001);
        }
        boolean manual=down || now<releaseAt;
        if(idle && !shaking && !manual && now>=snapUntil && now>=nextExpression) react(now);
        int id=shaking ? 18 : !idle ? state : now<snapUntil ? 19 : now<gestureUntil ? gesture : 0;
        blink=now>=blinkAt;
        if(blink) blinkAt=now+3000+rng.nextInt(3001);
        if(manual){x=touchX;y=touchY;return id;}
        if(!idle || shaking){x=y=0;return id;}
        if(now>=lookAt){
            base();
            double a=rng.nextDouble()*Math.PI*2;
            float r=14+rng.nextInt(10);
            lookX=r*(float)Math.cos(a);lookY=.75f*r*(float)Math.sin(a);
            if(Math.hypot(x-lookX,y-lookY)<10){lookX=-lookX;lookY=-lookY;}
            lookAt=now+2000+rng.nextInt(1001);
        }
        if(now>=microAt){
            microX=(rng.nextInt(31)-15)*.1f;microY=(rng.nextInt(19)-9)*.1f;
            microAt=now+440+rng.nextInt(590);
        }
        x=lockX+limit(impulseX,18)+(id==0 ? lookX+microX : 0);
        y=lockY+limit(impulseY,14)+(id==0 ? lookY+microY : 0);
        return id;
    }
}
