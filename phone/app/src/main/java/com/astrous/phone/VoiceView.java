package com.astrous.phone;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.util.AttributeSet;
import android.view.View;
import android.widget.Button;


public final class VoiceView extends View {
    private static final int[] HEIGHTS = {8, 20, 14, 32, 23, 12, 18, 7};
    private final Paint pen = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final int ink = getContext().getColor(R.color.ink);
    private final int paper = getContext().getColor(R.color.paper);
    private final ValueAnimator cycle = ValueAnimator.ofFloat(0, (float) (2 * Math.PI));
    private float phase, level, target;
    private boolean active;

    public VoiceView(Context context, AttributeSet attrs) {
        super(context, attrs);
        pen.setStrokeCap(Paint.Cap.ROUND);
        cycle.setInterpolator(null);
        cycle.setRepeatCount(ValueAnimator.INFINITE);
        cycle.addUpdateListener(a -> {
            phase = (float) a.getAnimatedValue();
            level += (target - level) * .25f;
            invalidate();
        });
    }

    @Override public CharSequence getAccessibilityClassName() { return Button.class.getName(); }

    public void listen(boolean listening) {
        active = listening;
        level = target = 0;
        setContentDescription(active ? "结束说话" : "开始语音输入");
        updateCycle();
    }

    public void volume(float db) {
        target = Math.max(0, Math.min(1, (db + 2) / 12f));
        if (!cycle.isRunning()) {
            level = target;
            invalidate();
        }
    }

    @Override public void onVisibilityAggregated(boolean visible) {
        super.onVisibilityAggregated(visible);
        if (visible) updateCycle();
        else cycle.cancel();
    }

    private void updateCycle() {
        cycle.cancel();
        phase = 0;
        if (isShown() && ValueAnimator.areAnimatorsEnabled()) {
            cycle.setDuration(active ? 1750 : 5400);
            cycle.start();
        }
        invalidate();
    }

    @Override protected void onDetachedFromWindow() {
        cycle.cancel();
        super.onDetachedFromWindow();
    }

    @Override public void setPressed(boolean pressed) {
        super.setPressed(pressed);
        float scale = pressed ? .94f : 1f;
        animate().scaleX(scale).scaleY(scale).setDuration(pressed ? 100 : 240).start();
    }

    @Override protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        float scale = Math.min(getWidth() / 410f, getHeight() / 344f);
        canvas.translate(getWidth() / 2f, getHeight() / 2f);
        canvas.scale(scale, scale);
        pen.setStyle(Paint.Style.STROKE);
        pen.setStrokeWidth(1.4f);
        for (int i = 7; i > 0; i--) {
            float wave = (float) Math.sin(phase - .45f * i);
            float radius = 76 + i * i * 1.65f + i * (active ? .7f + .62f * wave + level * .6f : .22f * wave);
            pen.setColor(ink);
            pen.setAlpha(Math.round(255 * (.25f - .028f * i + (active ? .06f * level : 0))));
            canvas.drawCircle(0, 0, radius, pen);
        }
        pen.setColor(ink);
        pen.setStyle(Paint.Style.FILL);
        canvas.drawCircle(0, 0, 74, pen);
        pen.setColor(paper);
        pen.setStrokeWidth(5);
        for (int i = 0; i < HEIGHTS.length; i++) {
            float x = -38.5f + i * 11;
            float h = HEIGHTS[i];
            if (active) h = h * (.65f + level * .55f) + (4 + 9 * level) * (1 + (float) Math.sin(phase * 3 + i * 1.6f)) / 2;
            canvas.drawLine(x, -h, x, h, pen);
        }
    }
}
