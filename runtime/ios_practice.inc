/* Local practice mode for the 3.10 server. Included in lab_offline.c. */
#include "ios_practice.h"
#include <stdatomic.h>
#include <pthread.h>

extern volatile int rt_net_online;
extern volatile uint32_t rt_lan_direct_ip;
static _Atomic unsigned practice;
static _Atomic uint64_t practice_since;
static _Atomic unsigned practice_percent = 125;
unsigned rt_practice_speed_percent(void) { return atomic_load(&practice_percent); }
void rt_practice_speed(unsigned percent) {
    if (percent == 125 || percent == 150 || percent == 200) atomic_store(&practice_percent,percent);
}
static struct { uint64_t owner; float original, applied; } practice_speed;
static uint64_t practice_owner;  /* server thread only, compared and never dereferenced */
static struct {
    uint64_t owner;
    uint32_t override_bit, view;
    uint8_t scale;
} practice_kick;

/* Only IDs and rounded distances cross from the local server to the HUD.
 * LUI tracks the actors with the current camera on every rendered frame. */
enum { PRACTICE_MARK_LIMIT = 16 };
typedef struct {
    uint64_t time;
    int count;
    struct { int slot, metres; } mark[PRACTICE_MARK_LIMIT];
} PracticeMarkers;
static pthread_mutex_t practice_mark_lock = PTHREAD_MUTEX_INITIALIZER;
static PracticeMarkers practice_marks;

static void practice_marks_clear(void) {
    pthread_mutex_lock(&practice_mark_lock);
    practice_marks.count = 0;
    pthread_mutex_unlock(&practice_mark_lock);
}

unsigned rt_practice_status(void) { return atomic_load(&practice); }

void rt_practice_set(unsigned option, int enabled) {
    if (!(option & PRACTICE_OPTIONS) || (option & (option - 1))) return;
    unsigned old = atomic_load(&practice);
    do {
        if (old & PRACTICE_BLOCKED) return;
    } while (!atomic_compare_exchange_weak(&practice, &old, enabled ? old | option : old & ~option));
    if (option == PRACTICE_ENEMIES && !enabled) practice_marks_clear();
    fprintf(stderr, "[practice] %s %s\n", option == PRACTICE_PROTECT ? "protection" :
            option == PRACTICE_THIRD ? "third person" : option == PRACTICE_ENEMIES ? "enemy markers" :
            option == PRACTICE_NO_RECOIL ? "no recoil" : option == PRACTICE_RESERVE ? "reserve" :
            option == PRACTICE_MAGAZINE ? "magazine" : option == PRACTICE_SPEED ? "movement speed" :
            option == PRACTICE_STREAKS ? "streaks" : option == PRACTICE_SKILLS ? "field upgrades" : "noclip",
            enabled ? "requested" : "off");
}

static void practice_reset(int block) {
    atomic_store(&practice, block ? PRACTICE_BLOCKED : 0);
    practice_marks_clear();
}
static int practice_network(void) { return lobby_hosting || rt_net_online || rt_lan_direct_ip; }

static void practice_begin(void) {
    if (practice_network()) { practice_reset(1); return; }
    practice_marks_clear();
    atomic_store(&practice_since, lab_now_ms());
    unsigned old = atomic_load(&practice);
    /* A lobby selection arms the next solo game. Never inherit an active match. */
    unsigned pending;
    do {
        pending = (old & ~PRACTICE_OPTIONS) ? 0 : old;
    } while (!atomic_compare_exchange_weak(&practice, &old, pending | PRACTICE_WAIT));
}

static void practice_lobby_event(const char *s) {
    if (!strncmp(s, "local-play:lan-lobby-start:", 27)) practice_reset(1);
    else if (!strcmp(s, "local-play:ready-again") || !strncmp(s, "local-play:rules-not-applied", 28) ||
             (!strncmp(s, "menu=MainMenuMobile;", 20) && (atomic_load(&practice) & (PRACTICE_READY | PRACTICE_BLOCKED))))
        practice_reset(practice_network());
}

static void practice_net_command(const char *cmd) {
    if (!strncmp(cmd, "join=", 5) || !strncmp(cmd, "net_join=", 9) ||
        !strncmp(cmd, "lobby_guest_stats=1", 19) || !strncmp(cmd, "lobby_hosting=1", 15) ||
        !strcmp(cmd, "online=1") || (!strncmp(cmd, "ip=", 3) && cmd[3]) ||
        (!strncmp(cmd, "net_host=", 9) && cmd[9] && strcmp(cmd + 9, "0")))
        practice_reset(1);
}

/* Include spectators and downed players: they need not have a live entity. */
static int practice_solo(void) {
    if (practice_network()) return 0;
    uint64_t party = IMG(0x5da2db8);
    if (*(uint8_t *)HP(party + 0x51ec9) && !*(uint8_t *)HP(party + 0x51ec8)) return 0;
    uint64_t clients = BR_RD64(IMG(0x5657e70));
    if (!clients || !BR_RD64(clients) || brd_is_bot(0)) return 0;
    for (int i = 1, n = brd_maxc(); i < n; ++i) {
        uint64_t cl = BR_RD64(clients + (uint64_t)i * 8);
        if (cl && *(volatile uint8_t *)HP(cl + 8) >= 2 && !brd_is_bot(i)) return 0;
    }
    return 1;
}

static int practice_show_enemies(void) {
    unsigned needed = PRACTICE_READY | PRACTICE_ENEMIES;
    return (atomic_load(&practice) & needed) == needed && !practice_network();
}

/* Called after the solo check, only for a living local player. Team zero
 * is free-for-all. Ignore unassigned clients during team transitions. */
static void practice_scan_enemies(uint64_t ps) {
    PracticeMarkers next = { .time = lab_now_ms() };
    const float *origin = HP(ps + 0x40);
    unsigned team = *(uint8_t *)HP(ps + 0x7bfc);
    for (int i = 1, n = brd_maxc(); i < n; i++) {
        uint64_t other;
        if (!brd_is_bot(i) || (sv.on && i < 64 && sv.parked[i]) || !brd_alive(i, &other)) continue;
        if (BR_RD32(other + 0x2c0) != i || *(uint8_t *)HP(other + 0x8824)) continue;
        unsigned side = *(uint8_t *)HP(other + 0x7bfc);
        if (team ? (!side || side == team) : side != 0) continue;
        const float *pos = HP(other + 0x40);
        float x = pos[0] - origin[0], y = pos[1] - origin[1], z = pos[2] - origin[2];
        float dist = __builtin_sqrtf(x*x + y*y + z*z) * 0.0254f;
        if (!(dist >= 0 && dist <= 150)) continue;
        int metres = (int)(dist + 0.5f), at = next.count;
        while (at && next.mark[at-1].metres > metres) --at;
        if (at == PRACTICE_MARK_LIMIT) continue;
        if (next.count < PRACTICE_MARK_LIMIT) ++next.count;
        for (int j = next.count-1; j > at; --j) next.mark[j] = next.mark[j-1];
        next.mark[at].slot = i;
        next.mark[at].metres = metres;
    }
    pthread_mutex_lock(&practice_mark_lock);
    if (practice_show_enemies()) practice_marks = next;
    pthread_mutex_unlock(&practice_mark_lock);
}

/* Omission clears the entire layer, including on stalled/ended matches.
 * Never truncate the shared settings table when there is little space. */
static void practice_enemy_cfg(char *cfg, size_t cap) {
    if (!practice_show_enemies()) return;
    pthread_mutex_lock(&practice_mark_lock);
    PracticeMarkers snap = practice_marks;
    pthread_mutex_unlock(&practice_mark_lock);
    if (!snap.count || lab_now_ms() - snap.time > 400 || !practice_show_enemies()) return;
    size_t len = strlen(cfg);
    if (len < 2 || cfg[len-1] != '}') return;
    char tail[32 + PRACTICE_MARK_LIMIT*16];
    int used = snprintf(tail, sizeof tail, "%sios_enemies={", len == 2 || cfg[len-2] == ',' ? "" : ",");
    for (int i = 0; i < snap.count; i++) {
        int n = snprintf(tail + used, sizeof tail - used, "{%d,%d},", snap.mark[i].slot, snap.mark[i].metres);
        if (n < 0 || (size_t)n >= sizeof tail - used) return;
        used += n;
    }
    if (len + used + 2 > cap) return;
    memcpy(cfg + len - 1, tail, (size_t)used);
    memcpy(cfg + len - 1 + used, "}}", 3);
}

/* The 3.10 local player script setters at 0x408e5f4 and 0x408c878
 * control recoilScale (percent) and viewKickScale (float). Use the same
 * fields on the local server only, without changing aim or weapon data.
 * Restore only owned values, never dereference the previous owner. */
static void practice_recoil(uint64_t ps, int enable) {
    const uint32_t bit = 0x2000;
    volatile uint32_t *flags = HP(ps + 0xcc4), *view = HP(ps + 0x1bdc);
    volatile uint8_t *scale = HP(ps + 0x50a1);
    if (ps != practice_kick.owner) practice_kick.owner = 0;
    if (enable) {
        if (!practice_kick.owner || !(*flags & bit) || *scale) {
            practice_kick.override_bit = *flags & bit;
            practice_kick.scale = *scale;
        }
        if (!practice_kick.owner || *view) practice_kick.view = *view;
        practice_kick.owner = ps;
        *scale = 0;
        *flags |= bit;
        *view = 0;
    } else if (practice_kick.owner) {
        if ((*flags & bit) && !*scale) {
            *scale = practice_kick.scale;
            *flags = (*flags & ~bit) | practice_kick.override_bit;
        }
        if (!*view) *view = practice_kick.view;
        practice_kick.owner = 0;
    }
}

/* The server encodes this multiplier into the predicted movement state
 * every frame. Scale the game's own value once, never compound it. */
static void practice_movement(uint64_t ps, int enabled) {
    volatile float *movement = HP(ps + 0x7b6c);
    if (practice_speed.owner != ps) practice_speed.owner = 0;
    float current = *movement;
    if (!enabled) {
        if (practice_speed.owner && current == practice_speed.applied) *movement = practice_speed.original;
        practice_speed.owner = 0;
        return;
    }
    if (!(current > 0.f && current <= 5.f)) { practice_speed.owner=0; return; }
    if (!practice_speed.owner || current != practice_speed.applied) practice_speed.original = current;
    practice_speed.owner = ps;
    float scaled = practice_speed.original * ((float)rt_practice_speed_percent() / 100.f);
    practice_speed.applied = scaled > 5.f ? 5.f : scaled;
    *movement = practice_speed.applied;
}

/* The engine evaluates client flags at 0x4078dd4 every server frame.
 * Bit 0 selects native noclip movement, including view and joystick input.
 * Leave pm_type and all flags belonging to other modes alone. */
static void practice_frame(uint64_t ent) {
    unsigned state = atomic_load(&practice);
    if (!(state & (PRACTICE_WAIT | PRACTICE_READY)) && !practice_owner && !practice_kick.owner && !practice_speed.owner) return;
    if (!ent || BR_RDU16(ent) != 0 || ent != sv_gents()) return;
    uint64_t ps = BR_RD64(ent + 0x168);
    if (!ps || BR_RD32(ps + 0x2c0) != 0) return;
    if (practice_owner != ps) practice_owner = 0;
    int pm = BR_RD32(ps + 0x10);
    int alive = BR_RD32(ent + 0x1d0) > 0 && (pm == 0 || (pm == 2 && practice_owner)) &&
                !*(uint8_t *)HP(ps + 0x8824) && !BR_RD64(ent + 0x328);
    if (state & (PRACTICE_WAIT | PRACTICE_READY)) {
        int solo = practice_solo();
        if (!solo && (state & PRACTICE_READY)) practice_reset(1);
        if (state & PRACTICE_WAIT) {
            if (lab_now_ms() - atomic_load(&practice_since) > 600000) practice_reset(0);
            else if (solo && alive && atomic_compare_exchange_strong(&practice, &state,
                         (state & PRACTICE_OPTIONS) | PRACTICE_READY))
                fprintf(stderr, "[practice] local server ready, slots=%d pm=%d\n", brd_maxc(), pm);
        }
    }
    state = atomic_load(&practice);
    if ((state & PRACTICE_NO_RECOIL) || practice_kick.owner)
        practice_recoil(ps, alive && (state & PRACTICE_READY) && (state & PRACTICE_NO_RECOIL) && !practice_network());
    if ((state & PRACTICE_SPEED) || practice_speed.owner)
        practice_movement(ps, alive && pm==0 && (state & PRACTICE_READY) && (state & PRACTICE_SPEED) &&
                          !(state & PRACTICE_NOCLIP) && !practice_network());
    if (practice_show_enemies()) {
        if (alive) practice_scan_enemies(ps);
        else practice_marks_clear();
    }
    volatile uint32_t *flags = (volatile uint32_t *)HP(ps + 0x866c);
    int fly = (state & PRACTICE_READY) && (state & PRACTICE_NOCLIP) && alive;
    if (fly && !(*flags & 3u)) {
        *flags |= 1u;
        practice_owner = ps;
        fprintf(stderr, "[practice] enabled noclip for player 0\n");
    } else if (!fly && practice_owner) {
        *flags &= ~1u;
        practice_owner = 0;
        fprintf(stderr, "[practice] restored player movement\n");
    }
#if WZM_DEV
    static int prev_pm = -1;
    if (prev_pm != pm) {
        fprintf(stderr, "[practice] pm=%d flags=%x hp=%d session=%d/%d local=%d enabled=%x\n",
                pm, *flags, BR_RD32(ent + 0x1d0), BR_RD32(ps + 0x76b0), BR_RD32(ps + 0x76b4),
                practice_solo(), state);
        prev_pm = pm;
    }
#endif
}

/* Use the same transition as the game's scripted camera. Scope ownership
 * to one living player state. Vehicle, downed and spectator cameras win. */
static int practice_camera(uint64_t ent, uint64_t *out) {
    static uint64_t camera_owner;
    unsigned state = atomic_load(&practice);
    int requested = (state & (PRACTICE_READY | PRACTICE_THIRD)) == (PRACTICE_READY | PRACTICE_THIRD);
    if (!requested && !camera_owner) return -1;
    if (!ent || BR_RDU16(ent) != 0 || ent != sv_gents()) return -1;
    uint64_t ps = BR_RD64(ent + 0x168);
    if (camera_owner != ps) camera_owner = 0;
    if (!ps || BR_RD32(ps + 0x2c0) != 0) return -1;
    int pm = BR_RD32(ps + 0x10);
    int active = (BR_RD32(ps + 0x28) & 0x20000) != 0;
    int enable = requested && BR_RD32(ent + 0x1d0) > 0 && (pm == 0 || pm == 2) &&
                 !*(uint8_t *)HP(ps + 0x8824) && !BR_RD64(ent + 0x328);
    *out = ps;
    if (enable && !active) { camera_owner = ps; return 1; }
    if (!enable && camera_owner) { camera_owner = 0; if (active) return 0; }
    return -1;
}

static int practice_protected(uint64_t target) {
    unsigned s = atomic_load(&practice);
    if ((s & (PRACTICE_READY | PRACTICE_PROTECT)) != (PRACTICE_READY | PRACTICE_PROTECT) ||
        !target || target != sv_gents() || BR_RDU16(target) != 0 ||
        BR_RD32(target + 0x1d0) <= 0 || !practice_solo()) return 0;
    uint64_t ps = BR_RD64(target + 0x168);
    if (!ps || BR_RD32(ps + 0x2c0) != 0) return 0;
    static unsigned dropped;
    if (dropped++ < 4) fprintf(stderr, "[practice] player damage blocked, hp=%d\n", BR_RD32(target + 0x1d0));
    return 1;
}

/* Both the predicted and the authoritative movement call the same acceleration
 * routine. For pm_type 2, 0x4593510 multiplies the normal analog wish speed
 * by 3, with a possible further 15x boost at 0x45935f0. Remove both without
 * changing input axes, camera direction, acceleration or the walking stats. */
float rt_practice_walk_speed(uint64_t move, float wish) {
    const unsigned needed = PRACTICE_READY | PRACTICE_NOCLIP;
    if (!move || !(wish > 0) || (atomic_load(&practice) & needed) != needed) return wish;
    uint64_t ps = BR_RD64(move + 8);
    if (!ps || BR_RD32(ps + 0x10) != 2 || BR_RD32(ps + 0x2c0) != 0) return wish;
    unsigned base = BR_RDU16(ps + 0x13a);
    if (!base) return wish;
    int fwd = abs(*(int8_t *)HP(move + 0x104)), side = abs(*(int8_t *)HP(move + 0x105));
    int vertical = abs((int)*(uint8_t *)HP(move + 0x14d) - (int)*(uint8_t *)HP(move + 0x14e));
    if (BR_RD64(move + 0x10) & (1u | 0x20000u)) vertical = 127;
    int axis = fwd > side ? fwd : side;
    if (vertical > axis) axis = vertical;
    if (axis > 127) axis = 127;
    float limit = (float)base * (float)axis / 127.f;
    float adjusted = wish / 3.f;
    if (adjusted > limit) adjusted = limit;
#if WZM_DEV
    static unsigned samples;
    if (__atomic_fetch_add(&samples, 1, __ATOMIC_RELAXED) < 6)
        fprintf(stderr, "[practice] noclip input=%d, wish=%.1f walk=%u output=%.1f\n", axis, wish, base, adjusted);
#endif
    return adjusted;
}
