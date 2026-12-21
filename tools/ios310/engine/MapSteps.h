// Milestones only. The mobile engine exposes lobby/scene transitions but no
// reliable overall byte count for native map loading.
#pragma once
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

enum MapStep { MapIdle, MapHost, MapPlayers, MapScene, MapReady };
typedef struct { enum MapStep step; int joined; } MapLoad;
static inline bool mapStepCanForce(enum MapStep step) {
    return step>=MapHost && step<=MapScene;
}
static inline bool mapForceShouldReset(enum MapStep step) {
    return step==MapIdle || step==MapReady;
}
static inline bool mapForceIsActive(unsigned currentGen,unsigned forcedGen) {
    return currentGen!=0 && forcedGen==currentGen;
}
// During deployment and spectator transitions there can be zero slots.
// Require the front end and a fresh UI binding before ending a match.
static inline bool mapReturnedToFront(const char *status,unsigned scene,unsigned map,int slots) {
    return scene==3 && map==0 && slots==0 && !strcmp(status,"binding");
}
static MapLoad mapStatus(MapLoad prior,const char *status) {
    if (strstr(status,"match=idle") || strstr(status,"match=error") || strstr(status,"menu error"))
        return (MapLoad){0};
    if (strstr(status,"game=1") || strstr(status,"ui=MobileIngame")) {
        if (prior.step) prior.step=MapReady;
        return prior;
    }
    if (strstr(status,"match=hosting") || strstr(status,"match=create"))
        return (MapLoad){MapHost,0};
    if (strstr(status,"match=start") || strstr(status,"match=loading")) {
        if (prior.step!=MapScene) prior.step=MapPlayers;
        const char *members=strstr(status," members=");
        if (members) {
            int joined=atoi(members+9);
            if (joined>=0 && joined<=128) prior.joined=joined;
        }
    } else if (prior.step==MapPlayers && (!strcmp(status,"wait") || !strcmp(status,"queued"))) {
        prior.step=MapScene;
    }
    return prior;
}
