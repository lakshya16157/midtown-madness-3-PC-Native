package org.mm3native.game;

import android.app.Activity;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageInfo;
import android.content.pm.PackageInstaller;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.security.MessageDigest;
import java.util.Locale;

/**
 * Newer versions, from the project's release page. Android itself makes the update safe: it installs a
 * package over this one only when both carry the same signature, asks the player, and keeps the game files.
 */
final class Updater {
    interface Listener {
        void found(Release r);                  /* null: this is the newest */
        void progress(long done, long total);
        void failed(String why);
    }

    static final class Release { String version, notes, apk, sum; long size; }

    /* The PC version's releases are on the same page; the Android ones have tags of their own. The project is
     * asked for by its number, which stays when it is renamed. */
    private static final String PAGE = "https://api.github.com/repositories/1413789897/releases?per_page=50";
    private static final String TAG = "android-v", DONE = "org.mm3native.game.INSTALLED";

    private final Activity activity;
    private final Listener listener;
    private volatile boolean busy;
    private BroadcastReceiver receiver;

    Updater(Activity a, Listener l) { activity = a; listener = l; }

    static String version(Context c) {
        try {
            return c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName;
        } catch (PackageManager.NameNotFoundException e) {
            return "0";
        }
    }

    /** "1.10" is newer than "1.9"; "1.1-test2" counts as 1.1. */
    static int compare(String a, String b) {
        String[] x = a.split("-")[0].split("\\."), y = b.split("-")[0].split("\\.");
        for (int i = 0; i < Math.max(x.length, y.length); i++) {
            int d = Integer.compare(number(x, i), number(y, i));
            if (d != 0) return d;
        }
        return 0;
    }

    private static int number(String[] p, int i) {
        try {
            return i < p.length ? Integer.parseInt(p[i].trim()) : 0;
        } catch (NumberFormatException e) {
            return 0;
        }
    }

    private static HttpURLConnection open(String url) throws IOException {
        HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
        c.setConnectTimeout(10000);
        c.setReadTimeout(20000);
        c.setRequestProperty("User-Agent", "MM3-Android");
        if (c.getResponseCode() != 200) throw new IOException("The download page answered " + c.getResponseCode() + ".");
        return c;
    }

    private static String read(String url, int most) throws IOException {
        try (InputStream in = open(url).getInputStream()) {
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] b = new byte[1 << 14];
            for (int n; (n = in.read(b)) > 0; ) {
                out.write(b, 0, n);
                if (out.size() > most) throw new IOException("The answer is too long.");
            }
            return out.toString("UTF-8");
        }
    }

    /** The newest Android release above `now` in the page's JSON, or null. */
    static Release newest(String json, String now) throws Exception {
        JSONArray all = new JSONArray(json);
        Release best = null;
        for (int i = 0; i < all.length(); i++) {
            JSONObject r = all.getJSONObject(i);
            String tag = r.optString("tag_name");
            if (!tag.startsWith(TAG) || r.optBoolean("draft") || r.optBoolean("prerelease")) continue;
            Release n = new Release();
            n.version = tag.substring(TAG.length());
            n.notes = r.optString("body");
            JSONArray files = r.getJSONArray("assets");
            for (int k = 0; k < files.length(); k++) {
                JSONObject f = files.getJSONObject(k);
                String name = f.getString("name");
                if (name.endsWith(".apk")) { n.apk = f.getString("browser_download_url"); n.size = f.getLong("size"); }
                if (name.endsWith(".apk.sha256")) n.sum = f.getString("browser_download_url");
            }
            if (n.apk != null && n.sum != null && compare(n.version, best == null ? now : best.version) > 0) best = n;
        }
        return best;
    }

    void check() {
        if (busy) return;
        busy = true;
        new Thread() { @Override public void run() {
            try {
                final Release r = newest(read(PAGE, 8 << 20), version(activity));
                tell(new Runnable() { @Override public void run() { listener.found(r); } });
            } catch (Exception e) {
                fail(e);
            }
            busy = false;
        } }.start();
    }

    /** Downloads the release and hands it to Android, which asks the player. */
    void install(final Release r) {
        if (busy) return;
        if (!activity.getPackageManager().canRequestPackageInstalls()) {
            activity.startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                    Uri.parse("package:" + activity.getPackageName())));
            listener.failed("Allow Midtown Madness 3 to install its updates, then tap the button again.");
            return;
        }
        busy = true;
        new Thread() { @Override public void run() {
            File apk = new File(activity.getCacheDir(), "update.apk");
            try {
                MessageDigest h = MessageDigest.getInstance("SHA-256");
                try (InputStream in = open(r.apk).getInputStream(); FileOutputStream out = new FileOutputStream(apk)) {
                    byte[] b = new byte[1 << 16];
                    long done = 0, said = 0;
                    for (int n; (n = in.read(b)) > 0; ) {
                        out.write(b, 0, n);
                        h.update(b, 0, n);
                        done += n;
                        if (System.currentTimeMillis() - said > 200) {
                            said = System.currentTimeMillis();
                            final long d = done;
                            tell(new Runnable() { @Override public void run() { listener.progress(d, r.size); } });
                        }
                    }
                }
                StringBuilder hex = new StringBuilder();
                for (byte v : h.digest()) hex.append(String.format(Locale.ROOT, "%02x", v & 0xFF));
                if (!read(r.sum, 4096).trim().toLowerCase(Locale.ROOT).startsWith(hex.toString()))
                    throw new IOException("The download is damaged. Please try again.");
                PackageInfo p = activity.getPackageManager().getPackageArchiveInfo(apk.getPath(), 0);
                if (p == null || !activity.getPackageName().equals(p.packageName))
                    throw new IOException("The download is not this app.");
                hand(apk);
            } catch (Exception e) {
                fail(e);
            }
            apk.delete();
            busy = false;
        } }.start();
    }

    private void hand(File apk) throws IOException {
        listen();
        PackageInstaller installer = activity.getPackageManager().getPackageInstaller();
        PackageInstaller.SessionParams p = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
        p.setAppPackageName(activity.getPackageName());
        p.setSize(apk.length());
        int id = installer.createSession(p);
        try (PackageInstaller.Session s = installer.openSession(id)) {
            try (FileInputStream in = new FileInputStream(apk); OutputStream out = s.openWrite("app", 0, apk.length())) {
                byte[] b = new byte[1 << 16];
                for (int n; (n = in.read(b)) > 0; ) out.write(b, 0, n);
                s.fsync(out);
            }
            /* Android adds its answer to this intent, so it has to be changeable; it names this app only. */
            int mutable = Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0;
            s.commit(PendingIntent.getBroadcast(activity, id, new Intent(DONE).setPackage(activity.getPackageName()),
                    PendingIntent.FLAG_UPDATE_CURRENT | mutable).getIntentSender());
        }
    }

    private synchronized void listen() {
        if (receiver != null) return;
        receiver = new BroadcastReceiver() {
            @Override public void onReceive(Context c, Intent i) {
                int status = i.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
                if (status == PackageInstaller.STATUS_PENDING_USER_ACTION) {
                    Intent ask = i.getParcelableExtra(Intent.EXTRA_INTENT);
                    if (ask != null) activity.startActivity(ask);
                } else if (status == PackageInstaller.STATUS_FAILURE_ABORTED) {
                    listener.failed("The update was not installed.");
                } else if (status != PackageInstaller.STATUS_SUCCESS) {
                    listener.failed("The update could not be installed: " + i.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE));
                }
            }
        };
        IntentFilter f = new IntentFilter(DONE);
        if (Build.VERSION.SDK_INT >= 33) activity.registerReceiver(receiver, f, Context.RECEIVER_NOT_EXPORTED);
        else activity.registerReceiver(receiver, f);
    }

    synchronized void close() {
        if (receiver != null) activity.unregisterReceiver(receiver);
        receiver = null;
    }

    private void tell(Runnable r) {
        activity.runOnUiThread(r);
    }

    private void fail(final Exception e) {
        tell(new Runnable() { @Override public void run() {
            listener.failed(e instanceof java.net.UnknownHostException || e instanceof java.net.SocketTimeoutException
                    ? "No connection to the download page." : String.valueOf(e.getMessage()));
        } });
    }
}
