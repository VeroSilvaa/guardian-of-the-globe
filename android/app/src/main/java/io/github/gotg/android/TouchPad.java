package io.github.gotg.android;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.view.MotionEvent;
import android.view.View;

/** Os controles na tela: direcional, analogico esquerdo, botoes, ombros, Start, Select e o menu do jogo. */
final class TouchPad extends View {
    // a ordem dos bits e a de Button em host/window.cpp
    private static final int SELECT = 1, L3 = 1 << 1, R3 = 1 << 2, START = 1 << 3, UP = 1 << 4, RIGHT = 1 << 5, DOWN = 1 << 6, LEFT = 1 << 7,
            L2 = 1 << 8, R2 = 1 << 9, L1 = 1 << 10, R1 = 1 << 11, TRIANGLE = 1 << 12, CIRCLE = 1 << 13, CROSS = 1 << 14, SQUARE = 1 << 15;
    private static final int MENU = 1 << 16;

    private static final class Key {
        final int bit;
        final String label;
        final int color;
        final float fx, fy, r;  // posicao em alturas de tela a partir do canto (negativo: do lado oposto), raio em alturas de tela
        float x, y, radius;

        Key(int bit, String label, int color, float fx, float fy, float r) {
            this.bit = bit;
            this.label = label;
            this.color = color;
            this.fx = fx;
            this.fy = fy;
            this.r = r;
        }
    }

    private final Key[] keys = {
            new Key(UP, "\u25B2", Color.WHITE, 0.24f, 0.36f, 0.062f), new Key(DOWN, "\u25BC", Color.WHITE, 0.24f, 0.60f, 0.062f),
            new Key(LEFT, "\u25C0", Color.WHITE, 0.12f, 0.48f, 0.062f), new Key(RIGHT, "\u25B6", Color.WHITE, 0.36f, 0.48f, 0.062f),
            new Key(TRIANGLE, "\u25B3", 0xFF5FD39A, -0.26f, 0.50f, 0.075f), new Key(CROSS, "\u2715", 0xFF7FA8F0, -0.26f, 0.80f, 0.075f),
            new Key(SQUARE, "\u25A1", 0xFFE79AC8, -0.41f, 0.65f, 0.075f), new Key(CIRCLE, "\u25CB", 0xFFF07F7F, -0.11f, 0.65f, 0.075f),
            new Key(L1, "L1", Color.WHITE, 0.12f, 0.20f, 0.06f), new Key(L2, "L2", Color.WHITE, 0.28f, 0.20f, 0.06f),
            // sem analogico direito: na fase ele so troca de alienigena (como L2 e R2), e R3 so transforma (como R1)
            new Key(R1, "R1", Color.WHITE, -0.12f, 0.20f, 0.06f), new Key(R2, "R2", Color.WHITE, -0.28f, 0.20f, 0.06f),
            new Key(SELECT, "SEL", Color.WHITE, 0.62f, 0.93f, 0.05f), new Key(START, "START", Color.WHITE, -0.62f, 0.93f, 0.05f),
            new Key(MENU, "MENU", Color.WHITE, -0.50f, 0.07f, 0.05f),
    };
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private float stickX, stickY, stickRadius;
    private int stickPointer = -1, held;
    private boolean playing = true;
    private float knobX, knobY;  // -1 a 1

    TouchPad(Context context) { super(context); }

    /** false: so o botao MENU fica na tela, para quem joga com controle; sem ele nao haveria como trazer os outros de volta. */
    void setPlaying(boolean on) {
        playing = on;
        release();
    }

    /** Solta tudo o que estava apertado. */
    void release() {
        stickPointer = -1;
        knobX = knobY = 0;
        held = 0;
        GameActivity.nativePad(0, 0x80, 0x80, 0x80, 0x80);
        invalidate();
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldW, int oldH) {
        for (Key k : keys) {
            k.x = k.fx >= 0 ? k.fx * h : w + k.fx * h;
            k.y = k.fy * h;
            k.radius = k.r * h;
        }
        stickX = 0.27f * h;
        stickY = 0.81f * h;
        stickRadius = 0.11f * h;
    }

    @Override
    protected void onDraw(Canvas canvas) {
        paint.setTextAlign(Paint.Align.CENTER);
        for (Key k : keys)
            if (playing || k.bit == MENU) circle(canvas, k.x, k.y, k.radius, k.color, (held & k.bit) != 0, k.label);
        if (!playing) return;
        circle(canvas, stickX, stickY, stickRadius, Color.WHITE, false, "");
        circle(canvas, stickX + knobX * stickRadius * 0.6f, stickY + knobY * stickRadius * 0.6f, stickRadius * 0.45f, Color.WHITE, stickPointer >= 0, "");
    }

    private void circle(Canvas canvas, float x, float y, float r, int color, boolean on, String label) {
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(color);
        paint.setAlpha(on ? 130 : 28);
        canvas.drawCircle(x, y, r, paint);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(2);
        paint.setAlpha(120);
        canvas.drawCircle(x, y, r, paint);
        if (label.isEmpty()) return;
        paint.setStyle(Paint.Style.FILL);
        paint.setTextSize(r * (label.length() > 2 ? 0.55f : 0.9f));
        paint.setAlpha(200);
        canvas.drawText(label, x, y - (paint.ascent() + paint.descent()) / 2, paint);
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        int action = e.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN && GameActivity.nativeMenuOpen()) return false;  // o toque e do menu do jogo, que esta atras
        if (!playing && action == MotionEvent.ACTION_DOWN && !onMenu(e.getX(), e.getY())) return false;
        int buttons = 0;
        boolean stickSeen = false;
        int lifted = action == MotionEvent.ACTION_POINTER_UP ? e.getActionIndex() : -1;
        if (action != MotionEvent.ACTION_UP && action != MotionEvent.ACTION_CANCEL) {
            for (int i = 0; i < e.getPointerCount(); ++i) {
                if (i == lifted) continue;
                float x = e.getX(i), y = e.getY(i);
                int id = e.getPointerId(i);
                if (playing && (id == stickPointer || (stickPointer < 0 && distance(x, y, stickX, stickY) < stickRadius * 1.2f))) {
                    stickPointer = id;
                    stickSeen = true;
                    float dx = (x - stickX) / stickRadius, dy = (y - stickY) / stickRadius, length = (float) Math.hypot(dx, dy);
                    if (length > 1) {
                        dx /= length;
                        dy /= length;
                    }
                    knobX = dx;
                    knobY = dy;
                    continue;
                }
                for (Key k : keys)
                    if ((playing || k.bit == MENU) && distance(x, y, k.x, k.y) < k.radius * 1.25f) buttons |= k.bit;  // um dedo entre dois botoes aperta os dois
            }
        }
        if (!stickSeen) {
            stickPointer = -1;
            knobX = knobY = 0;
        }
        if ((buttons & MENU) != 0 && (held & MENU) == 0) GameActivity.toggleMenu();
        held = buttons;
        GameActivity.nativePad(buttons & 0xFFFF, axis(knobX), axis(knobY), 0x80, 0x80);
        invalidate();
        return true;
    }

    private boolean onMenu(float x, float y) {
        for (Key k : keys) if (k.bit == MENU) return distance(x, y, k.x, k.y) < k.radius * 1.25f;
        return false;
    }

    private static float distance(float x, float y, float cx, float cy) { return (float) Math.hypot(x - cx, y - cy); }

    private static int axis(float v) { return Math.max(0, Math.min(255, Math.round(128 + v * 127))); }
}
