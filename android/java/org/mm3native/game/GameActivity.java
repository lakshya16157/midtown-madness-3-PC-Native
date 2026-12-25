package org.mm3native.game;

import android.app.AlertDialog;
import android.content.Context;
import android.content.DialogInterface;
import android.content.SharedPreferences;
import android.hardware.input.InputManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.system.ErrnoException;
import android.system.Os;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.PointerIcon;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.ViewGroup;
import android.view.WindowManager;

import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLSurface;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;

/** The game itself, in a process of its own: the recompiled program cannot start twice in one. */
public class GameActivity extends SDLActivity {
    private TouchControls touch;
    private static int fps = 60;
    private static boolean smooth;

    static native void nativePad(int buttons, int lt, int rt, int lx, int ly, int rx, int ry);
    /** Bit 0: the player drives; bits 8-15, 16-23: the game's vibration when no controller takes it. */
    static native int nativeState();

    private final Handler handler = new Handler(Looper.getMainLooper());

    /** A refresh time of the screen (System.nanoTime's clock) and the rate Android claims. */
    static native void nativeRefresh(long ns, float rate);

    /** Once a second: the game's frames follow the screen's real rate, not the "60" on its label. */
    @SuppressWarnings("deprecation")
    private final android.view.Choreographer.FrameCallback refresh = new android.view.Choreographer.FrameCallback() {
        @Override public void doFrame(long ns) {
            nativeRefresh(ns, getWindowManager().getDefaultDisplay().getRefreshRate());
            android.view.Choreographer.getInstance().postFrameCallbackDelayed(this, 1000);
        }
    };
    private Vibrator vibrator;
    private int shaking;
    private android.widget.TextView preparing;

    /** Ten times a second: which controls fit now, and the vibration. */
    private final Runnable watch = new Runnable() {
        @Override public void run() {
            handler.postDelayed(this, 100);
            int s = nativeState();
            touch.driving((s & 1) != 0);
            preparing(s >>> 24 & 127);
            if (vibrator == null) return;
            int strong = Math.max(s >> 8 & 255, (s >> 16 & 255) / 2);
            /* A pulse a little longer than the wait, so that they join. */
            if (strong > 8) vibrator.vibrate(VibrationEffect.createOneShot(140, strong));
            else if (shaking > 8) vibrator.cancel();
            shaking = strong;
        }
    };

    /** At the first start the screen would stay black while the graphics driver builds the game's programs. */
    private void preparing(int state) {
        if (state == 0) {
            if (preparing != null) mLayout.removeView(preparing);
            preparing = null;
            return;
        }
        if (preparing == null) {
            preparing = new android.widget.TextView(this);
            preparing.setTextSize(18);
            preparing.setTextColor(0xFFE8EDF2);
            preparing.setGravity(android.view.Gravity.CENTER);
            android.widget.RelativeLayout.LayoutParams at = new android.widget.RelativeLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            at.addRule(android.widget.RelativeLayout.CENTER_IN_PARENT);
            mLayout.addView(preparing, at);
        }
        preparing.setText("Preparing the graphics: " + (state - 1) + " %\nThis takes long only the first time.");
    }

    private final InputManager.InputDeviceListener pads = new InputManager.InputDeviceListener() {
        @Override public void onInputDeviceAdded(int id) { }
        @Override public void onInputDeviceChanged(int id) { }
        @Override public void onInputDeviceRemoved(int id) {
            if (touch != null && controller() == null) touch.unhide();
        }
    };

    /** The name of a connected Xbox, PlayStation or other game controller, or null. */
    static String controller() {
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d == null || d.isVirtual()) continue;
            if ((d.getSources() & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                    && (d.getSources() & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK) return d.getName();
        }
        return null;
    }

    @Override protected String[] getLibraries() { return new String[] { "main" }; }
    @Override protected String getMainFunction() { return "mm3_android_main"; }

    /** The manifest fixes landscape; SDL would allow portrait for a resizable window. */
    @Override public void setOrientationBis(int w, int h, boolean resizable, String hint) { }

    @Override
    protected void onCreate(Bundle state) {
        SharedPreferences p = getSharedPreferences(MainActivity.PREFS, MODE_PRIVATE);
        MainActivity.migrate(p);
        try {
            environment(p);
        } catch (ErrnoException | IOException e) {
            throw new RuntimeException(e);
        }
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        getWindow().setDecorFitsSystemWindows(false);
        WindowManager.LayoutParams wp = getWindow().getAttributes();
        wp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        /* The screen at the game's own rate: each picture stands for one refresh, a late one is covered by the
         * one waiting in turn, and Android puts the screen together half as often. */
        if (smooth) {
            int mode = modeFor(Math.max(fps, 60));
            if (mode != 0) wp.preferredDisplayModeId = mode;
        }
        getWindow().setAttributes(wp);
        if (mLayout != null) {
            touch = new TouchControls(this, p);
            mLayout.addView(touch, new ViewGroup.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            /* A PlayStation pad's touch plate is a mouse to Android: no arrow on the picture. */
            touch.setPointerIcon(PointerIcon.getSystemIcon(this, PointerIcon.TYPE_NULL));
            shaker(p);
            getSystemService(InputManager.class).registerInputDeviceListener(pads, handler);
        }
    }

    /** The screen's mode of its present size with this many refreshes a second, 0 where it has none. */
    @SuppressWarnings("deprecation")
    private int modeFor(int rate) {
        android.view.Display d = getWindowManager().getDefaultDisplay();
        android.view.Display.Mode now = d.getMode();
        for (android.view.Display.Mode m : d.getSupportedModes())
            if (m.getPhysicalWidth() == now.getPhysicalWidth() && m.getPhysicalHeight() == now.getPhysicalHeight()
                    && Math.abs(m.getRefreshRate() - rate) < 0.6f) return m.getModeId();
        return 0;
    }

    /** The driver's own choice of buttons, while the game waits (a dialog takes the window's focus). */
    void controlSettings() {
        final SharedPreferences p = getSharedPreferences(MainActivity.PREFS, MODE_PRIVATE);
        new ControlSettings(this, p, new Runnable() {
            @Override public void run() {
                /* The controls are made for one choice of settings: make them again, where they were. */
                TouchControls old = touch;
                int at = mLayout.indexOfChild(old);
                old.active(false);
                mLayout.removeView(old);
                touch = new TouchControls(GameActivity.this, p);
                touch.setPointerIcon(PointerIcon.getSystemIcon(GameActivity.this, PointerIcon.TYPE_NULL));
                touch.driving(old.isDriving());
                mLayout.addView(touch, at, new ViewGroup.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
                touch.active(true);
                shaker(p);
            }
        }).show();
    }

    private void shaker(SharedPreferences p) {
        if (vibrator != null) vibrator.cancel();
        vibrator = "1".equals(MainActivity.setting(p, "rumble")) ? (Vibrator) getSystemService(VIBRATOR_SERVICE) : null;
        if (vibrator != null && !vibrator.hasVibrator()) vibrator = null;      /* most tablets */
    }

    private static void set(String name, String value) throws ErrnoException { Os.setenv(name, value, true); }

    /** Every setting of the game is an environment variable (see mm3_recomp --help). */
    private void environment(SharedPreferences p) throws ErrnoException, IOException {
        File root = getExternalFilesDir(null);
        if (root == null) throw new IOException("storage not available");
        String dir = root.getPath(), scale = MainActivity.setting(p, "scale");
        fps = Integer.parseInt(MainActivity.setting(p, "fps"));
        /* More lines than the screen has are thrown away again: 1440 on a 1220-line phone cost 40 % more pixels. */
        android.graphics.Rect panel = getWindowManager().getMaximumWindowMetrics().getBounds();
        float most = Math.min(panel.width(), panel.height()) / 480f, wanted = Float.parseFloat(scale);
        if (most >= 1 && wanted > most) scale = Float.toString(most);
        set("MM3_ANDROID_DIR", dir);
        set("HOME", dir);
        set("TMPDIR", getCacheDir().getPath());
        set("RECOMP_SHADER_CACHE_DIR", dir + "/shaders");
        set("RECOMP_PB_EXEC", "1");
        set("RECOMP_FB_WINDOW", "1");
        set("RECOMP_USB", "1");
        set("RECOMP_APU_DSP_ACK", "0x80458810");      /* as the PC Setup's start script */
        set("RECOMP_KEYBOARD", "1");
        set("RECOMP_MENU_KEYS", "1");                  /* menu items answer to a tap */
        set("RECOMP_FULLSCREEN", "1");
        set("RECOMP_PAUSE_UNFOCUSED", "1");
        set("RECOMP_GUEST_CPUS", "fast");
        set("RECOMP_RENDER_SCALE", scale);
        set("RECOMP_FPS_LIMIT", Integer.toString(fps));
        smooth = "1".equals(MainActivity.setting(p, "smooth"));
        set("RECOMP_VSYNC", smooth ? "1" : "0");
        set("RECOMP_HOLD_FPS", MainActivity.setting(p, "steady"));
        set("RECOMP_HOLD_FPS_FILE", dir + "/resolution2.txt");
        /* The first guess (480, 540 or 720 lines): the resolution stays as it is while the game runs, and what it measures
         * counts from the next start on. */
        if (!MainActivity.flagship()) set("RECOMP_HOLD_FPS_START", MainActivity.weak() ? "1.0" : MainActivity.strong() ? "1.5" : "1.125");
        set("RECOMP_SDLGPU_PRELOAD", "1");
        set("RECOMP_ANISO", "1.0".equals(scale) || MainActivity.weak() ? "1" : MainActivity.flagship() ? "8" : "2");
        set("RECOMP_MSAA", "1");
        String look = MainActivity.setting(p, "look");
        set("MM3_IMPROVED", look);
        set("RECOMP_DRAW_DISTANCE", "1".equals(look) ? "2" : "1");
        set("RECOMP_VIEW_DISTANCE", "1".equals(look) ? "2" : "1");
        set("RECOMP_READBACK_HOLD", MainActivity.setting(p, "hold"));
        set("MM3_LIGHT_JOBS", MainActivity.setting(p, "jobs"));
        set("MM3_TREE_WATCH", "0");                    /* a developer's check of every tree */
        String dsp = MainActivity.setting(p, "dsp");
        set("RECOMP_APU_DSP", dsp);
        set("RECOMP_APU_HRTF", dsp);
        set("MM3_DIRECT_LOG", MainActivity.setting(p, "log"));
        /* The lists of pipelines and shaders to build at the first start, so races do not stutter. */
        for (String part : new String[] {"", ".vs", ".ps"}) {
            String name = "sdlgpu-pipelines-seed.bin" + part;
            try (InputStream in = getAssets().open(name);
                 FileOutputStream out = new FileOutputStream(new File(root, name))) {
                byte[] b = new byte[1 << 16];
                for (int n; (n = in.read(b)) > 0; ) out.write(b, 0, n);
            } catch (java.io.FileNotFoundException none) {
                /* built without a list: pipelines are made as they are met */
            }
        }
        /* The graphics driver failed in an earlier game of this version: without the newer ways through it. */
        File lost = new File(root, "gpu-lost.txt");
        try {
            if (lost.isFile() && lost.lastModified() < getPackageManager().getPackageInfo(getPackageName(), 0).lastUpdateTime)
                lost.delete();
        } catch (android.content.pm.PackageManager.NameNotFoundException ignored) {
        }
        set("RECOMP_GPU_LOST_FILE", lost.getPath());
        if (lost.isFile()) {
            set("RECOMP_SDLGPU_DIRECT", "0");
            set("RECOMP_SDLGPU_FEW_MIPS", "0");
        }
        /* For tests: NAME=value lines that replace any of the settings above. */
        File extra = new File(root, "env.txt");
        try {
            android.content.pm.PackageInfo me = getPackageManager().getPackageInfo(getPackageName(), 0);
            /* Those of an older version's test are not for this one. */
            if (extra.isFile() && extra.lastModified() < me.lastUpdateTime) extra.delete();
            /* Test versions time their render passes now and then, for the log. */
            if (String.valueOf(me.versionName).contains("test")) {
                set("RECOMP_SDLGPU_PASSES", "600");
                /* One frame of the sound chip's work, some minutes in, to measure its code with. */
                set("RECOMP_DSP_FRAME_DUMP", dir + "/dspf");
                set("RECOMP_DSP_FRAME_INDEX", "240000");
            }
        } catch (android.content.pm.PackageManager.NameNotFoundException ignored) {
        }
        if (extra.isFile())
            try (java.io.BufferedReader in = new java.io.BufferedReader(new java.io.FileReader(extra))) {
                for (String l; (l = in.readLine()) != null; ) {
                    int eq = l.indexOf('=');
                    if (eq > 0 && l.charAt(0) != '#') set(l.substring(0, eq).trim(), l.substring(eq + 1).trim());
                }
            }
    }

    /**
     * The surface has the size of the screen, always; the renderer makes the picture at the chosen
     * resolution and enlarges it in its last pass. (A smaller surface enlarged by Android came out at
     * two sizes: the graphics driver used the panel's size for some of the images.)
     */
    private static final class GameSurface extends SDLSurface {
        GameSurface(Context c) { super(c); }

        @Override
        public void surfaceChanged(SurfaceHolder holder, int format, int w, int h) {
            super.surfaceChanged(holder, format, w, h);
            try {
                holder.getSurface().setFrameRate(fps, Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE);
            } catch (IllegalArgumentException | IllegalStateException ignored) {
            }
        }
    }

    @Override protected SDLSurface createSDLSurface(Context context) { return new GameSurface(context); }

    private static boolean pad(int source) {
        return (source & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                || (source & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK;
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        if (pad(e.getSource())) {
            if (touch != null) touch.hide();
        } else if (e.getKeyCode() == KeyEvent.KEYCODE_BACK) {
            if (e.getAction() == KeyEvent.ACTION_UP) askQuit();
            return true;
        }
        return super.dispatchKeyEvent(e);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (touch != null && pad(e.getSource())
                && (Math.abs(e.getAxisValue(MotionEvent.AXIS_X)) > 0.4f || e.getAxisValue(MotionEvent.AXIS_GAS) > 0.4f
                    || e.getAxisValue(MotionEvent.AXIS_RTRIGGER) > 0.4f)) touch.hide();
        return super.dispatchGenericMotionEvent(e);
    }

    /* The dialog takes the window's focus, which pauses the game (RECOMP_PAUSE_UNFOCUSED). */
    private void askQuit() {
        new AlertDialog.Builder(this).setMessage("Quit the game?")
                .setPositiveButton("Quit", new DialogInterface.OnClickListener() {
                    @Override public void onClick(DialogInterface d, int w) { finish(); }
                })
                .setNegativeButton("Keep playing", null).show();
    }

    @Override public void onBackPressed() { askQuit(); }

    /** Tablets that open apps in windows: this one takes the whole screen; and no system bars. */
    private void fillScreen() {
        android.view.WindowInsetsController bars = getWindow().getInsetsController();
        if (bars != null) {
            bars.setSystemBarsBehavior(android.view.WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            bars.hide(android.view.WindowInsets.Type.systemBars());
        }
        if (android.os.Build.VERSION.SDK_INT < 34 || !isInMultiWindowMode()) return;
        try {
            requestFullscreenMode(FULLSCREEN_MODE_REQUEST_ENTER, new android.os.OutcomeReceiver<Void, Throwable>() {
                @Override public void onResult(Void v) { android.util.Log.i("MM3", "full screen"); }
                @Override public void onError(Throwable e) { android.util.Log.w("MM3", "no full screen: " + e); }
            });
        } catch (RuntimeException e) {
            android.util.Log.w("MM3", "no full screen: " + e);
        }
    }

    @Override
    public void onWindowFocusChanged(boolean has) {
        super.onWindowFocusChanged(has);
        if (has) fillScreen();
    }

    @Override
    protected void onPause() {
        handler.removeCallbacks(watch);
        android.view.Choreographer.getInstance().removeFrameCallback(refresh);
        if (vibrator != null) vibrator.cancel();
        if (touch != null) touch.active(false);
        super.onPause();
    }

    @Override
    protected void onResume() {
        super.onResume();
        fillScreen();
        if (touch == null) return;
        android.view.Choreographer.getInstance().removeFrameCallback(refresh);
        if (smooth) android.view.Choreographer.getInstance().postFrameCallback(refresh);
        touch.active(true);
        handler.removeCallbacks(watch);
        handler.post(watch);
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        android.os.Process.killProcess(android.os.Process.myPid());
    }
}
