// The phone bridge (engine/peanuts/peanuts_bridge.c) on a Linux PC, over a real socket, with a small WebSocket client of its own. What is checked:
//   1. the QOI encoder against a decoder written from the format's text: boxes of a page, runs, alpha, the 62-pixel run limit;
//   2. the handshake (the accept key of RFC 6455's own example), a wrong path refused;
//   3. hello / welcome, the first frame is the whole page and decodes to it;
//   4. flow control: publishes while the viewer acknowledges nothing make at most PN_BRIDGE_MAX_INFLIGHT frames, and the frame after an ack covers every box
//      published meanwhile, so the viewer's picture ends equal to the page;
//   5. presence: "view shown" counts until 1.5 s after the last message; "view hidden" at once;
//   6. the viewer's panel is the one reported while it shows the page (from a panel message, or from hello);
//   7. touches reach the host with ids of their own, and a finger still down is lifted when the viewer goes;
//   8. haptics and the game's state arrive as messages; raw frames for a viewer that does not take QOI;
//   9. the pairing code: a hello without it, or with another, gets error "token" and is closed; welcome tells the game's state; a code that is not one is refused;
//      a new code while serving closes the viewers the old one let in, and from then on only the new one is taken.
// `t_peanuts_bridge serve [port] [code]` instead serves a moving test page until stopped, for the CLI inspector (tools/companion-inspect.py --token in the duo-companion repository).
#define _GNU_SOURCE
#include "../../peanuts/peanuts_bridge.c"
#include <netdb.h>
#include <signal.h>

static int g_fail;
static void check(int ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); g_fail += !ok; fflush(stdout); }
static void ms(int n) { usleep((useconds_t)n * 1000); }

// ---- QOI decoder (qoiformat.org) into RGBA words like the page's (0xAARRGGBB) ----
static int qoi_decode(const uint8_t *in, size_t n, uint32_t *out, unsigned *w, unsigned *h) {
    if (n < 22 || memcmp(in, "qoif", 4)) return 0;
    *w = (unsigned)in[4] << 24 | in[5] << 16 | in[6] << 8 | in[7]; *h = (unsigned)in[8] << 24 | in[9] << 16 | in[10] << 8 | in[11];
    uint8_t idx[64][4]; memset(idx, 0, sizeof idx); uint8_t px[4] = {0, 0, 0, 255};
    size_t p = 14, total = (size_t)*w * *h; unsigned run = 0;
    for (size_t k = 0; k < total; k++) {
        if (run) run--;
        else if (p < n - 8) {
            uint8_t b = in[p++];
            if (b == 0xfe) { px[0] = in[p++]; px[1] = in[p++]; px[2] = in[p++]; }
            else if (b == 0xff) { px[0] = in[p++]; px[1] = in[p++]; px[2] = in[p++]; px[3] = in[p++]; }
            else if ((b & 0xc0) == 0x00) memcpy(px, idx[b], 4);
            else if ((b & 0xc0) == 0x40) { px[0] += ((b >> 4) & 3) - 2; px[1] += ((b >> 2) & 3) - 2; px[2] += (b & 3) - 2; }
            else if ((b & 0xc0) == 0x80) { uint8_t b2 = in[p++]; int vg = (b & 0x3f) - 32; px[0] += vg - 8 + ((b2 >> 4) & 15); px[1] += vg; px[2] += vg - 8 + (b2 & 15); }
            else run = b & 0x3f;
            memcpy(idx[(px[0] * 3 + px[1] * 5 + px[2] * 7 + px[3] * 11) % 64], px, 4);
        }
        out[k] = (uint32_t)px[3] << 24 | (uint32_t)px[0] << 16 | (uint32_t)px[1] << 8 | px[2];
    }
    return 1;
}

// ---- a WebSocket client ----
static int cl_connect(int port, const char *path, char *resp, size_t rn) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = {0}; a.sin_family = AF_INET; a.sin_port = htons((uint16_t)port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, (struct sockaddr *)&a, sizeof a)) { close(fd); return -1; }
    struct timeval tv = {3, 0}; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    char req[256]; snprintf(req, sizeof req, "GET %s HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n", path);
    if (send(fd, req, strlen(req), 0) < 0) { close(fd); return -1; }
    size_t got = 0; resp[0] = 0;
    while (got + 1 < rn && !strstr(resp, "\r\n\r\n")) { ssize_t r = recv(fd, resp + got, 1, 0); if (r <= 0) break; got += (size_t)r; resp[got] = 0; }
    return fd;
}
static void cl_send(int fd, const char *s) {
    size_t n = strlen(s); uint8_t h[14]; size_t hl = 0;
    h[hl++] = 0x81;
    if (n < 126) h[hl++] = (uint8_t)(0x80 | n); else { h[hl++] = 0x80 | 126; h[hl++] = (uint8_t)(n >> 8); h[hl++] = (uint8_t)n; }
    uint8_t m[4] = {0x12, 0x34, 0x56, 0x78}; memcpy(h + hl, m, 4); hl += 4;
    uint8_t *b = malloc(hl + n); memcpy(b, h, hl); for (size_t k = 0; k < n; k++) b[hl + k] = (uint8_t)s[k] ^ m[k & 3];
    send(fd, b, hl + n, MSG_NOSIGNAL); free(b);
}
static int recv_all(int fd, uint8_t *p, size_t n) { size_t got = 0; while (got < n) { ssize_t r = recv(fd, p + got, n - got, 0); if (r <= 0) return 0; got += (size_t)r; } return 1; }
static uint8_t *cl_recv(int fd, int *op, size_t *len, int timeout_ms) {   // one message, or NULL on timeout
    struct timeval tv = {timeout_ms / 1000, (timeout_ms % 1000) * 1000}; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    uint8_t h[10]; if (!recv_all(fd, h, 2)) return NULL;
    *op = h[0] & 15; uint64_t n = h[1] & 127;
    if (n == 126) { if (!recv_all(fd, h + 2, 2)) return NULL; n = (uint64_t)h[2] << 8 | h[3]; }
    else if (n == 127) { if (!recv_all(fd, h + 2, 8)) return NULL; n = 0; for (int k = 0; k < 8; k++) n = n << 8 | h[2 + k]; }
    tv.tv_sec = 3; tv.tv_usec = 0; setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    uint8_t *p = malloc(n + 1); if (!recv_all(fd, p, n)) { free(p); return NULL; }
    p[n] = 0; *len = n; return p;
}
// The viewer's picture, kept from the frames it receives
typedef struct { uint32_t *pic; unsigned w, h; uint32_t last_seq; int frames; unsigned bw, bh; } View;
static int apply_frame(View *v, const uint8_t *p, size_t n) {
    if (n < 20 || p[0] != 1) return 0;
    uint32_t seq = p[4] | p[5] << 8 | p[6] << 16 | (uint32_t)p[7] << 24;
    unsigned pw = p[8] | p[9] << 8, ph = p[10] | p[11] << 8, x = p[12] | p[13] << 8, y = p[14] | p[15] << 8, bw = p[16] | p[17] << 8, bh = p[18] | p[19] << 8;
    if (pw != v->w || ph != v->h) { free(v->pic); v->pic = calloc((size_t)pw * ph, 4); v->w = pw; v->h = ph; }
    uint32_t *box = malloc((size_t)bw * bh * 4);
    if (p[1] == 1) { unsigned dw, dh; if (!qoi_decode(p + 20, n - 20, box, &dw, &dh) || dw != bw || dh != bh) { free(box); return 0; } }
    else { if (n - 20 != (size_t)bw * bh * 4) { free(box); return 0; } for (size_t k = 0; k < (size_t)bw * bh; k++) { const uint8_t *q = p + 20 + 4 * k; box[k] = (uint32_t)q[3] << 24 | (uint32_t)q[0] << 16 | (uint32_t)q[1] << 8 | q[2]; } }
    for (unsigned r = 0; r < bh; r++) memcpy(v->pic + (size_t)(y + r) * pw + x, box + (size_t)r * bw, (size_t)bw * 4);
    free(box); v->last_seq = seq; v->frames++; v->bw = bw; v->bh = bh;
    return 1;
}

// ---- the host's side: touches recorded ----
static _Atomic int t_n, t_down_n, t_up_n; static _Atomic uint32_t t_id; static float t_x, t_y;
static void host_touch(uint32_t id, float x, float y, int down) { atomic_store(&t_id, id); t_x = x; t_y = y; atomic_fetch_add(&t_n, 1); atomic_fetch_add(down ? &t_down_n : &t_up_n, 1); }

#define PW 320
#define PH 240
static uint32_t g_page[PW * PH];
static void paint(int phase) {
    for (int y = 0; y < PH; y++) for (int x = 0; x < PW; x++) g_page[y * PW + x] = 0xff000000u | (uint32_t)((x + phase) & 255) << 16 | (uint32_t)(y & 255) << 8 | (uint32_t)((x ^ y) & 0x30);
}
static void box(int x0, int y0, int w, int h, uint32_t c) { for (int y = y0; y < y0 + h; y++) for (int x = x0; x < x0 + w; x++) g_page[y * PW + x] = c; }

static int serve(int port, const char *token) {
    PnBridgeInfo bi = {0x010015100B514000ull, "0000000000000000", "test-page", 25, token};
    PnBridgeHost bh = {host_touch};
    if (pn_bridge_start(port, &bi, &bh)) return 1;
    printf("serving a %dx%d test page on ws://127.0.0.1:%d/v1 (a marker moves, a fade every 10 s)%s; Ctrl-C stops\n", PW, PH, port, token ? ", the pairing code given" : ", no pairing code");
    paint(0); pn_bridge_publish(PW, PH, g_page, 0, 0, PW, PH);
    int bx = 0, last_n = 0;
    for (int tick = 0;; tick++) {
        ms(33);
        if (tick % 300 == 299) { paint(tick); pn_bridge_publish(PW, PH, g_page, 0, 0, PW, PH); pn_bridge_haptic(0.5f, 20, 1, 0); continue; }
        int old = bx;
        box(bx, 100, 16, 16, 0xff202020); bx = (bx + 3) % (PW - 16); box(bx, 100, 16, 16, 0xffffd000);
        if (bx < old) pn_bridge_publish(PW, PH, g_page, old, 100, 16, 16);   // wrapped: the old marker's box too
        pn_bridge_publish(PW, PH, g_page, bx > 3 ? bx - 3 : 0, 100, 22, 16);
        if (atomic_load(&t_n) != last_n) { last_n = atomic_load(&t_n); printf("touch id %u at %.0f,%.0f (%d down, %d up so far)\n", atomic_load(&t_id), t_x, t_y, atomic_load(&t_down_n), atomic_load(&t_up_n)); fflush(stdout); }
        if (tick % 900 == 0) { char st[600]; pn_bridge_stats(st, sizeof st); printf("stats%s\n", st); fflush(stdout); }
    }
}

int main(int argc, char **argv) {
    signal(SIGPIPE, SIG_IGN);
    int port = 20000 + getpid() % 20000;
    if (argc > 1 && !strcmp(argv[1], "serve")) return serve(argc > 2 ? atoi(argv[2]) : PN_BRIDGE_DEFAULT_PORT, argc > 3 ? argv[3] : NULL);

    // 1. QOI
    {
        paint(7); box(10, 10, 100, 50, 0x80ff0000u); box(200, 30, 3, 3, 0x00000000u);
        static uint8_t enc[PW * PH * 5 + 22]; static uint32_t dec[PW * PH]; unsigned w, h;
        unsigned n = pn_bridge_qoi(g_page, PW, PW, PH, enc, sizeof enc);
        int ok = n && qoi_decode(enc, n, dec, &w, &h) && w == PW && h == PH && !memcmp(dec, g_page, sizeof dec);
        check(ok, "QOI: a whole page decodes to itself (gradients, translucent and transparent boxes)");
        printf("     (%u x %u: %u bytes, raw %u)\n", PW, PH, n, PW * PH * 4);
        static uint32_t sub[37 * 21]; for (int r = 0; r < 21; r++) memcpy(sub + r * 37, g_page + (50 + r) * PW + 90, 37 * 4);
        n = pn_bridge_qoi(g_page + 50 * PW + 90, PW, 37, 21, enc, sizeof enc);
        ok = n && qoi_decode(enc, n, dec, &w, &h) && w == 37 && h == 21 && !memcmp(dec, sub, sizeof sub);
        check(ok, "QOI: a box of the page with the page's stride");
        static uint32_t flat[1000]; for (int k = 0; k < 1000; k++) flat[k] = 0xff123456u;
        n = pn_bridge_qoi(flat, 1000, 1000, 1, enc, sizeof enc);
        ok = n && qoi_decode(enc, n, dec, &w, &h) && !memcmp(dec, flat, sizeof flat) && n < 60;
        check(ok, "QOI: one colour over 1000 pixels is runs of at most 62");
        check(pn_bridge_qoi(g_page, PW, PW, PH, enc, 100) == 0, "QOI: a buffer too small is refused, not overrun");
    }

    // 2. handshake. A code that is not one (too long, or characters a QR code's k does not have) is refused before anything listens
    #define CODE "Zm9vYmFyYmF6cXV4LTEyMw"
    PnBridgeInfo badcode = {0x010015100B514000ull, "FF773E90", "wonder", 25, "no spaces\"allowed"};
    check(pn_bridge_start(port, &badcode, NULL) == -1 && !pn_bridge_running(), "a pairing code with other characters is refused: not serving");
    PnBridgeInfo bi = {0x010015100B514000ull, "FF773E90", "wonder", 25, CODE};
    PnBridgeHost bh = {host_touch};
    check(pn_bridge_start(port, &bi, &bh) == 0 && pn_bridge_running(), "the bridge listens");
    char resp[1024];
    int bad = cl_connect(port, "/nope", resp, sizeof resp);
    check(bad >= 0 && strstr(resp, "404"), "a wrong path is refused");
    if (bad >= 0) close(bad);
    int fd = cl_connect(port, "/v1", resp, sizeof resp);
    check(fd >= 0 && strstr(resp, "101") && strstr(resp, "Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo="), "the handshake's accept key (RFC 6455's example)");

    // 3. hello, welcome, the whole page first
    paint(0);
    pn_bridge_publish(PW, PH, g_page, 0, 0, PW, PH);   // before the viewer says hello: kept, sent once it does
    cl_send(fd, "{\"t\":\"hello\",\"proto\":1,\"client\":{\"name\":\"t_peanuts_bridge\"},\"caps\":{\"encodings\":[\"qoi\",\"raw\"],\"ack\":true},\"k\":\"" CODE "\"}");
    int op; size_t len; uint8_t *m = cl_recv(fd, &op, &len, 2000);
    check(m && op == 1 && strstr((char *)m, "\"t\":\"welcome\"") && strstr((char *)m, "\"title_id\":\"010015100B514000\"") && strstr((char *)m, "\"encoding\":\"qoi\"")
          && strstr((char *)m, "\"canvas\":{\"w\":320,\"h\":240}") && strstr((char *)m, "\"state\":\"resumed\""), "welcome: the game and its state, QOI chosen, the canvas");
    if (m) printf("     (%s)\n", m);
    free(m);
    View v = {0};
    m = cl_recv(fd, &op, &len, 2000);
    check(m && op == 2 && apply_frame(&v, m, len) && v.bw == PW && v.bh == PH && !memcmp(v.pic, g_page, sizeof g_page), "the first frame is the whole page, and decodes to it");
    free(m);

    // 4. flow control: one frame is in flight (seq 1, not acknowledged); 10 boxes published make one more frame at most until an ack
    for (int k = 0; k < 10; k++) { box(20 * k, 20, 10, 10, 0xff00ff00u + (uint32_t)k); pn_bridge_publish(PW, PH, g_page, 20 * k, 20, 10, 10); ms(5); }
    int frames = 0;
    while ((m = cl_recv(fd, &op, &len, 300))) { if (op == 2) { apply_frame(&v, m, len); frames++; } free(m); }
    check(frames == 1, "10 boxes published with one frame unacknowledged: one more frame, then nothing until an ack");
    printf("     (%d frame(s); its box %u x %u)\n", frames, v.bw, v.bh);
    char ack[64]; snprintf(ack, sizeof ack, "{\"t\":\"frame.ack\",\"seq\":%u}", v.last_seq); cl_send(fd, ack);
    while ((m = cl_recv(fd, &op, &len, 300))) { if (op == 2) { apply_frame(&v, m, len); snprintf(ack, sizeof ack, "{\"t\":\"frame.ack\",\"seq\":%u}", v.last_seq); cl_send(fd, ack); } free(m); }
    check(!memcmp(v.pic, g_page, sizeof g_page), "after the ack: the boxes merged into the next frame, the picture equals the page");
    // frame.full
    cl_send(fd, "{\"t\":\"frame.full\"}");
    m = cl_recv(fd, &op, &len, 1000);
    check(m && op == 2 && apply_frame(&v, m, len) && v.bw == PW && v.bh == PH, "frame.full: the whole page next");
    free(m); snprintf(ack, sizeof ack, "{\"t\":\"frame.ack\",\"seq\":%u}", v.last_seq); cl_send(fd, ack);

    // 5. presence, 6. panel
    check(!pn_bridge_shown(br_now_ms()), "connected but not showing: not shown");
    cl_send(fd, "{\"t\":\"panel\",\"w\":1080,\"h\":2200}");
    cl_send(fd, "{\"t\":\"view\",\"shown\":true}");
    ms(100);
    uint32_t pw = 0, ph = 0;
    check(pn_bridge_shown(br_now_ms()), "view shown: shown");
    check(pn_bridge_panel(&pw, &ph) && pw == 1080 && ph == 2200, "and its panel is the one reported");
    for (int k = 0; k < 4; k++) { ms(500); cl_send(fd, "{\"t\":\"ping\",\"id\":7}"); }
    check(pn_bridge_shown(br_now_ms()), "pinging every 500 ms for 2 s: still shown");
    while ((m = cl_recv(fd, &op, &len, 100))) free(m);
    ms(1700);
    check(!pn_bridge_shown(br_now_ms()) && !pn_bridge_panel(&pw, &ph), "silent for 1.7 s: not shown, and its panel no longer counts");
    cl_send(fd, "{\"t\":\"view\",\"shown\":true}"); ms(50);
    check(pn_bridge_shown(br_now_ms()), "shown again");
    cl_send(fd, "{\"t\":\"view\",\"shown\":false}"); ms(50);
    check(!pn_bridge_shown(br_now_ms()), "view hidden: not shown at once");

    // 7. touches
    cl_send(fd, "{\"t\":\"view\",\"shown\":true}");
    cl_send(fd, "{\"t\":\"touch\",\"fingers\":[{\"id\":2,\"x\":100.5,\"y\":50,\"down\":true}]}"); ms(100);
    check(atomic_load(&t_down_n) == 1 && atomic_load(&t_id) == 1000u + 0u * 32u + 2u && t_x > 100 && t_x < 101 && t_y == 50, "a touch reaches the host in page pixels, with an id of its own");
    // 8. haptics, game state
    pn_bridge_haptic(0.75f, 30, 1, 6); pn_bridge_game("suspended");
    int got_h = 0, got_g = 0;
    while ((m = cl_recv(fd, &op, &len, 300))) { if (op == 1) { got_h |= strstr((char *)m, "\"t\":\"haptic\"") && strstr((char *)m, "\"kind\":6") && strstr((char *)m, "\"ms\":30"); got_g |= strstr((char *)m, "\"state\":\"suspended\"") != NULL; } free(m); }
    check(got_h && got_g, "a haptic pulse and the game's state arrive as messages");
    close(fd); ms(300);
    check(atomic_load(&t_up_n) == 1 && atomic_load(&t_id) == 1000u + 2u, "the viewer gone: its finger still down is lifted");
    int port_s, cl, sh; pn_bridge_state(&port_s, &cl, &sh);
    check(port_s == port && cl == 0 && sh == 0, "and no viewer is left");

    // raw frames
    fd = cl_connect(port, "/v1", resp, sizeof resp);
    cl_send(fd, "{\"t\":\"hello\",\"proto\":1,\"caps\":{\"encodings\":[\"raw\"]},\"panel\":{\"w\":2992,\"h\":1344},\"k\":\"" CODE "\"}");
    View r = {0}; int ok = 0, susp = 0;
    while ((m = cl_recv(fd, &op, &len, 500))) { if (op == 1 && strstr((char *)m, "\"t\":\"welcome\"")) susp = strstr((char *)m, "\"state\":\"suspended\"") != NULL; if (op == 2) ok = apply_frame(&r, m, len) && m[1] == 0 && !memcmp(r.pic, g_page, sizeof g_page); free(m); if (ok) break; }
    check(ok, "a viewer without QOI gets raw RGBA frames");
    check(susp, "a viewer joining while the game is paused is told so in welcome");
    cl_send(fd, "{\"t\":\"view\",\"shown\":true}"); ms(100);
    check(pn_bridge_panel(&pw, &ph) && pw == 2992 && ph == 1344, "a panel in hello counts with no panel message");
    close(fd); ms(100);

    // 9. the pairing code: none, an old one, one longer than the code with it as a prefix, then the right one after all that
    const char *wrong[] = {"{\"t\":\"hello\",\"proto\":1,\"caps\":{\"encodings\":[\"raw\"]}}",
                           "{\"t\":\"hello\",\"proto\":1,\"caps\":{\"encodings\":[\"raw\"]},\"k\":\"b2xkY29kZW9sZGNvZGUxMg\"}",
                           "{\"t\":\"hello\",\"proto\":1,\"caps\":{\"encodings\":[\"raw\"]},\"k\":\"" CODE "x\"}",
                           "{\"t\":\"hello\",\"proto\":1,\"caps\":{\"encodings\":[\"raw\"]},\"k\":\"Zm9vYmFy\"}"};
    const char *what[] = {"no code", "an old code", "the code with more after it", "the start of the code"};
    for (int w = 0; w < 4; w++) {
        fd = cl_connect(port, "/v1", resp, sizeof resp);
        cl_send(fd, wrong[w]);
        int err = 0, frames = 0, welcomed = 0, closed = 0;
        for (int k = 0; k < 20; k++) {
            m = cl_recv(fd, &op, &len, 500);
            if (!m) { char b; closed = recv(fd, &b, 1, 0) == 0; break; }
            if (op == 1) { err |= strstr((char *)m, "\"t\":\"error\"") && strstr((char *)m, "\"code\":\"token\""); welcomed |= strstr((char *)m, "\"welcome\"") != NULL; }
            frames += op == 2; free(m);
        }
        char line[160]; snprintf(line, sizeof line, "a hello with %s: error token, no welcome, no frame, closed", what[w]);
        check(err && !welcomed && !frames && closed, line);
        close(fd); ms(50);
    }
    pn_bridge_state(&port_s, &cl, &sh);
    check(cl == 0, "refused viewers are not left connected");

    // a new code while serving (New code in the in-game menu)
    check(pn_bridge_token("bad code") == -1 && pn_bridge_token("") == -1, "a new code that is not one changes nothing");
    fd = cl_connect(port, "/v1", resp, sizeof resp);
    cl_send(fd, "{\"t\":\"hello\",\"proto\":1,\"caps\":{\"encodings\":[\"raw\"]},\"k\":\"" CODE "\"}");
    int welcomed = 0;
    while ((m = cl_recv(fd, &op, &len, 300))) { welcomed |= op == 1 && strstr((char *)m, "\"welcome\"") != NULL; free(m); }
    check(welcomed && pn_bridge_token("bmV3Y29kZV9uZXdjb2RlXzE") == 0, "a viewer with the code is in; the console takes a new code");
    int told = 0, gone = 0;
    for (int k = 0; k < 20; k++) {
        m = cl_recv(fd, &op, &len, 800);
        if (!m) { char b; gone = recv(fd, &b, 1, 0) == 0; break; }
        told |= op == 1 && strstr((char *)m, "\"code\":\"token\"") != NULL; free(m);
    }
    check(told && gone, "the viewer the old code let in is told (error token) and closed");
    close(fd); ms(50);
    fd = cl_connect(port, "/v1", resp, sizeof resp);
    cl_send(fd, "{\"t\":\"hello\",\"proto\":1,\"caps\":{\"encodings\":[\"raw\"]},\"k\":\"" CODE "\"}");
    told = 0; while ((m = cl_recv(fd, &op, &len, 300))) { told |= op == 1 && strstr((char *)m, "\"code\":\"token\"") != NULL; free(m); }
    check(told, "the old code is refused from then on");
    close(fd); ms(50);
    fd = cl_connect(port, "/v1", resp, sizeof resp);
    cl_send(fd, "{\"t\":\"hello\",\"proto\":1,\"caps\":{\"encodings\":[\"raw\"]},\"k\":\"bmV3Y29kZV9uZXdjb2RlXzE\"}");
    welcomed = 0; while ((m = cl_recv(fd, &op, &len, 300))) { welcomed |= op == 1 && strstr((char *)m, "\"welcome\"") != NULL; free(m); }
    check(welcomed, "and the new one is taken");
    close(fd); ms(100);
    free(v.pic); free(r.pic);

    char st[600]; pn_bridge_stats(st, sizeof st); ms(100); pn_bridge_stats(st, sizeof st);
    printf("     (stats%s)\n", st);
    puts(g_fail ? "FAILED" : "all passed");
    return g_fail != 0;
}
