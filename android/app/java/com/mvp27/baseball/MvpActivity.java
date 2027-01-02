package com.mvp27.baseball;
import android.app.Activity;
import android.content.ClipData;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.provider.OpenableColumns;
import java.io.*;
import java.util.*;
import org.libsdl.app.SDLActivity;

public class MvpActivity extends SDLActivity {
    private static final int DISC = 2701, MOD = 2702, MUSIC = 2703;
    private static native void nativePicked(String[] files);
    private static native void nativeProgress(int percent);
    @Override protected String[] getLibraries() { return new String[] {"SDL2", "main"}; }
    @Override protected String[] getArguments() { String[] a = getIntent().getStringArrayExtra("args"); return a == null ? new String[0] : a; }

    /** From the game's thread. The answer goes to nativePicked. */
    public void pickFiles(boolean music, boolean mod) {
        runOnUiThread(() -> {
            try {
                Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT); i.addCategory(Intent.CATEGORY_OPENABLE); i.setType(music ? "audio/*" : "*/*"); i.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, music);
                startActivityForResult(i, music ? MUSIC : mod ? MOD : DISC);
            } catch (Exception e) { nativePicked(new String[0]); }
        });
    }
    @Override protected void onActivityResult(int code, int result, Intent data) {
        if (code != DISC && code != MOD && code != MUSIC) { super.onActivityResult(code, result, data); return; }
        List<Uri> u = new ArrayList<>();
        if (result == Activity.RESULT_OK && data != null) { ClipData c = data.getClipData(); if (c != null) for (int i = 0; i < c.getItemCount(); i++) u.add(c.getItemAt(i).getUri()); else if (data.getData() != null) u.add(data.getData()); }
        new Thread(() -> { List<String> out = new ArrayList<>(); for (Uri x : u) { String p = copy(x, code); if (p != null) out.add(p); } nativePicked(out.toArray(new String[0])); }).start();
    }
    private String copy(Uri u, int code) {
        String name = "file"; long size = 0;
        try (Cursor c = getContentResolver().query(u, null, null, null, null)) { if (c != null && c.moveToFirst()) { int n = c.getColumnIndex(OpenableColumns.DISPLAY_NAME), s = c.getColumnIndex(OpenableColumns.SIZE); if (n >= 0 && c.getString(n) != null) name = c.getString(n); if (s >= 0) size = c.getLong(s); } } catch (Exception e) { }
        name = name.replaceAll("[\\\\/:*?\"<>|]", "_"); if (name.startsWith(".")) name = "_" + name;
        File dir = new File(getExternalFilesDir(null), code == MUSIC ? "import" : "disc"); dir.mkdirs(); File to = new File(dir, name), part = new File(dir, name + ".part");
        if (code != MUSIC && size > 0 && to.length() == size) return to.getPath();                       // it is there already
        if (size > 0 && dir.getUsableSpace() < size + (64L << 20)) return null;
        try (InputStream in = getContentResolver().openInputStream(u); OutputStream o = new FileOutputStream(part)) {
            byte[] b = new byte[1 << 20]; long done = 0; for (int n; (n = in.read(b)) > 0; ) { o.write(b, 0, n); done += n; if (size > 0) nativeProgress((int)(done * 100 / size)); }
        } catch (Exception e) { android.util.Log.e("MVP27", "copy", e); part.delete(); nativeProgress(-1); return null; }
        nativeProgress(-1); return part.renameTo(to) ? to.getPath() : null;
    }
    /** From the game's thread, just before it ends. */
    public void startAgain(String[] args) {
        Intent i = new Intent(this, SetupActivity.class); i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK); i.putExtra("args", args); i.putExtra("pid", android.os.Process.myPid()); startActivity(i);
    }
}
