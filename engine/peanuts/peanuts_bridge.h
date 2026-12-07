// Peanuts Native, host side: the companion page streamed to a phone (the live companion protocol v1, ws://<console>:<port>/v1; the protocol's text is
// docs/PROTOCOL.md in the duo-companion repository). The runtime draws as for a second display; this file keeps a copy of its page, and a thread of its own serves
// up to PN_BRIDGE_MAX_CLIENTS viewers over an insecure WebSocket: changed boxes as QOI or raw RGBA, haptics and the game's state as JSON, and back from the phone
// touches, its panel size and whether it shows the page. Plain C with no tie to the runtime: what it hands back goes through PnBridgeHost (peanuts.c), so
// a test on a PC runs it as it is (engine/host/tests/t_peanuts_bridge.c).
//
// Flow control: a viewer has one dirty rectangle, the union of every box published since its last frame. A frame is made from it only when that viewer's
// socket has taken the previous one whole and fewer than PN_BRIDGE_MAX_INFLIGHT frames are unacknowledged (frame.ack), so a viewer that falls behind gets
// fewer, larger boxes, never a queue of stale ones, and the runtime's drawing thread never waits for the network.
#ifndef PEANUTS_BRIDGE_H
#define PEANUTS_BRIDGE_H
#include <stdint.h>

#define PN_BRIDGE_MAX_CLIENTS 4
#define PN_BRIDGE_MAX_INFLIGHT 2
#define PN_BRIDGE_DEFAULT_PORT 8765
#define PN_BRIDGE_SHOWN_MS 1500   // a viewer that said "shown" counts as showing the page until this long after the last message it sent (it pings every 500 ms)

typedef struct PnBridgeHost {
    // A finger on the phone in page pixels (the page as published), id unique across viewers; down 0 lifts it. The bridge thread
    void (*touch)(uint32_t id, float page_x, float page_y, int down);
} PnBridgeHost;   // presence and panel are polled (pn_bridge_shown, pn_bridge_panel): the host's tick thread looks every tick

typedef struct PnBridgeInfo {   // for the welcome message; strings are copied
    uint64_t title_id;
    const char *build_id;   // hex
    const char *package;    // the package folder's name
    int runtime;            // DualScreenRuntimeVersion
    const char *token;      // the console's pairing code (the QR code's k, PN_BRIDGE_TOKEN): a hello without it is refused. NULL or "": no code is asked for
} PnBridgeInfo;

#define PN_BRIDGE_TOKEN_MAX 64   // longest code taken; only base64url and hex characters ([A-Za-z0-9_-])

// Starts listening on every interface at `port` (thread "pn-bridge"). 0 on success, -1 when the socket could not be made or the token is not a code of
// PN_BRIDGE_TOKEN_MAX [A-Za-z0-9_-] characters at most (logged). Once per process
int pn_bridge_start(int port, const PnBridgeInfo *info, const PnBridgeHost *host);
int pn_bridge_running(void);
// A new pairing code while serving (the launcher's New code): hellos must carry it from now on, and every viewer let in with the old one gets error
// "token" and is closed. -1 when it is not a code (empty, too long, other characters); nothing changes then. Any thread
int pn_bridge_token(const char *token);

// From the runtime's sink (its drawing thread): the whole page is w x h ARGB words (0xAARRGGBB); the box x, y, bw, bh of it changed. Copies the box
// into the bridge's page and adds it to every viewer's dirty rectangle. Does nothing until pn_bridge_start
void pn_bridge_publish(uint32_t w, uint32_t h, const uint32_t *argb, int x, int y, int bw, int bh);
void pn_bridge_clear(void);                                                       // the runtime cleared its page (clear_ui)
void pn_bridge_haptic(float amplitude, uint32_t ms, int respect_system, int kind);   // PnRtHaptics::pulse
void pn_bridge_game(const char *state);                                           // "suspended" / "resumed"; welcome tells the last one

// Whether a viewer shows the page now (said "shown" and was heard from in the last PN_BRIDGE_SHOWN_MS), any thread
int pn_bridge_shown(int64_t now_ms);
// The panel of the viewer that shows the page and told its size last: 1 and its size, or 0 when no showing viewer gave one. Any thread
int pn_bridge_panel(uint32_t *w, uint32_t *h);
// For the launcher: the port listened on (0 when not), and how many viewers are connected / show the page
void pn_bridge_state(int *port, int *clients, int *showing);

// Text for the host's 30 s statistics line, since the last call: the CPU of the runtime's drawing thread (DSModRedraw) and of the bridge's, the process's
// resident memory, and while serving the frames and bytes sent, publishes merged, encode time and box sizes. Read from /proc; works with the bridge off too
void pn_bridge_stats(char *out, unsigned n);

// The encoder on its own (the test checks it): QOI of a box of an ARGB page (stride in words). Writes at most `cap` bytes; returns the length, 0 if it did not fit
unsigned pn_bridge_qoi(const uint32_t *argb, unsigned stride, unsigned bw, unsigned bh, uint8_t *out, unsigned cap);
#endif
