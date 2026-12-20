// Solo training supported only by the native 202409120 in-process game server.
// Read the local client's player data on the game thread. Never cache a live
// player pointer across worlds and never operate on a remote-controlled match.
#include <math.h>
enum { kPracticeControls=PRACTICE_NOCLIP|PRACTICE_PROTECT|PRACTICE_THIRD|PRACTICE_ENEMIES|
    PRACTICE_NO_RECOIL|PRACTICE_RESERVE|PRACTICE_MAGAZINE|PRACTICE_SPEED };
static _Atomic bool ownMatch, hasHost;
static _Atomic unsigned gameSerial;
static void practiceScene(int previous,int scene) {
    if (scene==IOS_LOADING_MAP && previous==IOS_LOBBY) {
        ++gameSerial;
        ownMatch=true;
        hasHost=false;
    }
    if (scene==IOS_LOBBY && (previous==IOS_PLAYING || previous==IOS_LOADING_MAP)) {
        ownMatch=false;
        hasHost=false;
        lpFlags=0;
    }
}
typedef struct {
    uintptr_t actor;
    unsigned serial,last;
    int baseHealth,stock[15],capacity[15];
    unsigned short ammoKind[15],clipKind[15];
    uint32_t recoilBit;
    float kick,walk,adjusted;
    uint8_t recoil;
    bool camera,flying,protect,recoilOn,walking,engaged;
} PracticeState;
static PracticeState player;
enum { entitySize=0x6d8 };
typedef uint8_t *Record;
static inline Record objectAt(const void *address) {
    return __atomic_load_n((Record *)address,__ATOMIC_ACQUIRE);
}
static inline int get32(Record r,unsigned off) {
    int v;memcpy(&v,r+off,4);return v;
}
static inline uint16_t get16(Record r,unsigned off) {
    uint16_t v;memcpy(&v,r+off,2);return v;
}
static inline float numberAt(Record r,unsigned off) {
    float f;memcpy(&f,r+off,4);return f;
}
static inline void put32(Record r,unsigned off,int n) { memcpy(r+off,&n,4); }
static inline void putFloat(Record r,unsigned off,float n) { memcpy(r+off,&n,4); }
static bool isTrainingBot(Record c) {
    return c && get32(c,0xb360)==2 && objectAt(c+0x6b0)!=NULL;
}
enum { LocalSpectator = -1 };
static int privateRoster(Record *entities) {
    if (!ownMatch || lpScene!=IOS_PLAYING || !atomic_load(&active)) return 0;
    if (*(uint32_t *)(game+0x73db8ac)!=0 || *(uint32_t *)(game+0x739ac00)!=9) return 0;
    int count=*(int *)(game+0xbb5afb0);
    if (count<1 || count>68) return 0;
    Record first=objectAt((void *)(game+0xbb5afc0));
    if (!first || first[8]<2 || isTrainingBot(first)) return 0;
    for (int i=1;i<count;i++) {
        Record c=objectAt((void *)(game+0xbb5afc0+8*i));
        if (c && c[8]>=2 && !isTrainingBot(c)) return 0;
    }
    Record all=objectAt((void *)(game+0x68230b8));
    if (!all || get16(all,0)!=0) return 0;
    Record ps=objectAt(all+0x168);
    // When spectating a teammate the player state temporarily belongs to
    // another view. No actor is usable until the full check passes again.
    if (!ps || ps!=objectAt((void *)(game+0x68230c0)) || get32(ps,0x2c0)!=0) return LocalSpectator;
    if (get32(ps,0x10)<0 || get32(ps,0x10)>15) return 0;
    *entities=all;
    return count;
}
// Prime capacities from the real loadout, including magazine attachments.
// Equipment, grenades and single-use field upgrades are separate from ammo.
static void magazine(Record ps,unsigned flags) {
    for (int i=0;i<15;i++) {
        Record clip=ps+0x1314+0x7c*i, stock=ps+0xcfc+0x68*i;
        uint16_t kind=get16(clip,0), ammo=get16(stock,0);
        if (kind!=player.clipKind[i]) {player.clipKind[i]=kind;player.capacity[i]=0;}
        if (ammo!=player.ammoKind[i]) {player.ammoKind[i]=ammo;player.stock[i]=0;}
        if (kind && !get32(clip,0x60)) {
            int n=get32(clip,0x74);
            if (n>=2 && n<=300) player.capacity[i]=MAX(player.capacity[i],n);
            int capacity=player.capacity[i];
            if ((flags & PRACTICE_MAGAZINE) && capacity>1 && n>=0 && n<capacity)
                put32(clip,0x74,capacity);
            int left=get32(clip,0x78);
            if ((flags & PRACTICE_MAGAZINE) && left>0 && left<capacity)
                put32(clip,0x78,capacity);
        }
        if (ammo && !get32(stock,0x60)) {
            int n=get32(stock,0x64);
            if (n>=4 && n<=1500) player.stock[i]=MAX(player.stock[i],n);
            if ((flags & PRACTICE_RESERVE) && n>=0 && n<player.stock[i])
                put32(stock,0x64,player.stock[i]);
        }
    }
}
static void movement(Record ps,unsigned flags,int mode) {
    unsigned original=get32(ps,0x866c);
    if ((flags&PRACTICE_NOCLIP) && !(original&3U)) {
        put32(ps,0x866c,original|1U);player.flying=true;
    } else if (!(flags&PRACTICE_NOCLIP) && player.flying) {
        put32(ps,0x866c,original&~1U);player.flying=false;
    }
    unsigned view=get32(ps,0x28);
    if ((flags&PRACTICE_THIRD) && !(view&0x20000)) {
        put32(ps,0x28,view|0x20000);player.camera=true;
    } else if (!(flags&PRACTICE_THIRD) && player.camera) {
        put32(ps,0x28,view&~0x20000);player.camera=false;
    }
    float speed=numberAt(ps,0x7b6c);
    if ((flags&PRACTICE_SPEED) && mode==0 && !player.flying && speed>0 && speed<=5) {
        if (!player.walking || speed!=player.adjusted) player.walk=speed;
        player.adjusted=fminf(5,player.walk*(float)lpWalk/100.f);
        putFloat(ps,0x7b6c,player.adjusted);player.walking=true;
    } else if (player.walking) {
        if (speed==player.adjusted) putFloat(ps,0x7b6c,player.walk);
        player.walking=false;
    }
}
static void kick(Record ps,bool enabled) {
    int mask=get32(ps,0xcc4);
    if (enabled) {
        if (!player.recoilOn || !(mask&0x2000) || ps[0x50a1]) {
            player.recoilBit=mask&0x2000;player.recoil=ps[0x50a1];
        }
        if (!player.recoilOn || numberAt(ps,0x1bdc)!=0) player.kick=numberAt(ps,0x1bdc);
        player.recoilOn=true;
        ps[0x50a1]=0;put32(ps,0xcc4,mask|0x2000);putFloat(ps,0x1bdc,0);
    } else if (player.recoilOn) {
        if (!ps[0x50a1] && (mask&0x2000)) {
            ps[0x50a1]=player.recoil;
            put32(ps,0xcc4,(mask&~0x2000)|player.recoilBit);
        }
        if (numberAt(ps,0x1bdc)==0) putFloat(ps,0x1bdc,player.kick);
        player.recoilOn=false;
    }
}
static void protectPlayer(Record actor,bool enabled) {
    int hp=get32(actor,0x1d0);
    if (hp<=0) { player.protect=false; return; }
    if (enabled) {
        if (!player.protect || (hp<2000 && hp>0)) player.baseHealth=hp;
        if (hp<10000) put32(actor,0x1d0,10000);
        player.protect=true;
    } else if (player.protect) {
        if (hp>player.baseHealth && hp<=10000) put32(actor,0x1d0,player.baseHealth);
        player.protect=false;
    }
}
static int sendMarkers(GameUI *ui,Record all,int count,Record ps) {
    struct {int n,dist;} list[16];
    int n=0;
    for (int i=1;i<count;i++) {
        Record c=objectAt((void *)(game+0xbb5afc0+8*i));
        if (!isTrainingBot(c) || c[8]<2) continue;
        Record actor=all+i*entitySize,other=objectAt(actor+0x168);
        if (!other || get16(actor,0)!=i || get32(other,0x2c0)!=i || get32(actor,0x1d0)<=0 || other[0x8824]) continue;
        int ours=ps[0x7bfc],theirs=other[0x7bfc];
        if (ours ? (!theirs || theirs==ours):theirs!=0) continue;
        float x=numberAt(other,0x40)-numberAt(ps,0x40),y=numberAt(other,0x44)-numberAt(ps,0x44),z=numberAt(other,0x48)-numberAt(ps,0x48);
        float distance=sqrtf(x*x+y*y+z*z)*.0254f;
        if (!(distance>=0 && distance<=150)) continue;
        int at=n,d=(int)(distance+0.5f);
        while (at>0 && list[at-1].dist>d) at--;
        if (at==16) continue;
        if (n<16) n++;
        for (int j=n-1;j>at;j--) list[j]=list[j-1];
        list[at].n=i;list[at].dist=d;
    }
    char buffer[192]={0};
    size_t pos=0;
    for (int i=0;i<n;i++) pos+=snprintf(buffer+pos,sizeof buffer-pos,"%d/%d ",list[i].n,list[i].dist);
    api.pushString(ui,buffer);
    return 1;
}
#ifndef LP_MATCH_TUNING_TICK
#define LP_MATCH_TUNING_TICK(ready) ((void)(ready))
#endif
#ifndef LP_MATCH_TUNING_STOP
#define LP_MATCH_TUNING_STOP() ((void)0)
#endif
static int localPractice(GameUI *ui) {
    if (ui!=currentUI()) return 0;
    if (!ownMatch || lpScene!=IOS_PLAYING) { LP_MATCH_TUNING_STOP(); return 0; }
    Record entities=NULL;
    int count=privateRoster(&entities);
    if (count==LocalSpectator) {
        if (hasHost) report("local view suspended, awaiting redeployment");
        hasHost=false;
        player=(PracticeState){.serial=gameSerial,.engaged=player.engaged && player.serial==gameSerial};
        LP_MATCH_TUNING_TICK(false);
        return 0;
    }
    if (!count) {
        if (player.engaged && player.serial==gameSerial) {lpFlags=0;ownMatch=false;}
        LP_MATCH_TUNING_STOP();
        if (hasHost) {
            // Bot slots are populated in two passes, after the level enters
            // the loadout screen. Retain selection but apply nothing while
            // that initial list is incomplete. A roster change during play
            // immediately ends training for this world.
            hasHost=false;
            report("waiting for local roster");
        }
        return 0;
    }
    Record ps=objectAt(entities+0x168);
    if (!ps) return 0;
    int pm=get32(ps,0x10);
    bool alive=(pm==0 || (pm==2 && player.flying)) && get32(entities,0x1d0)>0 && !ps[0x8824] && !objectAt(entities+0x328);
    if (player.actor!=(uintptr_t)ps || player.serial!=gameSerial) {
        player=(PracticeState){.actor=(uintptr_t)ps,.serial=gameSerial};
    }
    if (alive) player.engaged=true;
    unsigned flags=alive ? (lpFlags&lpSupported):0;
    if (!hasHost || flags!=player.last) {
        report("local training slots=%d hp=%d pm=%d flags=%u",count,get32(entities,0x1d0),pm,flags);
        hasHost=true;
    }
    LP_MATCH_TUNING_TICK(true);
    player.last=flags;
    if (alive) magazine(ps,flags);
    movement(ps,flags,pm);
    protectPlayer(entities,(flags&PRACTICE_PROTECT)!=0);
    kick(ps,(flags&PRACTICE_NO_RECOIL)!=0);
    if (flags&PRACTICE_ENEMIES) return sendMarkers(ui,entities,count,ps);
    return 0;
}
