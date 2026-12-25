package org.mm3native.game;

import android.content.ContentResolver;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.FileChannel;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

/** Copies the player's own game files into the app's folder, from the PC version's folder or a disc image. */
final class Importer extends Thread {
    interface Listener {
        void onProgress(long done, long total, String name);
        void onFinished(String error);   /* null: complete */
    }

    /* The same checks as scripts/extract_disc.py: the native code belongs to these code bytes. */
    static final String CODE_SHA256 = "9c437324a42a8dbd2d7dd6852969f942ad2da3a6a513196b068db4776bbf8ba4";
    static final int MEDIA_PATCH_VA = 0x87226;

    /* Never read by the game: other programs and demos on the disc, PC-only caches and backups. */
    private static final Set<String> SKIP = new HashSet<>(java.util.Arrays.asList(
            "demos", "blank0", "blank1", "blank2", "dashupdate.xbe", "cdx.xbe", "update.xbe", "downloader.xbe",
            "cache", "shader-cache", "mod-backups", ".mm3-car-mods"));

    private static final class Entry {
        final String path; final long size; final String id; final long offset;
        Entry(String path, long size, String id, long offset) {
            this.path = path; this.size = size; this.id = id; this.offset = offset;
        }
    }

    /** The import under way; it outlives a closed start screen. */
    static volatile Importer current;

    private final Context context;
    private final Uri uri;
    private final boolean iso;
    private volatile Listener listener;
    private volatile boolean stop;

    Importer(Context context, Uri uri, boolean iso) { this.context = context; this.uri = uri; this.iso = iso; }

    void listen(Listener l) { listener = l; }
    void cancel() { stop = true; }

    static File root(Context c) { return c.getExternalFilesDir(null); }

    static boolean ready(Context c) {
        File root = root(c);
        return root != null && new File(root, "import-complete").exists()
                && new File(root, "game_files/default.xbe").exists();
    }

    @Override
    public void run() {
        String error = null;
        try {
            File root = root(context);
            if (root == null) throw new IOException("The phone's storage is not available.");
            if (iso) importIso(root); else importFolder(root);
        } catch (Throwable e) {
            error = e.getMessage() != null ? e.getMessage() : e.toString();
        }
        Listener l = listener;
        current = null;
        if (l != null) l.onFinished(error);
    }

    /* ------------------------------------------------------------ folder */

    private void importFolder(File root) throws Exception {
        ContentResolver cr = context.getContentResolver();
        String top = DocumentsContract.getTreeDocumentId(uri);
        List<String[]> here = children(cr, top);
        String game = null, hd = null;
        boolean direct = false;
        for (String[] c : here) {
            String n = c[1].toLowerCase(Locale.ROOT);
            if (n.equals("default.xbe")) direct = true;
            if (n.equals("game_files") && c[3] != null) game = c[0];
            if (n.equals("hd_textures") && c[3] != null) hd = c[0];
        }
        if (direct) game = top;
        if (game == null)
            throw new IOException("That folder has no game files. Choose the PC version's folder "
                    + "(the one with \"game_files\" inside), or the game_files folder itself.");
        List<Entry> list = new ArrayList<>();
        walk(cr, game, "game_files", list, true);
        if (hd != null) walk(cr, hd, "hd_textures", list, false);
        copyAll(root, list, null, 0);
    }

    private List<String[]> children(ContentResolver cr, String id) throws IOException {
        List<String[]> out = new ArrayList<>();
        Uri q = DocumentsContract.buildChildDocumentsUriUsingTree(uri, id);
        try (Cursor c = cr.query(q, new String[] { Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME,
                Document.COLUMN_SIZE, Document.COLUMN_MIME_TYPE }, null, null, null)) {
            if (c == null) throw new IOException("The folder could not be read.");
            while (c.moveToNext())
                out.add(new String[] { c.getString(0), c.getString(1), c.isNull(2) ? "0" : c.getString(2),
                        Document.MIME_TYPE_DIR.equals(c.getString(3)) ? "dir" : null });
        }
        return out;
    }

    private void walk(ContentResolver cr, String id, String path, List<Entry> list, boolean top) throws IOException {
        check();
        for (String[] c : children(cr, id)) {
            if (!safe(c[1]) || (top && SKIP.contains(c[1].toLowerCase(Locale.ROOT)))) continue;
            if (c[3] != null) walk(cr, c[0], path + "/" + c[1], list, false);
            else list.add(new Entry(path + "/" + c[1], Long.parseLong(c[2]), c[0], 0));
        }
    }

    /* -------------------------------------------------------- disc image */

    private static final long SECTOR = 2048;
    private static final long[] PARTITIONS = { 0, 0x18300000L, 0xFD90000L, 0x89D80000L, 0x2080000L };

    private void importIso(File root) throws Exception {
        try (ParcelFileDescriptor fd = context.getContentResolver().openFileDescriptor(uri, "r")) {
            if (fd == null) throw new IOException("The disc image could not be opened.");
            try (FileInputStream in = new FileInputStream(fd.getFileDescriptor())) {
                FileChannel ch = in.getChannel();
                List<Entry> list = new ArrayList<>();
                long base = readIso(ch, list);
                copyAll(root, list, ch, base);
            }
        }
    }

    /** Lists the game partition; returns its start. Throws when this is no Xbox disc. */
    static long readIso(FileChannel ch, List<Entry> list) throws IOException {
        byte[] magic = "MICROSOFT*XBOX*MEDIA".getBytes(StandardCharsets.US_ASCII);
        for (long base : PARTITIONS) {
            if (base + 33 * SECTOR > ch.size()) continue;
            ByteBuffer h = read(ch, base + 32 * SECTOR, 28);
            boolean same = true;
            for (int i = 0; i < magic.length; i++) same &= h.get(i) == magic[i];
            if (!same) continue;
            readDir(ch, base, h.getInt(20) & 0xFFFFFFFFL, h.getInt(24), "game_files", list, 0);
            return base;
        }
        throw new IOException("This file is not an Xbox disc image.");
    }

    private static void readDir(FileChannel ch, long base, long sector, int size, String path, List<Entry> list,
                                int depth) throws IOException {
        if (size == 0) return;
        if (depth > 16 || size < 0 || size > 16 << 20) throw new IOException("The disc image is damaged.");
        ByteBuffer d = read(ch, base + sector * SECTOR, size);
        /* The entries are a binary tree of 4-byte offsets; a set stops damaged loops. */
        List<Integer> todo = new ArrayList<>();
        Set<Integer> seen = new HashSet<>();
        todo.add(0);
        while (!todo.isEmpty()) {
            int at = todo.remove(todo.size() - 1);
            if (at + 14 > size || !seen.add(at)) continue;
            int left = d.getShort(at) & 0xFFFF, right = d.getShort(at + 2) & 0xFFFF;
            if (left == 0xFFFF) continue;
            long start = d.getInt(at + 4) & 0xFFFFFFFFL, length = d.getInt(at + 8) & 0xFFFFFFFFL;
            int attributes = d.get(at + 12), n = d.get(at + 13) & 0xFF;
            if (left != 0) todo.add(left * 4);
            if (right != 0 && right != 0xFFFF) todo.add(right * 4);
            if (n == 0 || at + 14 + n > size) continue;
            byte[] raw = new byte[n];
            for (int i = 0; i < n; i++) raw[i] = d.get(at + 14 + i);
            String name = new String(raw, StandardCharsets.ISO_8859_1);
            if (!safe(name) || (depth == 0 && SKIP.contains(name.toLowerCase(Locale.ROOT)))) continue;
            if ((attributes & 0x10) != 0)
                readDir(ch, base, start, (int) length, path + "/" + name, list, depth + 1);
            else list.add(new Entry(path + "/" + name, length, null, start * SECTOR));
        }
    }

    private static ByteBuffer read(FileChannel ch, long at, int size) throws IOException {
        ByteBuffer b = ByteBuffer.allocate(size).order(ByteOrder.LITTLE_ENDIAN);
        while (b.hasRemaining()) {
            int n = ch.read(b, at + b.position());
            if (n <= 0) throw new IOException("The disc image ends too early.");
        }
        b.flip();
        return b;
    }

    /* -------------------------------------------------------------- copy */

    /** One path component: nothing that could leave the app's folder. */
    static boolean safe(String name) {
        return name != null && !name.isEmpty() && !name.equals(".") && !name.equals("..")
                && name.indexOf('/') < 0 && name.indexOf('\\') < 0 && name.indexOf('\0') < 0;
    }

    private void check() throws IOException {
        if (stop) throw new IOException("Stopped. Import again to continue where it left off.");
    }

    private void copyAll(File root, List<Entry> list, FileChannel disc, long base) throws Exception {
        long total = 0, needed = 0, done = 0, said = 0;
        Entry xbe = null;
        for (Entry e : list) {
            total += e.size;
            if (!present(root, e)) needed += e.size;
            if (e.path.equalsIgnoreCase("game_files/default.xbe")) xbe = e;
        }
        if (xbe == null) throw new IOException("default.xbe is missing: these are not the game's files.");
        if (root.getUsableSpace() < needed + (200L << 20))
            throw new IOException("Not enough free space: " + (needed >> 20) + " MB are needed and "
                    + (root.getUsableSpace() >> 20) + " MB are free.");
        new File(root, "import-complete").delete();
        /* The program first: a wrong version is refused before gigabytes are copied. */
        list.remove(xbe);
        list.add(0, xbe);
        byte[] buffer = new byte[1 << 20];
        for (Entry e : list) {
            check();
            File to = new File(root, e.path);
            if (e == xbe || !present(root, e)) {
                File dir = to.getParentFile(), part = new File(root, e.path + ".part");
                if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("Cannot create " + dir);
                try (FileOutputStream out = new FileOutputStream(part)) {
                    if (disc != null) {
                        ByteBuffer b = ByteBuffer.wrap(buffer);
                        for (long at = 0; at < e.size; ) {
                            check();
                            b.clear();
                            b.limit((int) Math.min(buffer.length, e.size - at));
                            int n = disc.read(b, base + e.offset + at);
                            if (n <= 0) throw new IOException("The disc image ends too early.");
                            out.write(buffer, 0, n);
                            at += n;
                            said = tell(done + at, total, e.path, said);
                        }
                    } else {
                        Uri from = DocumentsContract.buildDocumentUriUsingTree(uri, e.id);
                        try (java.io.InputStream in = context.getContentResolver().openInputStream(from)) {
                            if (in == null) throw new IOException("Cannot read " + e.path);
                            long at = 0;
                            for (int n; (n = in.read(buffer)) > 0; ) {
                                check();
                                out.write(buffer, 0, n);
                                at += n;
                                said = tell(done + at, total, e.path, said);
                            }
                        }
                    }
                }
                if (part.length() != e.size && e.size > 0) throw new IOException("Copying " + e.path + " failed.");
                if (e == xbe) checkXbe(part);
                if (!part.renameTo(to)) throw new IOException("Cannot write " + to);
            }
            done += e.size;
            said = tell(done, total, e.path, said);
        }
        new FileOutputStream(new File(root, "import-complete")).close();
    }

    /** Already copied. Saves on the phone are never replaced by an import. */
    private static boolean present(File root, Entry e) {
        File f = new File(root, e.path);
        if (!f.isFile()) return false;
        return f.length() == e.size || e.path.toLowerCase(Locale.ROOT).startsWith("game_files/udata/");
    }

    private long tell(long done, long total, String name, long said) {
        long now = System.currentTimeMillis();
        Listener l = listener;
        if (now - said < 200) return said;
        if (l != null) l.onProgress(done, total, name);
        return now;
    }

    /** Refuses another version of the game, and applies the media patch as the PC version does. */
    static void checkXbe(File file) throws Exception {
        byte[] x;
        try (RandomAccessFile f = new RandomAccessFile(file, "r")) {
            if (f.length() < 0x200 || f.length() > 64 << 20) throw new IOException("default.xbe is damaged.");
            x = new byte[(int) f.length()];
            f.readFully(x);
        }
        ByteBuffer b = ByteBuffer.wrap(x).order(ByteOrder.LITTLE_ENDIAN);
        if (b.getInt(0) != 0x48454258) throw new IOException("default.xbe is not an Xbox program.");
        MessageDigest h = MessageDigest.getInstance("SHA-256");
        int patch = -1;
        try {
            int base = b.getInt(0x104), count = b.getInt(0x11C), table = b.getInt(0x120) - base;
            for (int i = 0; i < count; i++) {
                int at = table + i * 0x38, va = b.getInt(at + 4), raw = b.getInt(at + 12), size = b.getInt(at + 16);
                if (va <= MEDIA_PATCH_VA && MEDIA_PATCH_VA < va + size) {
                    int p = raw + MEDIA_PATCH_VA - va;
                    if (x[p] == 0x7D || (x[p] & 0xFF) == 0xEB) { patch = p; x[p] = 0x7D; }
                }
                h.update(ByteBuffer.allocate(8).order(ByteOrder.LITTLE_ENDIAN).putInt(va).putInt(size).array());
                h.update(x, raw, size);
            }
        } catch (RuntimeException e) {
            throw new IOException("default.xbe is damaged.");
        }
        StringBuilder hex = new StringBuilder();
        for (byte v : h.digest()) hex.append(String.format(Locale.ROOT, "%02x", v & 0xFF));
        if (!hex.toString().equals(CODE_SHA256))
            throw new IOException("This is a different version of the game. The European, USA and Japanese discs work; the Asian one does not.");
        if (patch >= 0)
            try (RandomAccessFile f = new RandomAccessFile(file, "rw")) {
                f.seek(patch);
                f.write(0xEB);
            }
    }
}
