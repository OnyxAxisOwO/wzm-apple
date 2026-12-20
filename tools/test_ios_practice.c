/* Host-only regression test. No game files, network sockets or iOS runtime.
 * clang -std=c11 -Wall -Wextra -Werror -Iruntime -fsanitize=address,undefined \
 *   tools/test_ios_practice.c -o /tmp/wzm-practice && /tmp/wzm-practice
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WZM_IOS 1
#ifndef WZM_DEV
#define WZM_DEV 0
#endif
#define HP(a) ((void *)(uintptr_t)(a))
#define ADDRESS(p) ((uint64_t)(uintptr_t)(p))
#define BR_RD32(a)  (*(volatile int32_t *)HP(a))
#define BR_RDU16(a) (*(volatile uint16_t *)HP(a))
#define BR_RD64(a)  (*(volatile uint64_t *)HP(a))

/* Mirror the server fields read by ios_practice.inc. The last slot is a
 * possible spectator, deliberately outside both a 12-player and a 64-slot scan. */
enum { SLOTS=68, LAST=SLOTS-1, HOST=0x51ec8, ACTIVE=0x51ec9 };
static uint8_t party[ACTIVE+1];
static uint64_t roster[SLOTS], clients;
static struct { uint8_t pad[8], state; int bot; } player[SLOTS];
static _Alignas(8) uint8_t entity[SLOTS][0x6d8], ps[SLOTS][0x8830];
static struct { int on; uint8_t parked[64]; } sv;
#define LOCAL ADDRESS(entity[0])
#define BOT ADDRESS(entity[1])
#define FLAGS(i) (*(uint32_t *)HP(ADDRESS(ps[i])+0x866c))
#define PM(i) BR_RD32(ADDRESS(ps[i])+0x10)
#define CLIENT_ID(i) BR_RD32(ADDRESS(ps[i])+0x2c0)
#define HP_LEFT(i) BR_RD32(ADDRESS(entity[i])+0x1d0)
#define OTHER_FLAGS 0xa1010440u

static volatile int lobby_hosting;
volatile int rt_net_online;
volatile uint32_t rt_lan_direct_ip;
static uint64_t now;
static uint64_t lab_now_ms(void) { return now; }
static int brd_maxc(void) { return SLOTS; }
static int brd_is_bot(int slot) { return roster[slot] && player[slot].bot; }
static int brd_alive(int slot, uint64_t *out) {
    *out = BR_RD64(ADDRESS(entity[slot])+0x168);
    return *out && HP_LEFT(slot)>0 && PM(slot)==0;
}
static uint64_t sv_gents(void) { return LOCAL; }
static uint64_t IMG(uint64_t addr) {
    switch (addr) {
    case 0x5da2db8: return ADDRESS(party);
    case 0x5657e70: return ADDRESS(&clients);
    default: abort();
    }
}
#include "ios_practice.inc"

static int failures;
#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "FAIL %s:%d: %s\n", __func__, __LINE__, #expr); failures++; \
} } while (0)

static void setup(void) {
    practice_reset(0);
    lobby_hosting = rt_net_online = rt_lan_direct_ip = 0;
    now = 1234;
    memset(entity, 0, sizeof entity);
    memset(ps, 0, sizeof ps);
    memset(party, 0, sizeof party);
    memset(&sv, 0, sizeof sv);
    memset(player, 0, sizeof player);
    memset(roster, 0, sizeof roster);
    party[HOST] = party[ACTIVE] = 1;
    clients = ADDRESS(roster);
    for (int i=0; i<2; ++i) {
        roster[i] = ADDRESS(&player[i]);
        player[i].state = 6;
        player[i].bot = i != 0;
        BR_RDU16(ADDRESS(entity[i])) = i;
        BR_RD64(ADDRESS(entity[i])+0x168) = ADDRESS(ps[i]);
        CLIENT_ID(i) = i;
        HP_LEFT(i) = 100;
        FLAGS(i) = OTHER_FLAGS;
    }
    practice_frame(LOCAL);  /* let the server release any previous ownership */
    CHECK(rt_practice_status() == 0 && !practice_protected(LOCAL));
    rt_practice_set(PRACTICE_PROTECT, 1);
    rt_practice_set(PRACTICE_NOCLIP, 1);
}

static void activate(void) {
    setup();
    practice_begin();
    practice_frame(LOCAL);
    CHECK(rt_practice_status() == (PRACTICE_READY | PRACTICE_PROTECT | PRACTICE_NOCLIP));
    CHECK(practice_protected(LOCAL) && FLAGS(0) == (OTHER_FLAGS | 1u));
}

static void local_only(void) {
    setup();
    /* Lobby choices may be armed but cannot take effect before a local start. */
    practice_frame(LOCAL);
    CHECK(!practice_protected(LOCAL) && FLAGS(0) == OTHER_FLAGS);
    practice_begin();
    practice_frame(0);
    practice_frame(BOT);
    CHECK((rt_practice_status() & PRACTICE_READY) == 0);
    PM(0) = 1;
    practice_frame(LOCAL);
    CHECK(!practice_protected(LOCAL) && FLAGS(0) == OTHER_FLAGS);
    PM(0) = 0;
    practice_frame(LOCAL);
    CHECK(practice_protected(LOCAL) && !practice_protected(0));
    CHECK(!practice_protected(BOT) && FLAGS(1) == OTHER_FLAGS);
    /* A stale copy of the local entity with the same IDs is not the owner. */
    BR_RDU16(BOT) = CLIENT_ID(1) = 0;
    practice_frame(BOT);
    CHECK(!practice_protected(BOT) && FLAGS(1) == OTHER_FLAGS);
    CLIENT_ID(0) = 1;
    CHECK(!practice_protected(LOCAL));
    CLIENT_ID(0) = 0;
    /* The engine can switch pm_type and set unrelated flags during flight. */
    PM(0) = 2;
    FLAGS(0) |= 0x20u;
    practice_frame(LOCAL);
    CHECK(FLAGS(0) == (OTHER_FLAGS | 0x21u));
    rt_practice_set(PRACTICE_NOCLIP, 0);
    practice_frame(LOCAL);
    CHECK(FLAGS(0) == (OTHER_FLAGS | 0x20u) && PM(0) == 2);
    CHECK(practice_protected(LOCAL));
    PM(0) = 0;
    rt_practice_set(PRACTICE_PROTECT, 0);
    rt_practice_set(PRACTICE_NOCLIP, 1);
    rt_practice_set(PRACTICE_BLOCKED, 1); /* invalid UI option */
    practice_frame(LOCAL);
    CHECK(!practice_protected(LOCAL) && FLAGS(0) == (OTHER_FLAGS | 0x21u));
    HP_LEFT(0) = 0;
    practice_frame(LOCAL);
    CHECK(FLAGS(0) == (OTHER_FLAGS | 0x20u));
}

static void ownership(void) {
    for (unsigned existing=1; existing<=3; ++existing) {
        setup();
        FLAGS(0) |= existing;
        practice_begin();
        practice_frame(LOCAL);
        CHECK(FLAGS(0) == (OTHER_FLAGS | existing));
        rt_practice_set(PRACTICE_NOCLIP, 0);
        practice_frame(LOCAL);
        CHECK(FLAGS(0) == (OTHER_FLAGS | existing));
    }
    activate();
    ps[0][0x8824] = 1; /* downed */
    practice_frame(LOCAL);
    CHECK(FLAGS(0) == OTHER_FLAGS);
    ps[0][0x8824] = 0;
    BR_RD64(LOCAL+0x328) = 1; /* attached to another entity */
    practice_frame(LOCAL);
    CHECK(FLAGS(0) == OTHER_FLAGS);
    BR_RD64(LOCAL+0x328) = 0;
    practice_frame(LOCAL);
    CHECK(FLAGS(0) == (OTHER_FLAGS | 1u));
    /* Never undo a different object's preexisting native noclip bit. */
    BR_RD64(LOCAL+0x168) = ADDRESS(ps[1]);
    CLIENT_ID(1) = 0;
    FLAGS(1) |= 1u;
    rt_practice_set(PRACTICE_NOCLIP, 0);
    practice_frame(LOCAL);
    CHECK(FLAGS(1) == (OTHER_FLAGS | 1u));
}

static void exit_tests(void) {
    const char *events[] = {"local-play:ready-again", "menu=MainMenuMobile;open=true;scene=true"};
    for (size_t i=0; i<sizeof events/sizeof *events; ++i) {
        activate();
        practice_lobby_event(events[i]);
        practice_frame(LOCAL);
        CHECK(rt_practice_status() == 0 && !practice_protected(LOCAL) && FLAGS(0) == OTHER_FLAGS);
    }
    setup();
    practice_begin();
    practice_lobby_event("local-play:rules-not-applied:scoreLimit:0:75");
    practice_frame(LOCAL);
    CHECK(rt_practice_status() == 0 && !practice_protected(LOCAL) && FLAGS(0) == OTHER_FLAGS);
    setup();
    practice_begin();
    now += 600001;
    practice_frame(LOCAL);
    CHECK(rt_practice_status() == 0 && !practice_protected(LOCAL) && FLAGS(0) == OTHER_FLAGS);
    activate();
    practice_begin(); /* a second match cannot inherit active switches */
    practice_frame(LOCAL);
    CHECK(!practice_protected(LOCAL) && FLAGS(0) == OTHER_FLAGS);
}

static void blocked(void) {
    CHECK(!practice_protected(LOCAL)); /* immediately, before the next frame */
    practice_frame(LOCAL);
    CHECK(rt_practice_status() == PRACTICE_BLOCKED && FLAGS(0) == OTHER_FLAGS);
    rt_practice_set(PRACTICE_NOCLIP, 1);
    rt_practice_set(PRACTICE_PROTECT, 1);
    CHECK(rt_practice_status() == PRACTICE_BLOCKED);
}

static void network_tests(void) {
    activate();
    practice_net_command("net_host=0");
    practice_net_command("lobby_hosting=0");
    practice_net_command("lobby_guest_stats=0");
    practice_net_command("ip=");
    CHECK(rt_practice_status() == (PRACTICE_READY | PRACTICE_PROTECT | PRACTICE_NOCLIP));
    const char *commands[] = {"join=0", "lobby_hosting=1", "lobby_guest_stats=1", "online=1",
                              "ip=192.168.1.24", "net_join=ff0123", "net_host=TEAM DEATHMATCH|MEAT|1|12|lobby"};
    for (size_t i=0; i<sizeof commands/sizeof *commands; ++i) {
        activate();
        practice_net_command(commands[i]);
        if (rt_practice_status()!=PRACTICE_BLOCKED) fprintf(stderr,"Unexpected state after %s\n",commands[i]);
        blocked();
    }
    activate();
    practice_lobby_event("local-play:lan-lobby-start:2:mp:0:0:0");
    blocked();
    for (int i=0; i<3; ++i) {
        setup();
        if (!i) lobby_hosting = 1;
        else if (i==1) rt_net_online = 1;
        else rt_lan_direct_ip = 0xc0a80118;
        practice_begin();
        blocked();
    }
    activate();
    party[HOST] = 0;
    blocked();
    activate();
    roster[LAST] = ADDRESS(&player[LAST]);
    player[LAST].state = 2; /* joining human, no entity, no HP */
    blocked();
    roster[LAST] = 0;
    practice_frame(LOCAL);
    CHECK(rt_practice_status() == PRACTICE_BLOCKED);
    activate();
    player[0].bot = 1;
    blocked();
    activate();
    clients = 0;
    blocked();
}

static void camera_tests(void) {
    uint64_t obj = 0;
    setup();
    rt_practice_set(PRACTICE_THIRD, 1);
    CHECK(practice_camera(LOCAL, &obj) == -1);
    practice_begin();
    practice_frame(LOCAL);
    CHECK(practice_camera(BOT, &obj) == -1);
    CHECK(practice_camera(LOCAL, &obj) == 1 && obj == ADDRESS(ps[0]));
    BR_RD32(obj + 0x28) |= 0x20000;
    CHECK(practice_camera(LOCAL, &obj) == -1);
    rt_practice_set(PRACTICE_THIRD, 0);
    CHECK(practice_camera(LOCAL, &obj) == 0);
    /* Already in third person when requested: leave the game's camera alone. */
    rt_practice_set(PRACTICE_THIRD, 1);
    CHECK(practice_camera(LOCAL, &obj) == -1);
    practice_reset(1);
    CHECK(practice_camera(LOCAL, &obj) == -1);
    BR_RD32(obj + 0x28) = 0;
    activate();
    rt_practice_set(PRACTICE_THIRD, 1);
    CHECK(practice_camera(LOCAL, &obj) == 1);
    BR_RD32(obj + 0x28) |= 0x20000;
    practice_net_command("join=1");
    CHECK(practice_camera(LOCAL, &obj) == 0);
}

static void marker_check(int visible) {
    char cfg[512] = "{a=1}";
    practice_enemy_cfg(cfg,sizeof cfg);
    CHECK(!strcmp(cfg,visible ? "{a=1,ios_enemies={{1,10},}}" : "{a=1}"));
}

static void marker_tests(void) {
    activate();
    *(float *)HP(ADDRESS(ps[1])+0x40) = 400;
    marker_check(0);
    rt_practice_set(PRACTICE_ENEMIES,1);
    practice_frame(LOCAL);
    marker_check(1); /* team zero, free-for-all */
    char small[6] = "{a=1}";
    practice_enemy_cfg(small,sizeof small);
    CHECK(!strcmp(small,"{a=1}"));
    ps[0][0x7bfc] = ps[1][0x7bfc] = 1;
    practice_frame(LOCAL); marker_check(0);
    ps[1][0x7bfc] = 2;
    practice_frame(LOCAL); marker_check(1);
    sv.on = sv.parked[1] = 1;
    practice_frame(LOCAL); marker_check(0);
    sv.on = 0;
    HP_LEFT(1) = 0;
    practice_frame(LOCAL); marker_check(0);
    HP_LEFT(1) = 100;
    ps[1][0x8824] = 1;
    practice_frame(LOCAL); marker_check(0);
    ps[1][0x8824] = 0;
    PM(0) = 5;
    practice_frame(LOCAL); marker_check(0);
    PM(0) = 0;
    *(float *)HP(ADDRESS(ps[1])+0x48) = 6000;
    practice_frame(LOCAL); marker_check(0);
    *(float *)HP(ADDRESS(ps[1])+0x48) = 0;
    practice_frame(LOCAL); marker_check(1);
    now += 401; marker_check(0);
    practice_frame(LOCAL); marker_check(1);
    rt_practice_set(PRACTICE_ENEMIES,0); marker_check(0);
    rt_practice_set(PRACTICE_ENEMIES,1); marker_check(0);
    practice_frame(LOCAL); marker_check(1);
    for (int i=2;i<=LAST;i++) {
        roster[i] = ADDRESS(&player[i]);
        player[i].bot = 1;
        player[i].state = 6;
        BR_RD64(ADDRESS(entity[i])+0x168) = ADDRESS(ps[i]);
        ps[i][0x7bfc] = 2;
        CLIENT_ID(i) = i;
        HP_LEFT(i) = 100;
        *(float *)HP(ADDRESS(ps[i])+0x40) = (SLOTS-i)*39.37f;
    }
    practice_frame(LOCAL);
    CHECK(practice_marks.count==16 && practice_marks.mark[0].slot==LAST);
    CHECK(practice_marks.mark[15].metres==15);
    player[LAST].bot = 0;
    practice_frame(LOCAL); marker_check(0);
    CHECK(rt_practice_status()==PRACTICE_BLOCKED);
    activate();
    rt_practice_set(PRACTICE_ENEMIES,1);
    practice_frame(LOCAL);
    practice_net_command("online=1"); marker_check(0);
}

static void test_recoil(void) {
    const int32_t active=0x2000, unrelated=0x8004;
    volatile int32_t *flags=HP(ADDRESS(ps[0])+0xcc4);
    volatile int32_t *view=HP(ADDRESS(ps[0])+0x1bdc);
    uint8_t *kick=&ps[0][0x50a1];
    activate();
    *flags=unrelated; *view=0x3f800000; *kick=100;
    ps[1][0x50a1]=68;
    rt_practice_set(PRACTICE_NO_RECOIL,1);
    practice_frame(BOT);
    CHECK(*kick==100 && ps[1][0x50a1]==68);
    practice_frame(LOCAL);
    CHECK(!*kick && !*view && *flags==(active|unrelated));
    *flags|=0x10;
    practice_frame(LOCAL);
    rt_practice_set(PRACTICE_NO_RECOIL,0);
    practice_frame(LOCAL);
    CHECK(*kick==100 && *view==0x3f800000 && *flags==(unrelated|0x10));
    *flags=unrelated|active; *kick=80; *view=0x3f400000;
    rt_practice_set(PRACTICE_NO_RECOIL,1);
    practice_frame(LOCAL);
    HP_LEFT(0)=0;
    practice_frame(LOCAL);
    CHECK(*kick==80 && *view==0x3f400000 && *flags==(unrelated|active));
    HP_LEFT(0)=100;
    practice_frame(LOCAL);
    CHECK(!*kick && !*view);
    practice_net_command("online=1");
    practice_frame(LOCAL);
    CHECK(*kick==80 && *view==0x3f400000 && *flags==(unrelated|active));
    CHECK(!practice_kick.owner && rt_practice_status()==PRACTICE_BLOCKED);
    activate();
    rt_practice_set(PRACTICE_NO_RECOIL,1);
    practice_frame(LOCAL);
    *kick=60; *view=0x3f000000; /* later game changes take priority */
    practice_lobby_event("local-play:ready-again");
    practice_frame(LOCAL);
    CHECK(*kick==60 && *view==0x3f000000 && !practice_kick.owner);
}

static void walk_speed(void) {
    _Alignas(8) uint8_t move[0x160] = {0};
    uint64_t addr = ADDRESS(move);
    BR_RD64(addr+8) = ADDRESS(ps[0]);
    activate();
    BR_RDU16(ADDRESS(ps[0])+0x13a) = 180;
    move[0x104] = 127;
    CHECK(rt_practice_walk_speed(addr, 540) == 540); /* ordinary walk */
    PM(0) = 2;
    CHECK(rt_practice_walk_speed(addr, 540) == 180);
    CHECK(rt_practice_walk_speed(addr, 8100) == 180); /* 15x boost */
    move[0x104] = 64;
    CHECK(rt_practice_walk_speed(addr, 270) == 90);
    move[0x104] = 0;
    move[0x105] = (uint8_t)-127;
    CHECK(rt_practice_walk_speed(addr, 540) == 180);
    move[0x105] = 0;
    move[0x14d] = 127;
    CHECK(rt_practice_walk_speed(addr, 540) == 180);
    CLIENT_ID(0) = 1;
    CHECK(rt_practice_walk_speed(addr, 540) == 540);
    CLIENT_ID(0) = 0;
    practice_reset(1);
    CHECK(rt_practice_walk_speed(addr, 540) == 540);
}

int main(void) {
    local_only();
    ownership();
    exit_tests();
    network_tests();
    camera_tests();
    marker_tests();
    test_recoil();
    walk_speed();
    if (failures) { fprintf(stderr, "FAIL: %d practice check(s)\n", failures); return 1; }
    puts("PASS: local practice ownership, toggles, match cleanup and network isolation");
    return 0;
}
