package us.thumpermusic.luma;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Base64;
import android.util.Log;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;
import android.webkit.JavascriptInterface;
import android.webkit.ValueCallback;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Shows the screens in web/, passes the handheld's buttons on, keeps the songs, and runs the sound. */
public class MainActivity extends Activity {
    static final String HOST = "luma.app.local";
    static final int REQ_FILE = 1;
    WebView web;
    ValueCallback<Uri[]> fileCb;
    final ExecutorService worker = Executors.newSingleThreadExecutor();
    static volatile boolean ready = false;
    volatile boolean direct = false, showing = false;
    final int[][] load = new int[8][2];
    boolean select = false;
    final Handler hands = new Handler(Looper.getMainLooper());
    final Pad pad = new Pad(new Pad.Out() {
        public void button(int c, boolean down, boolean repeat) { MainActivity.this.button(c, down, repeat); if (down && !repeat && c >= Pad.UP && c <= Pad.RIGHT) again(c, 420); }
        public void raw(String id) { js("window.__raw&&__raw('" + id + "')"); }
    });
    final boolean[] held = new boolean[8];

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        getWindow().setStatusBarColor(Color.parseColor("#111315"));
        getWindow().setNavigationBarColor(Color.parseColor("#111315"));
        web = new WebView(this);
        web.setBackgroundColor(Color.parseColor("#111315"));
        WebSettings s = web.getSettings();
        s.setJavaScriptEnabled(true);
        s.setAllowFileAccess(false);
        s.setAllowContentAccess(true);
        s.setTextZoom(100);
        web.setOverScrollMode(View.OVER_SCROLL_NEVER);
        web.setHapticFeedbackEnabled(false);
        web.addJavascriptInterface(new Bridge(), "LumaNative");
        web.setWebViewClient(new WebViewClient() {
            @Override public WebResourceResponse shouldInterceptRequest(WebView v, WebResourceRequest r) {
                String path = r.getUrl().getPath();
                if (!HOST.equals(r.getUrl().getHost()) || path == null) return null;
                try {
                    String mime = path.endsWith(".html") ? "text/html" : path.endsWith(".js") ? "text/javascript" : path.endsWith(".css") ? "text/css" : path.endsWith(".woff2") ? "font/woff2" : "application/octet-stream";
                    return new WebResourceResponse(mime, "utf-8", getAssets().open(path.substring(1)));
                } catch (IOException e) { return null; }
            }
            @Override public boolean shouldOverrideUrlLoading(WebView v, WebResourceRequest r) { return !HOST.equals(r.getUrl().getHost()); }
        });
        web.setWebChromeClient(new WebChromeClient() {
            @Override public boolean onShowFileChooser(WebView v, ValueCallback<Uri[]> cb, FileChooserParams p) {
                if (fileCb != null) fileCb.onReceiveValue(null);
                fileCb = cb;
                Intent i = new Intent(Intent.ACTION_GET_CONTENT);
                i.addCategory(Intent.CATEGORY_OPENABLE);
                i.setType("audio/*");
                try { startActivityForResult(Intent.createChooser(i, "Choose a sample"), REQ_FILE); }
                catch (Exception e) { fileCb = null; return false; }
                return true;
            }
        });
        setContentView(web);
        try { pad.teach(new String(bytes(file("buttons")), "UTF-8")); } catch (IOException e) { /* nothing taught yet */ }
        worker.execute(new Runnable() { public void run() {
            if (!ready) { Engine.prepare(); ready = true; }
            if (showing) Engine.resume();
        }});
        web.loadUrl("https://" + HOST + "/index.html");
    }

    @Override protected void onResume() {
        super.onResume();
        showing = true;
        web.onResume();
        worker.execute(new Runnable() { public void run() { if (ready && showing) Engine.resume(); }});
    }
    @Override protected void onPause() {
        pad.clear();
        js("window.__pause&&__pause()");
        for (int i = 0; i < 8; i++) if (held[i]) { held[i] = false; if (ready) Engine.key(i, 0); }
        select = false;
        js("window.__key&&__key(109,false,false)");
        showing = false;
        worker.execute(new Runnable() { public void run() { if (ready && !showing) Engine.pause(); }});
        super.onPause();
    }
    @Override protected void onDestroy() { worker.shutdown(); super.onDestroy(); }
    @Override public void onWindowFocusChanged(boolean on) {
        super.onWindowFocusChanged(on);
        if (on) getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
            | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
    }

    void js(final String code) { runOnUiThread(new Runnable() { public void run() { web.evaluateJavascript(code, null); }}); }

    // ---- buttons ----
    static int noteOf(int c) {
        switch (c) {
            case KeyEvent.KEYCODE_DPAD_LEFT: return 0;
            case KeyEvent.KEYCODE_DPAD_DOWN: return 1;
            case KeyEvent.KEYCODE_DPAD_UP: return 2;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return 3;
            case KeyEvent.KEYCODE_BUTTON_Y: return 4;
            case KeyEvent.KEYCODE_BUTTON_B: return 5;
            case KeyEvent.KEYCODE_BUTTON_X: return 6;
            case KeyEvent.KEYCODE_BUTTON_A: return 7;
            default: return -1;
        }
    }
    /** Notes go straight to the sound engine, so they don't wait for the screen; the screen hears about them as well. */
    void button(int c, boolean down, boolean repeat) {
        if (c == KeyEvent.KEYCODE_BUTTON_SELECT) select = down;
        int n = noteOf(c);
        if (n >= 0 && ready) {
            if (down && !repeat && direct && !select) { held[n] = true; Engine.key(n, 1); }
            else if (!down && held[n]) { held[n] = false; Engine.key(n, 0); }
        }
        js("window.__key&&__key(" + c + "," + down + "," + repeat + ")");
    }
    /** A hat or stick held down doesn't repeat the way a key does, so this does it. */
    void again(final int c, int wait) {
        hands.postDelayed(new Runnable() { public void run() { if (pad.needsRepeat(c)) { button(c, true, true); again(c, 90); } }}, wait);
    }
    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        int c = e.getKeyCode(), s = e.getSource();
        boolean controls = KeyEvent.isGamepadButton(c) || (c >= KeyEvent.KEYCODE_DPAD_UP && c <= KeyEvent.KEYCODE_DPAD_RIGHT) || (c >= KeyEvent.KEYCODE_DPAD_UP_LEFT && c <= KeyEvent.KEYCODE_DPAD_DOWN_RIGHT)
            || (c >= KeyEvent.KEYCODE_SYSTEM_NAVIGATION_UP && c <= KeyEvent.KEYCODE_SYSTEM_NAVIGATION_RIGHT) || c == KeyEvent.KEYCODE_BACK;
        boolean system = c == KeyEvent.KEYCODE_VOLUME_UP || c == KeyEvent.KEYCODE_VOLUME_DOWN || c == KeyEvent.KEYCODE_VOLUME_MUTE || c == KeyEvent.KEYCODE_POWER || c == KeyEvent.KEYCODE_HOME;
        boolean fromPad = (s & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD || (s & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK || (s & InputDevice.SOURCE_DPAD) == InputDevice.SOURCE_DPAD;
        if (system || !(controls || fromPad || pad.learning)) return super.dispatchKeyEvent(e);
        if (e.getAction() == KeyEvent.ACTION_DOWN) pad.key(c, true, e.getRepeatCount() > 0);
        else if (e.getAction() == KeyEvent.ACTION_UP) pad.key(c, false, false);
        return true;
    }
    @Override public boolean dispatchGenericMotionEvent(MotionEvent e) {
        int s = e.getSource();
        if ((s & InputDevice.SOURCE_CLASS_JOYSTICK) == 0 && (s & InputDevice.SOURCE_DPAD) != InputDevice.SOURCE_DPAD && (s & InputDevice.SOURCE_GAMEPAD) != InputDevice.SOURCE_GAMEPAD) return super.dispatchGenericMotionEvent(e);
        if (e.getActionMasked() != MotionEvent.ACTION_MOVE) return true;
        for (int h = 0; h < e.getHistorySize(); h++) for (int a : Pad.AXES) pad.axis(a, e.getHistoricalAxisValue(a, h));   // quick taps arrive bundled together
        InputDevice d = e.getDevice();
        for (int a : Pad.AXES) pad.axis(a, e.getAxisValue(a));
        if (d != null) for (InputDevice.MotionRange m : d.getMotionRanges()) { int a = m.getAxis(); boolean known = false; for (int k : Pad.AXES) known |= k == a; if (!known) pad.axis(a, e.getAxisValue(a)); }
        return true;
    }

    @Override protected void onActivityResult(int code, int result, Intent data) {
        if (code != REQ_FILE || fileCb == null) return;
        fileCb.onReceiveValue(result == RESULT_OK && data != null && data.getData() != null ? new Uri[]{data.getData()} : null);
        fileCb = null;
    }

    // ---- what the screens can ask for ----
    File file(String key) { return new File(getFilesDir(), key.replaceAll("[^A-Za-z0-9_]", "")); }
    static byte[] bytes(File f) throws IOException {
        InputStream in = new FileInputStream(f);
        try { ByteArrayOutputStream o = new ByteArrayOutputStream(); byte[] b = new byte[65536]; int n; while ((n = in.read(b)) > 0) o.write(b, 0, n); return o.toByteArray(); } finally { in.close(); }
    }
    /** Written beside the old file and swapped in, so a flat battery can't leave half a song. */
    static boolean put(File f, byte[] d) {
        File t = new File(f.getPath() + ".new");
        try { FileOutputStream o = new FileOutputStream(t); try { o.write(d); o.getFD().sync(); } finally { o.close(); } return t.renameTo(f); } catch (IOException e) { Log.w("Luma", e); return false; }
    }
    void loadClip(final String key, final int lane, final int kind) {
        final int turn; synchronized (load) { turn = ++load[lane & 7][kind & 1]; }
        worker.execute(new Runnable() { public void run() {
            boolean ok = false;
            try {
                String[] m = new String(bytes(file(key + "_i")), "UTF-8").split("\n", 2); byte[] d = bytes(file(key + "_p"));
                synchronized (load) { if (load[lane & 7][kind & 1] != turn) return; }
                Engine.load(lane, kind, m[1], d, Integer.parseInt(m[0])); ok = true;
            } catch (Exception e) { Log.w("Luma", e); }
            js("window.__loaded&&__loaded(" + lane + "," + kind + "," + ok + ")");
        }});
    }

    class Bridge {
        String key, name; int rate; ByteArrayOutputStream pcm;
        @JavascriptInterface public boolean ready() { return ready; }
        @JavascriptInterface public void cmd(String t) { Engine.cmd(t); }
        @JavascriptInterface public String status() { return Engine.status(); }
        @JavascriptInterface public String scope() { return Engine.scope(); }
        @JavascriptInterface public String recipes(int p) { return Engine.recipes(p); }
        @JavascriptInterface public String recipe(int l, int p, int r) { return Engine.recipe(l, p, r); }
        @JavascriptInterface public String clip(int l, int k) { return Engine.clip(l, k); }
        @JavascriptInterface public void cut(int l, int n) { Engine.cut(l, n); }
        @JavascriptInterface public void resetClip(int l, int k) { synchronized (load) { load[l & 7][k & 1]++; } Engine.resetClip(l, k); }
        @JavascriptInterface public void key(int b, int d) { Engine.key(b, d); }
        @JavascriptInterface public void keymap(int s, float v) { Engine.keymap(s, v); }
        @JavascriptInterface public void direct(boolean on) { direct = on; }
        @JavascriptInterface public void learn(final boolean on) { runOnUiThread(new Runnable() { public void run() { pad.learn(on); }}); }
        @JavascriptInterface public void teach(final String map) { write("buttons", map); runOnUiThread(new Runnable() { public void run() { pad.teach(map); }}); }
        @JavascriptInterface public void leave() { runOnUiThread(new Runnable() { public void run() { moveTaskToBack(true); }}); }
        @JavascriptInterface public void log(String t) { Log.w("Luma", t); }
        @JavascriptInterface public String read(String k) { File f = file(k); if (!f.exists()) return ""; try { return new String(bytes(f), "UTF-8"); } catch (IOException e) { return ""; } }
        @JavascriptInterface public void write(String k, String t) { try { put(file(k), t.getBytes("UTF-8")); } catch (IOException e) { Log.w("Luma", e); } }
        @JavascriptInterface public boolean restore(String k, int lane, int kind) { if (!file(k + "_p").exists() || !file(k + "_i").exists()) return false; loadClip(k, lane, kind); return true; }
        @JavascriptInterface public void sampleBegin(String k, String n, int r) { key = k; name = n; rate = r; pcm = new ByteArrayOutputStream(); }
        @JavascriptInterface public void sampleChunk(String b64) { if (pcm != null) { byte[] d = Base64.decode(b64, Base64.DEFAULT); pcm.write(d, 0, d.length); } }
        @JavascriptInterface public boolean sampleEnd(int lane, int kind) {
            if (pcm == null) return false;
            byte[] d = pcm.toByteArray(); pcm = null;
            try { boolean ok = put(file(key + "_p"), d) && put(file(key + "_i"), (rate + "\n" + name).getBytes("UTF-8")); if (ok) loadClip(key, lane, kind); return ok; } catch (IOException e) { return false; }
        }
    }
}
