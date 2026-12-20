// Use an empty game image and two synthetic roster entries. No device required.
#include <assert.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../runtime/ios_practice.h"

#define MAX(a,b) ((a)>(b)?(a):(b))
#define report(...) ((void)0)
typedef int GameUI;
static GameUI menu;
static GameUI *currentUI(void) {return &menu;}
static struct {void (*pushString)(GameUI *,const char *);} api;
static uint8_t *game;
static _Atomic int active,lpScene;
static _Atomic unsigned lpFlags,lpSupported,lpWalk;
enum { IOS_STARTUP, IOS_LOBBY, IOS_LOADING_MAP, IOS_PLAYING };
#include "engine/Drills.inc"

static void point(Record base, size_t offset, Record value) {
    memcpy(base+offset,&value,sizeof value);
}
int main(void) {
    static _Alignas(8) uint8_t first[0xb380],second[0xb380],actor[entitySize],local[0x8900],spectator[0x8900];
    game=calloc(1,0xbb5b200);
    assert(game);
    active=1;lpSupported=kPracticeControls;
    practiceScene(IOS_LOBBY,IOS_LOADING_MAP);
    lpScene=IOS_PLAYING;
    put32(game,0x739ac00,9);
    put32(game,0xbb5afb0,2);
    point(game,0xbb5afc0,first);
    point(game,0xbb5afc8,second);
    first[8]=second[8]=2;
    put32(second,0xb360,2);
    point(second,0x6b0,second);
    point(game,0x68230b8,actor);
    point(game,0x68230c0,local);
    point(actor,0x168,local);
    put32(actor,0x1d0,100);
    localPractice(&menu);
    assert(hasHost && ownMatch && player.engaged);
    unsigned serial=gameSerial;
    point(actor,0x168,spectator);
    localPractice(&menu);
    assert(!hasHost && ownMatch && !player.actor);
    point(actor,0x168,NULL);
    localPractice(&menu);
    assert(!hasHost && ownMatch);
    point(actor,0x168,local);
    localPractice(&menu);
    assert(hasHost && ownMatch && gameSerial==serial);
    // A foreign roster entry during the transition must end the session.
    point(actor,0x168,spectator);
    localPractice(&menu);
    put32(second,0xb360,0);
    localPractice(&menu);
    assert(!ownMatch && !hasHost);
    put32(second,0xb360,2);
    point(actor,0x168,local);
    localPractice(&menu);
    assert(!ownMatch && !hasHost);
    practiceScene(IOS_PLAYING,IOS_LOBBY);
    free(game);
    return 0;
}
