/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright (c) 2026 REG-Linux <cjom@reglinux.org> */
/* Lockstep netplay over the frontend's netpacket interface (RetroArch,
 * Libra). Every device runs the game; only inputs travel.
 *
 * The host is player 1; client N is player N + 1. A client that joins sends
 * HELLO (protocol, source id, game file); the host answers with START
 * (session, players, input delay, the session date, its engine profile and
 * gameplay options) and every device restarts the engine, so all start from
 * the same boot on any CPU. Options stay as they were at START until the
 * next one; a reset on the host starts a new session, on a client it is
 * ignored, and state loads are refused. Tick t runs once every player's
 * input for t has arrived; a device samples its pad for t + its lead. Each
 * device asks the others (PACE) to send further ahead when their inputs
 * arrive two or more frames late (one-frame waits are a slower peer), or closer when they always arrive early; a player's input
 * stream only has to cover every tick once, so leads need no agreement.
 * Movies run outside the tick count, since
 * their length follows each decoder: skips are shared and every player
 * leaves together (see OBOR_SYNC_* in anybor_abi.h). A framebuffer hash
 * every NP_CHECK_EVERY ticks reports a desync.
 *
 * Included once by libretro.cpp, after read_pad(). Glue statics are bulk
 * restored on boot and state load, so all state lives in one heap block
 * whose pointer is carried by glue_save/glue_load. */
#ifndef ANYBOR_NETPLAY_H
#define ANYBOR_NETPLAY_H

#include <chrono>

#include "anybor_file64.h"
#include "anybor_imohash.h"

#define NP_PROTOCOL 2u
#define NP_PROTOCOL_TEXT "2"
/* tools/build.py: hash of the gameplay sources, the same on every CPU */
#ifndef OBOR_NETPLAY_SOURCE
#define OBOR_NETPLAY_SOURCE OBOR_CORE_VERSION
#endif
#define NP_PLAYERS 4
#define NP_RING 512
#define NP_DELAY 3
#define NP_LEAD_MIN 2
#define NP_LEAD_MAX 8
/* a hold this long is a peer loading or paused, not network delay */
#define NP_LATE_HOLD 10u
/* shorter holds are a slower peer; more lead cannot help those */
#define NP_SPIKE_HOLD 2u
#define NP_PACE_EVERY 120u
#define NP_PACE_CALM 3          /* calm windows before asking for less lead */
#define NP_STATS_EVERY 600u
#define NP_CHECK_EVERY 120u
#define NP_CHECK_SLOTS 16
#define NP_MOVIE_SLOTS 8
#define NP_OPTIONS 1536

enum { NP_HELLO = 1, NP_REJECT, NP_START, NP_INPUT, NP_SKIP, NP_END, NP_LEAVE, NP_CHECK,
       NP_PACE };

/* Options whose value changes the game; clients boot with the host's.
 * The engine profile travels on its own (np_engine). */
static const char *const kNetplayOptions[] = {
    "anybor_allow_inserting_coins", "anybor_coin_slots", "anybor_coins_per_credit",
    "anybor_content_overrides", "anybor_credits", "anybor_energy", "anybor_health",
    "anybor_implacable_march", "anybor_lives", "anybor_multihit_glitch",
    "anybor_system_type", "anybor_touch_of_death", "anybor_unlock_all_secrets",
};

struct np_movie {
    uint32_t seq;
    bool used, skip;
    uint8_t ended;
    int32_t result;
    uint64_t clock;
};

struct np_check {
    uint32_t tick;
    uint8_t have;
    uint32_t hash[NP_PLAYERS];
};

struct obor_np {
    retro_netpacket_send_t send;
    retro_netpacket_poll_receive_t poll_receive;
    bool started, host, rejected;
    uint32_t hello_wait;       /* client: frames until HELLO is sent again */
    uint16_t self;
    uint8_t joined;            /* host: players whose HELLO matched */
    uint8_t hello_waiting;     /* host: HELLOs that arrived before boot */
    uint8_t hello[NP_PLAYERS][4 + 32 + 16];

    uint32_t session;          /* 0: none yet */
    bool reset_due, running, resetting;
    uint8_t players, delay;
    uint64_t epoch_us;
    char engine[48];           /* host's engine profile */
    char options[NP_OPTIONS];  /* key\0value\0 ... */
    size_t options_len;

    uint32_t tick, sent;
    uint32_t have[NP_PLAYERS], leave_at[NP_PLAYERS];
    uint16_t in[NP_PLAYERS][NP_RING];

    bool movie, end_sent;
    uint32_t movie_seq;
    uint16_t skip_prev;
    bool skip_press;
    np_movie movies[NP_MOVIE_SLOTS];

    np_check checks[NP_CHECK_SLOTS];
    bool desync_shown;

    /* pacing: this device's lead, and how each peer's inputs arrive */
    uint8_t lead;
    uint32_t hold;                  /* frames held in a row */
    uint8_t hold_on;                /* players those frames waited for */
    uint32_t late[NP_PLAYERS];      /* short holds this window */
    uint32_t slow[NP_PLAYERS];      /* one-frame holds this window */
    uint8_t slack[NP_PLAYERS];      /* least spare ticks this window */
    uint8_t calm[NP_PLAYERS];
    int8_t asked[NP_PLAYERS];       /* each peer's last request to us */
    /* log line */
    uint32_t held_frames, stalled_frames, waits, single_waits;
    uint8_t lead_lo, lead_hi;
};

/* ---- wire helpers (little endian) ---- */
struct np_writer { uint8_t buf[2048]; size_t len; };
static void np_u8(np_writer *w, uint8_t v) { if (w->len < sizeof(w->buf)) w->buf[w->len++] = v; }
static void np_u16(np_writer *w, uint16_t v) { np_u8(w, (uint8_t)v); np_u8(w, (uint8_t)(v >> 8)); }
static void np_u32(np_writer *w, uint32_t v) { np_u16(w, (uint16_t)v); np_u16(w, (uint16_t)(v >> 16)); }
static void np_u64(np_writer *w, uint64_t v) { np_u32(w, (uint32_t)v); np_u32(w, (uint32_t)(v >> 32)); }
static void np_bytes(np_writer *w, const void *p, size_t n)
{
    for (size_t i = 0; i < n; ++i) np_u8(w, ((const uint8_t *)p)[i]);
}

struct np_reader { const uint8_t *p; size_t len, at; bool bad; };
static uint8_t np_r8(np_reader *r)
{
    if (r->at >= r->len) { r->bad = true; return 0; }
    return r->p[r->at++];
}
static uint16_t np_r16(np_reader *r) { uint16_t v = np_r8(r); return (uint16_t)(v | (np_r8(r) << 8)); }
static uint32_t np_r32(np_reader *r) { uint32_t v = np_r16(r); return v | ((uint32_t)np_r16(r) << 16); }
static uint64_t np_r64(np_reader *r) { uint64_t v = np_r32(r); return v | ((uint64_t)np_r32(r) << 32); }

static void np_message(const char *text)
{
    if (log_cb) log_cb(RETRO_LOG_INFO, "[OpenBOR] netplay: %s\n", text);
    if (!env_cb) return;
    unsigned version = 0;
    if (env_cb(RETRO_ENVIRONMENT_GET_MESSAGE_INTERFACE_VERSION, &version) && version >= 1) {
        struct retro_message_ext m;
        memset(&m, 0, sizeof(m));
        m.msg = text;
        m.duration = 4000;
        m.priority = 2;
        m.level = RETRO_LOG_INFO;
        m.target = RETRO_MESSAGE_TARGET_OSD;
        m.type = RETRO_MESSAGE_TYPE_NOTIFICATION;
        m.progress = -1;
        env_cb(RETRO_ENVIRONMENT_SET_MESSAGE_EXT, &m);
    } else {
        struct retro_message m = { text, 240 };
        env_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &m);
    }
}

/* OBOR_NETPLAY_TRACE=file: checkpoints and movie results, to compare
 * the devices of a session. */
static void np_trace(const char *fmt, ...)
{
    const char *path = getenv("OBOR_NETPLAY_TRACE");
    FILE *f = path ? fopen(path, "a") : NULL;
    if (!f) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static void np_send(const np_writer *w, uint16_t to)
{
    if (g_np && g_np->send)
        g_np->send(RETRO_NETPACKET_RELIABLE | RETRO_NETPACKET_FLUSH_HINT, w->buf, w->len, to);
}

static bool np_lockstep(void) { return g_np && g_np->running; }

/* ---- identity: the same core build and the same game ---- */
static int np_pak_read(void *context, uint64_t offset, void *data, size_t size)
{
    FILE *f = (FILE *)context;
    return obor_file_seek64(f, (int64_t)offset, SEEK_SET) == 0 &&
           fread(data, 1, size, f) == size;
}

static void np_identity(uint8_t build[32], uint8_t pak[16])
{
    memset(build, 0, 32);
    memset(pak, 0, 16);
    snprintf((char *)build, 32, "%s", OBOR_NETPLAY_SOURCE);
    struct stat st;
    FILE *f = NULL;
    /* the content as loaded, before any extraction to a cache */
    const char *path = g_error_path;
    if (stat(path, &st) == 0 && S_ISREG(st.st_mode))
        f = fopen(path, "rb");
    if (f) {
        obor_imohash_read(np_pak_read, f, (uint64_t)st.st_size, pak);
        fclose(f);
    } else {
        /* Unpacked content: its folder name stands in. */
        const char *name = strrchr(path, '/');
        name = name ? name + 1 : path;
        obor_imohash(name, strlen(name), pak);
    }
}

/* ---- options: every device keeps the session's gameplay options ---- */
static bool np_gameplay_option(const char *key)
{
    for (const char *k : kNetplayOptions)
        if (!strcmp(k, key)) return true;
    return false;
}

static const char *np_option(const char *key)
{
    if (!g_np || !(g_np->running || g_np->reset_due) || !np_gameplay_option(key))
        return NULL;
    for (size_t at = 0; at < g_np->options_len;) {
        const char *k = g_np->options + at;
        size_t kl = strlen(k);
        const char *v = k + kl + 1;
        if (!strcmp(k, key)) return v;
        at += kl + 1 + strlen(v) + 1;
    }
    return NULL;
}

static const char *np_engine(void)
{
    if (!g_np || g_np->host || !(g_np->running || g_np->reset_due) || !g_np->engine[0])
        return NULL;
    return g_np->engine;
}

static void np_collect_options(void)
{
    g_np->options_len = 0;
    for (const char *key : kNetplayOptions) {
        struct retro_variable var = { key, NULL };
        if (!env_cb || !env_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) || !var.value) continue;
        size_t kl = strlen(key) + 1, vl = strlen(var.value) + 1;
        if (g_np->options_len + kl + vl > sizeof(g_np->options)) break;
        memcpy(g_np->options + g_np->options_len, key, kl);
        memcpy(g_np->options + g_np->options_len + kl, var.value, vl);
        g_np->options_len += kl + vl;
    }
}

/* ---- session ---- */
static void np_begin_session(uint32_t session, uint8_t players, uint8_t delay, uint64_t epoch)
{
    obor_np *np = g_np;
    np->session = session;
    np->players = players;
    np->delay = delay;
    np->epoch_us = epoch;
    np->tick = 0;
    np->sent = delay;
    np->lead = np->lead_lo = np->lead_hi = delay;
    np->hold = np->hold_on = 0;
    memset(np->late, 0, sizeof(np->late));
    memset(np->slow, 0, sizeof(np->slow));
    memset(np->slack, 0xff, sizeof(np->slack));
    memset(np->calm, 0, sizeof(np->calm));
    memset(np->asked, 0, sizeof(np->asked));
    np->held_frames = np->stalled_frames = np->waits = np->single_waits = 0;
    memset(np->in, 0, sizeof(np->in));
    for (int p = 0; p < NP_PLAYERS; ++p) {
        np->have[p] = delay;
        np->leave_at[p] = (players >> p) & 1u ? UINT32_MAX : 0;
    }
    np->movie = np->end_sent = np->skip_press = false;
    np->movie_seq = 0;
    np->skip_prev = 0;
    memset(np->movies, 0, sizeof(np->movies));
    memset(np->checks, 0, sizeof(np->checks));
    np->desync_shown = false;
    np->running = false;
    np->reset_due = true;
}

static void np_host_start(void)
{
    obor_np *np = g_np;
    uint64_t epoch = (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    np_collect_options();
    np_begin_session(np->session + 1, (uint8_t)(1u | np->joined), NP_DELAY, epoch);
}

/* Host, after its own restart: START names the engine profile it booted. */
static void np_send_start(void)
{
    obor_np *np = g_np;
    snprintf(np->engine, sizeof(np->engine), "%s", g_logical_engine);
    np_writer w = {};
    np_u8(&w, NP_START);
    np_u32(&w, np->session);
    np_u8(&w, np->players);
    np_u8(&w, np->delay);
    np_u64(&w, np->epoch_us);
    np_u8(&w, (uint8_t)strlen(np->engine));
    np_bytes(&w, np->engine, strlen(np->engine));
    np_u16(&w, (uint16_t)np->options_len);
    np_bytes(&w, np->options, np->options_len);
    np_send(&w, RETRO_NETPACKET_BROADCAST);
}

static void np_send_hello(void);
static void np_host_hello(uint16_t from);

/* Called at the top of retro_run: a new session restarts the engine. */
static void np_frame_begin(void)
{
    obor_np *np = g_np;
    if (!np || !np->started) return;
    if (g_booted && !g_loading) {
        /* RetroArch drops a client's packets until it is playing, which
         * follows start(): repeat HELLO until the host answers. */
        if (!np->host && !np->session && !np->rejected && np->self < NP_PLAYERS &&
            !np->hello_wait--) {
            np->hello_wait = 30;
            np_send_hello();
        }
        for (uint16_t p = 1; p < NP_PLAYERS; ++p)
            if ((np->hello_waiting >> p) & 1u) {
                np->hello_waiting &= (uint8_t)~(1u << p);
                np_host_hello(p);
            }
    }
    if (!np->reset_due) return;
    np->reset_due = false;
    np->running = true;
    np_trace("session %u starts", (unsigned)np->session);
    np->resetting = true;
    retro_reset();
    np->resetting = false;
    if (np->host) np_send_start();
    char text[96];
    int count = 0;
    for (int p = 0; p < NP_PLAYERS; ++p) count += (np->players >> p) & 1u;
    snprintf(text, sizeof(text), "Netplay: %d players, you are player %u", count,
             (unsigned)np->self + 1);
    np_message(text);
}

/* ---- inputs ---- */
static void np_store_input(int player, uint32_t tick, uint16_t mask)
{
    obor_np *np = g_np;
    if (tick != np->have[player] || tick - np->tick >= NP_RING) return;
    np->in[player][tick % NP_RING] = mask;
    np->have[player] = tick + 1;
}

static bool np_required(int player, uint32_t tick)
{
    return ((g_np->players >> player) & 1u) && tick < g_np->leave_at[player];
}

/* Before a counted tick: send this device's input for tick + delay, then
 * report whether every player's input for the tick is here. */
static bool np_tick_ready(void)
{
    obor_np *np = g_np;
    while (np->sent <= np->tick + np->lead) {
        /* the screenshot key writes a file on one device only */
        uint16_t mask = (uint16_t)(read_pad(0, np->self) & ~(1u << OBOR_BTN_SCREENSHOT));
        np_store_input(np->self, np->sent, mask);
        np_writer w = {};
        np_u8(&w, NP_INPUT);
        np_u32(&w, np->session);
        np_u8(&w, (uint8_t)np->self);
        np_u32(&w, np->sent);
        np_u16(&w, mask);
        np_send(&w, RETRO_NETPACKET_BROADCAST);
        ++np->sent;
    }
    uint8_t missing = 0;
    for (int attempt = 0; attempt < 2; ++attempt) {
        missing = 0;
        for (int p = 0; p < NP_PLAYERS; ++p)
            if (np_required(p, np->tick) && np->have[p] <= np->tick) missing |= (uint8_t)(1u << p);
        if (!missing) break;
        if (!attempt && np->poll_receive) np->poll_receive();
        /* a stop delivered by that poll ends the session */
        if (!np->running) return false;
    }
    if (missing) {
        np->hold++;
        np->hold_on |= missing;
        return false;
    }
    if (np->hold) {
        /* short: the input was late; long: a peer was loading */
        if (np->hold <= NP_LATE_HOLD) {
            np->held_frames += np->hold;
            np->waits++;
            if (np->hold < NP_SPIKE_HOLD) np->single_waits++;
            for (int p = 0; p < NP_PLAYERS; ++p)
                if ((np->hold_on >> p) & 1u) {
                    if (np->hold < NP_SPIKE_HOLD) np->slow[p]++;
                    else np->late[p]++;
                }
        } else {
            np->stalled_frames += np->hold;
        }
        np->hold = np->hold_on = 0;
    }
    for (int p = 0; p < NP_PLAYERS; ++p) {
        if (p == np->self || !np_required(p, np->tick)) continue;
        uint32_t spare = np->have[p] - 1 - np->tick;
        if (spare < np->slack[p]) np->slack[p] = (uint8_t)(spare > 255 ? 255 : spare);
    }
    return true;
}

/* Every NP_PACE_EVERY ticks: ask each peer for one more tick of lead if
 * its inputs made this device wait, or one less after calm windows. */
static void np_pace(void)
{
    obor_np *np = g_np;
    int8_t want[NP_PLAYERS] = {};
    bool any = false;
    for (int p = 0; p < NP_PLAYERS; ++p) {
        if (p == np->self || !np_required(p, np->tick)) continue;
        if (np->late[p]) {
            want[p] = 1;
            np->calm[p] = 0;
        } else if (np->slow[p] || (np->slack[p] >= 2 && np->slack[p] != 0xff)) {
            /* a slower peer's inputs arrive just in time at any lead */
            if (++np->calm[p] >= NP_PACE_CALM) {
                want[p] = -1;
                np->calm[p] = 0;
            }
        } else {
            np->calm[p] = 0;
        }
        any |= want[p] != 0;
        np->late[p] = np->slow[p] = 0;
        np->slack[p] = 0xff;
    }
    if (!any) return;
    np_writer w = {};
    np_u8(&w, NP_PACE);
    np_u32(&w, np->session);
    np_u8(&w, (uint8_t)np->self);
    for (int p = 0; p < NP_PLAYERS; ++p) np_u8(&w, (uint8_t)want[p]);
    np_send(&w, RETRO_NETPACKET_BROADCAST);
}

/* A peer's request: more lead at once; less only once no peer wants more. */
static void np_paced(int from, int8_t want)
{
    obor_np *np = g_np;
    np->asked[from] = want;
    int lead = np->lead;
    if (want > 0) {
        lead = lead + 1;
    } else if (want < 0) {
        for (int p = 0; p < NP_PLAYERS; ++p)
            if (p != np->self && np_required(p, np->tick) && np->asked[p] > 0) return;
        lead = lead - 1;
    }
    if (lead < NP_LEAD_MIN) lead = NP_LEAD_MIN;
    if (lead > NP_LEAD_MAX) lead = NP_LEAD_MAX;
    if (lead == np->lead) return;
    np->lead = (uint8_t)lead;
    if (np->lead < np->lead_lo) np->lead_lo = np->lead;
    if (np->lead > np->lead_hi) np->lead_hi = np->lead;
}

static void np_stats(uint32_t done)
{
    obor_np *np = g_np;
    if (log_cb)
        log_cb(RETRO_LOG_INFO, "[OpenBOR] netplay: ticks %u-%u: waited %u frames in %u waits "
               "(%u of one frame: a slower peer), %u frames for loading peers, "
               "input lead %u (%u-%u)\n",
               (unsigned)(done + 1 - NP_STATS_EVERY), (unsigned)done,
               (unsigned)np->held_frames, (unsigned)np->waits, (unsigned)np->single_waits,
               (unsigned)np->stalled_frames,
               (unsigned)np->lead, (unsigned)np->lead_lo, (unsigned)np->lead_hi);
    np_trace("tick %u waited %u in %u (%u single), stalled %u, lead %u", (unsigned)done,
             (unsigned)np->held_frames, (unsigned)np->waits, (unsigned)np->single_waits,
             (unsigned)np->stalled_frames,
             (unsigned)np->lead);
    np->held_frames = np->stalled_frames = np->waits = np->single_waits = 0;
    np->lead_lo = np->lead_hi = np->lead;
}

/* Edge of any skip button on this device's pad, read without macros. */
static uint16_t np_skip_buttons(void)
{
    static const unsigned ids[] = {
        RETRO_DEVICE_ID_JOYPAD_A, RETRO_DEVICE_ID_JOYPAD_B, RETRO_DEVICE_ID_JOYPAD_X,
        RETRO_DEVICE_ID_JOYPAD_Y, RETRO_DEVICE_ID_JOYPAD_START, RETRO_DEVICE_ID_JOYPAD_L,
        RETRO_DEVICE_ID_JOYPAD_R,
    };
    uint16_t held = 0;
    for (unsigned i = 0; i < sizeof(ids) / sizeof(ids[0]); ++i)
        if (input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, ids[i])) held |= (uint16_t)(1u << i);
    return held;
}

static void np_apply_inputs(void)
{
    obor_np *np = g_np;
    if (np->movie) {
        /* the engine sees no pads during a movie; a local press is shared
         * at its next skip check */
        uint16_t held = np_skip_buttons();
        if (held & ~np->skip_prev) np->skip_press = true;
        np->skip_prev = held;
        for (int pl = 0; pl < OBOR_MAX_PLAYERS; ++pl)
            for (int button = 0; button < OBOR_BTN_COUNT; ++button)
                p_set_button(pl, button, 0);
        return;
    }
    for (int pl = 0; pl < OBOR_MAX_PLAYERS; ++pl) {
        unsigned mask = pl < NP_PLAYERS && np_required(pl, np->tick) ?
                        np->in[pl][np->tick % NP_RING] : 0;
        for (int button = 0; button < OBOR_BTN_COUNT; ++button)
            p_set_button(pl, button, (mask >> button) & 1u);
    }
}

/* ---- desync check ---- */
static void np_compare(np_check *c)
{
    obor_np *np = g_np;
    if (!((c->have >> np->self) & 1u) || np->desync_shown) return;
    for (int p = 0; p < NP_PLAYERS; ++p) {
        if (p == np->self || !((c->have >> p) & 1u)) continue;
        if (c->hash[p] != c->hash[np->self]) {
            char text[96];
            snprintf(text, sizeof(text), "Netplay desync with player %d at tick %u",
                     p + 1, (unsigned)c->tick);
            np_message(text);
            np->desync_shown = true;
            return;
        }
    }
}

static np_check *np_check_slot(uint32_t tick)
{
    np_check *c = &g_np->checks[(tick / NP_CHECK_EVERY) % NP_CHECK_SLOTS];
    if (c->tick != tick) { memset(c, 0, sizeof(*c)); c->tick = tick; }
    return c;
}

static void np_record_check(int player, uint32_t tick, uint32_t hash)
{
    np_check *c = np_check_slot(tick);
    c->hash[player] = hash;
    c->have |= (uint8_t)(1u << player);
    np_compare(c);
}

static uint32_t np_frame_hash(void)
{
    const uint32_t *px = NULL;
    int32_t w = 0, h = 0, pitch = 0;
    p_get_video(&px, &w, &h, &pitch);
    uint32_t hash = 2166136261u ^ (uint32_t)w ^ ((uint32_t)h << 16);
    if (!px) return hash;
    for (int32_t y = 0; y < h; ++y)
        for (int32_t x = 0; x < w; ++x) {
            hash ^= px[(size_t)y * (size_t)pitch + (size_t)x] & 0xFFFFFFu;
            hash *= 16777619u;
        }
    return hash;
}

/* After a counted tick. */
static void np_tick_done(void)
{
    obor_np *np = g_np;
    uint32_t done = np->tick++;
    if (done && done % NP_PACE_EVERY == NP_PACE_EVERY / 2) np_pace();
    if (done && (done + 1) % NP_STATS_EVERY == 0) np_stats(done);
    if (done % NP_CHECK_EVERY) return;
    uint32_t hash = np_frame_hash();
    np_trace("tick %u hash %08x", (unsigned)done, (unsigned)hash);
    np_record_check(np->self, done, hash);
    np_writer w = {};
    np_u8(&w, NP_CHECK);
    np_u32(&w, np->session);
    np_u8(&w, (uint8_t)np->self);
    np_u32(&w, done);
    np_u32(&w, hash);
    np_send(&w, RETRO_NETPACKET_BROADCAST);
}

/* ---- movies (obor_boot_info.sync_point) ---- */
static np_movie *np_movie_slot(uint32_t seq)
{
    np_movie *m = &g_np->movies[seq % NP_MOVIE_SLOTS];
    if (!m->used || m->seq != seq) {
        memset(m, 0, sizeof(*m));
        m->used = true;
        m->seq = seq;
        m->result = INT32_MAX;
    }
    return m;
}

static void np_movie_end_from(np_movie *m, int player, int32_t result, uint64_t clock)
{
    m->ended |= (uint8_t)(1u << player);
    if (result < m->result) m->result = result;
    if (clock > m->clock) m->clock = clock;
}

static int32_t RETRO_CALLCONV np_sync_point(uint32_t kind, int32_t value, uint64_t *clock_us)
{
    obor_np *np = g_np;
    if (!np || !np->running) {
        if (kind == OBOR_SYNC_EPOCH) return 0;
        return value;
    }
    switch (kind) {
    case OBOR_SYNC_EPOCH:
        if (clock_us) *clock_us = np->epoch_us;
        return 1;
    case OBOR_SYNC_MOVIE_BEGIN:
        np_trace("movie %u begins at tick %u", (unsigned)np->movie_seq, (unsigned)np->tick);
        np->movie = true;
        np->end_sent = np->skip_press = false;
        np->skip_prev = np_skip_buttons();
        return 0;
    case OBOR_SYNC_MOVIE_SKIP: {
        np_movie *m = np_movie_slot(np->movie_seq);
        if (np->skip_press && !m->skip) {
            m->skip = true;
            np_writer w = {};
            np_u8(&w, NP_SKIP);
            np_u32(&w, np->session);
            np_u32(&w, np->movie_seq);
            np_send(&w, RETRO_NETPACKET_BROADCAST);
        }
        np->skip_press = false;
        return m->skip;
    }
    case OBOR_SYNC_MOVIE_END: {
        np_movie *m = np_movie_slot(np->movie_seq);
        if (!np->end_sent) {
            np->end_sent = true;
            uint64_t clock = clock_us ? *clock_us : 0;
            np_movie_end_from(m, np->self, value, clock);
            np_writer w = {};
            np_u8(&w, NP_END);
            np_u32(&w, np->session);
            np_u32(&w, np->movie_seq);
            np_u8(&w, (uint8_t)np->self);
            np_u32(&w, (uint32_t)value);
            np_u64(&w, clock);
            np_send(&w, RETRO_NETPACKET_BROADCAST);
        }
        if (np->poll_receive) np->poll_receive();
        if (!np->running) return value;
        m = np_movie_slot(np->movie_seq);
        for (int p = 0; p < NP_PLAYERS; ++p)
            if (((np->players >> p) & 1u) && np->leave_at[p] == UINT32_MAX &&
                !((m->ended >> p) & 1u))
                return OBOR_SYNC_PENDING;
        int32_t result = m->result;
        if (clock_us) *clock_us = m->clock;
        np_trace("movie %u at tick %u: skip %d result %d clock %llu", (unsigned)np->movie_seq,
                 (unsigned)np->tick, (int)m->skip, (int)result, (unsigned long long)m->clock);
        m->used = false;
        ++np->movie_seq;
        np->movie = false;
        return result;
    }
    }
    return value;
}

/* ---- frontend callbacks ---- */
/* Host: answer a HELLO once this device's game has booted. */
static void np_host_hello(uint16_t from)
{
    obor_np *np = g_np;
    np_reader r = { np->hello[from], sizeof(np->hello[from]), 0, false };
    uint32_t protocol = np_r32(&r);
    uint8_t build[32], pak[16], my_build[32], my_pak[16];
    for (int i = 0; i < 32; ++i) build[i] = np_r8(&r);
    for (int i = 0; i < 16; ++i) pak[i] = np_r8(&r);
    np_identity(my_build, my_pak);
    const char *why = protocol != NP_PROTOCOL ? "a different netplay version" :
                      memcmp(build, my_build, 32) ? "a different AnyBOR build" :
                      memcmp(pak, my_pak, 16) ? "a different game file" : NULL;
    if (why) {
        np_writer w = {};
        np_u8(&w, NP_REJECT);
        np_bytes(&w, why, strlen(why) + 1);
        np_send(&w, from);
        char text[128];
        snprintf(text, sizeof(text), "Netplay: player %u refused, %s", (unsigned)from + 1, why);
        np_message(text);
        return;
    }
    np->joined |= (uint8_t)(1u << from);
    char text[96];
    snprintf(text, sizeof(text), "Netplay: player %u joined, restarting the game",
             (unsigned)from + 1);
    np_message(text);
    np_host_start();
}

static void np_receive_packet(const uint8_t *buf, size_t len, uint16_t from)
{
    obor_np *np = g_np;
    np_reader r = { buf, len, 0, false };
    uint8_t type = np_r8(&r);
    if (type == NP_HELLO) {
        if (!np->host || from == 0 || from >= NP_PLAYERS || len - 1 != sizeof(np->hello[0])) return;
        if ((np->joined >> from) & 1u) return;
        memcpy(np->hello[from], buf + 1, sizeof(np->hello[0]));
        np->hello_waiting |= (uint8_t)(1u << from);
        return;
    }
    if (type == NP_REJECT) {
        char why[128] = "";
        size_t n = 0;
        while (n + 1 < sizeof(why)) { char c = (char)np_r8(&r); if (r.bad || !c) break; why[n++] = c; }
        why[n] = 0;
        np->rejected = true;
        char text[192];
        snprintf(text, sizeof(text), "Netplay: the host refused this device, %s", why);
        np_message(text);
        return;
    }
    if (type == NP_START) {
        if (np->host || from != 0) return;
        uint32_t session = np_r32(&r);
        uint8_t players = np_r8(&r), delay = np_r8(&r);
        uint64_t epoch = np_r64(&r);
        uint8_t elen = np_r8(&r);
        if (r.bad || elen >= sizeof(np->engine) || r.at + elen > len) return;
        memcpy(np->engine, buf + r.at, elen);
        np->engine[elen] = 0;
        r.at += elen;
        uint16_t olen = np_r16(&r);
        if (r.bad || olen > sizeof(np->options) || r.at + olen > len || delay >= NP_RING / 4) return;
        memcpy(np->options, buf + r.at, olen);
        np->options_len = olen;
        np_begin_session(session, players, delay, epoch);
        return;
    }
    uint32_t session = np_r32(&r);
    if (r.bad || !np->session || session != np->session) return;
    switch (type) {
    case NP_INPUT: {
        uint8_t player = np_r8(&r);
        uint32_t tick = np_r32(&r);
        uint16_t mask = np_r16(&r);
        if (!r.bad && player < NP_PLAYERS && player != np->self)
            np_store_input(player, tick, mask);
        break;
    }
    case NP_SKIP: {
        uint32_t seq = np_r32(&r);
        if (!r.bad) np_movie_slot(seq)->skip = true;
        break;
    }
    case NP_END: {
        uint32_t seq = np_r32(&r);
        uint8_t player = np_r8(&r);
        int32_t result = (int32_t)np_r32(&r);
        uint64_t clock = np_r64(&r);
        if (!r.bad && player < NP_PLAYERS)
            np_movie_end_from(np_movie_slot(seq), player, result, clock);
        break;
    }
    case NP_LEAVE: {
        uint8_t player = np_r8(&r);
        uint32_t from_tick = np_r32(&r);
        if (!r.bad && player < NP_PLAYERS && player != np->self &&
            from_tick < np->leave_at[player]) {
            np->leave_at[player] = from_tick;
            char text[64];
            snprintf(text, sizeof(text), "Netplay: player %u left", (unsigned)player + 1);
            np_message(text);
        }
        break;
    }
    case NP_CHECK: {
        uint8_t player = np_r8(&r);
        uint32_t tick = np_r32(&r), hash = np_r32(&r);
        if (!r.bad && player < NP_PLAYERS && player != np->self)
            np_record_check(player, tick, hash);
        break;
    }
    case NP_PACE: {
        uint8_t player = np_r8(&r);
        int8_t want[NP_PLAYERS];
        for (int p = 0; p < NP_PLAYERS; ++p) want[p] = (int8_t)np_r8(&r);
        if (!r.bad && player < NP_PLAYERS && player != np->self && np->self < NP_PLAYERS &&
            want[np->self])
            np_paced(player, want[np->self]);
        break;
    }
    }
}

static void RETRO_CALLCONV np_cb_start(uint16_t client_id, retro_netpacket_send_t send,
                                       retro_netpacket_poll_receive_t poll_receive)
{
    if (!g_np) g_np = (obor_np *)calloc(1, sizeof(obor_np));
    if (!g_np) return;
    memset(g_np, 0, sizeof(*g_np));
    g_np->send = send;
    g_np->poll_receive = poll_receive;
    g_np->started = true;
    g_np->host = client_id == 0;
    g_np->self = client_id;
    if (g_np->host) {
        np_message("Netplay: hosting, waiting for players");
        return;
    }
    if (client_id >= NP_PLAYERS) {
        np_message("Netplay: the session is full");
        return;
    }
}

static void np_send_hello(void)
{
    uint8_t build[32], pak[16];
    np_identity(build, pak);
    np_writer w = {};
    np_u8(&w, NP_HELLO);
    np_u32(&w, NP_PROTOCOL);
    np_bytes(&w, build, 32);
    np_bytes(&w, pak, 16);
    np_send(&w, 0);
}

static void RETRO_CALLCONV np_cb_receive(const void *buf, size_t len, uint16_t client_id)
{
    if (g_np && g_np->started && buf && len)
        np_receive_packet((const uint8_t *)buf, len, client_id);
}

static void RETRO_CALLCONV np_cb_stop(void)
{
    if (!g_np) return;
    bool was = g_np->running;
    np_trace("stop");
    memset(g_np, 0, sizeof(*g_np));
    if (was) np_message("Netplay: session ended");
}

static bool RETRO_CALLCONV np_cb_connected(uint16_t client_id)
{
    return client_id > 0 && client_id < NP_PLAYERS;
}

static void RETRO_CALLCONV np_cb_disconnected(uint16_t client_id)
{
    obor_np *np = g_np;
    if (!np || !np->host || client_id >= NP_PLAYERS) return;
    np->joined &= (uint8_t)~(1u << client_id);
    np->hello_waiting &= (uint8_t)~(1u << client_id);
    if (!np->session || !((np->players >> client_id) & 1u) ||
        np->leave_at[client_id] != UINT32_MAX)
        return;
    /* Every input the host relayed is already with the others: the player
     * stops after the last one. */
    uint32_t from = np->have[client_id];
    np->leave_at[client_id] = from;
    np_writer w = {};
    np_u8(&w, NP_LEAVE);
    np_u32(&w, np->session);
    np_u8(&w, (uint8_t)client_id);
    np_u32(&w, from);
    np_send(&w, RETRO_NETPACKET_BROADCAST);
    char text[64];
    snprintf(text, sizeof(text), "Netplay: player %u left", (unsigned)client_id + 1);
    np_message(text);
}

static struct retro_netpacket_callback g_np_callbacks = {
    np_cb_start, np_cb_receive, np_cb_stop, NULL, np_cb_connected, np_cb_disconnected, NULL,
};

/* A frontend reset during a session. */
static bool np_hold_reset(void)
{
    obor_np *np = g_np;
    if (!np || !np->running || np->resetting) return false;
    if (np->host) np_host_start();
    return true;
}

static int32_t (*np_boot_sync(void))(uint32_t, int32_t, uint64_t *)
{
    return g_np && g_np->running ? np_sync_point : NULL;
}

static void np_register(retro_environment_t cb)
{
    /* read-only text: glue statics are reset to their boot image. RetroArch
     * sends at most 31 characters and compares them with the whole string. */
    g_np_callbacks.protocol_version = "AnyBOR np" NP_PROTOCOL_TEXT " " OBOR_NETPLAY_SOURCE;
    static_assert(sizeof("AnyBOR np" NP_PROTOCOL_TEXT " " OBOR_NETPLAY_SOURCE) <= 32,
                  "netplay version must fit RetroArch's 32-byte field");
    cb(RETRO_ENVIRONMENT_SET_NETPACKET_INTERFACE, &g_np_callbacks);
}

#endif
