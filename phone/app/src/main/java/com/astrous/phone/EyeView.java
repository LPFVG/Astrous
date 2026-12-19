package com.astrous.phone;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.*;
import android.hardware.*;
import android.os.SystemClock;
import android.util.AttributeSet;
import android.view.*;
import android.widget.Button;


public final class EyeView extends View implements SensorEventListener {
    static { System.loadLibrary("eyes"); }
    private static native long createEngine();
    private static native void destroyEngine(long handle);
    private static native void drawEyes(long handle,int expression,long ms,float x,float y,
                                        boolean blink,float volume,float typing,boolean still,float[] result);
    private final SensorManager sensors;
    private final EyeGaze gaze=new EyeGaze();
    private final float[] vertices=new float[800];
    private final Path path=new Path();
    private final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG);
    private final int[] position=new int[2];
    private long engine;
    private final int touchSlop;
    private float pressX,pressY;
    private boolean dragged;
    private boolean tracking,visible,listening,processing,thinking,speaking,animating;
    private float gx,gy,gz,volume,typing;
    private int rotation=-1,expression;
    private final Runnable resetReply=()->{speaking=false;expression=0;gaze.rest(SystemClock.uptimeMillis());invalidate();};

    public EyeView(Context context,AttributeSet attrs) {
        super(context,attrs);
        touchSlop=ViewConfiguration.get(context).getScaledTouchSlop();
        sensors=context.getSystemService(SensorManager.class);
        paint.setStrokeCap(Paint.Cap.ROUND);
        setOnClickListener(v->{
            if(listening || processing || thinking || speaking) return;
            gaze.react(SystemClock.uptimeMillis());
            performHapticFeedback(HapticFeedbackConstants.CLOCK_TICK);
            invalidate();
        });
    }
    @Override public boolean onTouchEvent(MotionEvent event){
        int action=event.getActionMasked();
        if(action==MotionEvent.ACTION_DOWN){
            pressX=event.getX();pressY=event.getY();dragged=false;
        }
        if(event.getPointerCount()>1 ||
                Math.hypot(event.getX()-pressX,event.getY()-pressY)>touchSlop) dragged=true;
        if(action==MotionEvent.ACTION_UP && !dragged &&
                event.getEventTime()-event.getDownTime()<ViewConfiguration.getLongPressTimeout()) performClick();
        return true;
    }
    @Override public boolean performClick(){return super.performClick();}

    
    void moveWithLayout(){
        if(!animating || getHeight()==0) return;
        animate().cancel();
        float centre=getY()+getHeight()*.5f;
        float size=eyeScale()*getScaleX();
        addOnLayoutChangeListener(new OnLayoutChangeListener(){
            @Override public void onLayoutChange(View v,int l,int t,int r,int b,int ol,int ot,int or,int ob){
                removeOnLayoutChangeListener(this);
                float scale=getHeight()==0 ? 1 : size/eyeScale();
                setTranslationY(centre-getTop()-getHeight()*.5f);
                setScaleX(scale);setScaleY(scale);
                animate().translationY(0).scaleX(1).scaleY(1).setDuration(330)
                        .setInterpolator(new android.view.animation.PathInterpolator(.2f,.75f,.27f,1)).start();
            }
        });
    }
    private float eyeScale(){
        return getHeight()>=getWidth()*.62f ? Math.min(getWidth()*.464f,getHeight()*.46f)/136f
                : Math.min(getWidth()/250f,getHeight()/151f);
    }
    @Override public CharSequence getAccessibilityClassName(){return Button.class.getName();}
    @Override protected void onAttachedToWindow(){
        super.onAttachedToWindow();
        engine=createEngine();
        track();
    }
    @Override protected void onDetachedFromWindow(){
        visible=false;
        track();
        if(engine!=0) destroyEngine(engine);
        engine=0;
        removeCallbacks(resetReply);
        super.onDetachedFromWindow();
    }
    @Override public void onVisibilityAggregated(boolean shown){
        super.onVisibilityAggregated(shown);visible=shown;track();
    }
    @Override public void onWindowFocusChanged(boolean focused){
        super.onWindowFocusChanged(focused);track();
    }
    private void track(){
        boolean run=visible && hasWindowFocus() && engine!=0;
        if(tracking==run) return;
        tracking=run;
        if(!tracking){sensors.unregisterListener(this);return;}
        gaze.reset(SystemClock.uptimeMillis());
        gx=gy=gz=0;
        animating=ValueAnimator.areAnimatorsEnabled();
        if(animating){
            for(int type:new int[]{Sensor.TYPE_ACCELEROMETER,Sensor.TYPE_GYROSCOPE}){
                Sensor s=sensors.getDefaultSensor(type);
                if(s!=null) sensors.registerListener(this,s,20000);
            }
        }
        invalidate();
    }
    @Override public void onAccuracyChanged(Sensor s,int accuracy){}
    @Override public void onSensorChanged(SensorEvent e){
        if(!tracking || getDisplay()==null) return;
        long now=SystemClock.uptimeMillis();
        int r=getDisplay().getRotation();
        if(r!=rotation){rotation=r;gaze.reset(now);gx=gy=gz=0;}
        float x=e.values[0],y=e.values[1],z=e.values[2];
        if(r==Surface.ROTATION_90){x=-e.values[1];y=e.values[0];}
        else if(r==Surface.ROTATION_180){x=-x;y=-y;}
        else if(r==Surface.ROTATION_270){x=e.values[1];y=-e.values[0];}
        if(e.sensor.getType()==Sensor.TYPE_GYROSCOPE){
            gx=x*57.29578f;gy=y*57.29578f;gz=z*57.29578f;
        } else {
            float g=SensorManager.GRAVITY_EARTH;
            gaze.sample(now,x/g,y/g,z/g,gx,gy,gz);
        }
    }

    
    void follow(MotionEvent event){
        int action=event.getActionMasked();
        if(action==MotionEvent.ACTION_CANCEL || action==MotionEvent.ACTION_UP){
            gaze.release(SystemClock.uptimeMillis());
        } else if(action==MotionEvent.ACTION_DOWN || action==MotionEvent.ACTION_MOVE){
            getLocationInWindow(position);
            float range=Math.max(1,getWidth()*.43f*getScaleX());
            gaze.touch((event.getX()-position[0]-getWidth()*.5f*getScaleX())/range,
                       (event.getY()-position[1]-getHeight()*.5f*getScaleY())/range);
        }
    }
    void listen(boolean on){listening=on;processing=false;volume=0;invalidate();}
    void recognizing(){listen(false);processing=true;}
    void volume(float db){volume=Math.max(0,Math.min(1,(db+2)/12));}
    void waitForReply(){
        removeCallbacks(resetReply);
        thinking=true;speaking=false;expression=0;invalidate();
    }
    void stream(){removeCallbacks(resetReply);thinking=false;speaking=true;typing=1;invalidate();}
    void expression(int id){expression=id;invalidate();}
    void finishReply(){
        thinking=false;
        removeCallbacks(resetReply);
        if(speaking && expression!=0) postDelayed(resetReply,450);
        else resetReply.run();
    }

    private void dial(Canvas c,float radius){
        float dp=getResources().getDisplayMetrics().density;
        paint.setColor(0xff1f2a44);
        for(int i=0;i<60;i++){
            boolean major=i%5==0;
            paint.setStrokeWidth((major?1.6f:1)*dp);
            paint.setAlpha(major?105:46);
            if(i==0){
                path.rewind();path.moveTo(-4*dp,-radius);path.lineTo(4*dp,-radius);
                path.lineTo(0,-radius+8*dp);path.close();paint.setAlpha(198);c.drawPath(path,paint);
            } else c.drawLine(0,-radius,0,-radius+(major?8:3.5f)*dp,paint);
            c.rotate(6);
        }
    }
    @Override protected void onDraw(Canvas c){
        if(engine==0 || getWidth()==0 || getHeight()==0) return;
        long now=SystemClock.uptimeMillis();
        int mode=listening ? 17 : processing || thinking ? 9 : speaking ? expression : 0;
        int id=gaze.frame(now,mode,!listening && !processing && !thinking && !speaking);
        drawEyes(engine,id,now,gaze.x,gaze.y,gaze.blink,volume,typing,!animating,vertices);
        typing*=.69f;
        c.save();
        c.translate(getWidth()*.5f,getHeight()*.5f);
        float r=Math.min(getWidth()*.464f,getHeight()*.46f);
        boolean large=getHeight()>=getWidth()*.62f;
        if(large) dial(c,r);
        float scale=eyeScale();
        c.scale(scale,scale);
        for(int offset=0;offset<=400;offset+=400){
            int end=offset+(int)vertices[offset];
            if(end<=offset+2) continue;
            path.rewind();
            path.moveTo(vertices[offset+2],vertices[offset+3]);
            for(int j=offset+4;j<end;j+=2) path.lineTo(vertices[j],vertices[j+1]);
            path.close();
            float lite=vertices[offset+1];
            paint.setColor(Color.rgb(Math.round(.31f*lite),Math.round(.42f*lite),Math.round(.68f*lite)));
            c.drawPath(path,paint);
        }
        c.restore();
        if(tracking && animating) postInvalidateOnAnimation();
    }
}
