/* Match hardware independently of the Android quality preferences. */
static int ios_base_shader(unsigned nonbindless, unsigned nofp16, unsigned feature, unsigned optional) {
    for (unsigned index = 0; index < 10; ++index) {
        uint64_t row = IMG(0x5564a28) + index * 0x38u;
        if (ld8(row + 0x28) != nonbindless || ld8(row + 0x29) != nofp16 ||
            ld8(row + 0x2e) != feature || (ld8(row + 0x2f) && !optional)) continue;
        if (ld32(row + 8) == UINT32_MAX) return (int)index;
    }
    return -1;
}

/* 3.10 may request a fixed Android shader variant which the Metal device
 * cannot use. Mirror the three capability checks at 0x2922d68..0x2922d78.
 * Keep the user's graphics settings and the tables intact. */
static int ios_shader_variant(Ctx *c) {
    unsigned table = (uint32_t)c->x[0];
    if (table > 1) return 0;
    Ctx saved = *c;
    uint64_t sp = c->sp - 0x480; /* original selector's aligned frame */
    c->sp = sp;
    c->x[0] = 0x0d9f45b13576587bull;
    c->x[30] = IMG(0x2922c80);
    rt_call(c, IMG(0x143b948));
    if (c->sp != sp) return 1; /* propagate guest unwind */
    unsigned requested = (uint32_t)c->x[0];
    unsigned count = table ? 8u : 10u;
    int fixed = requested < count;
    if (table && !fixed) { *c = saved; return 0; }
    uint64_t video = ld64(IMG(0x5657488));
    if (!video) { *c = saved; return 0; }
    unsigned nonbindless = ld8(IMG(0x6975ec8) + 0x128) != 0;
    unsigned feature = (ld32(video + 0x39c) >> 14) & 1;
    unsigned optional = ld8(video + 0xe980) & 1;
    unsigned nofp16 = ld8(IMG(0x6975ec8) + 0x140) != 0;
    if (fixed) {
        uint64_t row = IMG(table ? 0x5564868 : 0x5564a28) + 0x38u * requested;
        if ((!nonbindless || ld8(row + 0x28)) && ld8(row + 0x2e) == feature &&
            (!ld8(row + 0x2f) || optional)) { *c = saved; return 0; }
    }

    /* Reproduce 0x2922cb0 for BOTH automatic requests and rejected fixed
     * requests. A return of 10 leaves the active index at UINT32_MAX in
     * 0x2923220. The zone loader then indexes the table with it (0x29223d0). */
    c->x[0] = sp + 0x18;
    c->x[30] = IMG(0x2922cb8);
    rt_call(c, IMG(0x2923068));
    if (c->sp != sp) return 1;
    c->x[0] = sp + 0x18;
    c->x[1] = table;
    c->x[30] = IMG(0x2922cc4);
    rt_call(c, IMG(0x2922494));
    if (c->sp != sp) return 1;
    unsigned selected = (uint32_t)c->x[0];
    *c = saved;
#ifdef WZM_IOS
    int compat_fallback = fixed && rt_ios_startup_compat();
    const char *plat = "iOS";
#else
    int compat_fallback = 0;
    const char *plat = "macOS";
#endif
    if (!table && (selected >= count || compat_fallback)) {
        int base = ios_base_shader(nonbindless, nofp16, feature, optional);
        if (base >= 0) {
            c->x[0] = (unsigned)base;
            fprintf(stderr,"[gfx] %s shader fallback table=0 requested=%u fixed=%d caps=%u/%u/%u nofp16=%u ranked=%u\n",
                    plat, fixed ? requested : count, base, nonbindless, feature, optional, nofp16, selected);
            return 1;
        }
    }
    c->x[0] = selected;
    fprintf(stderr,"[gfx] %s shader %s table=%u requested=%u auto=%u caps=%u/%u/%u nofp16=%u\n",
            plat, fixed ? "fallback" : "automatic", table, fixed ? requested : count, selected,
            nonbindless, feature, optional, nofp16);
    return 1;
}
