package dev.peanuts;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.util.Base64;
import android.util.Log;

import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.List;

/**
 * The phone's lobby: while Companion on another device is on and no game runs, the launcher's process answers on the bridge's port
 * ({@link PhoneLink#PORT}) so a phone that scans the QR code connects at once. The QR sheet then closes, and the phone shows "waiting for a game".
 * <p>
 * It speaks just enough of the live companion protocol v1 (docs/PROTOCOL.md in the duo-companion repository): the WebSocket handshake on /v1, the same code check as the game's
 * bridge (error "token", then closed), {@code welcome} with {@code game: {state: "none"}} and a 0x0 canvas, ping / pong, bye. When a game starts
 * ({@link #gameStarting}) it says {@code game: {state: "starting"}} and lets go of the port; the phone reconnects on its own and finds the game's bridge
 * (engine/peanuts/peanuts_bridge.c, which retries its bind for a few seconds). Every game start goes through Screens.startGame in this process (Home,
 * a frontend's launch, Who's playing?), so the lobby does not need Home in front: a watcher brings it back every 2 s once no ":game" process runs (and not
 * sooner than 10 s after a start, before the game's process may exist). Proof of concept: a thread a phone, at most four, nothing drawn; when Android ends
 * this process in the background there is no lobby until the app opens again.
 */
public final class PhoneLobby {
    private static final String TAG = "peanuts";
    private static final int MAX = 4;
    private static ServerSocket server;
    private static final List<Socket> clients = new ArrayList<>();
    private static Context app;
    private static Runnable onPaired;   // the QR sheet in Settings: a phone with the code said hello
    private static long startedAt;      // the last game start (elapsedRealtime)
    private static Thread watcher;

    private PhoneLobby() {}

    /** The app shows (MainActivity.onResume), the switch went on, or the watcher looks: listen, when the switch is on and no game runs */
    public static synchronized void resume(Context c) {
        app = c.getApplicationContext();
        if (watcher == null) {
            watcher = new Thread(() -> {
                for (;;) {
                    try { Thread.sleep(2000); } catch (InterruptedException e) { return; }
                    if (android.os.SystemClock.elapsedRealtime() - startedAt > 10000 && !gameRuns()) resume(app);
                }
            }, "pn-lobby-watch");
            watcher.setDaemon(true);
            watcher.start();
        }
        if (!PhoneLink.on(app) || server != null || gameRuns()) return;
        try {
            ServerSocket s = new ServerSocket();
            s.setReuseAddress(true);
            s.bind(new InetSocketAddress(PhoneLink.PORT), 4);
            server = s;
            Thread t = new Thread(() -> accept(s), "pn-lobby");
            t.setDaemon(true);
            t.start();
            Log.i(TAG, "phone lobby: listening on port " + PhoneLink.PORT + " while no game runs");
        } catch (IOException e) {
            Log.i(TAG, "phone lobby: port " + PhoneLink.PORT + " not free (a game still runs?): " + e.getMessage());
        }
    }

    /** The switch went off (Settings): every phone dropped, the port let go */
    public static synchronized void pause() { stop(null); }

    /** A game starts (Screens.startGame): phones are told, so they wait for the game's bridge rather than report a lost console */
    public static synchronized void gameStarting() {
        startedAt = android.os.SystemClock.elapsedRealtime();
        stop("{\"t\":\"game\",\"state\":\"starting\"}");
    }

    /** Whether the game's process (":game") runs: then its bridge has the port, or will */
    private static boolean gameRuns() {
        android.app.ActivityManager am = app == null ? null : app.getSystemService(android.app.ActivityManager.class);
        List<android.app.ActivityManager.RunningAppProcessInfo> ps = am == null ? null : am.getRunningAppProcesses();
        // A game's process left cached after the game ended does not count (Android keeps it around until it needs the memory)
        if (ps != null) for (android.app.ActivityManager.RunningAppProcessInfo p : ps)
            if (p.processName != null && p.processName.endsWith(":game") && p.importance < android.app.ActivityManager.RunningAppProcessInfo.IMPORTANCE_CACHED) return true;
        return false;
    }

    /** New code: phones the old code let in are told (error token) and dropped, as the game's bridge does */
    public static synchronized void newCode() {
        drop(new ArrayList<>(clients), "{\"t\":\"error\",\"code\":\"token\",\"message\":\"the console shows a new code: scan it\"}");
    }

    /** The QR sheet in Settings closes when a phone with the code says hello (null: no sheet) */
    public static synchronized void onPaired(Runnable r) { onPaired = r; }

    private static void stop(String last) {
        drop(new ArrayList<>(clients), last);
        clients.clear();
        if (server != null) {
            try { server.close(); } catch (IOException ignored) {}
            server = null;
            Log.i(TAG, "phone lobby: stopped" + (last != null ? " (a game starts)" : ""));
        }
    }

    /** Tells phones the last word (null: none) and closes them, on a thread of its own: the callers run on the main thread, where Android refuses network writes */
    private static void drop(List<Socket> phones, String last) {
        if (phones.isEmpty()) return;
        Thread t = new Thread(() -> { for (Socket c : phones) { if (last != null) send(c, last); close(c); } }, "pn-lobby-bye");
        t.setDaemon(true);
        t.start();
    }

    private static void accept(ServerSocket s) {
        while (!s.isClosed()) {
            try {
                Socket c = s.accept();
                synchronized (PhoneLobby.class) {
                    if (server != s || clients.size() >= MAX) { c.close(); continue; }
                    clients.add(c);
                }
                Thread t = new Thread(() -> serve(c), "pn-lobby-phone");
                t.setDaemon(true);
                t.start();
            } catch (IOException e) { return; }
        }
    }

    private static void serve(Socket c) {
        String who = c.getInetAddress().getHostAddress();
        try {
            c.setSoTimeout(10000);   // the viewer pings every 500 ms
            c.setTcpNoDelay(true);
            InputStream in = c.getInputStream();
            if (!handshake(c, in)) return;
            boolean hello = false;
            for (;;) {
                int[] op = new int[1];
                byte[] p = frame(in, op);
                if (p == null || op[0] == 8) break;
                if (op[0] == 9) { write(c, 10, p); continue; }
                if (op[0] != 1) continue;
                JSONObject m = new JSONObject(new String(p, StandardCharsets.UTF_8));
                String t = m.optString("t");
                if (t.equals("hello")) {
                    byte[] k = m.optString("k", "").getBytes(StandardCharsets.UTF_8), code = PhoneLink.code(app).getBytes(StandardCharsets.UTF_8);
                    if (!MessageDigest.isEqual(k, code)) {
                        send(c, "{\"t\":\"error\",\"code\":\"token\",\"message\":\"not this console's current code: scan the code it shows\"}");
                        Log.i(TAG, "phone lobby: a phone from " + who + " refused: " + (k.length == 0 ? "no code in its hello" : "an old or wrong code"));
                        break;
                    }
                    hello = true;
                    JSONObject caps = m.optJSONObject("caps");
                    boolean ack = caps != null && caps.optBoolean("ack");
                    send(c, "{\"t\":\"welcome\",\"proto\":1,\"runtime\":0,\"game\":{\"state\":\"none\"},\"package\":{},\"canvas\":{\"w\":0,\"h\":0},"
                            + "\"caps\":{\"encoding\":\"qoi\",\"ack\":" + ack + ",\"max_inflight\":2,\"shown_ms\":1500}}");
                    JSONObject client = m.optJSONObject("client");
                    Log.i(TAG, "phone lobby: " + (client != null ? client.optString("name", "a phone") : "a phone") + " from " + who + " paired; waiting for a game");
                    Runnable r;
                    synchronized (PhoneLobby.class) { r = onPaired; }
                    if (r != null) new Handler(Looper.getMainLooper()).post(r);
                } else if (!hello) {
                    send(c, "{\"t\":\"error\",\"code\":\"no_hello\",\"message\":\"send hello first\"}");
                } else if (t.equals("ping")) {
                    send(c, m.has("id") ? "{\"t\":\"pong\",\"id\":" + m.optLong("id") + "}" : "{\"t\":\"pong\"}");
                } else if (t.equals("bye")) {
                    break;
                }   // view, panel, touch, frame.*: nothing to draw yet
            }
        } catch (IOException | org.json.JSONException | RuntimeException ignored) {
        } finally {
            close(c);
        }
    }

    // ---- WebSocket, as little as the viewer needs (RFC 6455) ----

    private static boolean handshake(Socket c, InputStream in) throws IOException {
        ByteArrayOutputStream head = new ByteArrayOutputStream();
        while (head.size() < 8192) {
            int b = in.read();
            if (b < 0) return false;
            head.write(b);
            byte[] h = head.toByteArray();
            int n = h.length;
            if (n >= 4 && h[n - 4] == '\r' && h[n - 3] == '\n' && h[n - 2] == '\r' && h[n - 1] == '\n') break;
        }
        String req = head.toString("ISO-8859-1"), key = null;
        for (String line : req.split("\r\n")) if (line.toLowerCase(java.util.Locale.ROOT).startsWith("sec-websocket-key:")) key = line.substring(18).trim();
        OutputStream out = c.getOutputStream();
        if (!req.startsWith("GET /v1") || key == null) {
            out.write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n".getBytes(StandardCharsets.ISO_8859_1));
            return false;
        }
        String accept;
        try {
            accept = Base64.encodeToString(MessageDigest.getInstance("SHA-1").digest((key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").getBytes(StandardCharsets.ISO_8859_1)), Base64.NO_WRAP);
        } catch (java.security.NoSuchAlgorithmException e) { return false; }
        out.write(("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + accept + "\r\n\r\n").getBytes(StandardCharsets.ISO_8859_1));
        out.flush();
        return true;
    }

    /** One whole message (fragments put together); null at the end of the stream */
    private static byte[] frame(InputStream in, int[] op) throws IOException {
        ByteArrayOutputStream msg = new ByteArrayOutputStream();
        for (;;) {
            int b0 = in.read(), b1 = in.read();
            if (b0 < 0 || b1 < 0) return null;
            long n = b1 & 127;
            if (n == 126) n = (long) read(in) << 8 | read(in);
            else if (n == 127) { n = 0; for (int i = 0; i < 8; i++) n = n << 8 | read(in); }
            if (n > 1 << 20) return null;
            byte[] mask = new byte[4];
            boolean masked = (b1 & 128) != 0;
            if (masked) for (int i = 0; i < 4; i++) mask[i] = (byte) read(in);
            byte[] p = new byte[(int) n];
            for (int i = 0; i < n; i++) p[i] = (byte) (read(in) ^ (masked ? mask[i & 3] : 0));
            if ((b0 & 15) != 0) op[0] = b0 & 15;
            if ((b0 & 15) >= 8) return p;   // a control frame stands alone
            msg.write(p);
            if ((b0 & 128) != 0) return msg.toByteArray();
        }
    }

    private static int read(InputStream in) throws IOException { int b = in.read(); if (b < 0) throw new IOException("closed"); return b; }

    private static void send(Socket c, String json) {
        try { write(c, 1, json.getBytes(StandardCharsets.UTF_8)); } catch (IOException ignored) {}
    }

    private static void write(Socket c, int op, byte[] p) throws IOException {
        ByteArrayOutputStream f = new ByteArrayOutputStream();
        f.write(0x80 | op);
        if (p.length < 126) f.write(p.length);
        else { f.write(126); f.write(p.length >> 8); f.write(p.length & 255); }
        f.write(p);
        synchronized (c) { OutputStream out = c.getOutputStream(); out.write(f.toByteArray()); out.flush(); }
    }

    private static void close(Socket c) {
        synchronized (PhoneLobby.class) { clients.remove(c); }
        try { c.close(); } catch (IOException ignored) {}
    }
}
