package org.mm3native.game;

import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.View;
import android.widget.FrameLayout;

import org.libsdl.app.SDLActivity;

/**
 * The controls on the screen: pedals, a steering wheel (or arrows, tilt, a stick) and
 * small round buttons while driving; a d-pad and the Xbox buttons in the menus.
 *
 * Every control is a small view of its own that is drawn once. Pressing one changes its
 * opacity and turning the wheel its rotation, so the screen is never redrawn as a whole.
 */
final class TouchControls extends FrameLayout implements SensorEventListener {
    /* XInput's button bits; the triggers come after them. */
    static final int UP = 1, DOWN = 2, LEFT = 4, RIGHT = 8, START = 0x10, BACK = 0x20, RS = 0x80,
            LB = 0x100, RB = 0x200, A = 0x1000, B = 0x2000, X = 0x4000, Y = 0x8000,
            LT = 1 << 16, RT = 1 << 17, STEER_LEFT = 1 << 18, STEER_RIGHT = 1 << 19, SETTINGS = 1 << 20;

    private static final int NONE = -1, STEER = 1000, LOOK = 1001, TAP = 1002;
    private static final int GAME_DEAD_ZONE = 21;      /* percent of a thumbstick the game ignores */
    private static final float WHEEL_LOCK = 100;       /* degrees of the wheel for full lock */

    /** One control. `look` picks the drawing. */
    private static final class Key extends View {
        final int bit;
        final String look;
        final boolean drive, menu;
        float x, y, w, h;
        boolean down;
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Path path = new Path();
        private final RectF box = new RectF();

        Key(Context c, int bit, String look, boolean drive, boolean menu) {
            super(c);
            this.bit = bit; this.look = look; this.drive = drive; this.menu = menu;
        }

        /* Fading needs no extra buffer for each control. */
        @Override public boolean hasOverlappingRendering() { return false; }

        @Override
        protected void onDraw(Canvas c) {
            float W = getWidth(), H = getHeight(), s = Math.min(W, H), e = s * 0.03f;
            box.set(e, e, W - e, H - e);
            boolean pedal = look.equals("gas") || look.equals("brake"), arrow = look.equals("steer<") || look.equals("steer>");
            float round = pedal ? s * 0.22f : arrow ? s * 0.25f : s / 2;
            paint.setStyle(Paint.Style.FILL);
            paint.setShader(new LinearGradient(0, 0, 0, H, 0xB0303A46, 0xB0101418, Shader.TileMode.CLAMP));
            if (look.equals("ring")) { paint.setShader(null); paint.setColor(0x30101418); }
            if (look.equals("knob")) { paint.setShader(null); paint.setColor(0xB0E8EDF2); }
            c.drawRoundRect(box, round, round, paint);
            paint.setShader(null);
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(s * 0.035f);
            paint.setColor(tint());
            c.drawRoundRect(box, round, round, paint);
            paint.setStrokeCap(Paint.Cap.ROUND);
            paint.setStrokeJoin(Paint.Join.ROUND);
            if (pedal) { pedal(c, W, H, s); return; }
            if (look.equals("wheel")) { wheel(c, s); return; }
            if (look.equals("ring") || look.equals("knob")) return;
            c.save();
            c.translate(W / 2, H / 2);
            c.scale(s / 100, s / 100);           /* icons are drawn on a 100 by 100 field */
            icon(c);
            c.restore();
        }

        private int tint() {
            switch (look) {
            case "A": return 0xFF58D26A;
            case "B": return 0xFFE5594F;
            case "X": return 0xFF5AA7F0;
            case "Y": return 0xFFF2C14B;
            default: return 0xE0FFFFFF;
            }
        }

        private void pedal(Canvas c, float W, float H, float s) {
            paint.setStrokeWidth(s * 0.07f);
            int n = look.equals("gas") ? 5 : 3;
            for (int i = 0; i < n; i++) {
                float y = H * (0.2f + 0.6f * i / (n - 1));
                c.drawLine(W * 0.26f, y, W * 0.74f, y, paint);
            }
        }

        private void wheel(Canvas c, float s) {
            float m = s / 2;
            paint.setStrokeWidth(s * 0.09f);
            paint.setColor(0xFF20262D);
            c.drawCircle(m, m, m * 0.86f, paint);
            paint.setStrokeWidth(s * 0.015f);
            paint.setColor(0xC0FFFFFF);
            c.drawCircle(m, m, m * 0.95f, paint);
            c.drawCircle(m, m, m * 0.76f, paint);
            paint.setStrokeWidth(s * 0.07f);
            paint.setColor(0xFF66727F);
            c.drawLine(m * 0.24f, m, m * 1.76f, m, paint);
            c.drawLine(m, m, m, m * 1.76f, paint);
            paint.setStyle(Paint.Style.FILL);
            c.drawCircle(m, m, m * 0.24f, paint);
            /* The mark that shows straight ahead. */
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(s * 0.09f);
            paint.setStrokeCap(Paint.Cap.BUTT);
            paint.setColor(0xFFF2994A);
            box.set(m * 0.14f, m * 0.14f, m * 1.86f, m * 1.86f);
            c.drawArc(box, 264, 12, false, paint);
        }

        private void text(Canvas c, String t, float x, float y, float size) {
            paint.setStyle(Paint.Style.FILL);
            paint.setTextAlign(Paint.Align.CENTER);
            paint.setFakeBoldText(true);
            paint.setTextSize(size);
            c.drawText(t, x, y - (paint.ascent() + paint.descent()) / 2, paint);
            paint.setStyle(Paint.Style.STROKE);
        }

        private void line(Canvas c, float... p) {
            path.reset();
            path.moveTo(p[0], p[1]);
            for (int i = 2; i < p.length; i += 2) path.lineTo(p[i], p[i + 1]);
            c.drawPath(path, paint);
        }

        private void icon(Canvas c) {
            paint.setStrokeWidth(6);
            switch (look) {
            case "steer<": paint.setStrokeWidth(9); line(c, 14, -24, -14, 0, 14, 24); break;
            case "steer>": paint.setStrokeWidth(9); line(c, -14, -24, 14, 0, -14, 24); break;
            case "up": line(c, -18, 9, 0, -11, 18, 9); break;
            case "down": line(c, -18, -9, 0, 11, 18, -9); break;
            case "left": line(c, 9, -18, -11, 0, 9, 18); break;
            case "right": line(c, -9, -18, 11, 0, -9, 18); break;
            case "pause": paint.setStrokeWidth(10); line(c, -11, -18, -11, 18); line(c, 11, -18, 11, 18); break;
            case "gear+": line(c, -18, 0, 18, 0); line(c, 0, -18, 0, 18); break;
            case "gear-": line(c, -18, 0, 18, 0); break;
            case "P":
                c.drawCircle(0, 0, 21, paint);
                line(c, -31, -13, -33, 0, -31, 13);
                line(c, 31, -13, 33, 0, 31, 13);
                text(c, "P", 0, 0, 30);
                break;
            case "camera":
                box.set(-27, -15, 27, 21);
                c.drawRoundRect(box, 6, 6, paint);
                line(c, -10, -16, -6, -23, 6, -23, 10, -16);
                c.drawCircle(0, 3, 10, paint);
                break;
            case "horn":
                line(c, -22, -7, -8, -7, 10, -20, 10, 20, -8, 7, -22, 7, -22, -7);
                box.set(8, -12, 28, 12);
                c.drawArc(box, -55, 110, false, paint);
                break;
            case "lights":
                path.reset();
                path.moveTo(0, -20); path.cubicTo(-30, -20, -30, 20, 0, 20); path.close();
                c.drawPath(path, paint);
                for (int i = -1; i <= 1; i++) line(c, 9, 14 * i, 27, 14 * i + 4);
                break;
            case "map":
                line(c, -26, -14, -9, -21, 9, -14, 26, -21, 26, 14, 9, 21, -9, 14, -26, 21, -26, -14);
                line(c, -9, -21, -9, 14);
                line(c, 9, -14, 9, 21);
                break;
            case "gear":
                for (int i = 0; i < 8; i++) {
                    double a = Math.PI * i / 4;
                    float x = (float) Math.cos(a), y = (float) Math.sin(a);
                    paint.setStrokeWidth(9);
                    line(c, 21 * x, 21 * y, 27 * x, 27 * y);
                }
                paint.setStrokeWidth(6);
                c.drawCircle(0, 0, 18, paint);
                c.drawCircle(0, 0, 6, paint);
                break;
            case "reset":
                box.set(-20, -20, 20, 20);
                c.drawArc(box, -20, 290, false, paint);
                line(c, -13, -30, 1, -20, -11, -8);
                break;
            default:
                text(c, look, 0, 0, look.length() == 1 ? 50 : 100f / (0.75f * look.length() + 1));
                break;
            }
        }
    }

    private final Key[] keys;
    private final Key wheel, stick, knob;
    private final String steering;            /* wheel, arrows, tilt, stick */
    private final boolean autoGas, manual, buzz;
    private final boolean flip;               /* steering on the right, pedals on the left */
    private final float size, faint;
    private final int[] owner = new int[32];          /* pointer id -> index of a key, or STEER, LOOK, TAP */
    private final float[] fromX = new float[32], fromY = new float[32];
    private final int[] sent = new int[7];
    private float unit, homeX, homeY, turned, grabbed, stickX, stickY, tiltX, rightX, rightY;
    private int held;
    private boolean hidden, driving, listening;

    TouchControls(Context c, SharedPreferences p) {
        super(c);
        steering = MainActivity.setting(p, "steering");
        autoGas = "auto".equals(MainActivity.setting(p, "gas"));
        flip = "right".equals(MainActivity.setting(p, "sides"));
        manual = "manual".equals(MainActivity.setting(p, "gears"));
        buzz = "1".equals(MainActivity.setting(p, "rumble"));
        size = MainActivity.size(p);
        faint = Float.parseFloat(MainActivity.setting(p, "faint"));
        boolean arrows = "arrows".equals(steering);
        java.util.ArrayList<Key> k = new java.util.ArrayList<>();
        k.add(new Key(c, RT, "gas", true, false));
        k.add(new Key(c, LT, "brake", true, false));
        k.add(new Key(c, A, "P", true, false));
        k.add(new Key(c, Y, "horn", true, false));
        k.add(new Key(c, RB, "camera", true, false));
        k.add(new Key(c, RS, "map", true, false));
        k.add(new Key(c, LB, "lights", true, false));
        k.add(new Key(c, BACK, "reset", true, false));
        k.add(new Key(c, START, "pause", true, false));
        k.add(new Key(c, SETTINGS, "gear", true, false));
        if (manual) {
            k.add(new Key(c, B, "gear+", true, false));
            k.add(new Key(c, X, "gear-", true, false));
        }
        if (arrows) {
            k.add(new Key(c, STEER_LEFT, "steer<", true, false));
            k.add(new Key(c, STEER_RIGHT, "steer>", true, false));
        }
        k.add(new Key(c, UP, "up", false, true));
        k.add(new Key(c, DOWN, "down", false, true));
        k.add(new Key(c, LEFT, "left", false, true));
        k.add(new Key(c, RIGHT, "right", false, true));
        k.add(new Key(c, A, "A", false, true));
        k.add(new Key(c, B, "B", false, true));
        k.add(new Key(c, X, "X", false, true));
        k.add(new Key(c, Y, "Y", false, true));
        k.add(new Key(c, START, "START", false, true));
        k.add(new Key(c, BACK, "BACK", false, true));
        k.add(new Key(c, LT, "LT", false, true));
        k.add(new Key(c, RT, "RT", false, true));
        k.add(new Key(c, LB, "WHITE", false, true));
        k.add(new Key(c, RB, "BLACK", false, true));
        keys = k.toArray(new Key[0]);
        wheel = "wheel".equals(steering) ? new Key(c, 0, "wheel", true, false) : null;
        stick = "stick".equals(steering) ? new Key(c, 0, "ring", true, false) : null;
        knob = stick != null ? new Key(c, 0, "knob", true, false) : null;
        for (Key v : keys) add(v);
        if (wheel != null) add(wheel);
        if (stick != null) { add(stick); add(knob); }
        java.util.Arrays.fill(owner, NONE);
        setFocusable(false);
        setDescendantFocusability(FOCUS_BLOCK_DESCENDANTS);
        setMotionEventSplittingEnabled(false);
        show();
    }

    private void add(Key k) {
        k.setAlpha(faint);
        addView(k, new LayoutParams(1, 1));
    }

    /* ---------------------------------------------------------------- places */

    private void place(Key k, float x, float y, float w, float h) {
        if (k == null) return;
        k.x = x; k.y = y; k.w = w; k.h = h;
        LayoutParams p = (LayoutParams) k.getLayoutParams();
        p.width = Math.round(w); p.height = Math.round(h);
        p.leftMargin = Math.round(x - w / 2); p.topMargin = Math.round(y - h / 2);
        k.setLayoutParams(p);
    }

    private void place(boolean drive, int bit, float x, float y, float w, float h) {
        for (Key k : keys) if (k.bit == bit && k.drive == drive) place(k, x, y, w, h);
    }

    private void disc(boolean drive, int bit, float x, float y, float r) { place(drive, bit, x, y, 2 * r, 2 * r); }

    @Override
    protected void onSizeChanged(final int w, final int h, int ow, int oh) {
        super.onSizeChanged(w, h, ow, oh);
        post(new Runnable() { @Override public void run() { arrange(w, h); } });
    }

    private void arrange(int w, int h) {
        /* A thumb's size, not the screen's: on a tablet the controls stay in the corners. */
        float u = unit = size * Math.min(h / 100f, 5.35f * getResources().getDisplayMetrics().density);
        float l = 4 * u, r = w - 4 * u;            /* clear of rounded corners and the camera */
        boolean tilt = "tilt".equals(steering);

        /* Driving. */
        place(true, RT, r - 11 * u, h - 20 * u, 19 * u, 32 * u);      /* over the game's speedometer */
        if (tilt) place(true, LT, l + 13 * u, h - 17 * u, 22 * u, 24 * u);
        else place(true, LT, r - (autoGas ? 13 : 34) * u, h - 16 * u, 22 * u, 24 * u);
        round(true, A, r - 11 * u, h - (autoGas ? 40 : 48) * u, 8.5f);
        round(true, Y, l + 8 * u, h - 62 * u, 6.5f);
        round(true, RB, r - 7 * u, 8 * u, 6);
        round(true, RS, r - 21 * u, 8 * u, 6);
        round(true, START, l + 7 * u, 8 * u, 6);
        round(true, BACK, l + 21 * u, 8 * u, 6);
        round(true, LB, l + 35 * u, 8 * u, 6);
        round(true, SETTINGS, l + 49 * u, 8 * u, 6);
        round(true, B, r - 30 * u, h - 48 * u, 7);
        round(true, X, r - 46 * u, h - 48 * u, 7);
        place(true, STEER_LEFT, l + 13 * u, h - 19 * u, 24 * u, 26 * u);
        place(true, STEER_RIGHT, l + 40 * u, h - 19 * u, 24 * u, 26 * u);
        place(wheel, l + 25 * u, h - 27 * u, 46 * u, 46 * u);
        homeX = l + 56 * u; homeY = h - 25 * u;       /* beside the game's map */
        if (flip) {
            /* The two hands change places; the row of small buttons along the top stays. */
            for (Key k : keys)
                if (k.drive && k.y > 0.2f * h) {
                    /* Left stays left of right. */
                    float x = k.bit == STEER_LEFT ? l + 40 * u : k.bit == STEER_RIGHT ? l + 13 * u : k.x;
                    place(k, w - x, k.y, k.w, k.h);
                }
            if (wheel != null) place(wheel, w - wheel.x, wheel.y, wheel.w, wheel.h);
            homeX = w - homeX;                         /* beside the speedometer */
        }
        place(stick, homeX, homeY, 36 * u, 36 * u);
        place(knob, homeX, homeY, 16 * u, 16 * u);

        /* Menus. */
        float dx = l + 25 * u, dy = h - 25 * u;
        round(false, UP, dx, dy - 15 * u, 8);
        round(false, DOWN, dx, dy + 15 * u, 8);
        round(false, LEFT, dx - 15 * u, dy, 8);
        round(false, RIGHT, dx + 15 * u, dy, 8);
        float ax = r - 24 * u, ay = h - 25 * u;
        round(false, A, ax, ay + 14 * u, 9);
        round(false, B, ax + 15 * u, ay, 8);
        round(false, X, ax - 15 * u, ay, 7);
        round(false, Y, ax, ay - 14 * u, 7);
        round(false, START, w / 2f + 9 * u, h - 8 * u, 6);
        round(false, BACK, w / 2f - 9 * u, h - 8 * u, 6);
        round(false, LT, l + 7 * u, 8 * u, 5.5f);
        round(false, LB, l + 20 * u, 8 * u, 5.5f);
        round(false, RT, r - 7 * u, 8 * u, 5.5f);
        round(false, RB, r - 20 * u, 8 * u, 5.5f);
        releaseAll();
        update();
    }

    /** Android leaves the empty parts of this layer out of the picture, and works out which those are
     *  only when views are laid out, not when one moves. All the places the joystick can come to are
     *  therefore never empty: before, the part of its circle beyond the outermost buttons was missing
     *  until the next layout, seconds later. */
    @Override
    public boolean gatherTransparentRegion(android.graphics.Region region) {
        boolean opaque = super.gatherTransparentRegion(region);
        if (region == null || stick == null || !driving || hidden) return opaque;
        int[] at = new int[2];
        getLocationInWindow(at);
        float reach = stick.w / 2 + 2 * unit;
        int wide = (int) (0.48f * getWidth() + reach), left = at[0] + (flip ? getWidth() - wide : 0);
        region.op(left, at[1] + (int) Math.max(0, 0.3f * getHeight() - reach),
                  left + wide, at[1] + getHeight(), android.graphics.Region.Op.DIFFERENCE);
        return false;
    }

    private void round(boolean drive, int bit, float x, float y, float r) { disc(drive, bit, x, y, r * unit); }

    /** Which controls are on the screen now. */
    private void show() {
        for (int i = 0; i < getChildCount(); i++) {
            Key k = (Key) getChildAt(i);
            boolean on = !hidden && (driving ? k.drive : k.menu) && !(k.bit == RT && k.drive && autoGas);
            k.setVisibility(on ? VISIBLE : GONE);
        }
    }

    /* --------------------------------------------------------------- fingers */

    private boolean owned(int what) {
        for (int o : owner) if (o == what) return true;
        return false;
    }

    private int key(float x, float y) {
        int best = NONE;
        float near = 1.3f;                                      /* a little wider than drawn */
        for (int i = 0; i < keys.length; i++) {
            Key k = keys[i];
            if (k.getVisibility() != VISIBLE || k.w <= 0) continue;
            float dx = Math.abs(x - k.x) / (k.w / 2), dy = Math.abs(y - k.y) / (k.h / 2);
            float d = k.w == k.h ? (float) Math.hypot(dx, dy) : Math.max(dx, dy);
            if (d < near) { near = d; best = i; }
        }
        return best;
    }

    private int hit(float x, float y) {
        int k = key(x, y);
        if (k != NONE) return k;
        if (!driving) return owned(TAP) ? NONE : TAP;            /* a menu item itself */
        Key s = wheel != null ? wheel : stick;
        if (stick != null && (flip ? getWidth() - x : x) < 0.48f * getWidth() && y > 0.3f * getHeight()) return owned(STEER) ? NONE : STEER;
        if (s != null && Math.hypot(x - s.x, y - s.y) < 0.72f * s.w) return owned(STEER) ? NONE : STEER;
        return owned(LOOK) ? NONE : LOOK;                        /* free space looks around */
    }

    private float angle(float x, float y) { return (float) Math.toDegrees(Math.atan2(y - wheel.y, x - wheel.x)); }

    @Override public boolean onInterceptTouchEvent(MotionEvent e) { return true; }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        int action = e.getActionMasked(), at = e.getActionIndex(), id = e.getPointerId(at);
        if (hidden) {
            if (action == MotionEvent.ACTION_DOWN) { hidden = false; show(); }
            return true;
        }
        switch (action) {
        case MotionEvent.ACTION_DOWN:
        case MotionEvent.ACTION_POINTER_DOWN:
            if (id >= owner.length) return true;
            owner[id] = hit(e.getX(at), e.getY(at));
            fromX[id] = e.getX(at);
            fromY[id] = e.getY(at);
            if (owner[id] >= 0 && owner[id] < keys.length && keys[owner[id]].bit == SETTINGS) {
                releaseAll();
                update();
                ((GameActivity) getContext()).controlSettings();
                return true;
            }
            if (owner[id] == STEER && wheel != null) {
                grabbed = angle(fromX[id], fromY[id]);
                wheel.animate().cancel();
            } else if (owner[id] == STEER) {
                /* The joystick comes to the thumb: its middle is where the thumb landed. */
                float in = stick.w / 2 + 2 * unit;               /* the whole circle stays on the screen */
                stick.x = Math.max(in, Math.min(getWidth() - in, fromX[id]));
                stick.y = Math.max(in, Math.min(getHeight() - in, fromY[id]));
                float mx = stick.x - homeX, my = stick.y - homeY;
                stick.setTranslationX(mx); stick.setTranslationY(my);
                stick.setAlpha(Math.min(1, faint + 0.25f)); knob.setAlpha(1);
            } else if (owner[id] == TAP) {
                tap(MotionEvent.ACTION_DOWN, fromX[id], fromY[id]);
            } else if (owner[id] >= 0 && owner[id] < keys.length && buzz) {
                performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
            }
            break;
        case MotionEvent.ACTION_UP:
        case MotionEvent.ACTION_POINTER_UP:
            if (id < owner.length) {
                if (owner[id] == TAP) tap(MotionEvent.ACTION_UP, e.getX(at), e.getY(at));
                release(id);
            }
            break;
        case MotionEvent.ACTION_CANCEL:
            releaseAll();
            break;
        default:
            break;
        }
        for (int i = 0; i < e.getPointerCount(); i++) {
            int p = e.getPointerId(i);
            if (p >= owner.length) continue;
            float x = e.getX(i), y = e.getY(i);
            if (owner[p] == STEER && wheel != null) {
                float now = angle(x, y), by = now - grabbed;
                if (by > 180) by -= 360; else if (by < -180) by += 360;
                grabbed = now;
                turned = Math.max(-WHEEL_LOCK, Math.min(WHEEL_LOCK, turned + by));
                wheel.setRotation(turned);
            } else if (owner[p] == STEER) {
                float dx = x - stick.x, dy = y - stick.y, R = stick.w / 2, d = (float) Math.hypot(dx, dy), s = d > R ? R / d : 1;
                stickX = dx * s / R; stickY = -dy * s / R;
                s *= (R - knob.w / 2) / R;                       /* and the knob inside the circle */
                knob.setTranslationX(stick.x - homeX + dx * s); knob.setTranslationY(stick.y - homeY + dy * s);
            } else if (owner[p] == LOOK) {
                rightX = clamp((x - fromX[p]) / (20 * unit));
                rightY = clamp((fromY[p] - y) / (20 * unit));
            } else if (owner[p] == TAP && action == MotionEvent.ACTION_MOVE) {
                tap(MotionEvent.ACTION_MOVE, x, y);
            } else if (owner[p] >= 0 && owner[p] < keys.length) {
                int now = key(x, y);                             /* a thumb may roll between buttons */
                if (now != NONE && keys[now].bit != SETTINGS) owner[p] = now;
            }
        }
        update();
        return true;
    }

    /** SDL turns the first finger into the mouse, which the game's menus follow. */
    private void tap(int action, float x, float y) {
        SDLActivity.onNativeTouch(1, 0, action, x / Math.max(1, getWidth()), y / Math.max(1, getHeight()), 1);
    }

    private void release(int id) {
        if (owner[id] == STEER) {
            turned = stickX = stickY = 0;
            if (wheel != null) wheel.animate().rotation(0).setDuration(120).start();
            if (knob != null) {
                stick.x = homeX; stick.y = homeY;
                stick.setTranslationX(0); stick.setTranslationY(0); stick.setAlpha(faint);
                knob.setTranslationX(0); knob.setTranslationY(0); knob.setAlpha(faint);
            }
        }
        if (owner[id] == LOOK) rightX = rightY = 0;
        owner[id] = NONE;
    }

    private void releaseAll() {
        for (int i = 0; i < owner.length; i++) if (owner[i] != NONE) release(i);
    }

    private static float clamp(float v) { return Math.max(-1, Math.min(1, v)); }

    /** Fine near the middle, and past the part of a thumbstick that the game ignores. */
    static float steer(float v, float still) {
        float a = (Math.abs(v) - still) / (1 - still);
        if (a <= 0) return 0;
        a = 0.6f * a + 0.4f * a * a;
        return Math.copySign(Math.min(1, GAME_DEAD_ZONE / 100f + (1 - GAME_DEAD_ZONE / 100f) * a), v);
    }

    /* ------------------------------------------------------------ to the game */

    private void update() {
        int now = 0;
        for (int o : owner) if (o >= 0 && o < keys.length) now |= keys[o].bit;
        if (now != held) {
            held = now;
            for (Key k : keys) {
                boolean down = (now & k.bit) != 0;
                if (down != k.down) { k.down = down; k.setAlpha(down ? 1 : faint); }
            }
        }
        float x = 0, y = 0;
        if (driving && !hidden) {
            if (wheel != null) x = steer(turned / WHEEL_LOCK, 0.03f);
            else if (stick != null) x = steer(stickX, 0.06f);
            else if ("tilt".equals(steering)) x = steer(tiltX, 0.04f);
            else x = ((now & STEER_RIGHT) != 0 ? 1 : 0) - ((now & STEER_LEFT) != 0 ? 1 : 0);
            if (stick != null) y = steer(stickY, 0.3f);
        }
        boolean brake = (now & LT) != 0, gas = (now & RT) != 0 || autoGas && driving && !hidden && !brake;
        int[] s = { now & 0xFFFF, brake ? 255 : 0, gas ? 255 : 0,
                    (int) (x * 32767), (int) (y * 32767), (int) (rightX * 32767), (int) (rightY * 32767) };
        if (java.util.Arrays.equals(s, sent)) return;
        System.arraycopy(s, 0, sent, 0, s.length);
        GameActivity.nativePad(s[0], s[1], s[2], s[3], s[4], s[5], s[6]);
    }

    /** The game went from a menu to the road, or back. */
    void driving(boolean on) {
        if (on == driving) return;
        driving = on;
        releaseAll();
        show();
        update();
    }

    boolean isDriving() { return driving; }

    /** A real controller is in use: out of the way until the screen is touched. */
    void hide() {
        if (hidden) return;
        releaseAll();
        hidden = true;
        show();
        update();
    }

    /** The controller is gone. */
    void unhide() {
        if (!hidden) return;
        hidden = false;
        show();
        update();
    }

    /* ----------------------------------------------------------------- tilt */

    void active(boolean on) {
        if (!on) {
            releaseAll();
            tiltX = 0;
            update();
        }
        if (!"tilt".equals(steering) || on == listening) return;
        SensorManager m = (SensorManager) getContext().getSystemService(Context.SENSOR_SERVICE);
        m.unregisterListener(this);
        listening = on;
        Sensor s = m.getDefaultSensor(Sensor.TYPE_GRAVITY);
        if (s == null) s = m.getDefaultSensor(Sensor.TYPE_ACCELEROMETER);
        if (on && s != null) m.registerListener(this, s, SensorManager.SENSOR_DELAY_GAME);
    }

    @Override
    public void onSensorChanged(SensorEvent e) {
        float x = e.values[0], y = e.values[1], z = e.values[2], side, up;
        switch (getDisplay() != null ? getDisplay().getRotation() : Surface.ROTATION_90) {
        case Surface.ROTATION_90: side = -y; up = x; break;
        case Surface.ROTATION_180: side = -x; up = -y; break;
        case Surface.ROTATION_270: side = y; up = -x; break;
        default: side = x; up = y; break;
        }
        /* Full lock at 35 degrees. */
        tiltX = clamp((float) (Math.toDegrees(Math.atan2(-side, Math.hypot(up, z))) / 35.0));
        update();
    }

    @Override public void onAccuracyChanged(Sensor s, int a) { }
}
