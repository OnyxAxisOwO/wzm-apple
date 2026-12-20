/* 3.10 allocates four empty PMem descriptors inside the sparse paged pool
 * before it reserves the database. Reassign capacity to DB and streams.
 * Repartition once at startup, never move an existing allocation. */
static uint64_t ios_db_extra;
static uint64_t ios_stream_extra;
/* The fixed 1550 MiB reservation and both 16 KiB page counts have to
 * change together. The loader installs this allocator before other users. */
static int ios_virtual_init(Ctx *c, uint64_t off) {
    static __thread int nested;
    if (!ios_stream_extra || nested) return 0;
    nested = 1;
    rt_call(c, IMG(off));
    nested = 0;
    uint64_t allocator=IMG(0x713b8f8);
    uint32_t pages=(uint32_t)(((1550ull << 20)-ios_stream_extra)>>14);
    st32(allocator,pages);
    st32(allocator+0x1c,pages);
    fprintf(stderr,"[mm] iOS Mem_Virtual ready: %u pages (%u MiB)\n",pages,pages>>6);
    return 1;
}
static void ios_virtual_reserve(Ctx *c) {
    if (ios_stream_extra && c->x[30]==IMG(0x1717234) && c->x[0]==(1550ull<<20) &&
        c->x[1]==0x4000 && (uint32_t)c->x[3]==1) c->x[0]-=ios_stream_extra;
}
static void ios_compact_pmem(void) {
    extern uint64_t rt_ios_shrunk_pool_size(void);
    uint64_t size = rt_ios_shrunk_pool_size();
    const int tight = size == (4096ull << 20);
    if (ios_db_extra || (!tight && size < (4608ull << 20))) return;
    const uint64_t desc = IMG(0x713aa20), base = ld64(IMG(0x7114f90));
    const unsigned original[] = {600, 1550, 256, 64};
    const unsigned compact[] = {tight ? 224u : 256u, tight ? 1518u : 1550u, 256, 64};
    uint64_t regions[4], pos = base;
    for (int i = 0; i < 4; ++i) {
        uint64_t ref = desc + 0x338 + 0x340 * i, r = ld64(ref);
        if (r != desc + 0xd10 + 24*i || ld64(r) != pos ||
            ld64(r + 8) != ((uint64_t)original[i] << 20) || ld64(ref + 8)) {
            fprintf(stderr, "[mm] unexpected PMem region %d, keeping stock layout\n", i);
            return;
        }
        regions[i] = r;
        pos += ld64(r + 8);
    }
    if (ld64(IMG(0x7114fa8)) != pos-base) return;
    pos = base;
    for (int i = 0; i < 4; ++i) {
        uint64_t length = (uint64_t)compact[i] << 20;
        st64(regions[i], pos);
        st64(regions[i]+8, length);
        pos += length;
    }
    ios_db_extra = (tight ? 296ull : 344ull) << 20;
    ios_stream_extra = (uint64_t)(original[1]-compact[1]) << 20;
    st64(IMG(0x7114fa8), pos-base);
    fprintf(stderr, "[mm] iOS PMem reserved %llu MiB, reallocating %llu MiB to DB Zone, %u MiB to streams\n",
            (pos-base)>>20, ios_db_extra>>20, tight ? 160u : 0u);
}

static int ios_pmem_init(Ctx *c, uint64_t off) {
    static __thread int nested;
    if (nested) return 0;
    nested = 1;
    rt_call(c, IMG(off));
    nested = 0;
    ios_compact_pmem();
    return 1;
}
