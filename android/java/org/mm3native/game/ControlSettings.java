package org.mm3native.game;

import android.app.Dialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Typeface;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

/** The small settings page of the touch controls, opened while driving. The game waits behind it. */
final class ControlSettings extends Dialog {
    /* key, title, labels, values: a selection of MainActivity.SETTINGS in fewer words. */
    private static final Object[][] ROWS = {
        { "steering", "Steering", new String[] { "Joystick", "\u25C0  \u25B6 keys", "Tilt", "Wheel" },
          new String[] { "stick", "arrows", "tilt", "wheel" } },
        { "sides", "Steer with", new String[] { "Left thumb", "Right thumb" }, new String[] { "left", "right" } },
        { "gas", "Gas", new String[] { "Pedal", "Automatic" }, new String[] { "pedal", "auto" } },
        { "gears", "Gear buttons", new String[] { "Hidden", "Shown" }, new String[] { "auto", "manual" } },
        { "size", "Size", null, null },
        { "faint", "Visibility", new String[] { "Faint", "Normal", "Strong" }, new String[] { "0.3", "0.55", "0.85" } },
        { "rumble", "Vibration", new String[] { "On", "Off" }, new String[] { "1", "0" } },
    };

    private final SharedPreferences prefs;
    private final Runnable changed;
    private final float dp;

    ControlSettings(Context c, SharedPreferences p, Runnable changed) {
        super(c, android.R.style.Theme_DeviceDefault_Dialog_NoActionBar);
        prefs = p;
        this.changed = changed;
        dp = c.getResources().getDisplayMetrics().density;

        LinearLayout page = new LinearLayout(c);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(px(24), px(16), px(24), px(18));
        LinearLayout head = new LinearLayout(c);
        head.setGravity(Gravity.CENTER_VERTICAL);
        TextView title = words("Controls", 20, 0xFFFFFFFF);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        head.addView(title, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        TextView done = words("Done", 16, 0xFF10161D);
        done.setTypeface(Typeface.DEFAULT_BOLD);
        done.setPadding(px(24), px(10), px(24), px(10));
        done.setBackground(shape(0xFFF2F4F7, 0));
        done.setOnClickListener(new View.OnClickListener() { @Override public void onClick(View v) { dismiss(); } });
        head.addView(done);
        page.addView(head);
        for (Object[] r : ROWS) page.addView(row(r));

        ScrollView scroll = new ScrollView(c);
        scroll.setBackground(shape(0xF01A222C, 0x40FFFFFF));
        scroll.addView(page);
        setContentView(scroll);
        setCanceledOnTouchOutside(true);
    }

    private int px(float v) { return Math.round(v * dp); }

    private TextView words(String s, float size, int color) {
        TextView t = new TextView(getContext());
        t.setText(s);
        t.setTextSize(size);
        t.setTextColor(color);
        return t;
    }

    private GradientDrawable shape(int fill, int line) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(fill);
        d.setCornerRadius(px(14));
        if (line != 0) d.setStroke(px(1), line);
        return d;
    }

    private View row(final Object[] r) {
        final String key = (String) r[0];
        final String[] labels = (String[]) r[2], values = (String[]) r[3];
        LinearLayout line = new LinearLayout(getContext());
        line.setGravity(Gravity.CENTER_VERTICAL);
        line.setPadding(0, px(12), 0, 0);
        line.addView(words((String) r[1], 15, 0xFFB8C4D0),
                new LinearLayout.LayoutParams(px(120), ViewGroup.LayoutParams.WRAP_CONTENT));
        if (labels == null) {                    /* a slider; the controls behind this page follow it */
            final TextView now = words(MainActivity.percent(MainActivity.size(prefs)), 15, 0xFFFFFFFF);
            now.setGravity(Gravity.END);
            line.addView(MainActivity.slider(getContext(), prefs, new MainActivity.Sized() {
                @Override public void changed(float size) {
                    prefs.edit().putString(key, Float.toString(size)).commit();
                    now.setText(MainActivity.percent(size));
                    changed.run();
                }
            }), new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
            line.addView(now, new LinearLayout.LayoutParams(px(56), ViewGroup.LayoutParams.WRAP_CONTENT));
            return line;
        }
        final TextView[] cell = new TextView[labels.length];
        for (int i = 0; i < labels.length; i++) {
            final int at = i;
            TextView t = cell[i] = words(labels[i], 15, 0xFFFFFFFF);
            t.setGravity(Gravity.CENTER);
            t.setSingleLine(true);
            t.setPadding(px(8), px(11), px(8), px(11));
            t.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    prefs.edit().putString(key, values[at]).commit();       /* the start page reads it in another process */
                    mark(cell, values, values[at]);
                    changed.run();
                }
            });
            LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1);
            p.leftMargin = px(8);
            line.addView(t, p);
        }
        mark(cell, values, MainActivity.setting(prefs, key));
        return line;
    }

    private void mark(TextView[] cell, String[] values, String now) {
        for (int i = 0; i < cell.length; i++) {
            boolean on = values[i].equals(now);
            cell[i].setBackground(shape(on ? 0xFFE9EDF2 : 0xFF2A3440, 0));
            cell[i].setTextColor(on ? 0xFF10161D : 0xFFD5DCE4);
        }
    }

    @Override
    protected void onStart() {
        super.onStart();
        Window w = getWindow();
        w.setBackgroundDrawable(new ColorDrawable(0));
        w.setDimAmount(0.35f);
        int wide = getContext().getResources().getDisplayMetrics().widthPixels;
        w.setLayout(Math.min(px(620), Math.round(wide * 0.86f)), ViewGroup.LayoutParams.WRAP_CONTENT);
        WindowInsetsController bars = w.getInsetsController();
        if (bars != null) {
            bars.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            bars.hide(WindowInsets.Type.systemBars());
        }
    }
}
