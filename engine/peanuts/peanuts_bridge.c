// Peanuts Native, host side: the companion page streamed to a phone (peanuts_bridge.h says what and how). Built into libnxhost beside peanuts.c.
#define _GNU_SOURCE
#include "peanuts_bridge.h"
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <android/log.h>
#define BLOG(...) __android_log_print(ANDROID_LOG_INFO, "peanuts", __VA_ARGS__)
#else
#define BLOG(...) (fprintf(stderr, "peanuts: " __VA_ARGS__), fputc('\n', stderr))
#endif

#define IN_MAX (64 * 1024)      // a message from a viewer larger than this closes it (touch messages are a few hundred bytes)
#define TEXT_OUT_MAX (1 << 20)  // text queued for a viewer that does not read: past this it is closed
#define RING 64                 // messages for every viewer (haptics, game state, clear): a viewer this far behind misses the oldest
#define RING_LEN 320
#define FRAME_HDR 20

static int64_t br_now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000; }
static int64_t br_now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec; }

// ---- QOI (qoiformat.org, the format as specified there): lossless, one pass, no tables beyond 64 colours ----
unsigned pn_bridge_qoi(const uint32_t *argb, unsigned stride, unsigned bw, unsigned bh, uint8_t *out, unsigned cap) {
    if ((uint64_t)bw * bh * 5 + 22 > cap) return 0;
    uint8_t *o = out;
    memcpy(o, "qoif", 4); o += 4;
    for (int s = 24; s >= 0; s -= 8) *o++ = (uint8_t)(bw >> s);
    for (int s = 24; s >= 0; s -= 8) *o++ = (uint8_t)(bh >> s);
    *o++ = 4; *o++ = 0;   // RGBA, sRGB with linear alpha
    uint32_t index[64]; memset(index, 0, sizeof index);   // RGBA packed as r | g << 8 | b << 16 | a << 24
    uint32_t prev = 0xff000000u; unsigned run = 0;
    for (unsigned y = 0; y < bh; y++) {
        const uint32_t *row = argb + (size_t)y * stride;
        for (unsigned x = 0; x < bw; x++) {
            uint32_t p = row[x];
            uint8_t a = (uint8_t)(p >> 24), r = (uint8_t)(p >> 16), g = (uint8_t)(p >> 8), b = (uint8_t)p;
            uint32_t px = r | (uint32_t)g << 8 | (uint32_t)b << 16 | (uint32_t)a << 24;
            int last = y == bh - 1 && x == bw - 1;
            if (px == prev) {
                if (++run == 62 || last) { *o++ = (uint8_t)(0xc0 | (run - 1)); run = 0; }
                continue;
            }
            if (run) { *o++ = (uint8_t)(0xc0 | (run - 1)); run = 0; }
            unsigned h = (r * 3u + g * 5u + b * 7u + a * 11u) & 63u;
            if (index[h] == px) { *o++ = (uint8_t)h; prev = px; continue; }
            index[h] = px;
            uint8_t pa = (uint8_t)(prev >> 24);
            if (a == pa) {
                int8_t vr = (int8_t)(r - (uint8_t)prev), vg = (int8_t)(g - (uint8_t)(prev >> 8)), vb = (int8_t)(b - (uint8_t)(prev >> 16));
                int vgr = vr - vg, vgb = vb - vg;
                if (vr > -3 && vr < 2 && vg > -3 && vg < 2 && vb > -3 && vb < 2) *o++ = (uint8_t)(0x40 | (vr + 2) << 4 | (vg + 2) << 2 | (vb + 2));
                else if (vgr > -9 && vgr < 8 && vg > -33 && vg < 32 && vgb > -9 && vgb < 8) { *o++ = (uint8_t)(0x80 | (vg + 32)); *o++ = (uint8_t)((vgr + 8) << 4 | (vgb + 8)); }
                else { *o++ = 0xfe; *o++ = r; *o++ = g; *o++ = b; }
            } else { *o++ = 0xff; *o++ = r; *o++ = g; *o++ = b; *o++ = a; }
            prev = px;
        }
    }
    static const uint8_t end[8] = {0, 0, 0, 0, 0, 0, 0, 1};
    memcpy(o, end, 8); o += 8;
    return (unsigned)(o - out);
}

// ---- SHA-1 and br_base64, for the WebSocket handshake's accept key only ----
static void br_sha1(const uint8_t *msg, size_t len, uint8_t out[20]) {
    uint32_t h[5] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
    size_t total = ((len + 8) / 64 + 1) * 64;
    uint8_t blk[64];
    for (size_t off = 0; off < total; off += 64) {
        for (int i = 0; i < 64; i++) {
            size_t k = off + i;
            blk[i] = k < len ? msg[k] : k == len ? 0x80 : 0;
        }
        if (off + 64 == total) for (int i = 0; i < 8; i++) blk[56 + i] = (uint8_t)(((uint64_t)len * 8) >> (56 - 8 * i));
        uint32_t w[80];
        for (int i = 0; i < 16; i++) w[i] = (uint32_t)blk[4 * i] << 24 | (uint32_t)blk[4 * i + 1] << 16 | (uint32_t)blk[4 * i + 2] << 8 | blk[4 * i + 3];
        for (int i = 16; i < 80; i++) { uint32_t t = w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16]; w[i] = t << 1 | t >> 31; }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            uint32_t f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5a827999; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ed9eba1; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8f1bbcdc; }
            else { f = b ^ c ^ d; k = 0xca62c1d6; }
            uint32_t t = (a << 5 | a >> 27) + f + e + k + w[i];
            e = d; d = c; c = b << 30 | b >> 2; b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    for (int i = 0; i < 20; i++) out[i] = (uint8_t)(h[i / 4] >> (24 - 8 * (i % 4)));
}
static void br_base64(const uint8_t *in, size_t n, char *out) {
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t i = 0; char *o = out;
    for (; i + 2 < n; i += 3) { uint32_t v = (uint32_t)in[i] << 16 | (uint32_t)in[i + 1] << 8 | in[i + 2]; *o++ = t[v >> 18]; *o++ = t[(v >> 12) & 63]; *o++ = t[(v >> 6) & 63]; *o++ = t[v & 63]; }
    if (i < n) {
        uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0);
        *o++ = t[v >> 18]; *o++ = t[(v >> 12) & 63]; *o++ = i + 1 < n ? t[(v >> 6) & 63] : '='; *o++ = '=';
    }
    *o = 0;
}

// ---- a few keys out of a viewer's JSON message (the messages are small and flat but for "fingers" and "caps"; nothing else is read) ----
static const char *br_jval(const char *s, const char *end, const char *key) {   // the value after "key":, or NULL
    size_t kl = strlen(key);
    for (const char *p = s; p && p < end; p++) {
        p = memchr(p, '"', (size_t)(end - p)); if (!p) return NULL;
        if ((size_t)(end - p) > kl + 1 && !memcmp(p + 1, key, kl) && p[kl + 1] == '"') {
            const char *q = p + kl + 2;
            while (q < end && (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')) q++;
            if (q < end && *q == ':') { q++; while (q < end && (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')) q++; return q; }
        }
    }
    return NULL;
}
static int br_jstr(const char *s, const char *end, const char *key, char *out, size_t n) {
    const char *v = br_jval(s, end, key); if (!v || *v != '"') return 0;
    size_t i = 0; v++;
    while (v < end && *v != '"' && i + 1 < n) out[i++] = *v++;
    out[i] = 0; return 1;
}
static int br_jnum(const char *s, const char *end, const char *key, double *out) {
    const char *v = br_jval(s, end, key); if (!v) return 0;
    if (!strncmp(v, "true", 4)) { *out = 1; return 1; }
    if (!strncmp(v, "false", 5)) { *out = 0; return 1; }
    char buf[40]; size_t i = 0;
    while (v < end && i + 1 < sizeof buf && strchr("+-0123456789.eE", *v)) buf[i++] = *v++;
    buf[i] = 0; if (!i) return 0;
    *out = strtod(buf, NULL); return 1;
}

// ---- state ----
typedef struct BrClient {
    int fd, ws, closing;   // ws: the br_handshake is done; closing: br_drop once the output is out
    uint8_t *in; size_t in_len, in_cap;
    uint8_t *out; size_t out_len, out_off, out_cap;
    uint8_t *msg; size_t msg_len; int msg_op;   // a fragmented message being put together
    int hello, acks, qoi;
    uint32_t sent_seq, acked_seq;
    unsigned ring_next;
    uint32_t fingers;   // finger ids 0..31 down on this viewer
    // under BR.mu (the drawing thread adds to it):
    int dirty, dx0, dy0, dx1, dy1;
} BrClient;

static struct {
    int listen_fd, wake[2], port;
    PnBridgeHost host;
    char build[80], pkg[160]; uint64_t title; int runtime;
    char token[PN_BRIDGE_TOKEN_MAX + 1];   // "" = no code asked for
    char game[16];                         // the game's state as pn_bridge_game last told it, for welcome (under mu)
    pthread_mutex_t mu;   // the page, the clients' dirty rectangles, the ring
    uint32_t *page, pw, ph;
    BrClient cl[PN_BRIDGE_MAX_CLIENTS];
    char ring[RING][RING_LEN]; unsigned ring_head;   // ring_head: messages ever put; entry i % RING
    uint32_t *scratch; size_t scratch_cap;   // a box copied out of the page (bridge thread)
    uint8_t *enc; size_t enc_cap;            // a box encoded (bridge thread)
} BR = {.listen_fd = -1, .wake = {-1, -1}, .mu = PTHREAD_MUTEX_INITIALIZER};
static _Atomic int br_running, br_nclients;
static _Atomic unsigned br_token_gen;   // pn_bridge_token bumps it: the bridge thread then closes every viewer the old code let in
// Per viewer, read from any thread: shown until (ms, 0 = not shown), its panel and when it told it (a counter)
static _Atomic int64_t br_shown_until[PN_BRIDGE_MAX_CLIENTS];
static _Atomic uint32_t br_panel_w[PN_BRIDGE_MAX_CLIENTS], br_panel_h[PN_BRIDGE_MAX_CLIENTS];
static _Atomic uint64_t br_panel_at[PN_BRIDGE_MAX_CLIENTS], br_panel_counter;
// Statistics since the last pn_bridge_stats
static _Atomic uint64_t s_bufs;   // bytes of the boxes' buffers (bridge thread), for the statistics
static _Atomic uint64_t s_publishes, s_frames, s_bytes, s_px, s_enc_ns, s_enc_max_ns, s_full;

int pn_bridge_running(void) { return atomic_load(&br_running); }

static void br_wake(void) { if (BR.wake[1] >= 0) { char c = 1; ssize_t r = write(BR.wake[1], &c, 1); (void)r; } }

static void br_ring_put(const char *json) {   // under BR.mu
    snprintf(BR.ring[BR.ring_head % RING], RING_LEN, "%s", json);
    BR.ring_head++;
}

void pn_bridge_publish(uint32_t w, uint32_t h, const uint32_t *argb, int x, int y, int bw, int bh) {
    if (!atomic_load(&br_running) || !w || !h || w > 8192 || h > 8192) return;
    atomic_fetch_add(&s_publishes, 1);
    pthread_mutex_lock(&BR.mu);
    if (w != BR.pw || h != BR.ph) {
        free(BR.page); BR.page = malloc((size_t)w * h * 4); BR.pw = BR.page ? w : 0; BR.ph = BR.page ? h : 0;
        x = 0; y = 0; bw = (int)w; bh = (int)h;
        if (BR.page) memset(BR.page, 0, (size_t)w * h * 4);
        for (int i = 0; i < PN_BRIDGE_MAX_CLIENTS; i++) BR.cl[i].dirty = 0;   // the next frame is the whole page (below)
    }
    if (BR.page) {
        if (x < 0) { bw += x; x = 0; } if (y < 0) { bh += y; y = 0; }
        if (x + bw > (int)w) bw = (int)w - x; if (y + bh > (int)h) bh = (int)h - y;
        if (bw > 0 && bh > 0) {
            for (int r = y; r < y + bh; r++) memcpy(BR.page + (size_t)r * w + x, argb + (size_t)r * w + x, (size_t)bw * 4);
            for (int i = 0; i < PN_BRIDGE_MAX_CLIENTS; i++) {
                BrClient *c = &BR.cl[i];
                if (c->fd < 0 || !c->hello) continue;
                if (!c->dirty) { c->dirty = 1; c->dx0 = x; c->dy0 = y; c->dx1 = x + bw; c->dy1 = y + bh; }
                else {
                    if (x < c->dx0) c->dx0 = x; if (y < c->dy0) c->dy0 = y;
                    if (x + bw > c->dx1) c->dx1 = x + bw; if (y + bh > c->dy1) c->dy1 = y + bh;
                }
            }
        }
    }
    pthread_mutex_unlock(&BR.mu);
    br_wake();
}

void pn_bridge_clear(void) {
    if (!atomic_load(&br_running)) return;
    pthread_mutex_lock(&BR.mu);
    if (BR.page) memset(BR.page, 0, (size_t)BR.pw * BR.ph * 4);
    for (int i = 0; i < PN_BRIDGE_MAX_CLIENTS; i++) BR.cl[i].dirty = 0;
    br_ring_put("{\"t\":\"frame.clear\"}");
    pthread_mutex_unlock(&BR.mu);
    br_wake();
}

void pn_bridge_haptic(float amplitude, uint32_t ms, int respect_system, int kind) {
    if (!atomic_load(&br_running)) return;
    char m[160];
    snprintf(m, sizeof m, "{\"t\":\"haptic\",\"amplitude\":%.3f,\"ms\":%u,\"respect_system\":%s,\"kind\":%d}", amplitude, ms, respect_system ? "true" : "false", kind);
    pthread_mutex_lock(&BR.mu); br_ring_put(m); pthread_mutex_unlock(&BR.mu);
    br_wake();
}

void pn_bridge_game(const char *state) {
    if (!atomic_load(&br_running)) return;
    char m[96]; snprintf(m, sizeof m, "{\"t\":\"game\",\"state\":\"%s\"}", state);
    pthread_mutex_lock(&BR.mu); br_ring_put(m); snprintf(BR.game, sizeof BR.game, "%s", state); pthread_mutex_unlock(&BR.mu);
    br_wake();
}

int pn_bridge_shown(int64_t now) {
    for (int i = 0; i < PN_BRIDGE_MAX_CLIENTS; i++) if (atomic_load(&br_shown_until[i]) > now) return 1;
    return 0;
}

int pn_bridge_panel(uint32_t *w, uint32_t *h) {
    int64_t now = br_now_ms(); uint64_t best = 0; int got = 0;
    for (int i = 0; i < PN_BRIDGE_MAX_CLIENTS; i++) {
        uint64_t at = atomic_load(&br_panel_at[i]);
        if (!at || at < best || atomic_load(&br_shown_until[i]) <= now) continue;
        uint32_t pw = atomic_load(&br_panel_w[i]), ph = atomic_load(&br_panel_h[i]);
        if (!pw || !ph) continue;
        best = at; *w = pw; *h = ph; got = 1;
    }
    return got;
}

void pn_bridge_state(int *port, int *clients, int *showing) {
    if (port) *port = atomic_load(&br_running) ? BR.port : 0;
    if (clients) *clients = atomic_load(&br_nclients);
    if (showing) { int64_t now = br_now_ms(); int n = 0; for (int i = 0; i < PN_BRIDGE_MAX_CLIENTS; i++) n += atomic_load(&br_shown_until[i]) > now; *showing = n; }
}

// ---- one viewer's output ----
static int br_out_reserve(BrClient *c, size_t more) {
    if (c->out_off && c->out_off == c->out_len) c->out_off = c->out_len = 0;
    if (c->out_len + more <= c->out_cap) return 1;
    if (c->out_off) { memmove(c->out, c->out + c->out_off, c->out_len - c->out_off); c->out_len -= c->out_off; c->out_off = 0; if (c->out_len + more <= c->out_cap) return 1; }
    size_t cap = c->out_cap ? c->out_cap : 4096;
    while (cap < c->out_len + more) cap *= 2;
    uint8_t *p = realloc(c->out, cap); if (!p) return 0;
    c->out = p; c->out_cap = cap; return 1;
}
static int br_ws_head(BrClient *c, int op, size_t len) {   // a server frame's head (unmasked, final)
    if (!br_out_reserve(c, 10 + len)) return 0;
    uint8_t *o = c->out + c->out_len;
    *o++ = (uint8_t)(0x80 | op);
    if (len < 126) *o++ = (uint8_t)len;
    else if (len < 65536) { *o++ = 126; *o++ = (uint8_t)(len >> 8); *o++ = (uint8_t)len; }
    else { *o++ = 127; for (int s = 56; s >= 0; s -= 8) *o++ = (uint8_t)((uint64_t)len >> s); }
    c->out_len = (size_t)(o - c->out);
    return 1;
}
static void br_ws_send(BrClient *c, int op, const void *p, size_t len) {
    if (op == 1 && c->out_len - c->out_off > TEXT_OUT_MAX) { c->closing = 1; return; }
    if (!br_ws_head(c, op, len)) { c->closing = 1; return; }
    memcpy(c->out + c->out_len, p, len); c->out_len += len;
}
static void br_ws_text(BrClient *c, const char *s) { br_ws_send(c, 1, s, strlen(s)); }
static void br_raw_send(BrClient *c, const char *s) { if (br_out_reserve(c, strlen(s))) { memcpy(c->out + c->out_len, s, strlen(s)); c->out_len += strlen(s); } }

static int br_flush(BrClient *c) {   // -1 the socket failed
    while (c->out_off < c->out_len) {
        ssize_t n = send(c->fd, c->out + c->out_off, c->out_len - c->out_off, MSG_NOSIGNAL);
        if (n > 0) { c->out_off += (size_t)n; continue; }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return 0;
        if (n < 0 && errno == EINTR) continue;
        return -1;
    }
    c->out_off = c->out_len = 0;
    return 0;
}

static void br_lift_fingers(int i) {
    BrClient *c = &BR.cl[i];
    for (int f = 0; f < 32; f++) if (c->fingers & (1u << f)) { if (BR.host.touch) BR.host.touch(1000u + (uint32_t)i * 32u + (uint32_t)f, 0, 0, 0); }
    c->fingers = 0;
}

static void br_drop(int i, const char *why) {
    BrClient *c = &BR.cl[i];
    if (c->fd < 0) return;
    br_lift_fingers(i);
    atomic_store(&br_shown_until[i], 0); atomic_store(&br_panel_at[i], 0);
    close(c->fd);
    pthread_mutex_lock(&BR.mu);
    free(c->in); free(c->out); free(c->msg);
    memset(c, 0, sizeof *c); c->fd = -1;
    pthread_mutex_unlock(&BR.mu);
    int n = atomic_fetch_sub(&br_nclients, 1) - 1;
    BLOG("phone bridge: viewer %d gone (%s), %d left", i, why, n);
    if (!n) { free(BR.scratch); BR.scratch = NULL; BR.scratch_cap = 0; free(BR.enc); BR.enc = NULL; BR.enc_cap = 0; atomic_store(&s_bufs, 0); }   // the boxes' buffers only while someone watches
}

// ---- one viewer's messages ----
static void br_on_text(int i, const char *s, size_t len) {
    BrClient *c = &BR.cl[i];
    const char *end = s + len;
    char t[32] = "";
    if (!br_jstr(s, end, "t", t, sizeof t)) return;
    int64_t now = br_now_ms();
    if (atomic_load(&br_shown_until[i])) atomic_store(&br_shown_until[i], now + PN_BRIDGE_SHOWN_MS);   // any message keeps a showing viewer showing
    double v;
    if (!strcmp(t, "hello")) {
        // The pairing code (PROTOCOL.md "Connecting"): only a viewer that scanned the code the console shows now may see the page and send touches.
        // Any other gets error "token" and is closed; a viewer takes that as final and asks for a new scan. Compared in time that does not depend on where it differs
        char k[PN_BRIDGE_TOKEN_MAX + 2] = ""; br_jstr(s, end, "k", k, sizeof k);
        pthread_mutex_lock(&BR.mu);   // the code can change while the game runs (pn_bridge_token)
        size_t tl = strlen(BR.token), kl = strlen(k); unsigned diff = (unsigned)(tl ^ kl);
        for (size_t j = 0; j < tl; j++) diff |= (unsigned)(uint8_t)BR.token[j] ^ (unsigned)(uint8_t)(j < kl ? k[j] : 0);
        if (!tl) diff = 0;
        pthread_mutex_unlock(&BR.mu);
        if (diff) {
            br_ws_text(c, "{\"t\":\"error\",\"code\":\"token\",\"message\":\"not this console's current code: scan the code it shows\"}");
            c->closing = 1;
            BLOG("phone bridge: viewer %d refused: %s", i, kl ? "an old or wrong code" : "no code in its hello");
            return;
        }
        const char *enc = br_jval(s, end, "encodings");
        const char *encend = enc ? memchr(enc, ']', (size_t)(end - enc)) : NULL;
        c->qoi = enc && encend && memmem(enc, (size_t)(encend - enc), "\"qoi\"", 5);
        c->acks = br_jnum(s, end, "ack", &v) && v != 0;
        // Optional: the drawing area already in hello (panel {w, h}), taken as a panel message would be, so it is known before the first frame
        const char *pv = br_jval(s, end, "panel"), *pe = pv && *pv == '{' ? memchr(pv, '}', (size_t)(end - pv)) : NULL;
        double hw = 0, hh = 0;
        if (pe && br_jnum(pv, pe, "w", &hw) && br_jnum(pv, pe, "h", &hh) && hw >= 1 && hh >= 1 && hw < 16384 && hh < 16384) {
            atomic_store(&br_panel_w[i], (uint32_t)hw); atomic_store(&br_panel_h[i], (uint32_t)hh);
            atomic_store(&br_panel_at[i], atomic_fetch_add(&br_panel_counter, 1) + 1);
        }
        char m[640];
        pthread_mutex_lock(&BR.mu);
        uint32_t pw = BR.pw, ph = BR.ph;
        snprintf(m, sizeof m, "{\"t\":\"welcome\",\"proto\":1,\"runtime\":%d,\"game\":{\"title_id\":\"%016llX\",\"build_id\":\"%s\",\"state\":\"%s\"},\"package\":{\"id\":\"%s\"},"
                 "\"canvas\":{\"w\":%u,\"h\":%u},\"caps\":{\"encoding\":\"%s\",\"ack\":%s,\"max_inflight\":%d,\"shown_ms\":%d}}",
                 BR.runtime, (unsigned long long)BR.title, BR.build, BR.game[0] ? BR.game : "resumed", BR.pkg, pw, ph, c->qoi ? "qoi" : "raw", c->acks ? "true" : "false", PN_BRIDGE_MAX_INFLIGHT, PN_BRIDGE_SHOWN_MS);
        c->hello = 1; c->ring_next = BR.ring_head;
        if (BR.page) { c->dirty = 1; c->dx0 = c->dy0 = 0; c->dx1 = (int)pw; c->dy1 = (int)ph; }
        pthread_mutex_unlock(&BR.mu);
        br_ws_text(c, m);
        char client[64] = ""; br_jstr(s, end, "name", client, sizeof client);
        BLOG("phone bridge: viewer %d says hello (%s): %s frames, acks %s", i, client[0] ? client : "?", c->qoi ? "QOI" : "raw", c->acks ? "on" : "off");
    } else if (!c->hello) {
        br_ws_text(c, "{\"t\":\"error\",\"code\":\"no_hello\",\"message\":\"send hello first\"}");
    } else if (!strcmp(t, "touch")) {
        const char *f = br_jval(s, end, "fingers");
        if (!f || *f != '[') return;
        for (const char *p = f; p < end && *p != ']'; ) {
            const char *o = memchr(p, '{', (size_t)(end - p)); if (!o) break;
            const char *oe = memchr(o, '}', (size_t)(end - o)); if (!oe) break;
            double id = 0, x = 0, y = 0, down = 0;
            if (br_jnum(o, oe, "id", &id) && br_jnum(o, oe, "x", &x) && br_jnum(o, oe, "y", &y) && br_jnum(o, oe, "down", &down) && id >= 0 && id < 32) {
                uint32_t fid = (uint32_t)id;
                if (down) c->fingers |= 1u << fid; else c->fingers &= ~(1u << fid);
                if (BR.host.touch) BR.host.touch(1000u + (uint32_t)i * 32u + fid, (float)x, (float)y, down != 0);
            }
            p = oe + 1;
        }
    } else if (!strcmp(t, "panel")) {
        double w = 0, h = 0;
        if (br_jnum(s, end, "w", &w) && br_jnum(s, end, "h", &h) && w >= 1 && h >= 1 && w < 16384 && h < 16384) {
            atomic_store(&br_panel_w[i], (uint32_t)w); atomic_store(&br_panel_h[i], (uint32_t)h);
            atomic_store(&br_panel_at[i], atomic_fetch_add(&br_panel_counter, 1) + 1);
        }
    } else if (!strcmp(t, "view")) {
        double shown = 0; br_jnum(s, end, "shown", &shown);
        atomic_store(&br_shown_until[i], shown ? now + PN_BRIDGE_SHOWN_MS : 0);
        if (!shown) br_lift_fingers(i);
        BLOG("phone bridge: viewer %d %s the page", i, shown ? "shows" : "hides");
    } else if (!strcmp(t, "frame.ack")) {
        if (br_jnum(s, end, "seq", &v) && v >= 0) { uint32_t seq = (uint32_t)v; if ((int32_t)(seq - c->acked_seq) > 0 && (int32_t)(c->sent_seq - seq) >= 0) c->acked_seq = seq; }
    } else if (!strcmp(t, "frame.full")) {
        pthread_mutex_lock(&BR.mu);
        if (BR.page) { c->dirty = 1; c->dx0 = c->dy0 = 0; c->dx1 = (int)BR.pw; c->dy1 = (int)BR.ph; }
        c->acked_seq = c->sent_seq;   // what was in flight is given up on
        pthread_mutex_unlock(&BR.mu);
    } else if (!strcmp(t, "ping")) {
        char m[96]; double id = 0;
        if (br_jnum(s, end, "id", &id)) snprintf(m, sizeof m, "{\"t\":\"pong\",\"id\":%.0f}", id); else snprintf(m, sizeof m, "{\"t\":\"pong\"}");
        br_ws_text(c, m);
    } else if (!strcmp(t, "bye")) {
        c->closing = 1;
    } else if (strcmp(t, "pong") && strcmp(t, "log")) {
        char m[128]; snprintf(m, sizeof m, "{\"t\":\"error\",\"code\":\"unknown\",\"message\":\"%s\"}", t);
        br_ws_text(c, m);
    }
}

static int br_handshake(int i) {   // 1 done, 0 more to read, -1 refused (the answer is queued; closing)
    BrClient *c = &BR.cl[i];
    uint8_t *e = memmem(c->in, c->in_len, "\r\n\r\n", 4);
    if (!e) { if (c->in_len < 8192) return 0; c->closing = 1; return -1; }
    size_t hl = (size_t)(e - c->in) + 4;
    char head[8192]; memcpy(head, c->in, hl - 4); head[hl - 4] = 0;
    memmove(c->in, c->in + hl, c->in_len - hl); c->in_len -= hl;
    char key[128] = "";
    for (char *line = strstr(head, "\r\n"); line; line = strstr(line + 2, "\r\n")) {
        if (!strncasecmp(line + 2, "Sec-WebSocket-Key:", 18)) {
            const char *k = line + 20; while (*k == ' ') k++;
            size_t n = strcspn(k, "\r\n "); if (n >= sizeof key - 40) n = sizeof key - 40;
            memcpy(key, k, n); key[n] = 0;
        }
    }
    if (strncmp(head, "GET /v1 ", 8) && strncmp(head, "GET /v1?", 8)) { br_raw_send(c, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"); c->closing = 1; return -1; }
    if (!key[0]) { br_raw_send(c, "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"); c->closing = 1; return -1; }
    strcat(key, "258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
    uint8_t dig[20]; char acc[32]; br_sha1((const uint8_t *)key, strlen(key), dig); br_base64(dig, 20, acc);
    char resp[256];
    snprintf(resp, sizeof resp, "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n", acc);
    br_raw_send(c, resp);
    c->ws = 1;
    return 1;
}

static int br_on_input(int i) {   // -1: br_drop the viewer
    BrClient *c = &BR.cl[i];
    if (!c->ws) { int r = br_handshake(i); if (r <= 0) return 0; }
    for (;;) {
        if (c->in_len < 2) return 0;
        const uint8_t *p = c->in;
        int fin = p[0] & 0x80, op = p[0] & 0x0f, masked = p[1] & 0x80;
        uint64_t len = p[1] & 0x7f; size_t h = 2;
        if (len == 126) { if (c->in_len < 4) return 0; len = (uint64_t)p[2] << 8 | p[3]; h = 4; }
        else if (len == 127) { if (c->in_len < 10) return 0; len = 0; for (int k = 0; k < 8; k++) len = len << 8 | p[2 + k]; h = 10; }
        if (!masked || len > IN_MAX) return -1;
        if (c->in_len < h + 4 + len) return 0;
        const uint8_t *mask = p + h; uint8_t *data = (uint8_t *)p + h + 4;
        for (uint64_t k = 0; k < len; k++) data[k] ^= mask[k & 3];
        if (op >= 8) {
            if (op == 8) { br_ws_send(c, 8, data, len >= 2 ? 2 : 0); c->closing = 1; }
            else if (op == 9) br_ws_send(c, 10, data, (size_t)len);
        } else {
            if (op) { c->msg_len = 0; c->msg_op = op; }
            if (c->msg_len + len > IN_MAX) return -1;
            uint8_t *m = realloc(c->msg, c->msg_len + len + 1); if (!m) return -1;
            c->msg = m; memcpy(c->msg + c->msg_len, data, (size_t)len); c->msg_len += (size_t)len;
            if (fin) { c->msg[c->msg_len] = 0; if (c->msg_op == 1) br_on_text(i, (const char *)c->msg, c->msg_len); c->msg_len = 0; }
        }
        size_t used = h + 4 + (size_t)len;
        memmove(c->in, c->in + used, c->in_len - used); c->in_len -= used;
        if (c->closing) return 0;
    }
}

// ---- making a frame for a viewer that can take one ----
static void br_make_frame(int i) {
    BrClient *c = &BR.cl[i];
    if (!c->hello || c->closing || c->out_len) return;
    if (c->acks && c->sent_seq - c->acked_seq >= PN_BRIDGE_MAX_INFLIGHT) return;
    pthread_mutex_lock(&BR.mu);
    if (!c->dirty || !BR.page) { pthread_mutex_unlock(&BR.mu); return; }
    int x = c->dx0, y = c->dy0, bw = c->dx1 - c->dx0, bh = c->dy1 - c->dy0;
    uint32_t pw = BR.pw, ph = BR.ph;
    c->dirty = 0;
    size_t need = (size_t)bw * bh;
    if (need > BR.scratch_cap) { free(BR.scratch); BR.scratch = malloc(need * 4); BR.scratch_cap = BR.scratch ? need : 0; }
    if (!BR.scratch) { pthread_mutex_unlock(&BR.mu); return; }
    for (int r = 0; r < bh; r++) memcpy(BR.scratch + (size_t)r * bw, BR.page + (size_t)(y + r) * pw + x, (size_t)bw * 4);
    pthread_mutex_unlock(&BR.mu);
    atomic_store(&s_bufs, BR.scratch_cap * 4 + BR.enc_cap);
    int64_t t0 = br_now_ns();
    const uint8_t *payload; size_t plen;
    if (c->qoi) {
        size_t cap = need * 5 + 22;
        if (cap > BR.enc_cap) { free(BR.enc); BR.enc = malloc(cap); BR.enc_cap = BR.enc ? cap : 0; }
        if (!BR.enc) return;
        plen = pn_bridge_qoi(BR.scratch, (unsigned)bw, (unsigned)bw, (unsigned)bh, BR.enc, (unsigned)cap);
        payload = BR.enc;
    } else {   // raw: R, G, B, A bytes
        for (size_t k = 0; k < need; k++) { uint32_t p = BR.scratch[k]; BR.scratch[k] = (p & 0xff00ff00u) | ((p >> 16) & 0xffu) | ((p & 0xffu) << 16); }
        payload = (const uint8_t *)BR.scratch; plen = need * 4;
    }
    int64_t dt = br_now_ns() - t0;
    uint32_t seq = ++c->sent_seq;
    uint8_t hd[FRAME_HDR];
    hd[0] = 1; hd[1] = c->qoi ? 1 : 0; hd[2] = hd[3] = 0;
    uint32_t v32[1] = {seq}; uint16_t v16[6] = {(uint16_t)pw, (uint16_t)ph, (uint16_t)x, (uint16_t)y, (uint16_t)bw, (uint16_t)bh};
    for (int k = 0; k < 4; k++) hd[4 + k] = (uint8_t)(v32[0] >> (8 * k));
    for (int j = 0; j < 6; j++) { hd[8 + 2 * j] = (uint8_t)v16[j]; hd[9 + 2 * j] = (uint8_t)(v16[j] >> 8); }
    if (!br_ws_head(c, 2, FRAME_HDR + plen)) { c->closing = 1; return; }
    memcpy(c->out + c->out_len, hd, FRAME_HDR); c->out_len += FRAME_HDR;
    memcpy(c->out + c->out_len, payload, plen); c->out_len += plen;
    atomic_fetch_add(&s_frames, 1); atomic_fetch_add(&s_bytes, FRAME_HDR + plen); atomic_fetch_add(&s_px, need);
    atomic_fetch_add(&s_enc_ns, (uint64_t)dt);
    if ((uint64_t)dt > atomic_load(&s_enc_max_ns)) atomic_store(&s_enc_max_ns, (uint64_t)dt);
    if ((uint32_t)bw == pw && (uint32_t)bh == ph) atomic_fetch_add(&s_full, 1);
}

static void br_drain_ring(int i) {
    BrClient *c = &BR.cl[i];
    if (!c->hello) return;
    char m[RING_LEN];
    for (;;) {
        pthread_mutex_lock(&BR.mu);
        if (BR.ring_head - c->ring_next > RING) c->ring_next = BR.ring_head - RING;   // fell this far behind: the oldest are gone
        int have = c->ring_next != BR.ring_head;
        if (have) { memcpy(m, BR.ring[c->ring_next % RING], RING_LEN); c->ring_next++; }
        pthread_mutex_unlock(&BR.mu);
        if (!have) return;
        br_ws_text(c, m);
    }
}

static void *br_bridge_thread(void *arg) {
    (void)arg;
    pthread_setname_np(pthread_self(), "pn-bridge");
    unsigned gen = atomic_load(&br_token_gen);
    for (;;) {
        if (atomic_load(&br_token_gen) != gen) {   // a new code: every viewer let in with the old one is told and closed, as a hello with it would be now
            gen = atomic_load(&br_token_gen);
            for (int i = 0; i < PN_BRIDGE_MAX_CLIENTS; i++) {
                BrClient *c = &BR.cl[i];
                if (c->fd < 0 || !c->hello) continue;
                br_ws_text(c, "{\"t\":\"error\",\"code\":\"token\",\"message\":\"the console shows a new code: scan it\"}");
                c->hello = 0; c->closing = 1;
                BLOG("phone bridge: viewer %d closed: the console has a new pairing code", i);
            }
        }
        struct pollfd pf[2 + PN_BRIDGE_MAX_CLIENTS]; int idx[2 + PN_BRIDGE_MAX_CLIENTS]; int n = 0;
        pf[n].fd = BR.listen_fd; pf[n].events = POLLIN; idx[n++] = -1;
        pf[n].fd = BR.wake[0]; pf[n].events = POLLIN; idx[n++] = -2;
        for (int i = 0; i < PN_BRIDGE_MAX_CLIENTS; i++) {
            BrClient *c = &BR.cl[i]; if (c->fd < 0) continue;
            pf[n].fd = c->fd; pf[n].events = POLLIN | (c->out_off < c->out_len ? POLLOUT : 0); idx[n++] = i;
        }
        int r = poll(pf, (nfds_t)n, 250);
        if (r < 0 && errno != EINTR) { BLOG("phone bridge: poll failed (%s), the bridge stops", strerror(errno)); break; }
        for (int k = 0; k < n && r > 0; k++) {
            if (!pf[k].revents) continue;
            if (idx[k] == -2) { char buf[64]; while (read(BR.wake[0], buf, sizeof buf) > 0) {} continue; }
            if (idx[k] == -1) {
                struct sockaddr_in a; socklen_t al = sizeof a;
                int fd = accept(BR.listen_fd, (struct sockaddr *)&a, &al);
                if (fd < 0) continue;
                int slot = -1; for (int i = 0; i < PN_BRIDGE_MAX_CLIENTS; i++) if (BR.cl[i].fd < 0) { slot = i; break; }
                char ip[INET_ADDRSTRLEN] = "?"; inet_ntop(AF_INET, &a.sin_addr, ip, sizeof ip);
                if (slot < 0) { BLOG("phone bridge: a viewer from %s refused, %d connected already", ip, PN_BRIDGE_MAX_CLIENTS); close(fd); continue; }
                fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
                int one = 1; setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
                pthread_mutex_lock(&BR.mu); memset(&BR.cl[slot], 0, sizeof BR.cl[slot]); BR.cl[slot].fd = fd; pthread_mutex_unlock(&BR.mu);
                int cnt = atomic_fetch_add(&br_nclients, 1) + 1;
                BLOG("phone bridge: viewer %d connected from %s (%d connected)", slot, ip, cnt);
                continue;
            }
            int i = idx[k]; BrClient *c = &BR.cl[i];
            if (c->fd < 0) continue;
            if (pf[k].revents & POLLIN) {
                if (c->in_cap - c->in_len < 16384) { size_t cap = c->in_cap ? c->in_cap * 2 : 32768; if (cap > 4 * IN_MAX) { br_drop(i, "too much input"); continue; } uint8_t *p = realloc(c->in, cap); if (!p) { br_drop(i, "out of memory"); continue; } c->in = p; c->in_cap = cap; }
                ssize_t got = recv(c->fd, c->in + c->in_len, c->in_cap - c->in_len, 0);
                if (got == 0) { br_drop(i, "closed by the viewer"); continue; }
                if (got < 0) { if (errno != EAGAIN && errno != EINTR) br_drop(i, strerror(errno)); continue; }
                c->in_len += (size_t)got;
                if (br_on_input(i) < 0) { br_drop(i, "bad message"); continue; }
            } else if (pf[k].revents & (POLLERR | POLLHUP | POLLNVAL)) { br_drop(i, "socket error"); continue; }
        }
        int64_t now = br_now_ms();
        for (int i = 0; i < PN_BRIDGE_MAX_CLIENTS; i++) {
            BrClient *c = &BR.cl[i]; if (c->fd < 0) continue;
            int64_t until = atomic_load(&br_shown_until[i]);
            if (until && until <= now && c->fingers) br_lift_fingers(i);   // stopped hearing from it: no finger stays down
            br_drain_ring(i);
            if (br_flush(c) < 0) { br_drop(i, "send failed"); continue; }
            br_make_frame(i);
            if (br_flush(c) < 0) { br_drop(i, "send failed"); continue; }
            if (c->closing && c->out_off == c->out_len) br_drop(i, "closed");
        }
    }
    return NULL;
}

int pn_bridge_start(int port, const PnBridgeInfo *info, const PnBridgeHost *host) {
    if (atomic_load(&br_running)) return 0;
    for (int i = 0; i < PN_BRIDGE_MAX_CLIENTS; i++) BR.cl[i].fd = -1;
    if (host) BR.host = *host;
    if (info) {
        BR.title = info->title_id; BR.runtime = info->runtime;
        snprintf(BR.build, sizeof BR.build, "%s", info->build_id ? info->build_id : "");
        snprintf(BR.pkg, sizeof BR.pkg, "%s", info->package ? info->package : "");
        for (char *p = BR.pkg; *p; p++) if (*p == '"' || *p == '\\' || (unsigned char)*p < 32) *p = '_';
        for (char *p = BR.build; *p; p++) if (*p == '"' || *p == '\\' || (unsigned char)*p < 32) *p = '_';
    }
    const char *tok = info && info->token ? info->token : "";
    size_t tl = strlen(tok);
    if (tl > PN_BRIDGE_TOKEN_MAX || strspn(tok, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") != tl) {
        BLOG("phone bridge: the pairing code is not one (%zu characters, at most %d of A-Z a-z 0-9 _ -): not serving", tl, PN_BRIDGE_TOKEN_MAX); return -1;
    }
    memcpy(BR.token, tok, tl + 1);
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) { BLOG("phone bridge: no socket (%s)", strerror(errno)); return -1; }
    int one = 1; setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a = {0}; a.sin_family = AF_INET; a.sin_port = htons((uint16_t)port); a.sin_addr.s_addr = htonl(INADDR_ANY);
    // The launcher's lobby (dev.peanuts.PhoneLobby) answers on this port while no game runs and lets go of it as the game starts: up to 5 s of tries
    int bound = 0;
    for (int tries = 0; tries < 50; tries++) {
        if (!bind(fd, (struct sockaddr *)&a, sizeof a)) { bound = 1; break; }
        if (errno != EADDRINUSE) break;
        if (!tries) BLOG("phone bridge: port %d in use (the launcher's lobby?), trying again for up to 5 s", port);
        struct timespec ts = {0, 100000000}; nanosleep(&ts, NULL);
    }
    if (!bound || listen(fd, 4)) { BLOG("phone bridge: cannot listen on port %d (%s)", port, strerror(errno)); close(fd); return -1; }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    if (pipe2(BR.wake, O_NONBLOCK | O_CLOEXEC)) { close(fd); return -1; }
    BR.listen_fd = fd; BR.port = port;
    atomic_store(&br_running, 1);
    pthread_t th; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&th, &at, br_bridge_thread, NULL)) { atomic_store(&br_running, 0); close(fd); BR.listen_fd = -1; pthread_attr_destroy(&at); return -1; }
    pthread_attr_destroy(&at);
    if (BR.token[0]) BLOG("phone bridge: listening on port %d (ws://<this device>:%d/v1); a viewer needs the console's pairing code", port, port);
    else BLOG("phone bridge: listening on port %d (ws://<this device>:%d/v1), no pairing code: anyone on this network can connect", port, port);
    { char st[600]; pn_bridge_stats(st, sizeof st); }   // the statistics' starting point: the host's first 30 s line then has its rates (it gave 0.0 kB/s)
    return 0;
}

int pn_bridge_token(const char *token) {
    size_t tl = token ? strlen(token) : 0;
    if (!tl || tl > PN_BRIDGE_TOKEN_MAX || strspn(token, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") != tl) return -1;
    pthread_mutex_lock(&BR.mu); memcpy(BR.token, token, tl + 1); pthread_mutex_unlock(&BR.mu);
    atomic_fetch_add(&br_token_gen, 1);
    br_wake();
    BLOG("phone bridge: a new pairing code: viewers with the old one are closed");
    return 0;
}

// ---- statistics ----
// CPU time of the threads named `name` in this process, in clock ticks (utime + stime of /proc/self/task/<tid>/stat); -1 when none
static long long br_thread_ticks(const char *name) {
    DIR *d = opendir("/proc/self/task"); if (!d) return -1;
    long long sum = -1; struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[64], buf[512]; snprintf(p, sizeof p, "/proc/self/task/%s/stat", e->d_name);
        FILE *f = fopen(p, "r"); if (!f) continue;
        size_t n = fread(buf, 1, sizeof buf - 1, f); fclose(f); buf[n] = 0;
        char *lp = strchr(buf, '('), *rp = strrchr(buf, ')');
        if (!lp || !rp || (size_t)(rp - lp - 1) != strlen(name) || strncmp(lp + 1, name, strlen(name))) continue;
        unsigned long long ut = 0, st = 0;   // fields 14 and 15; after ") " comes field 3
        if (sscanf(rp + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu", &ut, &st) == 2) sum = (sum < 0 ? 0 : sum) + (long long)(ut + st);
    }
    closedir(d);
    return sum;
}

void pn_bridge_stats(char *out, unsigned n) {
    static long long last_draw = -1, last_br = -1; static int64_t last_at;
    int64_t now = br_now_ns();
    long long draw = br_thread_ticks("DSModRedraw"), br = atomic_load(&br_running) ? br_thread_ticks("pn-bridge") : -1;
    double span = last_at ? (now - last_at) / 1e9 : 0, hz = (double)sysconf(_SC_CLK_TCK);
    char cpu[96] = "";
    if (span > 0 && draw >= 0 && last_draw >= 0) snprintf(cpu, sizeof cpu, "; drawing thread %.1f%% of one core", 100.0 * (draw - last_draw) / hz / span);
    if (span > 0 && br >= 0 && last_br >= 0) snprintf(cpu + strlen(cpu), sizeof cpu - strlen(cpu), "%s phone bridge %.1f%%", cpu[0] ? "," : ";", 100.0 * (br - last_br) / hz / span);
    last_draw = draw; last_br = br; last_at = now;
    long rss_kb = 0; FILE *f = fopen("/proc/self/status", "r");
    if (f) { char line[128]; while (fgets(line, sizeof line, f)) if (!strncmp(line, "VmRSS:", 6)) { rss_kb = strtol(line + 6, NULL, 10); break; } fclose(f); }
    int len = snprintf(out, n, "%s; resident %.0f MB", cpu, rss_kb / 1024.0);
    if (len < 0 || (unsigned)len >= n || !atomic_load(&br_running)) return;
    uint64_t pub = atomic_exchange(&s_publishes, 0), fr = atomic_exchange(&s_frames, 0), by = atomic_exchange(&s_bytes, 0), px = atomic_exchange(&s_px, 0);
    uint64_t en = atomic_exchange(&s_enc_ns, 0), em = atomic_exchange(&s_enc_max_ns, 0), full = atomic_exchange(&s_full, 0);
    int port, cl, sh; pn_bridge_state(&port, &cl, &sh);
    pthread_mutex_lock(&BR.mu); size_t page = (size_t)BR.pw * BR.ph * 4; pthread_mutex_unlock(&BR.mu);
    size_t bufs = (size_t)atomic_load(&s_bufs);
    snprintf(out + len, n - (unsigned)len, "; phone bridge: %d viewer(s), %d showing, %llu publishes, %llu frames (%llu whole pages), %.1f kB/s, boxes %.0f px on average, encoding %.2f ms each, longest %.2f ms, buffers %.1f MB",
             cl, sh, (unsigned long long)pub, (unsigned long long)fr, (unsigned long long)full, span > 0 ? by / 1024.0 / span : 0.0, fr ? (double)px / fr : 0.0,
             fr ? en / 1e6 / fr : 0.0, em / 1e6, (page + bufs) / 1048576.0);
}
