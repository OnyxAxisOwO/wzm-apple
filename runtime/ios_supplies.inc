/* Included by the local practice server. No retained pointers to the game. */
enum { PRACTICE_AMMO_SLOTS = 15 };
typedef struct {
    unsigned char weapon[0x64];
    int capacity;
} PracticeMagazine;

static void practice_ammo(Ctx *c, uint64_t ps, unsigned mode) {
    static PracticeMagazine slots[PRACTICE_AMMO_SLOTS];
    static uint64_t lastOwner;
    if (lastOwner!=ps) { memset(slots,0,sizeof slots); lastOwner=ps; }
    /* 0x1033924 looks up the two hand counts in the 0x7c-byte clip
     * records. Read the actual weapon capacity, including attachments,
     * only when a slot changes. Never turn equipment into a firearm. */
    for (int i=0;i<PRACTICE_AMMO_SLOTS;i++) {
        uint64_t clip=ps+0x1314+i*0x7c;
        if (!BR_RDU16(clip)) { slots[i].capacity=0; continue; }
        PracticeMagazine *slot=&slots[i];
        if (!slot->capacity || memcmp(slot->weapon,HP(clip),sizeof slot->weapon)) {
            memcpy(slot->weapon,HP(clip),sizeof slot->weapon);
            slot->capacity=-1;
            if (BR_RD32(clip+0x60)!=0 || !br_firearm(c,clip)) continue;
            int size=(int)lab_call(c,0x46d0a78,ps,clip,0,0);
            if (size>0 && size<=1023) slot->capacity=size;
        }
        int size=slot->capacity;
        if (size<1) continue;
        if (mode & PRACTICE_RESERVE) {
            uint64_t stock=lab_call(c,0x1034a54,ps,clip,0,0);
            if (stock>=ps+0xcfc && stock<ps+0x1314 && (stock-ps-0xcfc)%0x68==0) {
                int n=BR_RD32(stock+0x64);
                if (n>=0 && n<size) BR_RD32(stock+0x64)=size;
            }
        }
        if (mode & PRACTICE_MAGAZINE) {
            int n=BR_RD32(clip+0x74);
            if (n>=0 && n<size) BR_RD32(clip+0x74)=size;
            int left=BR_RD32(clip+0x78);
            if (left>0 && left<size) BR_RD32(clip+0x78)=size;
        }
    }
}

#if WZM_DEV
/* Local play reward behavior check, removed after the device run. */
static void inspect_training_rewards(Ctx *c,uint64_t ps,unsigned mode) {
    if (!getenv("WZM_AIR_VALIDATE")) return;
    static const char *keys[]={"ui_super_progress","ui_super_state","ui_score_streak_available_1","ui_score_streak_available_2","ui_score_streak_available_3","ui_score_streak_index_1","ui_score_streak_index_2","ui_score_streak_index_3","ui_score_streak_selected_slot","ui_score_streak","ui_super_ref","ui_killstreak_controls","ui_mobile_killstreak_is_deploying"};
    static int indices[16]; static uint64_t next; static unsigned n;
    if (lab_now_ms()<next) return;
    next=lab_now_ms()+250;
    uint32_t vals[16]={0}; uint64_t defs[16]={0};
    BrSave old; br_save(c,&old);
    for (unsigned i=0;i<sizeof(keys)/sizeof(keys[0]);i++) {
        if(n==0) indices[i]=(int)lab_call(c,0x131b4f8,(uint64_t)(uintptr_t)keys[i],0,0,0);
        int idx=indices[i];
        if (idx<0 || idx>=2048)continue;
        uint64_t d=IMG(0x6124880)+(uint64_t)idx*48; defs[i]=d;
        if (!(ld8(d+40)&6)) continue;
        lab_call(c,0x238bc70,idx,0,ps,(uint64_t)(uintptr_t)&vals[i]);
        if(n==0) fprintf(stderr,"[omni-test] %s idx=%d flags=%x type=%d min=%d max=%d value=%x size=%u ofs=%u\n",keys[i],idx,ld8(d+40),ld8(d+41),BR_RD32(d+16),BR_RD32(d+20),vals[i],BR_RD32(d+32),BR_RD32(d+36));
    }
    if(n++%4==0)fprintf(stderr,"[reward-test] meter=%x st=%d avail=%d,%d,%d indexes=%d,%d,%d sel=%d count=%d ref=%d busy=%d/%d\n",vals[0],vals[1],vals[2],vals[3],vals[4],vals[5],vals[6],vals[7],vals[8],vals[9],vals[10],vals[11],vals[12]);
    for(int i=0;i<5;i++) {
        uint64_t d=defs[i]; if(!d || !(ld8(d+40)&6) || !vals[10])continue;
        if(i<2 && (!(mode&PRACTICE_SKILLS) || (vals[1]!=1 && vals[1]!=2)))continue;
        if(i==1 && vals[1]==2)continue;
        if(i==0 && vals[0]==0x3f800000)continue;
        if(i>=2 && (!(mode&PRACTICE_STREAKS) || vals[i]!=1 || !vals[i+3] || vals[11] || vals[12]))continue;
        unsigned w=i==0?0x3f800000:2;
        lab_call(c,0x238c078,indices[i],0,ps,(uint64_t)(uintptr_t)&w);
    }
    if ((mode&PRACTICE_SKILLS) && (vals[1]==1 || vals[1]==2) && vals[10]) {
        uint64_t map=lab_call(c,0x3f97164,0,0,0,0);
        uint64_t ent=map ? BR_RD64(map+8) : 0;
        uint64_t lim=BR_RD64(IMG(0x5657ea8));
        if (ent && lim) for(int i=0;i<15;i++) {
            unsigned h=BR_RDU16(ps+0x964+2*i);
            if (!h || h>=BR_RDU16(lim) || *(uint8_t*)HP(ps + 0x98e + 0x34*i)!=3)continue;
            unsigned id=BR_RDU16(br_inv(ent,h)); if(!id) continue;
            for(int j=0;j<15;j++) {
                uint64_t clip=ps+0x1314+0x7c*j;
                if (BR_RDU16(clip)==id && !BR_RD32(clip+0x74)) {
                    BR_RD32(clip+0x74)=1;
                    fprintf(stderr,"[super-test] recharged field index %d weapon id %d slot %d\n",i,id,j);
                }
            }
        }
    }
    if ((mode&PRACTICE_STREAKS)&&n<3 && defs[8] && !vals[8]) {
        unsigned j=2;lab_call(c,0x238c078,indices[8],0,ps,(uint64_t)(uintptr_t)&j);
    }
    br_load(c,&old);
}
#endif
static void practice_supplies(Ctx *c, uint64_t ent) {
    unsigned mode=rt_practice_status();
    if (!(mode&PRACTICE_READY) || !(mode&(PRACTICE_MAGAZINE|PRACTICE_RESERVE|PRACTICE_SKILLS|PRACTICE_STREAKS)) ||
        !ent || BR_RDU16(ent)!=0 || ent!=sv_gents() || BR_RD32(ent+0x1d0)<=0 || BR_RD64(ent+0x328) ||
        practice_network()) return;
    uint64_t ps=BR_RD64(ent+0x168);
    if (!ps || BR_RD32(ps+0x2c0)!=0 || *(uint8_t *)HP(ps+0x8824)) return;
    int pm=BR_RD32(ps+0x10);
    if (pm!=0 && !(pm==2 && practice_owner==ps)) return;
#if WZM_DEV
    inspect_training_rewards(c,ps,mode);
#endif
#if WZM_DEV
    if (getenv("WZM_AIR_VALIDATE")) {
        static uint64_t next,seq;
        if (lab_now_ms()>=next) {
            next=lab_now_ms()+800;
            int t=++seq;
            fprintf(stderr,"[train-test] %d status=%x move=%.2f/%.2f packed=%d v=%.1f %.1f slot=%u field=%u,%u off=%u,%u,%u\n",t,mode,(double)*(float*)HP(ps+0x7b6c),(double)*(float*)HP(ps+0x7b70),BR_RD32(ps+0x518),*(float*)HP(ps+0x4c),*(float*)HP(ps+0x50),BR_RDU16(ps+0xcb8),BR_RDU16(ps+0x110),BR_RDU16(ps+0x112),BR_RDU16(ps+0xc90),BR_RDU16(ps+0xc94),BR_RDU16(ps+0xc98));
            if (t<4 || t%8==0) {
                for(int j=0;j<15;j++) {
                    uint64_t s=ps+0xcfc+0x68*j,l=ps+0x1314+0x7c*j;
                    if(BR_RDU16(s)||BR_RDU16(l)) fprintf(stderr,"[ammo-test] %d stock=%u/%d qty=%d clip=%u/%d qty=%d,%d\n",j,BR_RDU16(s),BR_RD32(s+0x60),BR_RD32(s+0x64),BR_RDU16(l),BR_RD32(l+0x60),BR_RD32(l+0x74),BR_RD32(l+0x78));
                    uint16_t handle=BR_RDU16(ps+0x964+2*j);
                    if (handle) { uint64_t w=ps+0x984+j*0x34;
                        fprintf(stderr,"[equip-test] %d handle=%u slot=%u id=%u charge=%x,%x,%x,%x,%x,%x,%x,%x,%x,%x\n",j,handle,BR_RDU16(w),BR_RDU16(w+2),BR_RD32(w+4),BR_RD32(w+8),BR_RD32(w+12),BR_RD32(w+16),BR_RD32(w+20),BR_RD32(w+24),BR_RD32(w+28),BR_RD32(w+32),BR_RD32(w+36),BR_RD32(w+40)); }
                }
                for (int j=0;j<7;j++) fprintf(stderr,"[slots-test] %d type=%u param=%u\n",j,BR_RD32(ps+0x1b80+4*j),BR_RDU16(ps+0x1b9c+2*j));
            }
        }
    }
#endif
    if (mode & (PRACTICE_MAGAZINE|PRACTICE_RESERVE)) {
        BrSave save; br_save(c,&save);
        practice_ammo(c,ps,mode);
        br_load(c,&save);
    }
}
