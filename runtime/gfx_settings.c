/* gfx_settings.c - the PC graphics settings behind the in-game ADVANCED GRAPHICS menu (recomp_lab/wzmGraphics.lua).
 *
 * The menu sends "key=value" commands (lab_offline.c picks them up from the Lua side); each one is checked against
 * the table below, stored with rt_setting_set, written to wzm_settings.ini and applied:
 *   render_scale   [graphics] 0 (the game's own choice) or 25..100 % of the window   live: asks the engine for a resize
 *   upscaler       [graphics] fsr1 | linear                                           live (shims_vulkan.c, at present)
 *   fsr_sharpness  [graphics] 0..2 (RCAS stops, 0 = sharpest)                         live (shims_vulkan.c)
 *   fps_limit      [graphics] 0 (the game's own 30 menu / 60 match) or 30..1000       live (hook 0x209f6f0, below)
 *   vsync          [graphics] 1 FIFO | 0 mailbox/immediate                            next swapchain (resolution change or restart)
 *   anisotropy     [graphics] 0 | 2 | 4 | 8 | 16                                      samplers created after the change (restart)
 *   overlay        [overlay] enabled 0 | 1                                            live
 * Values the menu shows come from rt_gfx_cfg_lua(). */
#include "rt.h"
#ifdef WZM_IOS
#include "ios_loading.h"
#include <sys/sysctl.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <pthread.h>

extern const char *rt_setting(const char *sec, const char *key, const char *def);
extern int rt_setting_int(const char *sec, const char *key, int def);
extern double rt_setting_num(const char *sec, const char *key, double def);
extern int rt_setting_set(const char *sec, const char *key, const char *val);
extern int rt_settings_save(void);
extern int rt_settings_gen(void);
extern void rt_overlay_enable(int on);
extern const char *rt_game_lang(void);
#ifdef __APPLE__
extern int rt_overlay_enabled(void);
extern void rt_vk_frame_stats2(double *fps, double *avg, double *mx);
extern int rt_vk_frame_times(float *out, int n);
extern void rt_vk_render_size(int *w, int *h);
extern double rt_cpu_percent(int k, int *ncores);
extern void rt_mem_numbers(double *priv_mb, double *ws_mb);
#endif

/* Every graphics option of the port (also in the launcher, tools/launcher/wzm_launcher.c). kind 0 int, 1 number, 2 word;
 * def = value when the ini has none (must match the code that reads it); clear = a negative value removes the key
 * (the game's own value; [dvars] overrides stay applied until the next start). */
typedef struct { const char *key, *sec, *ini; int kind; double lo, hi; const char *words, *def; int clear; } GfxKey;
static const GfxKey KEYS[] = {
    /* display */
#ifdef __APPLE__
    { "render_scale",  "graphics", "render_scale",  0, 0, 100, NULL, "100", 0 },
#else
    { "render_scale",  "graphics", "render_scale",  0, 0, 100, NULL, "0", 0 },
#endif
    { "upscaler",      "graphics", "upscaler",      2, 0, 0, "fsr1 linear", "fsr1", 0 },
    { "fsr_sharpness", "graphics", "fsr_sharpness", 1, 0, 2, NULL, "0.25", 0 },
    { "fps_limit",     "graphics", "fps_limit",     0, 0, 1000, NULL, "0", 0 },
    { "frame_gen",     "graphics", "frame_gen",     0, 0, 1, NULL, "0", 0 },   /* frame generation: Android wzm_android.js [framegen]; PC shims_vulkan.c [pcfg] (AMD FSR frame generation) */
    { "asr_quality",   "graphics", "asr_quality",   0, 1, 2, NULL, "1", 0 },   /* Android only: ARM ASR shader quality (3 = PERFORMANCE dropped: stripes on Mali, +2 fps) (wzm_android.js [asr]) */
#if defined(__APPLE__) && !defined(WZM_IOS)
    { "vsync",         "graphics", "vsync",         0, 0, 1, NULL, "0", 0 },
#else
    { "vsync",         "graphics", "vsync",         0, 0, 1, NULL, "1", 0 },
#endif
    { "frame_pacing",  "graphics", "frame_pacing",  0, 0, 1, NULL, "0", 0 },
    { "overlay",       "overlay",  "enabled",       0, 0, 1, NULL, "1", 0 },
    { "skip_game_graphics", "game", "skip_game_graphics", 0, 0, 1, NULL, "1", 0 },   /* Graphics in the game's settings opens ADVANCED GRAPHICS directly */
#ifdef __APPLE__
    { "language",      "game",     "language",      2, 0, 0, "auto en zh", "auto", 0 },
#else
    { "language",      "game",     "language",      2, 0, 0, "auto en zh", "en", 0 },
#endif
#ifdef WZM_IOS
    { "menu_style",    "game",     "menu_style",    2, 0, 0, "pc mobile", "mobile", 0 },
    { "hud_style",     "game",     "hud_style",     2, 0, 0, "console mobile", "mobile", 0 },
#else
    { "menu_style",    "game",     "menu_style",    2, 0, 0, "pc mobile", "pc", 0 },
    { "hud_style",     "game",     "hud_style",     2, 0, 0, "console mobile", "console", 0 },   /* in-match HUD: the game's console HUD (wzmGraphics.lua G.hudTick) or the touch HUD */   /* main menu layout: PC-style (wzmGraphics.lua G.pcHub) or the game's mobile hub */
#endif
    /* the game's own Graphics page (unlocked by wzmGraphics.lua), -1 = the game's own value; re-applied at start-up */
    { "game_visual_quality",  "game_graphics", "visual_quality",  0, -1, 5, NULL, "-1", 0 },
    { "game_shadow_quality",  "game_graphics", "shadow_quality",  0, -1, 2, NULL, "-1", 0 },
    { "game_fps_target",      "game_graphics", "fps_target",      0, -1, 3, NULL, "-1", 0 },
    { "game_resolution_mode", "game_graphics", "resolution_mode", 0, -1, 2, NULL, "-1", 0 },
    { "game_upscaling",       "game_graphics", "upscaling",       0, -1, 1, NULL, "-1", 0 },
    { "game_aa",              "game_graphics", "anti_aliasing",   0, -1, 1, NULL, "-1", 0 },   /* master switch; -1 = on (rt_gfx_cfg_lua) */
    { "game_fov",             "game_graphics", "fov",             0, -1, 120, NULL, "-1", 0 },   /* field of view 60..120, applied by the menu's Lua (FOVMobile) */
    /* bot count picked on the main menu's mode card (defaultLua.lua; synced by wzmGraphics.lua), -1 = default
     * (MP 11; BR 31). BR lobby limits: Verdansk 100 players, Rebirth 48 (whole squads). */
    { "lab_bots_mp",          "game",          "bots_mp",         0, -1, 11, NULL, "-1", 0 },
    /* per-team bots / difficulty from the BOTS page (Multiplayer; your side / the other side), -1 = not set. Kept here
     * because the Lua table holding them is rebuilt with every new Lua state (after a match, at start): 0 + 0 bots came
     * back as the 1-bot total of bots_mp (2026-12-05). */
    { "lab_bots_allies",      "game",          "bots_allies",     0, -1, 5, NULL, "-1", 0 },
    { "lab_bots_opponents",   "game",          "bots_opponents",  0, -1, 6, NULL, "-1", 0 },
    { "lab_bot_diff_allies",  "game",          "bot_diff_allies", 0, -1, 5, NULL, "-1", 0 },
    { "lab_bot_diff_opponents", "game",        "bot_diff_opponents", 0, -1, 5, NULL, "-1", 0 },
    { "lab_br_difficulty",    "game",          "br_difficulty",   0, -1, 4, NULL, "-1", 0 },   /* BR bots: 0..3 the game's, 4 ELITE */
    { "lab_br_resurgence",    "game",          "br_resurgence",   0, -1, 2, NULL, "-1", 0 },   /* BR mode: 1 Resurgence (default), 0 classic, 2 Rumble (Verdansk) */
    { "lobby_max_players",    "lan",           "max_players",     0, 2, 12, NULL, "12", 0 },   /* [kick] the lobby host's player limit (wzmGraphics.lua ONLINE: extra players are removed) */
    { "lab_section",          "game",          "section",         0, 0, 2, NULL, "0", 0 },     /* start screen: 0 not picked, 1 Warzone, 2 Multiplayer */
    { "lab_section_boot",     "game",          "section_boot",    0, 0, 999999, NULL, "0", 0 }, /* the start (boot_id) it was picked in */
    /* equipped calling card of the offline profile (playercard index; the game keeps it online only), -1 = none (wzmGraphics.lua / defaultLua.lua) */
    { "calling_card",         "game",          "calling_card",    0, -1, 100000, NULL, "-1", 0 },
    { "emblem",               "game",          "emblem",          0, -1, 100000, NULL, "-1", 0 },
    /* the PC main menu's background picture (ui/menu_bg.rgba, swapped into a game texture by shims_vulkan.c): 1 = shown, 0 = the 3D scene */
    { "menu_bg",              "ui",            "menu_bg",         0, 0, 1, NULL, "1", 0 },   /* 1 = the picture (shipped: runtime/menu_bg/menu_bg.rgba) */
    { "menu_bg_live",         "ui",            "menu_bg_live",    0, 0, 1, NULL, "0", 0 },
    { "menu_bg_depth",        "ui",            "menu_bg_depth",   1, -1, 1, NULL, "0.01", 0 },
    { "menu_bg_gain",         "ui",            "menu_bg_gain",    1, 0, 16, NULL, "3.5", 0 },
    { "menu_bg_which",        "ui",            "menu_bg_which",   0, 0, 16, NULL, "0", 0 },
    { "menu_bg_mode",         "ui",            "menu_bg_mode",    0, 0, 1, NULL, "1", 0 },
    { "menu_bg_debug",        "ui",            "menu_bg_debug",   0, 0, 2, NULL, "0", 0 },
    { "menu_bg_zk",           "ui",            "menu_bg_zk",      0, 0, 100000, NULL, "10", 0 },   /* picture depth in 1/100000 (0.0001): 0.01 let it through gear at lower render scales */
    { "menu_bg_exact",        "ui",            "menu_bg_exact",   0, 0, 1, NULL, "1", 0 },   /* 1 the picture's own pixels over the tonemapped image */
    { "menu_bg_exact_gain",   "ui",            "menu_bg_exact_gain", 1, 0, 4, NULL, "1.0", 0 },   /* 1 picture drawn first in the scene pass, 0 after it */   /* set by wzmGraphics.lua: picture drawn behind the 3D scene (shims_vulkan.c) */
    /* BARRACKS combat record, counted by wzmGraphics.lua from the scoreboard of offline / LAN matches (the game keeps it online) */
    { "stat_matches",         "stats",         "matches",         0, 0, 2000000000, NULL, "0", 0 },
    { "stat_wins",            "stats",         "wins",            0, 0, 2000000000, NULL, "0", 0 },
    { "stat_losses",          "stats",         "losses",          0, 0, 2000000000, NULL, "0", 0 },
    { "stat_kills",           "stats",         "kills",           0, 0, 2000000000, NULL, "0", 0 },
    { "stat_deaths",          "stats",         "deaths",          0, 0, 2000000000, NULL, "0", 0 },
    { "stat_assists",         "stats",         "assists",         0, 0, 2000000000, NULL, "0", 0 },
    { "stat_score",           "stats",         "score",           0, 0, 2000000000, NULL, "0", 0 },
    { "stat_time",            "stats",         "time",            0, 0, 2000000000, NULL, "0", 0 },
    { "stat_best",            "stats",         "best_kills",      0, 0, 2000000000, NULL, "0", 0 },
    /* match rules for multiplayer modes (PC main menu > RULES, wzmGraphics.lua; applied at match start by defaultLua.lua).
     * -1 = the mode's own value (the key is removed); booleans 0 / 1 */
    { "rule_time", "rules", "time_limit", 0, -1, 100000, NULL, "-1", 1 },
    { "rule_score", "rules", "score_limit", 0, -1, 100000, NULL, "-1", 1 },
    { "rule_wins", "rules", "rounds_to_win", 0, -1, 100, NULL, "-1", 1 },
    { "rule_lives", "rules", "lives", 0, -1, 100, NULL, "-1", 1 },
    { "rule_health", "rules", "max_health", 0, -1, 10000, NULL, "-1", 1 },
    { "rule_respawn", "rules", "respawn_delay", 0, -1, 600, NULL, "-1", 1 },
    { "rule_ff", "rules", "friendly_fire", 0, -1, 3, NULL, "-1", 1 },
    { "rule_hardcore", "rules", "hardcore", 0, -1, 1, NULL, "-1", 1 },
    { "rule_headshots", "rules", "headshots_only", 0, -1, 1, NULL, "-1", 1 },
    { "rule_killstreaks", "rules", "killstreaks", 0, -1, 1, NULL, "-1", 1 },
    { "rule_perks", "rules", "perks", 0, -1, 1, NULL, "-1", 1 },
    { "rule_killcam", "rules", "killcam", 0, -1, 1, NULL, "-1", 1 },
    { "rule_radar", "rules", "radar_always_on", 0, -1, 1, NULL, "-1", 1 },
    { "lab_bots_verdansk",    "game",          "bots_verdansk",   0, -1, 31, NULL, "-1", 0 },
    { "lab_bots_rebirth",     "game",          "bots_rebirth",    0, -1, 64, NULL, "-1", 0 },
    /* [side] the side played: 0 SpecGru (allies, team 2), 1 KorTac (axis, team 1); PC main menu SIDE card / X / T (wzmGraphics.lua G.sideSet) */
    { "team_side",            "game",          "team_side",       0, 0, 1, NULL, "0", 0 },
    /* keyboard + mouse / controllers (runtime/shims_window.c reads them live) */
#ifdef WZM_IOS
    { "keyboard_mouse",      "input", "keyboard_mouse",      0, 0, 1, NULL, "0", 0 },
#else
    { "keyboard_mouse",      "input", "keyboard_mouse",      0, 0, 1, NULL, "1", 0 },
#endif
    { "mouse_aim",           "input", "mouse_aim",           2, 0, 0, "direct stick native", "direct", 0 },
    { "mouse_sensitivity",   "input", "mouse_sensitivity",   1, 0.1, 10, NULL, "1.0", 0 },
    { "mouse_sensitivity_y", "input", "mouse_sensitivity_y", 1, 0.25, 4, NULL, "1.0", 0 },
    { "mouse_smoothing",     "input", "mouse_smoothing",     0, 0, 200, NULL, "25", 0 },
    { "invert_y",            "input", "invert_y",            0, 0, 1, NULL, "0", 0 },
    { "aim_toggle",          "input", "aim_toggle",          0, 0, 1, NULL, "0", 0 },
    { "kbm_prompts",         "input", "kbm_prompts",         0, 0, 1, NULL, "1", 0 },   /* 1 = button prompts show the bound keys while keyboard + mouse are in use */
    { "switch_layout",       "input", "switch_layout",       2, 0, 0, "label position", "label", 0 },
    { "pad_pointer",         "input", "pad_pointer",         0, 0, 1, NULL, "0", 0 },   /* 1 = the controller pointer in the game's menus (0: focus navigation, wzmGraphics.lua) */
    /* engine */
    { "texture_quality", "game",     "texture_quality",   0, 0, 2, NULL, "2", 0 },
    { "texture_dl",      "network",  "texture_dl",        0, 0, 1, NULL, "1", 0 },   /* streamed texture / model download (shims_io.c texture_dl_on, launcher, content_setup.py) */
    { "shader_quality",  "dvars",    "b96259c923b7ac85",  0, -1, 2, NULL, "-1", 1 },
    { "lighting",        "dvars",    "e3f56fe404e467cb",  0, -1, 7, NULL, "-1", 1 },
    { "shadow_cascades", "dvars",    "6d194d6c7f21172e",  0, -1, 2, NULL, "-1", 1 },
    { "texture_filter",  "dvars",    "c89d1f42b13d341c",  0, -1, 5, NULL, "-1", 1 },
    { "anisotropy",      "graphics", "anisotropy",        0, 0, 16, NULL, "0", 0 },
    { "aa_mode",         "dvars",    "d2a2a59552643885",  0, -1, 3, NULL, "-1", 1 },   /* None / SMAA 1x / SMAA T2x / Filmic SMAA T2x */
    { "smaa_quality",    "dvars",    "7b374f8d8b8f7d8e",  0, -1, 1, NULL, "-1", 1 },
    { "engine_upscaler", "dvars",    "fa96a2168c519506",  0, -1, 5, NULL, "-1", 1 },   /* Off / (CAS upscaling) / CAS sharpening / FSR 1 / FSR 2 / (Android: 5 = ARM ASR, see wzm_android.js [asr]) */
    { "upscale_quality", "dvars",    "19e76c718fbb7351",  0, -1, 6, NULL, "-1", 1 },
    { "upscaler_ml",     "graphics", "upscaler_ml",       0, 0, 1, NULL, "0", 0 },   /* [fsr4] 1 = FSR 4 / 3.1 (runtime/fsr4.c, shims_vulkan.c fx_*) replaces the engine's FSR 1 (ENGINE UPSCALER = FSR 4) */
    { "ao_mode",         "dvars",    "a2745f0302a0d8df",  0, -1, 3, NULL, "-1", 1 },   /* Off / GTAO / MDAO / both */
    { "ao_quality",      "dvars",    "aea2a028c757852f",  0, -1, 3, NULL, "-1", 1 },
    { "reflections",     "dvars",    "96831d6a7b80c1e0",  0, -1, 2, NULL, "-1", 1 },   /* water: off / depth / depth + SSR */
    { "colorblind",      "dvars",    "3e3a6b203eb7c47a",  0, -1, 3, NULL, "-1", 1 },   /* None / Protanope / Deuteranope / Tritanope */
    /* fixes of the port (on by default) */
    { "vt_decode",           "graphics", "vt_decode",           0, 0, 1, NULL, "1", 0 },
    { "subgroup_size",       "graphics", "subgroup_size",       0, 0, 64, NULL, "1", 0 },
    { "load_sync",           "graphics", "load_sync",           0, 0, 1, NULL, "1", 0 },
    { "image1d_transition",  "graphics", "image1d_transition",  0, 0, 1, NULL, "1", 0 },
    { "invariant_position",  "graphics", "invariant_position",  0, 0, 1, NULL, "1", 0 },
    { "static_shading_rate", "graphics", "static_shading_rate", 0, 0, 1, NULL, "1", 0 },
    { "pipeline_cache",      "graphics", "pipeline_cache",      0, 0, 1, NULL, "1", 0 },
    { "astc_gpu",            "graphics", "astc_gpu",            0, 0, 1, NULL, "1", 0 },
    { "half_float_shaders",  "graphics", "half_float_shaders",  0, 0, 1, NULL, "1", 0 },
    { "depth_clamp_fix",     "graphics", "depth_clamp_fix",     0, 0, 1, NULL, "1", 0 },
    { "queue_order",         "graphics", "queue_order",         0, 0, 1, NULL, "1", 0 },
    /* experimental (earlier tests; off by default; on by default on macOS for MoltenVK shadow/depth fixes) */
#ifdef __APPLE__
    { "shadow_compare_fix",  "graphics", "shadow_compare_fix",  0, 0, 1, NULL, "1", 0 },
#else
    { "shadow_compare_fix",  "graphics", "shadow_compare_fix",  0, 0, 1, NULL, "0", 0 },
#endif
    { "shadow_compare_bias", "graphics", "shadow_compare_bias", 1, 0, 1e7, NULL, "1", 0 },
#ifdef __APPLE__
    { "linear_depth32",      "graphics", "linear_depth32",      0, 0, 1, NULL, "1", 0 },
    { "depth24_emulation",   "graphics", "depth24_emulation",   0, 0, 1, NULL, "1", 0 },
#else
    { "linear_depth32",      "graphics", "linear_depth32",      0, 0, 1, NULL, "0", 0 },
    { "depth24_emulation",   "graphics", "depth24_emulation",   0, 0, 1, NULL, "0", 0 },
#endif
    { "ftou_floor",          "graphics", "ftou_floor",          0, 0, 1, NULL, "0", 0 },
    { "single_queue",        "graphics", "single_queue",        0, 0, 1, NULL, "0", 0 },
    { "depth_bias_live",     "graphics", "depth_bias_live",     0, 0, 1, NULL, "0", 0 },
    { "depth_match_bias",    "graphics", "depth_match_bias",    1, 0, 64, NULL, "0", 0 },
    { "depth_bias_scale",    "graphics", "depth_bias_scale",    1, 0, 8, NULL, "1", 0 },
    { "depth_slope_scale",   "graphics", "depth_slope_scale",   1, 0, 8, NULL, "1", 0 },
    { "depth_bias_add",      "graphics", "depth_bias_add",      1, -64, 64, NULL, "0", 0 },
    { "device_spec",         "game",     "device_spec",         0, -1, 2, NULL, "-1", 0 },
};

#ifdef WZM_IOS
/* Merge requests until the next game tick. UIKit only publishes a small
 * command word and never has to wait on the settings file or the renderer. */
enum { IOS_NATIVE = 4, IOS_HAS_QUALITY = 8, IOS_RESET_PROFILE = 16,
       IOS_FPS_SHIFT = 8, IOS_FPS_MASK = 255 << IOS_FPS_SHIFT,
       IOS_OVERLAY_SHIFT = 16, IOS_OVERLAY_MASK = 3 << IOS_OVERLAY_SHIFT };
static int ios_quality_active = -1, ios_quality_request;
static unsigned ios_quality_revision;

static int ios_active_quality(void) {
    int value = __atomic_load_n(&ios_quality_active, __ATOMIC_ACQUIRE);
    if (value >= 0) return value;
    int preset = rt_setting_int("graphics", "ios_quality", -1);
    if (preset < 0 || preset > 2) {
        uint64_t ram = 0;
        size_t n = sizeof ram;
        if (sysctlbyname("hw.memsize", &ram, &n, NULL, 0)) ram = 0;
        preset = (ram >> 20) < 7000 ? 0 : 1;
    }
    if (rt_setting_int("graphics", "ios_native", 0) == 1) preset |= IOS_NATIVE;
    __atomic_compare_exchange_n(&ios_quality_active, &value, preset, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
    return __atomic_load_n(&ios_quality_active, __ATOMIC_ACQUIRE);
}
static int ios_selected_quality(void) {
    int value = __atomic_load_n(&ios_quality_request, __ATOMIC_ACQUIRE);
    return value & IOS_HAS_QUALITY ? value & 7 : ios_active_quality();
}
int rt_ios_quality_preset(void) { return ios_selected_quality() & 3; }
int rt_ios_native_resolution(void) { return !!(ios_selected_quality() & IOS_NATIVE); }
void rt_ios_request_quality(int preset, int native) {
    if (preset < 0 || preset > 2) return;
    int choice = preset | (native ? IOS_NATIVE : 0);
    int prev = __atomic_load_n(&ios_quality_request, __ATOMIC_RELAXED), next;
    do {
        int before = prev & IOS_HAS_QUALITY ? prev & 7 : __atomic_load_n(&ios_quality_active, __ATOMIC_ACQUIRE);
        next = (prev & ~7) | IOS_HAS_QUALITY | choice;
        /* A preset supersedes an earlier FPS choice. Just toggling the
         * native-resolution switch does not reset the user's frame rate. */
        if ((before ^ choice) != IOS_NATIVE) next = (next & ~IOS_FPS_MASK) | IOS_RESET_PROFILE;
    } while (!__atomic_compare_exchange_n(&ios_quality_request, &prev, next, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED));
}
void rt_ios_request_frame_options(int fps, int overlay) {
    int prev = __atomic_load_n(&ios_quality_request, __ATOMIC_RELAXED), next;
    do {
        next = prev;
        if (fps == 30 || fps == 60 || fps == 90 || fps == 120)
            next = (next & ~IOS_FPS_MASK) | (fps << IOS_FPS_SHIFT);
        if (overlay == 0 || overlay == 1)
            next = (next & ~IOS_OVERLAY_MASK) | ((overlay + 1) << IOS_OVERLAY_SHIFT);
    } while (!__atomic_compare_exchange_n(&ios_quality_request, &prev, next, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED));
}
#endif

/* ---- render scale: [graphics] render_scale, WZM_RENDER_SCALE wins. 0 = the game's own resolution preset.
 * On macOS, default to 100% (native window/drawable resolution) when neither WZM_RENDER_SCALE nor
 * [graphics] render_scale is explicitly set; explicit 0 still restores the game's mobile preset. ---- */
int rt_gfx_render_scale(void) {
#ifdef WZM_IOS
    int active = ios_active_quality();
    if (active & IOS_NATIVE) return 100;
    const int def = active == 0 ? 70 : 100;
#elif defined(__APPLE__)
    const int def = 100;
#else
    const int def = 0;
#endif
    const char *e = getenv("WZM_RENDER_SCALE");
    int pct;
    if (e && *e) pct = atoi(e);
    else {
        const char *v = rt_setting("graphics", "render_scale", NULL);
        pct = (v && *v) ? atoi(v) : def;
    }
    if (pct < 0) pct = 0; if (pct > 100) pct = 100; if (pct && pct < 25) pct = 25;
    return pct;
}
/* The engine's video-restart request word: [*(img+0x5657488) + 0xe550]. The per-frame check 0x208d60c runs the
 * resize routine 0x18866d4 whenever it is non-zero (the game's own setters 0x208d5c4 / 0x208d5e8 OR in bits 2 / 0x40);
 * that routine recomputes the render size (0x188631c -> our render-scale hook 0x188a710) and recreates the swapchain
 * when the size changed. Bit 0x40 is the plain request (the routine tests only 0x84 for a forced rebuild). */
static void request_resize(void) {
    uint64_t p = ld64(IMG(0x5657488));
    if (!p) return;
    __atomic_fetch_or((uint32_t *)HP(p + 0xe550), 0x40u, __ATOMIC_SEQ_CST);
    fprintf(stderr, "[gfx] render resolution change requested (%d%%)\n", rt_gfx_render_scale());
}

/* ---- frame-rate limit ----
 * The engine stores its target frame rate (30 in menus, 60 in a match, from the active mode object's vtable+0xd0,
 * capped by a dvar) in the int at img+0x567e3e4 once per frame (0x1449ce0: str w19, then reloads it into w19) and
 * calls 0x209f6f0 right after (return address 0x1449cec). Every reader goes through that int: the frame limiter
 * (0x1444a90 -> 0x18844f8: wait 1e6/fps us per frame), 0x1444a9c (ms per frame), the present pacing (0x2e153e0).
 * Hooking 0x209f6f0's entry for that one caller lets the engine itself carry our value: we replace the stored int and
 * w19. 0 = keep the game's value; "unlimited" is 1000.
 * On iOS, auto follows the display up to 120 Hz. A lower explicit limit stays in effect.
 * On macOS, unset or "auto" tracks the display refresh rate (rt_window_refresh_hz(), clamped [60, 240], fallback 120);
 * explicit "0" still restores the game's 30/60 cap; vsync=0 + >=300 fps is safely capped to prevent starving WindowServer. */
static int gfx_effective_vsync(void) {
    const char *ve = getenv("WZM_VSYNC");
    if (ve && *ve) return atoi(ve) != 0 ? 1 : 0;
#if defined(__APPLE__) && !defined(WZM_IOS)
    return rt_setting_int("graphics", "vsync", 0) != 0 ? 1 : 0;
#else
    return rt_setting_int("graphics", "vsync", 1) != 0 ? 1 : 0;
#endif
}
#ifdef __APPLE__
extern int rt_window_refresh_hz(void);
static int streq_ci(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        a++; b++;
    }
    return *a == '\0' && *b == '\0';
}
static int is_auto_str(const char *s) { return streq_ci(s, "auto"); }
static volatile int fps_cached = 0;
static volatile uint64_t fps_key = ~0ull;
static pthread_mutex_t fps_mu = PTHREAD_MUTEX_INITIALIZER;
int rt_gfx_fps_limit(void) {
    int g = rt_settings_gen();
    int hz = rt_window_refresh_hz();
    uint64_t key = ((uint64_t)(uint32_t)g << 32) | (uint32_t)hz;
    if (__atomic_load_n(&fps_key, __ATOMIC_ACQUIRE) == key)
        return __atomic_load_n(&fps_cached, __ATOMIC_RELAXED);
    pthread_mutex_lock(&fps_mu);
    if (__atomic_load_n(&fps_key, __ATOMIC_RELAXED) == key) {
        int cur = __atomic_load_n(&fps_cached, __ATOMIC_RELAXED);
        pthread_mutex_unlock(&fps_mu);
        return cur;
    }
    const char *e = getenv("WZM_FPS_LIMIT");
    const char *ini = rt_setting("graphics", "fps_limit", NULL);
    /* Explicit numeric WZM_FPS_LIMIT always wins; "auto" (used by launcher scripts as a
     * soft default) yields to an explicit saved [graphics] fps_limit so F10 changes stick. */
    const char *src;
    if (e && *e) {
        src = (is_auto_str(e) && ini && *ini && !is_auto_str(ini)) ? ini : e;
    } else {
        src = ini;
    }
#ifdef WZM_IOS
    /* UIKit reports the panel maximum. The frame-rate range and the actual
     * refresh rate can change without a settings update or a new swapchain. */
    int panel_cap = hz > 0 ? (hz < 120 ? hz : 120) : 60;
#endif
    int v;
    if (!src || !*src || is_auto_str(src)) {
#ifdef WZM_IOS
        v = (ios_active_quality() & 3) == 0 ? 30 : panel_cap;
#else
        v = hz > 0 ? hz : 120;
        if (v < 60) v = 60;
        if (v > 240) v = 240;
#endif
    } else {
        v = atoi(src);
        if (v < 0) v = 0;
        if (v > 1000) v = 1000;
        if (v && v < 20) v = 20;
    }
#ifdef WZM_IOS
    /* Do not rewrite the saved preference when using a slower display. */
    if (v > panel_cap) v = panel_cap;
#else
    if (gfx_effective_vsync() == 0 && v >= 300) {
        int cap = 240;
        static int last_orig = -1, last_cap = -1;
        if (v != last_orig || cap != last_cap) {
            fprintf(stderr, "[gfx] macOS safety cap: vsync=0 with fps_limit=%d clamped to %d fps (avoids WindowServer starvation)\n", v, cap);
            fflush(stderr);
            last_orig = v; last_cap = cap;
        }
        v = cap;
    }
#endif
    __atomic_store_n(&fps_cached, v, __ATOMIC_RELAXED);
    __atomic_store_n(&fps_key, key, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&fps_mu);
    return v;
}
#else
static int fps_cached = -1, fps_gen = -1;
int rt_gfx_fps_limit(void) {
    int g = rt_settings_gen();
    if (g != fps_gen) {
        const char *e = getenv("WZM_FPS_LIMIT");
        int v = e ? atoi(e) : rt_setting_int("graphics", "fps_limit", 0);
        if (v < 0) v = 0; if (v > 1000) v = 1000; if (v && v < 20) v = 20;
        fps_cached = v; fps_gen = g;
    }
    return fps_cached;
}
#endif
int rt_gfx_fps_hook(Ctx *c) {   /* entry of 0x209f6f0 */
    if (c->x[30] != IMG(0x1449cec)) return 0;
    int v = rt_gfx_fps_limit();
#ifdef WZM_IOS
    /* Do not spend 120 presents/s on the empty map loading screen. */
    if (rt_ios_scene() == IOS_LOADING_MAP && v > 30) v = 30;
#endif
    static int last_game = -1, last_set = -1;
    int game = (int)(int32_t)ld32(IMG(0x567e3e4));
    if (game != last_game || v != last_set) {
        fprintf(stderr, "[gfx] frame-rate target: game %d -> %s%d\n", game, v ? "" : "unchanged ", v ? v : game); fflush(stderr);
        last_game = game; last_set = v;
    }
    if (v) { st32(IMG(0x567e3e4), (uint32_t)v); c->x[19] = (uint32_t)v; }
    return 0;   /* the function itself still runs */
}

/* The texture loader uses this guest file at startup, independently of the
 * graphics menu's copy in the INI. */
static void save_texture_quality(const char *value) {
    static const char path[] = "/storage/emulated/0/Android/data/com.activision.callofduty.wzm310x/files/local-texture-quality.txt";
    extern const char *rt_host_path(const char *, char *, size_t);
#ifdef WZM_IOS
    extern int rt_guest_file_create(const char *, const void *, size_t);
    if (rt_guest_file_create(path, value, strlen(value)) > 0) return;
#endif
    char hp[1024];
    rt_host_path(path, hp, sizeof hp);
    FILE *f = fopen(hp, "rb");
    if (!f) return;
    int same = fgetc(f) == value[0] && fgetc(f) == EOF;
    fclose(f);
    if (!same && (f = fopen(hp, "wb"))) { fputs(value, f); fclose(f); }
}

#ifdef WZM_IOS
/* Reuse the graphics menu's keys and Dvar mappings. The mobile visual-quality
 * enum runs in reverse (5 = very low, 0 = peak). The engine's resolution
 * and FPS controls are separate from the port's render and present limits. */
static const struct {
    const char *key;
    const char *values[3];     /* ultra-low, performance, highest */
    const char *native;        /* only these settings follow a resolution-only toggle */
} ios_profile[] = {
    { "render_scale",         { "70", "100", "100" }, "100" },
    { "game_resolution_mode", { "0", "2", "2" }, "2" },
    { "game_upscaling",       { "0", "1", "1" }, "1" },
    { "engine_upscaler",      { "0", "0", "0" }, "0" },
    { "upscaler_ml",          { "0", "0", "0" }, "0" },
    { "fps_limit",            { "30", "120", "120" }, NULL },
    { "game_fps_target",      { "0", "3", "3" }, NULL },
    { "frame_pacing",         { "0", "0", "0" }, NULL },
    { "game_visual_quality",  { "5", "3", "0" }, NULL },
    { "game_shadow_quality",  { "0", "1", "2" }, NULL },
    { "shadow_cascades",      { "0", "1", "2" }, NULL },
    { "game_aa",              { "0", "1", "1" }, NULL },
    { "aa_mode",              { "0", "1", "2" }, NULL },
    { "texture_quality",      { "0", "1", "2" }, NULL },
    { "texture_filter",       { "1", "2", "4" }, NULL },
    { "anisotropy",           { "0", "2", "8" }, NULL },
};
void rt_ios_apply_quality(void) {
    static int initialized;
    int cmd = __atomic_exchange_n(&ios_quality_request, 0, __ATOMIC_ACQ_REL);
    if (initialized && !cmd) return;
    int fps = (cmd & IOS_FPS_MASK) >> IOS_FPS_SHIFT;
    int overlay = ((cmd & IOS_OVERLAY_MASK) >> IOS_OVERLAY_SHIFT) - 1;
    int old = ios_active_quality();
    int next = cmd & IOS_HAS_QUALITY ? cmd & 7 : old;
    int preset = next & 3, native = !!(next & IOS_NATIVE);
    int scale_before = rt_gfx_render_scale();
    __atomic_store_n(&ios_quality_active, next, __ATOMIC_RELEASE);
    int dirty = 0, ok = 1;
    for (size_t i = 0; i < sizeof ios_profile / sizeof *ios_profile; i++) {
        int selected = (cmd & IOS_RESET_PROFILE) || ((cmd & IOS_HAS_QUALITY) && ios_profile[i].native);
        const char *value = native && ios_profile[i].native ? ios_profile[i].native : ios_profile[i].values[preset];
        char digits[8];
        if (fps && !strcmp(ios_profile[i].key, "fps_limit")) {
            snprintf(digits, sizeof digits, "%d", fps);
            value = digits; selected = 1;
        } else if (fps && !strcmp(ios_profile[i].key, "game_fps_target")) {
            value = fps == 30 ? "0" : "3"; selected = 1;
        } else if (fps && !strcmp(ios_profile[i].key, "frame_pacing")) selected = 1;
        if (initialized && !selected) continue;
        for (size_t k = 0; k < sizeof KEYS / sizeof *KEYS; k++) {
            if (strcmp(KEYS[k].key, ios_profile[i].key)) continue;
            const char *prior = rt_setting(KEYS[k].sec, KEYS[k].ini, NULL);
            /* At startup seed missing values only. Advanced settings chosen
             * after a preset should survive restarting the app. */
            if (prior && (!selected || !strcmp(prior, value))) break;
            ok &= rt_setting_set(KEYS[k].sec, KEYS[k].ini, value);
            dirty = 1;
            break;
        }
    }
    if (rt_setting_int("graphics", "ios_quality", -1) != preset ||
        rt_setting_int("graphics", "ios_native", -1) != native) {
        const char *names[] = { "0", "1", "2" };
        ok &= rt_setting_set("graphics", "ios_quality", names[preset]);
        ok &= rt_setting_set("graphics", "ios_native", names[native]);
        dirty = 1;
    }
    if (overlay >= 0) {
        ok &= rt_setting_set("overlay", "enabled", overlay ? "1" : "0");
        if (overlay && rt_setting_int("overlay", "mode", 1) == 0)
            ok &= rt_setting_set("overlay", "mode", "1");
        dirty = 1;
    } else if (!initialized) overlay = rt_setting_int("overlay", "enabled", -1);
    if (overlay >= 0) rt_overlay_enable(overlay);
    if (dirty) ok &= rt_settings_save();
    if (!initialized || (cmd & IOS_RESET_PROFILE)) {
        const char *texture = rt_setting("game", "texture_quality", "2");
        if (texture[0] >= '0' && texture[0] <= '2' && !texture[1]) save_texture_quality(texture);
    }
    if (scale_before != rt_gfx_render_scale()) request_resize();
    initialized = 1;
    ios_quality_revision++;
    fprintf(stderr, "[gfx] iOS quality=%d native=%d render=%d%% fps=%d%s\n", preset, native,
            rt_gfx_render_scale(), rt_gfx_fps_limit(), ok ? "" : " (settings write failed)");
}
#endif

/* ---- commands from the menu ---- */
static int valid(const GfxKey *k, const char *val, char *out, size_t n) {
    if (k->kind == 2) {
        size_t L = strlen(val); if (!L) return 0;
        for (const char *w = k->words; *w; ) {
            const char *sp = strchr(w, ' '); size_t wl = sp ? (size_t)(sp - w) : strlen(w);
            if (wl == L && !strncmp(w, val, L)) { snprintf(out, n, "%s", val); return 1; }
            w += wl; while (*w == ' ') w++;
        }
        return 0;
    }
    char *end; double d = strtod(val, &end);
    if (end == val || *end || d < k->lo || d > k->hi) return 0;
    if (k->kind == 0) snprintf(out, n, "%d", (int)d); else snprintf(out, n, "%.2f", d);
    return 1;
}
/* The map chosen on the main menu (wzmGraphics.lua sends "cur_map=<map>" when it changes; lab_offline.c sets it at
 * match creation too). Saved as [game] last_map: the device spec getter (rt.c 0x2a340a4) gives the next start base content
 * unless it is Verdansk. */
static char cur_map[64];
void rt_set_cur_map(const char *m) {
    char v[64]; size_t k = 0;
    for (; m && *m && k + 1 < sizeof v; m++) if ((unsigned char)*m > 32 && (unsigned char)*m < 127) v[k++] = *m;
    v[k] = 0;
    if (strcmp(v, cur_map)) {
        snprintf(cur_map, sizeof cur_map, "%s", v); fprintf(stderr, "[gfx] chosen map: %s\n", v); fflush(stderr);
        const char *old = rt_setting("game", "last_map", "");
        if (v[0] && strcmp(old, v)) { rt_setting_set("game", "last_map", v); rt_settings_save(); }   /* the next start's device tier */
    }
}
int rt_tier = -1;        /* the device tier this run answers with (-1 = the game's own) */
int rt_tier_base = 0;   /* set by the device spec getter (rt.c 0x2a340a4): this run has the base (phone) content */
void rt_gfx_command(const char *cmd) {
    char key[48]; const char *eq = strchr(cmd, '=');
    if (!eq || (size_t)(eq - cmd) >= sizeof key) { fprintf(stderr, "[gfx] bad command '%s'\n", cmd); return; }
    memcpy(key, cmd, (size_t)(eq - cmd)); key[eq - cmd] = 0;
    if (!strcmp(key, "cur_map")) { rt_set_cur_map(eq + 1); return; }
    if (!strcmp(key, "side_keep")) { extern void lab_side_keep_set(int); lab_side_keep_set(atoi(eq + 1)); return; }   /* [side] lab_offline.c */
    /* key bindings (KEYS tab) and "a menu is open in a match" go to the keyboard + mouse code */
    if (!strncmp(key, "kb_", 3) || !strcmp(key, "menu_open") || !strcmp(key, "pad_nav") || !strcmp(key, "pad_touch") || !strcmp(key, "touch_block") || !strcmp(key, "wheel_nav")) { extern void rt_kbm_command(const char *, const char *); rt_kbm_command(key, eq + 1); return; }
    const GfxKey *k = NULL; for (size_t i = 0; i < sizeof KEYS / sizeof *KEYS; i++) if (!strcmp(KEYS[i].key, key)) k = &KEYS[i];
    char v[64];
    if (!k || !valid(k, eq + 1, v, sizeof v)) { fprintf(stderr, "[gfx] rejected '%s'\n", cmd); fflush(stderr); return; }
    int clear = k->clear && atof(v) < 0;
    const char *old = rt_setting(k->sec, k->ini, NULL);
    int ov_same = 1;
#ifdef __APPLE__
    if (!strcmp(key, "overlay")) ov_same = ((rt_overlay_enabled() != 0) == (atoi(v) != 0));
#endif
    if (clear ? !old : (old && !strcmp(old, v) && ov_same)) return;
    int scale_before = rt_gfx_render_scale();
    if (clear) { extern int rt_setting_del(const char *, const char *); rt_setting_del(k->sec, k->ini); }
    else rt_setting_set(k->sec, k->ini, v);
    rt_settings_save();
    if (!strcmp(key, "texture_quality")) save_texture_quality(v);
    fprintf(stderr, "[gfx] %s = %s\n", key, v); fflush(stderr);
    if (!strcmp(key, "render_scale") && rt_gfx_render_scale() != scale_before) request_resize();
    else if (!strcmp(key, "overlay")) rt_overlay_enable(atoi(v));
}

#ifdef __APPLE__
static int ov_mode_setting(void) {
    const char *e = getenv("WZM_OVERLAY_MODE");
    const char *s = (e && *e) ? e : rt_setting("overlay", "mode", NULL);
    if (!s || !*s) return 1;
    if (streq_ci(s, "fps") || streq_ci(s, "compact")) return 1;
    if (streq_ci(s, "full")) return 2;
    if (streq_ci(s, "off") || streq_ci(s, "none")) return 0;
    int m = atoi(s);
    if (m <= 0) return 0;
    return m >= 2 ? 2 : 1;
}
static int ov_pos_setting(void) {
    const char *e = getenv("WZM_OVERLAY_POS");
    const char *s = (e && *e) ? e : rt_setting("overlay", "position", NULL);
    if (!s || !*s) s = rt_setting("overlay", "pos", NULL);
    if (!s || !*s) return 1;   /* macOS default: top-right */
    if (streq_ci(s, "tl") || streq_ci(s, "top-left") || streq_ci(s, "top_left") || streq_ci(s, "topleft")) return 0;
    if (streq_ci(s, "tr") || streq_ci(s, "top-right") || streq_ci(s, "top_right") || streq_ci(s, "topright")) return 1;
    if (streq_ci(s, "bl") || streq_ci(s, "bottom-left") || streq_ci(s, "bottom_left") || streq_ci(s, "bottomleft")) return 2;
    if (streq_ci(s, "br") || streq_ci(s, "bottom-right") || streq_ci(s, "bottom_right") || streq_ci(s, "bottomright")) return 3;
    if (isdigit((unsigned char)s[0])) {
        int p = atoi(s);
        if (p < 0) p = 0;
        if (p > 3) p = 3;
        return p;
    }
    return 1;
}
static int ov_int_setting(const char *env, const char *key, int def, int lo, int hi) {
    const char *e = getenv(env);
    const char *s = (e && *e) ? e : rt_setting("overlay", key, NULL);
    int v = (s && *s) ? atoi(s) : def;
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    return v;
}
/* In-engine LUI performance overlay fields for recomp_lab/wzmGraphics.lua G.ovTick (macOS, 5 Hz via lab_gfx_tick).
 * Formatted atomically into a scratch buffer first and only appended while keeping >=4608 bytes free for lab_lan_cfg/wzmnet_cfg. */
static int append_apple_overlay_lua(char *buf, size_t n, int o) {
    enum { OV_RESERVE = 4608 };
    static double fps_ema, avg_ema;
    static int ov_ticks;
    int enabled = rt_overlay_enabled() != 0;
    int mode = enabled ? ov_mode_setting() : 0;
    if (!enabled || mode <= 0) {
        fps_ema = 0.0; avg_ema = 0.0; ov_ticks = 0;
        if (o + 10 < (int)n - OV_RESERVE) o += snprintf(buf + o, n - (size_t)o, "ov_on=0,");
        return o;
    }
    int pos = ov_pos_setting();
    int size = ov_int_setting("WZM_OVERLAY_SIZE", "size", 100, 60, 160);
    int opacity = ov_int_setting("WZM_OVERLAY_OPACITY", "opacity", 65, 0, 100);
    double fps = 0.0, avg = 0.0, mx = 0.0;
    rt_vk_frame_stats2(&fps, &avg, &mx);
    if (fps <= 0.01 && avg > 0.05) fps = 1000.0 / avg;
    if (fps <= 0.01 && avg <= 0.01) {
        fps_ema = 0.0; avg_ema = 0.0; ov_ticks = 0;
    } else {
        if (ov_ticks == 0 || fps_ema <= 0.01) {
            fps_ema = fps;
            avg_ema = avg > 0.05 ? avg : (1000.0 / fps);
        } else {
            fps_ema = fps_ema * 0.55 + fps * 0.45;
            avg_ema = avg > 0.05 ? (avg_ema * 0.55 + avg * 0.45) : (1000.0 / fps_ema);
        }
        ov_ticks++;
    }
    int fps_i = (int)(fps_ema + 0.5);
    unsigned fps_col = fps_i >= 55 ? 0x78e678u : (fps_i >= 30 ? 0xffd25au : 0xff6e6eu);
    char ov[1536];
    int k = 0;
    #define OV_APP(...) do { if (k >= 0 && (size_t)k < sizeof ov) { int _w = snprintf(ov + k, sizeof ov - (size_t)k, __VA_ARGS__); if (_w < 0 || (size_t)_w >= sizeof ov - (size_t)k) k = -1; else k += _w; } } while (0)
    OV_APP("ov_on=%d,overlay_pos=%d,overlay_size=%d,overlay_opacity=%d,", mode, pos, size, opacity);
    if (mode == 1) {
        if (fps_i > 0 && avg_ema > 0.05) OV_APP("ov_lines={{\"FPS %d | %.1f ms\",%u},},", fps_i, avg_ema, fps_col);
        else OV_APP("ov_lines={{\"FPS 0\",%u},},", fps_col);
    } else {
        int tgt_fps = rt_gfx_fps_limit();
        if (tgt_fps <= 0) tgt_fps = 60;
        if (tgt_fps > 240) { int hz = rt_window_refresh_hz(); tgt_fps = hz > 0 ? hz : 120; }
        double tgt_ms = 1000.0 / (double)tgt_fps;
        int rw = 0, rh = 0; rt_vk_render_size(&rw, &rh);
        int ncores = 0; double cpu = rt_cpu_percent(2, &ncores);
        double priv_mb = 0.0, ws_mb = 0.0; rt_mem_numbers(&priv_mb, &ws_mb);
        OV_APP("ov_target=%.1f,ov_lines={", tgt_ms);
        OV_APP("{\"FPS   %d\",%u},", fps_i, fps_col);
        if (avg_ema > 0.05) OV_APP("{\"FRAME %.1f ms (max %.0f)\",%u},", avg_ema, mx, 0xebebebu);
        else OV_APP("{\"FRAME -- ms\",%u},", 0xebebebu);
        if (rw > 0 && rh > 0) OV_APP("{\"RES   %d x %d\",%u},", rw, rh, 0xebebebu);
        OV_APP("{\"CPU   %.0f%% (%dc)\",%u},", cpu, ncores > 0 ? ncores : 1, 0x6ec8ffu);
        if (priv_mb > 0.0 || ws_mb > 0.0) OV_APP("{\"RAM   %.1f GB (rss %.1f)\",%u},", priv_mb / 1024.0, ws_mb / 1024.0, 0xe68cffu);
        OV_APP("},ov_graph={");
        float ft[64];
        int m = rt_vk_frame_times(ft, 60);
        for (int i = 0; i < m; i++) {
            float v = (ft[i] >= 0.0f && ft[i] < 9999.0f) ? ft[i] : 0.0f;
            OV_APP("%.1f,", v);
        }
        OV_APP("},");
    }
    #undef OV_APP
    if (k > 0 && (size_t)k < sizeof ov && o + k < (int)n - OV_RESERVE) {
        memcpy(buf + o, ov, (size_t)k);
        o += k;
        buf[o] = 0;
    }
    return o;
}
#endif

/* Current values as a Lua table constructor, e.g. {render_scale=75,upscaler="fsr1",...} */
int rt_gfx_cfg_lua(char *buf, size_t n) {
    int o = snprintf(buf, n, "{");
    for (size_t i = 0; i < sizeof KEYS / sizeof *KEYS && o < (int)n - 80; i++) {
        const GfxKey *k = &KEYS[i]; const char *v;
        if (!strcmp(k->key, "render_scale")) { o += snprintf(buf + o, n - o, "render_scale=%d,", rt_gfx_render_scale()); continue; }
        if (!strcmp(k->key, "fps_limit")) { o += snprintf(buf + o, n - o, "fps_limit=%d,", rt_gfx_fps_limit()); continue; }
#ifdef __APPLE__
        if (!strcmp(k->key, "overlay")) { o += snprintf(buf + o, n - o, "overlay=%d,", rt_overlay_enabled() ? 1 : 0); continue; }
#endif
        v = rt_setting(k->sec, k->ini, NULL);
        if (!v || !*v) v = k->def;
        /* Anti-aliasing is on unless it was switched off (0). The phone profile leaves it off; then the menu's ANTI-ALIASING
         * modes (aa_mode) do nothing and the dithered soft shadows stay grainy. aa_mode = 0 (Off) still turns it off.
         * -1 means the same as no value: the launcher writes -1 into every settings file. */
        if (!strcmp(k->key, "game_aa") && atof(v) < 0) v = "1";
        if (k->kind == 2) { char w[32]; size_t j = 0; for (; v[j] && j < sizeof w - 1 && (isalnum((unsigned char)v[j]) || v[j] == '_'); j++) w[j] = v[j]; w[j] = 0;
                            o += snprintf(buf + o, n - o, "%s=\"%s\",", k->key, w); }
        else o += snprintf(buf + o, n - o, "%s=%g,", k->key, atof(v));
    }
#ifdef WZM_IOS
    if (o < (int)n - 100) o += snprintf(buf + o, n - o, "platform=\"ios\",ios_quality_rev=%u,ios_native=%d,pad_connected=%d,",
                                        ios_quality_revision, !!(ios_active_quality() & IOS_NATIVE),rt_ios_pad_connected());
#endif
    { const char *lg = rt_game_lang(); if (o < (int)n - 24) o += snprintf(buf + o, n - o, "lang=\"%s\",", (lg && !strcmp(lg, "zh")) ? "zh" : "en"); }
    { extern int rt_kbm_cfg_lua(char *, size_t); if (o < (int)n - 16) o += rt_kbm_cfg_lua(buf + o, n - o); }
    if (o < (int)n - 48) o += snprintf(buf + o, n - o, "tier_base=%d,tier=%d,", rt_tier_base, rt_tier);
    {   /* [section] a new id each start (the start screen WARZONE / MULTIPLAYER comes once per start; < 10^6: %g keeps it exact) */
        static unsigned boot = 0; if (!boot) boot = (unsigned)(time(NULL) % 999983u) + 1u;
        if (o < (int)n - 32) o += snprintf(buf + o, n - o, "boot_id=%u,", boot);
    }
    {   /* the last map chosen on the main menu: the menu starts on it again */
        const char *lm = rt_setting("game", "last_map", ""); char w[64]; size_t j = 0;
        for (; lm && lm[j] && j < sizeof w - 1 && (isalnum((unsigned char)lm[j]) || lm[j] == '_'); j++) w[j] = lm[j];
        w[j] = 0;
        if (o < (int)n - 96) o += snprintf(buf + o, n - o, "last_map=\"%s\",", w);
    }
#if defined(__APPLE__) && !defined(WZM_IOS)
    o = append_apple_overlay_lua(buf, n, o);
#endif
    o += snprintf(buf + o, n - o, "}");
    return o;
}

/* F10 (shims_window.c) opens / closes the menu wherever the game is; the Lua side consumes the request. */
volatile int rt_gfx_toggle_request;

/* ---- Swappy bypass ----
 * The game presents through Android's frame-pacing library Swappy (statically linked): 0x2e153fc
 * SwappyVk_setSwapIntervalNS(device, swapchain, 1e9 / target fps), then 0x2e15408 SwappyVk_queuePresent(queue, info)
 * = 0x489594c. Swappy rounds the interval up to whole refresh periods of the display it believes in (16.7 ms here), so
 * the game never went past 60 fps whatever its target. When the player sets a frame-rate limit or turns V-Sync off we
 * present directly, as the game itself does when Swappy is off (0x2e153a4: the vkQueuePresentKHR pointer at
 * img+0xdd61460); the engine's own frame limiter (fed by fps_limit above) and the present mode do the pacing.
 * WZM_SWAPPY=1 keeps Swappy always. */
static int sw_gen = -1, sw_fps = -1, sw_bypass;
int rt_gfx_swappy_hook(Ctx *c) {   /* entry of 0x489594c */
    int g = rt_settings_gen();
    int fps = rt_gfx_fps_limit();
    if (g != sw_gen || fps != sw_fps) {
        const char *e = getenv("WZM_SWAPPY");
        int vs = gfx_effective_vsync();
        int keep = (e && *e) ? !strcmp(e, "1") : rt_setting_int("graphics", "frame_pacing", 0) == 1;
        int next = !keep && (fps != 0 || vs == 0);
        if (sw_gen < 0 || next != sw_bypass) {
            fprintf(stderr, "[gfx] present: %s\n", next ? "direct (Swappy frame pacing bypassed)" : "through Swappy (the game's frame pacing)"); fflush(stderr);
        }
        sw_bypass = next;
        sw_gen = g;
        sw_fps = fps;
    }
    if (!sw_bypass) return 0;
    uint64_t fn = ld64(IMG(0xdd61460));
    if (!fn) return 0;
    uint64_t lr = c->x[30];
    rt_call(c, fn);                 /* x0 = queue, x1 = VkPresentInfoKHR, unchanged: result in x0 */
    c->x[30] = lr;
    return 1;
}
