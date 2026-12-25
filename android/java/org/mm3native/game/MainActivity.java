package org.mm3native.game;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.hardware.input.InputManager;
import android.net.Uri;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.AdapterView;
import android.widget.ArrayAdapter;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.Spinner;
import android.widget.TextView;

import java.io.File;
import java.io.FileInputStream;
import java.io.OutputStream;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/** The start screen: bring the player's own game files in, choose settings, play. */
public class MainActivity extends Activity implements Importer.Listener {
    private static final int PICK_FOLDER = 1, PICK_ISO = 2, SAVE_LOGS = 3;
    static final String PREFS = "settings";

    /** key, title, labels, values, default index, default index on the newest Snapdragons. */
    static final Object[][] SETTINGS = {
        { "scale", "Resolution (never more than the screen has)",
          new String[] { "480p (as the Xbox)", "600p", "720p", "960p", "1080p", "1440p",
          "Same as the screen" }, new String[] { "1.0", "1.25", "1.5", "2.0", "2.25", "3.0", "99" }, 6, 6 },
        { "fps", "Frame rate", new String[] { "30 (cooler, as the Xbox)", "60", "90", "120" },
          new String[] { "30", "60", "90", "120" }, 0, 1 },
        { "steady", "When the graphics chip cannot keep up", new String[] { "Lower the resolution from the next start on",
          "Keep the resolution" }, new String[] { "1", "0" }, 0, 0 },
        { "smooth", "Screen", new String[] { "Smoothest (pictures in turn, screen at the frame rate)",
          "Quickest reaction (may stutter more)" }, new String[] { "1", "0" }, 0, 0 },
        { "look", "Look", new String[] { "Original (faster)", "Improved lighting and distance" },
          new String[] { "0", "1" }, 0, 1 },
        { "hold", "Lights read back", new String[] { "Fast (recommended)", "Exact (slow: waits for the graphics chip)" },
          new String[] { "0", "1" }, 0, 0 },
        { "dsp", "Sound", new String[] { "Full effects", "Simple (faster)" },
          new String[] { "1", "0" }, 0, 0 },
        { "jobs", "Night lights", new String[] { "Worked out on several cores", "On the main core only" },
          new String[] { "1", "0" }, 0, 0 },
        { "steering", "Touch: steering", new String[] { "Virtual joystick", "Tilt the device", "Left and right buttons", "Steering wheel" },
          new String[] { "stick", "tilt", "arrows", "wheel" }, 0, 0 },
        { "sides", "Touch: steer with", new String[] { "Left thumb (pedals on the right)", "Right thumb (pedals on the left)" },
          new String[] { "left", "right" }, 0, 0 },
        { "gas", "Touch: accelerator", new String[] { "Pedal", "Automatic (you only steer and brake)" },
          new String[] { "pedal", "auto" }, 0, 0 },
        { "gears", "Touch: gear buttons", new String[] { "Hidden (automatic gearbox)", "Shown (manual gearbox)" },
          new String[] { "auto", "manual" }, 0, 0 },
        { "size", "Touch: size of the controls", null, null, 0, 0 },          /* a slider, see size() */
        { "faint", "Touch: visibility of the controls", new String[] { "Faint", "Normal", "Strong" },
          new String[] { "0.3", "0.55", "0.85" }, 1, 1 },
        { "rumble", "Vibration without a controller", new String[] { "On", "Off" },
          new String[] { "1", "0" }, 0, 0 },
        { "update", "Look for a new version", new String[] { "Once a day, when the app opens", "Only when I tap the button" },
          new String[] { "1", "0" }, 0, 0 },
        { "log", "Log for bug reports", new String[] { "On", "Off (slightly faster)" },
          new String[] { "1", "0" }, 0, 0 },
    };

    /** Which settings each group on the start screen holds; the controls also open from the gear while driving. */
    static final Object[][] GROUPS = {
        { "Graphics", new String[] { "scale", "fps", "steady", "smooth", "look" } },
        { "Controls", new String[] { "steering", "sides", "gas", "gears", "size", "faint", "rumble" } },
        { "Sound and advanced", new String[] { "dsp", "hold", "jobs", "update", "log" } },
    };

    /** Snapdragon 8 Gen 2 (SM8550), 8s Gen 3 (SM8635), 8 Elite (SM8750) and their successors. */
    static boolean flagship() {
        return android.os.Build.VERSION.SDK_INT >= 31 && android.os.Build.SOC_MODEL.matches("SM8[5-9]\\d\\d.*");
    }

    /** Chips that manage more than 540 lines at 60 frames: from Snapdragon 888, 7+ Gen 2, Dimensity 8100, Tensor and
     *  Exynos 2200 on. A Dimensity 7200, the middle of the road, does 540. */
    static boolean strong() {
        return android.os.Build.VERSION.SDK_INT >= 31 && android.os.Build.SOC_MODEL.matches(
                "(SM8(35|4[57]|[5-9]\\d)|SM7(475|675|[7-9]\\d\\d)|MT(689[5-9]|69[89]\\d)|GS\\d01|Tensor|s5e99\\d\\d).*");
    }

    /** Every 64-bit ARM processor will do. */
    static boolean supported() { return cpuHas("asimd"); }

    private static Boolean weak;

    /** Only cores from before 2018 (Cortex-A53, A73): the game starts with less there, the settings can ask for more. */
    static boolean weak() {
        if (weak == null) weak = !cpuHas("atomics");
        return weak;
    }

    private static boolean cpuHas(String feature) {
        try (java.io.BufferedReader in = new java.io.BufferedReader(new java.io.FileReader("/proc/cpuinfo"))) {
            for (String s; (s = in.readLine()) != null; )
                if (s.startsWith("Features")) {
                    java.util.List<String> has = java.util.Arrays.asList(s.split("\\s+"));
                    return has.contains(feature);
                }
        } catch (java.io.IOException ignored) {
        }
        return true;       /* not listed: let it try */
    }


    /** A processor to try 60 frames a second on: big cores of 2.4 GHz and more, or newer ones of 2 GHz. */
    static boolean quick() {
        long best = 0;
        for (int c = 0; c < 12; c++)
            try (java.io.BufferedReader in = new java.io.BufferedReader(new java.io.FileReader(
                    "/sys/devices/system/cpu/cpu" + c + "/cpufreq/cpuinfo_max_freq"))) {
                best = Math.max(best, Long.parseLong(in.readLine().trim()));
            } catch (java.io.IOException | NumberFormatException | NullPointerException ignored) {
            }
        return best >= 2400000 || best >= 2000000 && modernCore();
    }

    /** A core of the Cortex-A76 kind or later: at 2.2 GHz (Helio G99) it does more than an older one at 2.4. */
    private static boolean modernCore() {
        java.util.List<String> arm = java.util.Arrays.asList("0xd0b", "0xd0d", "0xd41", "0xd4b", "0xd44", "0xd47",
                "0xd48", "0xd4d", "0xd4e", "0xd81", "0xd82", "0xd85", "0xd87");
        String maker = "";
        try (java.io.BufferedReader in = new java.io.BufferedReader(new java.io.FileReader("/proc/cpuinfo"))) {
            for (String s; (s = in.readLine()) != null; ) {
                String value = s.substring(s.indexOf(':') + 1).trim();
                if (s.startsWith("CPU implementer")) maker = value;
                else if (s.startsWith("CPU part") && (maker.equals("0x41") && arm.contains(value)
                        || maker.equals("0x51") && value.equals("0x804"))) return true;      /* Kryo 4xx Gold */
            }
        } catch (java.io.IOException ignored) {
        }
        return false;
    }

    /** The controls' size against the normal one: 0.6 to 1.6, in steps of 0.05. */
    static final float SIZE_MIN = 0.6f, SIZE_MAX = 1.6f, SIZE_STEP = 0.05f;

    static float size(SharedPreferences p) {
        try {
            return Math.max(SIZE_MIN, Math.min(SIZE_MAX, Float.parseFloat(p.getString("size", "1.0"))));
        } catch (NumberFormatException e) {
            return 1;
        }
    }

    interface Sized { void changed(float size); }

    static android.widget.SeekBar slider(android.content.Context c, SharedPreferences p, final Sized to) {
        android.widget.SeekBar bar = new android.widget.SeekBar(c);
        bar.setMax(Math.round((SIZE_MAX - SIZE_MIN) / SIZE_STEP));
        bar.setProgress(Math.round((size(p) - SIZE_MIN) / SIZE_STEP));
        bar.setOnSeekBarChangeListener(new android.widget.SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(android.widget.SeekBar b, int at, boolean finger) {
                if (finger) to.changed(SIZE_MIN + at * SIZE_STEP);
            }
            @Override public void onStartTrackingTouch(android.widget.SeekBar b) { }
            @Override public void onStopTrackingTouch(android.widget.SeekBar b) { }
        });
        return bar;
    }

    static String percent(float size) { return Math.round(size * 100) + " %"; }

    /** The first page used to store every value it only showed, so a new version's better defaults for the
     *  picture never came: those two are asked for again once. */
    static void migrate(SharedPreferences p) {
        if (p.getInt("defaults", 0) < 2)
            p.edit().remove("scale").remove("fps").remove("steady").putInt("defaults", 2).commit();
    }

    static String setting(SharedPreferences p, String key) {
        for (Object[] s : SETTINGS)
            if (s[0].equals(key)) {
                String[] values = (String[]) s[3];
                String saved = p.getString(key, null);
                for (String v : values) if (v.equals(saved)) return v;
                if (key.equals("dsp") && weak()) return "0";
                return values[(Integer) s[flagship() || key.equals("fps") && quick() ? 5 : 4]];
            }
        throw new IllegalArgumentException(key);
    }

    private TextView status, pads;
    private ProgressBar bar;
    private Button play, folder, iso, cancel;
    private TextView steps;
    private Button update;
    private Updater updater;
    private Updater.Release newer;
    private boolean asked;                     /* by the button, so "no newer version" is worth saying */

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        final SharedPreferences prefs = getSharedPreferences(PREFS, MODE_MULTI_PROCESS);
        migrate(prefs);
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        int pad = dp(20);
        box.setPadding(pad, pad, pad, pad);
        box.setFitsSystemWindows(false);

        TextView title = text("Midtown Madness 3", 26, Color.WHITE);
        box.addView(title);
        status = text("", 15, 0xFFB8C4D0);
        box.addView(status);
        bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        bar.setMax(1000);
        box.addView(bar, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(24)));

        play = big("Play", 0xFFE8A317, 0xFF14181C, new View.OnClickListener() {
            @Override public void onClick(View v) {
                startActivity(new Intent(MainActivity.this, GameActivity.class));
            }
        });
        box.addView(play);
        update = big("", 0xFF2E6B4F, Color.WHITE, new View.OnClickListener() {
            @Override public void onClick(View v) { if (newer != null) updater.install(newer); }
        });
        update.setVisibility(View.GONE);
        box.addView(update);
        steps = text("1.  Copy your own Midtown Madness 3 disc image (an .iso file, European, USA or Japanese disc) to this device.\n"
                + "2.  Tap the button below and choose that file.\n"
                + "3.  Wait a few minutes while the game is installed. After that the .iso can be deleted.", 15, Color.WHITE);
        steps.setLineSpacing(dp(4), 1);
        box.addView(steps);
        iso = big("Choose the disc image (.iso)", 0xFFE8A317, 0xFF14181C, new View.OnClickListener() {
            @Override public void onClick(View v) {
                pick(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), PICK_ISO);
            }
        });
        box.addView(iso);
        folder = big("I have the PC version: choose its folder", 0xFF26303B, Color.WHITE, new View.OnClickListener() {
            @Override public void onClick(View v) {
                pick(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), PICK_FOLDER);
            }
        });
        box.addView(folder);
        cancel = big("Stop installing", 0xFF26303B, Color.WHITE, new View.OnClickListener() {
            @Override public void onClick(View v) { if (Importer.current != null) Importer.current.cancel(); }
        });
        box.addView(cancel);

        pads = text("", 14, 0xFFB8C4D0);
        box.addView(pads);

        for (Object[] g : GROUPS) {
            final LinearLayout group = new LinearLayout(this);
            group.setOrientation(LinearLayout.VERTICAL);
            group.setPadding(dp(12), 0, 0, dp(8));
            group.setVisibility(View.GONE);
            final String name = (String) g[0];
            final Button head = big(name + "  \u25BE", 0xFF1B232C, Color.WHITE, null);
            head.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    boolean open = group.getVisibility() != View.VISIBLE;
                    group.setVisibility(open ? View.VISIBLE : View.GONE);
                    head.setText(name + (open ? "  \u25B4" : "  \u25BE"));
                }
            });
            box.addView(head);
            box.addView(group);
            for (String key : (String[]) g[1]) addSetting(group, prefs, key);
        }
        box.addView(big("Check for updates", 0xFF1B232C, Color.WHITE, new View.OnClickListener() {
            @Override public void onClick(View v) {
                asked = true;
                status.setText("Looking for a new version\u2026");
                updater.check();
            }
        }));
        box.addView(big("Save logs for a bug report", 0xFF1B232C, Color.WHITE, new View.OnClickListener() {
            @Override public void onClick(View v) {
                pick(new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
                        .setType("application/zip").putExtra(Intent.EXTRA_TITLE, "mm3-logs.zip"), SAVE_LOGS);
            }
        }));

        /* A column of a readable width in the middle: a tablet is far wider than its buttons should be. */
        LinearLayout middle = new LinearLayout(this);
        middle.setGravity(android.view.Gravity.CENTER_HORIZONTAL);
        int wide = Math.min(getResources().getDisplayMetrics().widthPixels, dp(640));
        middle.addView(box, new LinearLayout.LayoutParams(wide, ViewGroup.LayoutParams.WRAP_CONTENT));
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(0xFF10161D);
        scroll.setFitsSystemWindows(true);
        scroll.addView(middle);
        box.addView(text("Version " + Updater.version(this), 13, 0xFF7C8894));
        setContentView(scroll);
        updater = new Updater(this, new Updater.Listener() {
            @Override public void found(Updater.Release r) {
                newer = r;
                if (r != null) {
                    update.setText("Update to version " + r.version + " (" + (r.size >> 20) + " MB)");
                    update.setVisibility(View.VISIBLE);
                }
                if (asked) status.setText(r != null ? "A new version is ready. Your game files and saves stay."
                        : "You have the newest version.");
                asked = false;
            }
            @Override public void progress(long done, long total) {
                status.setText("Downloading the update: " + (done >> 20) + " of " + (total >> 20) + " MB");
            }
            @Override public void failed(String why) {
                /* The daily look is silent without a connection; what the player started is not. */
                if (asked || newer != null) status.setText(why);
                asked = false;
            }
        });
        long now = System.currentTimeMillis(), last = prefs.getLong("updateLooked", 0);
        if ("1".equals(setting(prefs, "update")) && (now - last > 86400000L || now < last)) {
            prefs.edit().putLong("updateLooked", now).apply();
            updater.check();
        }
        if (Importer.current != null) Importer.current.listen(this);
        refresh(null);
    }

    private void addSetting(LinearLayout box, final SharedPreferences prefs, String key) {
        for (final Object[] s : SETTINGS) {
            if (!s[0].equals(key)) continue;
            final TextView title = text((String) s[1], 14, 0xFFB8C4D0);
            box.addView(title);
            if (s[2] == null) {
                title.setText(s[1] + ": " + percent(size(prefs)));
                box.addView(slider(this, prefs, new Sized() {
                    @Override public void changed(float size) {
                        prefs.edit().putString("size", Float.toString(size)).apply();
                        title.setText(s[1] + ": " + percent(size));
                    }
                }));
                continue;
            }
            Spinner spin = new Spinner(this);
            ArrayAdapter<String> list = new ArrayAdapter<>(this, android.R.layout.simple_spinner_item, (String[]) s[2]);
            list.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
            spin.setAdapter(list);
            final String[] values = (String[]) s[3];
            String now = setting(prefs, (String) s[0]);
            for (int i = 0; i < values.length; i++) if (values[i].equals(now)) spin.setSelection(i);
            spin.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
                @Override public void onItemSelected(AdapterView<?> a, View v, int i, long id) {
                    /* The list also reports what it shows at first: only a choice is stored. */
                    if (!values[i].equals(setting(prefs, (String) s[0]))) prefs.edit().putString((String) s[0], values[i]).apply();
                }
                @Override public void onNothingSelected(AdapterView<?> a) { }
            });
            box.addView(spin);
        }
    }

    @Override
    protected void onDestroy() {
        if (Importer.current != null) Importer.current.listen(null);
        updater.close();
        super.onDestroy();
    }

    /** Back from the game, where the controls may have been changed. */
    @Override
    protected void onRestart() {
        super.onRestart();
        if (Importer.current == null) recreate();
    }

    private void showController() {
        String name = GameActivity.controller();
        pads.setText(name != null ? "Controller: " + name + ". The touch buttons hide as soon as you use it."
                : "Xbox and PlayStation (PS4, PS5) controllers work by Bluetooth or USB. Pair one in Android's Bluetooth "
                  + "settings: hold the Xbox pad's pair button, or the PS5 pad's Create and PS buttons, until its light blinks.");
    }

    private final InputManager.InputDeviceListener listener = new InputManager.InputDeviceListener() {
        @Override public void onInputDeviceAdded(int id) { showController(); }
        @Override public void onInputDeviceChanged(int id) { showController(); }
        @Override public void onInputDeviceRemoved(int id) { showController(); }
    };

    @Override
    protected void onResume() {
        super.onResume();
        getSystemService(InputManager.class).registerInputDeviceListener(listener, null);
        showController();
        if (play.isEnabled()) play.requestFocus();       /* the pad's A starts the game */
    }

    @Override
    protected void onPause() {
        getSystemService(InputManager.class).unregisterInputDeviceListener(listener);
        super.onPause();
    }

    private void refresh(String message) {
        boolean busy = Importer.current != null, fits = supported(), ready = Importer.ready(this) && fits;
        boolean install = !busy && !ready && fits;
        play.setEnabled(ready && !busy);
        play.setVisibility(ready && !busy ? View.VISIBLE : View.GONE);
        steps.setVisibility(install ? View.VISIBLE : View.GONE);
        folder.setVisibility(install ? View.VISIBLE : View.GONE);
        iso.setVisibility(install ? View.VISIBLE : View.GONE);
        cancel.setVisibility(busy ? View.VISIBLE : View.GONE);
        bar.setVisibility(busy ? View.VISIBLE : View.GONE);
        if (message != null) status.setText(message);
        else if (!fits) status.setText("This device's processor is too old for the game (it needs 64-bit ARM).");
        else if (!busy) status.setText(ready
                ? "Ready to play. The first start takes longer while the graphics are prepared."
                : "The game comes from your own disc; it is not part of this app. About 3 GB of free space are needed "
                  + "besides the disc image.");
        if (busy) getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    }

    private void pick(Intent intent, int code) {
        try {
            startActivityForResult(intent, code);
        } catch (android.content.ActivityNotFoundException e) {
            status.setText("This device has no file picker.");
        }
    }

    @Override
    protected void onActivityResult(int code, int result, Intent data) {
        super.onActivityResult(code, result, data);
        if (result != RESULT_OK || data == null || data.getData() == null) return;
        if (code == SAVE_LOGS) { saveLogs(data.getData()); return; }
        if (Importer.current != null) return;
        Importer.current = new Importer(getApplicationContext(), data.getData(), code == PICK_ISO);
        Importer.current.listen(this);
        Importer.current.start();
        refresh("Looking at the files…");
    }

    @Override
    public void onProgress(final long done, final long total, final String name) {
        runOnUiThread(new Runnable() { @Override public void run() {
            bar.setProgress(total > 0 ? (int) (done * 1000 / total) : 0);
            status.setText("Copying " + (done >> 20) + " of " + (total >> 20) + " MB: " + name);
        } });
    }

    @Override
    public void onFinished(final String error) {
        runOnUiThread(new Runnable() { @Override public void run() {
            refresh(error);
            if (error != null && !isFinishing())
                new AlertDialog.Builder(MainActivity.this).setTitle("Import stopped").setMessage(error)
                        .setPositiveButton("OK", null).show();
        } });
    }

    private void saveLogs(final Uri to) {
        final File root = getExternalFilesDir(null);
        new Thread() { @Override public void run() {
            String said;
            int count = 0;
            try (OutputStream raw = getContentResolver().openOutputStream(to);
                 ZipOutputStream zip = new ZipOutputStream(raw)) {
                File[] logs = new File(root, "logs").listFiles();
                byte[] buffer = new byte[1 << 16];
                if (logs != null) for (File f : logs) {
                    if (!f.isFile()) continue;
                    zip.putNextEntry(new ZipEntry(f.getName()));
                    try (FileInputStream in = new FileInputStream(f)) {
                        for (int n; (n = in.read(buffer)) > 0; ) zip.write(buffer, 0, n);
                    }
                    zip.closeEntry();
                    count++;
                }
                said = count > 0 ? "Saved " + count + " log files." : "There are no logs yet: play once first.";
            } catch (Exception e) {
                said = "Could not save the logs: " + e.getMessage();
            }
            final String message = said;
            runOnUiThread(new Runnable() { @Override public void run() { status.setText(message); } });
        } }.start();
    }

    private int dp(int v) { return Math.round(v * getResources().getDisplayMetrics().density); }

    private TextView text(String s, int size, int color) {
        TextView t = new TextView(this);
        t.setText(s);
        t.setTextSize(size);
        t.setTextColor(color);
        t.setPadding(0, dp(8), 0, dp(4));
        return t;
    }

    private Button big(String s, int color, int ink, View.OnClickListener click) {
        Button b = new Button(this);
        b.setText(s);
        b.setAllCaps(false);
        b.setTextSize(17);
        b.setTextColor(ink);
        b.setStateListAnimator(null);
        android.graphics.drawable.GradientDrawable face = new android.graphics.drawable.GradientDrawable();
        face.setColor(color);
        face.setCornerRadius(dp(12));
        /* A controller's or keyboard's focus shows as a white rim; a touch as a ripple. */
        android.graphics.drawable.GradientDrawable lit = new android.graphics.drawable.GradientDrawable();
        lit.setColor(color);
        lit.setCornerRadius(dp(12));
        lit.setStroke(dp(3), Color.WHITE);
        android.graphics.drawable.StateListDrawable states = new android.graphics.drawable.StateListDrawable();
        states.addState(new int[] { android.R.attr.state_focused }, lit);
        states.addState(new int[0], face);
        b.setBackground(new android.graphics.drawable.RippleDrawable(
                android.content.res.ColorStateList.valueOf(0x40FFFFFF), states, null));
        b.setOnClickListener(click);
        LinearLayout.LayoutParams at = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, dp(56));
        at.topMargin = dp(10);
        b.setLayoutParams(at);
        return b;
    }
}
