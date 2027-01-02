package com.mvp27.baseball;
import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.graphics.*;
import android.view.View;
import android.view.WindowManager;
import java.io.*;
import java.util.zip.*;

/** The first page: unpacks what came with the app (once for each version), then opens the game. It also opens the game again when that asks for it. */
public class SetupActivity extends Activity {
    private Page page;
    private static boolean busy;
    @Override protected void onCreate(Bundle b) {
        super.onCreate(b); getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        page = new Page(this); setContentView(page);
        page.setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN);
        if (!busy) { busy = true; new Thread(this::work).start(); }
    }
    private void say(String s, float part) { runOnUiThread(() -> { page.words = s; page.part = part; page.invalidate(); }); }
    /** The same clay, cream board and dark red as the menus of the game. */
    private static class Page extends View {
        String words = ""; float part = -1; private final Bitmap clay, logo; private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
        Page(android.content.Context c) { super(c); BitmapFactory.Options o = new BitmapFactory.Options(); o.inScaled = false; clay = BitmapFactory.decodeResource(getResources(), R.drawable.clay, o); logo = BitmapFactory.decodeResource(getResources(), R.drawable.logo, o); }
        private void box(Canvas c, float x, float y, float w, float h, int color) { p.setShader(null); p.setColor(color); c.drawRect(x, y, x + w, y + h, p); }
        @Override protected void onDraw(Canvas c) {
            final float W = getWidth(), H = getHeight(), k = H / 1080f, m = W / 2; p.setColor(0xffffffff); final float z = Math.max(W / clay.getWidth(), H / clay.getHeight()), cw = clay.getWidth() * z, ch = clay.getHeight() * z;
            c.drawBitmap(clay, null, new RectF((W - cw) / 2, (H - ch) / 2, (W + cw) / 2, (H + ch) / 2), p); box(c, 0, 0, W, H, 0x66000000);
            final float lw = 860 * k, lh = lw * logo.getHeight() / logo.getWidth(); p.setColor(0xffffffff); c.drawBitmap(logo, null, new RectF(m - lw / 2, 300 * k, m + lw / 2, 300 * k + lh), p);
            if (words.isEmpty()) return; final String[] l = words.split("\n"); final float w = 1000 * k, h = (part >= 0 ? 190 : 70 + 62 * l.length) * k, x = m - w / 2, y = 620 * k;
            box(c, x - 9 * k, y - 9 * k, w + 18 * k, h + 18 * k, 0xffe9dfc6); box(c, x - 5 * k, y - 5 * k, w + 10 * k, h + 10 * k, 0xff2b2a26); box(c, x, y, w, h, 0xfff1ebdc);
            p.setColor(0xff1d1c1a); p.setTypeface(Typeface.create("sans-serif-condensed", Typeface.BOLD)); p.setTextAlign(Paint.Align.CENTER); p.setTextSize(46 * k); for (int i = 0; i < l.length; i++) c.drawText(l[i], m, y + (76 + 62 * i) * k, p);
            if (part >= 0) { final float bw = w - 120 * k, by = y + 112 * k; box(c, m - bw / 2, by, bw, 34 * k, 0xff2f3b35); box(c, m - bw / 2 + 4 * k, by + 4 * k, (bw - 8 * k) * Math.min(1, part), 26 * k, 0xff8c1d33); }
        }
    }
    private static void wipe(File f) { File[] l = f.listFiles(); if (l != null) for (File k : l) wipe(k); f.delete(); }
    private void work() {
        try {
            int old = getIntent().getIntExtra("pid", 0);
            for (int i = 0; old > 0 && i < 100 && new File("/proc/" + old).exists(); i++) Thread.sleep(100);
            showLog();
            File to = new File(getFilesDir(), "program"), mark = new File(to, "version.txt"); String want = "" + getPackageManager().getPackageInfo(getPackageName(), 0).lastUpdateTime;
            String have = ""; if (mark.exists()) try (BufferedReader r = new BufferedReader(new FileReader(mark))) { have = "" + r.readLine(); }
            if (!want.equals(have)) unpack(to, mark, want);
            Intent i = new Intent(this, MvpActivity.class); String[] a = getIntent().getStringArrayExtra("args"); if (a != null) i.putExtra("args", a);
            runOnUiThread(() -> { startActivity(i); finish(); });
        } catch (Throwable e) { android.util.Log.e("MVP27", "setup", e); say("The game could not be set up.\n" + e.getMessage() + "\nIs there enough free space?", -1); }
        finally { busy = false; }
    }
    /** The last log goes to Downloads, where it can be sent from: apps can't look into each other's folders. */
    private void showLog() {
        try {
            File dir = new File(getExternalFilesDir(null), "logs"); if (new File(dir, "mvp27.log").length() == 0) return;
            android.content.ContentResolver r = getContentResolver(); android.net.Uri all = android.provider.MediaStore.Downloads.EXTERNAL_CONTENT_URI; String name = "MVP27-log.txt";
            r.delete(all, "_display_name=? AND owner_package_name=?", new String[] {name, getPackageName()});
            android.content.ContentValues v = new android.content.ContentValues(); v.put("_display_name", name); v.put("mime_type", "text/plain"); v.put("relative_path", "Download");
            android.net.Uri u = r.insert(all, v); if (u == null) return;
            try (OutputStream o = r.openOutputStream(u)) { byte[] b = new byte[1 << 16];
                for (int k = 3; k >= 0; k--) { File f = new File(dir, k == 0 ? "mvp27.log" : "mvp27-" + k + ".log"); if (f.length() == 0) continue;
                    o.write(("\n======== " + (k == 0 ? "the last start" : k + " before the last") + ", ended " + new java.text.SimpleDateFormat("yyyy-MM-dd HH:mm", java.util.Locale.US).format(new java.util.Date(f.lastModified())) + "\n").getBytes("UTF-8"));
                    try (InputStream in = new FileInputStream(f)) { for (int n; (n = in.read(b)) > 0; ) o.write(b, 0, n); } } }
        } catch (Exception e) { android.util.Log.w("MVP27", "log", e); }
    }
    private void unpack(File to, File mark, String version) throws IOException {
        wipe(to); if (!to.mkdirs()) throw new IOException("No folder for the game"); String root = to.getCanonicalPath() + File.separator; byte[] b = new byte[1 << 18]; long shown = 0; final long[] read = {0}; long all = 0; say("Setting up. This happens only once.", 0);
        try (android.content.res.AssetFileDescriptor d = getAssets().openFd("program.zip")) { all = d.getLength(); }
        try (ZipInputStream z = new ZipInputStream(new BufferedInputStream(new FilterInputStream(getAssets().open("program.zip", android.content.res.AssetManager.ACCESS_STREAMING)) { @Override public int read(byte[] q, int o, int n) throws IOException { n = super.read(q, o, n); if (n > 0) read[0] += n; return n; } }, 1 << 18))) {
            for (ZipEntry e; (e = z.getNextEntry()) != null; ) {
                File f = new File(to, e.getName()); if (!f.getCanonicalPath().startsWith(root)) throw new IOException("Bad name: " + e.getName());
                if (e.isDirectory()) { f.mkdirs(); continue; } f.getParentFile().mkdirs();
                try (OutputStream o = new FileOutputStream(f)) { for (int n; (n = z.read(b)) > 0; ) { o.write(b, 0, n); if (read[0] - shown > 4 << 20) { shown = read[0]; say("Setting up. This happens only once.", (float)read[0] / Math.max(1, all)); } } }
            }
        }
        try (Writer w = new FileWriter(mark)) { w.write(version + "\n"); }
    }
}
