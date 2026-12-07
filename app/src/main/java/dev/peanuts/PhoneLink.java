package dev.peanuts;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.graphics.drawable.BitmapDrawable;
import android.os.Handler;
import android.os.Looper;
import android.util.Base64;
import android.view.Gravity;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

import io.nayuki.qrcodegen.QrCode;

import java.security.SecureRandom;
import java.util.List;

/**
 * Companion on another device (Settings › Screens): a phone viewer (the companion viewer app) shows the game's companion page, streamed by the host's phone
 * bridge (engine/peanuts/peanuts_bridge.c, the live companion protocol v1; its text is docs/PROTOCOL.md in the totk-map repository, "Connecting").
 * <p>
 * Scan once, no pairing list: one code for the whole console, made the first time the switch goes on and kept (turning the switch off and on again shows the
 * same code). The QR code carries {@code pncompanion://<this device's address>:<port>/v1?k=<code>}; the phone sends the code in its hello and the bridge
 * refuses any other. A phone that scanned it is the second screen for every game until New code makes another; the old phone is then refused (error
 * "token") and asks for a new scan. With the switch on every game listens on {@link #PORT} and loads its companion for the phone, even with the title's
 * Second screen Off (which then only keeps the page off this device's own screens).
 * <p>
 * The game runs in the ":game" process: the switch and the code are in a file of their own read with MODE_MULTI_PROCESS, so a game started after a change
 * sees it; New code in a running game also tells its bridge at once (Bridge.phoneToken).
 */
public final class PhoneLink {
    public static final int PORT = 8765;   // PN_BRIDGE_DEFAULT_PORT
    private static final String KEY_ON = "on", KEY_CODE = "code";

    private PhoneLink() {}

    private static SharedPreferences prefs(Context c) { return c.getSharedPreferences("peanuts_phone", Context.MODE_MULTI_PROCESS); }

    public static boolean on(Context c) { return prefs(c).getBoolean(KEY_ON, false); }
    public static void on(Context c, boolean on) { prefs(c).edit().putBoolean(KEY_ON, on).apply(); if (on) code(c); }

    /** The console's code: 128 random bits as base64url without padding (22 characters), made the first time it is asked for */
    public static synchronized String code(Context c) {
        String k = prefs(c).getString(KEY_CODE, null);
        return k != null && k.matches("[A-Za-z0-9_-]{22,64}") ? k : newCode(c);
    }

    /** New code: the phone that scanned the old one is refused from now on */
    public static synchronized String newCode(Context c) {
        byte[] b = new byte[16];
        new SecureRandom().nextBytes(b);
        String k = Base64.encodeToString(b, Base64.URL_SAFE | Base64.NO_PADDING | Base64.NO_WRAP);
        prefs(c).edit().putString(KEY_CODE, k).commit();   // committed now: the game's process reads the file at its next start
        return k;
    }

    /** The game's launch environment (Companion.env): the bridge's port and the code, while the switch is on */
    public static boolean env(Context c, List<String> env) {
        if (!on(c)) return false;
        env.add("PN_BRIDGE_PORT=" + PORT);
        env.add("PN_BRIDGE_TOKEN=" + code(c));
        return true;
    }

    /** This device's address on the local network (IPv4, Wi-Fi first: wlan, then a hotspot's interface); null when it has none */
    public static String address() {
        String ip = null;
        try {
            for (java.net.NetworkInterface ni : java.util.Collections.list(java.net.NetworkInterface.getNetworkInterfaces())) {
                if (!ni.isUp() || ni.isLoopback()) continue;
                for (java.net.InetAddress a : java.util.Collections.list(ni.getInetAddresses()))
                    if (a instanceof java.net.Inet4Address && a.isSiteLocalAddress() && (ip == null || ni.getName().startsWith("wlan"))) ip = a.getHostAddress();
            }
        } catch (java.net.SocketException | RuntimeException ignored) {}
        return ip;
    }

    /** What the QR code says; null without an address */
    static String url(Context c) {
        String ip = address();
        return ip == null ? null : "pncompanion://" + ip + ":" + PORT + "/v1?k=" + code(c);
    }

    /**
     * The QR code sheet: the code to scan, the address in words (the viewer's Advanced screen takes it typed), New code and Done. In a game (inGame) it closes
     * by itself once a phone shows the page; outside a game, once a phone with the code says hello to the launcher's lobby (PhoneLobby). changed runs after New
     * code (a settings row says so again).
     */
    public static void show(Activity a, boolean inGame, Runnable changed) {
        String url = url(a);
        LinearLayout box = new LinearLayout(a);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setGravity(Gravity.CENTER_HORIZONTAL);
        int pad = Math.round(20 * a.getResources().getDisplayMetrics().density);
        box.setPadding(pad, pad / 2, pad, 0);
        TextView text = new TextView(a);
        if (url != null) {
            ImageView qr = new ImageView(a);
            int side = Math.round(Math.min(260 * a.getResources().getDisplayMetrics().density, 0.6f * Math.min(a.getResources().getDisplayMetrics().widthPixels, a.getResources().getDisplayMetrics().heightPixels)));
            BitmapDrawable d = new BitmapDrawable(a.getResources(), bitmap(url));
            d.setFilterBitmap(false);   // sharp modules at any size
            qr.setImageDrawable(d);
            qr.setScaleType(ImageView.ScaleType.FIT_CENTER);
            box.addView(qr, new LinearLayout.LayoutParams(side, side));
            text.setText("Scan this with the companion viewer on your phone. It stays the companion screen for every game, until you show a new code.\n\n"
                    + "Typed in: " + address() + ":" + PORT + ", code " + code(a) + "\n\nThe phone must be on the same network as this device.");
        } else {
            text.setText("This device has no address on a network yet. Connect it to Wi-Fi (or to the phone's hotspot), then show the code again.");
        }
        text.setPadding(0, pad / 2, 0, 0);
        box.addView(text);
        AlertDialog dlg = new AlertDialog.Builder(a).setTitle("Companion on another device").setView(box)
                .setPositiveButton("Done", null)
                .setNeutralButton("New code", (x, w) -> new AlertDialog.Builder(a).setTitle("New code")
                        .setMessage("The phone that scanned the code shown now stops working until it scans the new one.")
                        .setPositiveButton("New code", (y, v) -> {
                            String k = newCode(a);
                            if (inGame) { try { Bridge.phoneToken(k); } catch (UnsatisfiedLinkError ignored) {} }
                            else PhoneLobby.newCode();
                            if (changed != null) changed.run();
                            show(a, inGame, changed);
                        }).setNegativeButton("Cancel", null).show())
                .create();
        if (!inGame) {   // the launcher's lobby answers the phone: the sheet closes once one with the code says hello
            PhoneLobby.resume(a);
            PhoneLobby.onPaired(() -> {
                if (!dlg.isShowing()) return;
                dlg.dismiss();
                Toast.makeText(a, "Paired: the phone shows the companion when a game starts", Toast.LENGTH_LONG).show();
            });
            dlg.setOnDismissListener(x -> PhoneLobby.onPaired(null));
        }
        if (inGame) {   // closes by itself once a phone shows the page
            Handler h = new Handler(Looper.getMainLooper());
            int before = showing();
            Runnable look = new Runnable() {
                @Override public void run() {
                    if (!dlg.isShowing()) return;
                    if (showing() > before) { dlg.dismiss(); Toast.makeText(a, "The phone shows the companion", Toast.LENGTH_SHORT).show(); return; }
                    h.postDelayed(this, 500);
                }
            };
            dlg.setOnShowListener(x -> h.postDelayed(look, 500));
        }
        dlg.show();
    }

    private static int showing() {
        try { return (Bridge.phoneBridge() >> 8) & 0xff; } catch (UnsatisfiedLinkError e) { return 0; }
    }

    /** The QR code as a bitmap, one pixel a module, with the standard 4-module quiet zone; medium error correction */
    static Bitmap bitmap(String text) {
        QrCode q = QrCode.encodeText(text, QrCode.Ecc.MEDIUM);
        int border = 4, n = q.size + 2 * border;
        int[] px = new int[n * n];
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++)
                px[y * n + x] = q.getModule(x - border, y - border) ? Color.BLACK : Color.WHITE;
        return Bitmap.createBitmap(px, n, n, Bitmap.Config.ARGB_8888);
    }
}
