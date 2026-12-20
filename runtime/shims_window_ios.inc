/* shims_window_ios.inc - iOS UIKit/Metal window, multi-touch and MFi controller bridge.
 * Included by shims_window.c when WZM_IOS is defined (replaces shims_window_sdl.inc). */

extern const char *rt_setting(const char *, const char *, const char *);
extern int rt_setting_int(const char *, const char *, int);
extern void rt_ios_get_display(int *w, int *h, int *hz);
extern void *rt_ios_metal_layer(void);
extern int rt_ios_vk_surface(void *instance, uint64_t *surface);
extern int rt_ios_pad_read(int slot, uint16_t *buttons, float axes[6]);

static short GetAsyncKeyState(int vk) { (void)vk; return 0; }
static void lx_post_kbm_update(void) {}
static int lx_mouse_follow(float *cx, float *cy, float W, float H) { (void)cx; (void)cy; (void)W; (void)H; return 0; }
static void lx_pointer_to(float cx, float cy) { (void)cx; (void)cy; }
static void key_event(int down, WPARAM vk, LPARAM l) {
    int code = vk_to_android(vk); if (!code) return;
    RtInputEv e = { 0 }; e.type = RT_IN_KEY; e.action = down ? 0 : 1; e.id = code;
    e.scan = (int)((l >> 16) & 0xff); e.t_ms = e.due_ms = now_ms_();
    tq_add(&e);
}

static volatile int ios_ov_on = -1;
static int ios_ov_init(void) {
    int v = __atomic_load_n(&ios_ov_on, __ATOMIC_RELAXED);
    if (v < 0) {
        const char *e = getenv("WZM_OVERLAY");
        v = (e && *e) ? (strcmp(e, "0") != 0) : (rt_setting_int("overlay", "enabled", 1) != 0);
        __atomic_store_n(&ios_ov_on, v, __ATOMIC_RELAXED);
    }
    return v;
}
void rt_overlay_enable(int on) { __atomic_store_n(&ios_ov_on, on ? 1 : 0, __ATOMIC_RELAXED); }
int rt_overlay_enabled(void) { return ios_ov_init(); }

/* Called directly from WZMGameView touchesBegan/Moved/Ended/Cancelled on UIKit main thread */
unsigned rt_ios_touch_counts[IOS_TOUCH_COUNTERS];
void rt_ios_push_touch(RtInputEv *e, double sample_age) {
    if (e->action==0) rt_ios_count_touch(IOS_TOUCH_BEGAN);
    if (e->action==2) rt_ios_count_touch(IOS_TOUCH_MOVE);
    if (!__atomic_load_n(&tq_init, __ATOMIC_ACQUIRE)) return;
    e->from_uikit = 1;
    e->due_ms = e->t_ms = now_ms_();
    /* UIKit timestamps use system uptime. Retain the sample age without
     * assuming that system uptime and CLOCK_MONOTONIC have the same epoch. */
    if (sample_age > 0 && sample_age < 60) e->t_ms -= (int64_t)(sample_age * 1000.0);
    if (e->moved) {
        for (int i = 0; i < RT_MAX_PTR; ++i)
            if (e->moved & (1u << i)) fs_map(&e->move_x[i], &e->move_y[i]);
    } else {
        fs_map(&e->x, &e->y);
    }
    tq_add(e);
}

/* Called when WZMGameView drawable size changes (orientation / fold / unfold on iPhone Duo) */
void rt_ios_on_drawable_resize(int dw, int dh, int hz) {
    if (hz > 0) __atomic_store_n(&win_refresh_hz, hz, __ATOMIC_RELAXED);
    if (dw > 0 && dh > 0 && (dw != cl_w || dh != cl_h)) {
        if (cl_w > 0 && cl_h > 0) { fs_prev_w = cl_w; fs_prev_h = cl_h; }
        cl_w = dw; cl_h = dh;
        if (win_hwnd) win_resize_gen++;
    }
}

int rt_pad_read(int slot, uint16_t *buttons, float axes[6]) {
    return rt_ios_pad_read(slot, buttons, axes);
}

static void lx_display_config(const char *mode, int *sw, int *sh) {
    (void)mode;
    int dw = 0, dh = 0, hz = 60;
    rt_ios_get_display(&dw, &dh, &hz);
    win_borderless = 1;
    if (hz > 0) __atomic_store_n(&win_refresh_hz, hz, __ATOMIC_RELAXED);
    if (dw >= 320 && dh >= 200) {
        *sw = dw;
        *sh = dh;
        cl_w = dw;
        cl_h = dh;
    }
}

static void lx_window_open(void) {
    int dw = 0, dh = 0, hz = 60;
    rt_ios_get_display(&dw, &dh, &hz);
    if (dw >= 320 && dh >= 200) {
        win_w = dw; win_h = dh;
        cl_w = dw; cl_h = dh;
    }
    if (hz > 0) __atomic_store_n(&win_refresh_hz, hz, __ATOMIC_RELAXED);
    win_hwnd = rt_ios_metal_layer();
}

int rt_window_vk_instance_exts(const char **names, int max) {
    static const char *const exts[] = { "VK_KHR_surface", "VK_EXT_metal_surface" };
    int n = max < 2 ? max : 2;
    for (int i = 0; i < n; i++) names[i] = exts[i];
    return n;
}

int rt_window_vk_surface(void *instance, uint64_t *surface) {
    return rt_ios_vk_surface(instance, surface);
}
