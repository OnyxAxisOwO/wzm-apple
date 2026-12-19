/* wzm_launcher.c - installer + launcher for the recompiled Warzone Mobile. Layout: a glass tab bar on top
 * (Play / Display / Overlay / Game / Install), a column of cards on the left (game, folders, log, background,
 * rebuild), a frosted detail panel with stats, wide action bars and an install progress bar, and a key-hint bar at
 * the bottom. Look ([theme], 2026-12-12): the WZM theme (dark panels, the game's yellow, Stratum2 from the player's base.apk).
 *
 * Install: drop the .apks onto the window (or Browse), press Install: fetches the toolchain once
 * (tools\setup_toolchain.ps1) and builds (tools\builder.py) into output\WZM, with the build output shown live.
 * Settings: display (resolution, windowed / borderless), in-game overlay (on/off, corner, size, backdrop, lines),
 * game (offline mode, texture quality, live log window). Saved to output\WZM\wzm_settings.ini (read by the game).
 * Play: starts output\WZM\wzm.exe, log in output\WZM\wzm_log.txt. Lives next to WZM-Builder.bat.
 * Updates: at start the launcher reads update.json from the release server (update_url.txt, else [launcher] update_url,
 * else DEFAULT_UPDATE_URL) and offers "Update to <version>" when its build number is newer than version.txt; Update runs
 * tools\update.py --apply (download, checksum, replace the port's files) and then rebuilds from the .apks.
 * Beta channel ([launcher] channel = beta, "..." menu): a personal beta key from staff + the Discord Beta Tester role.
 * "Beta: enter key and sign in" asks for the key (small dialog, saved in %APPDATA%\WZM Recomp\beta_key.txt), then runs
 * tools\beta_client.py login (browser + code); the check then reads the beta update.json with that token and
 * update.py gets --channel beta. version.txt ends in " beta" for beta builds, so switching channels always offers a build. */
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <commdlg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
#include <winhttp.h>
#include "ui.h"

/* ---------------- settings model ---------------- */
static const wchar_t *const RES_L[] = { L"1280 \x00D7 720", L"1600 \x00D7 900", L"1920 \x00D7 1080", L"2560 \x00D7 1440", L"3840 \x00D7 2160" };
static const int RES_W[] = { 1280, 1600, 1920, 2560, 3840 }, RES_H[] = { 720, 900, 1080, 1440, 2160 };
static const wchar_t *const MODE_L[] = { L"Windowed", L"Borderless" };
static const wchar_t *const POS_L[] = { L"Top left", L"Top right", L"Bottom left", L"Bottom right" };
static const wchar_t *const POS_V[] = { L"top-left", L"top-right", L"bottom-left", L"bottom-right" };
static const wchar_t *const SCALE_L[] = { L"75%", L"100%", L"125%", L"150%", L"200%" };
static const wchar_t *const SCALE_V[] = { L"0.75", L"1.0", L"1.25", L"1.5", L"2.0" };
static const wchar_t *const OPAC_L[] = { L"Clear", L"25%", L"40%", L"60%", L"75%", L"90%" };
static const int OPAC_V[] = { 0, 25, 40, 60, 75, 90 };
static const wchar_t *const TEXQ_L[] = { L"Low", L"Medium", L"High" };
static const wchar_t *const RSC_L[] = { L"Game setting", L"100% (native)", L"90%", L"80%", L"75%", L"67%", L"50%" };
static const int RSC_V[] = { 0, 100, 90, 80, 75, 67, 50 };
#define N_RSC 7
static const wchar_t *const UPS_L[] = { L"FSR 1 (sharp)", L"Linear" };
static const wchar_t *const UPS_V[] = { L"fsr1", L"linear" };
static const wchar_t *const SHARP_L[] = { L"Max", L"High", L"Medium", L"Low", L"Off" };
static const wchar_t *const SHARP_V[] = { L"0.0", L"0.25", L"0.5", L"1.0", L"2.0" };
static const wchar_t *const OV_KEY[] = { L"fps", L"frametime", L"graph", L"gpu", L"cpu", L"ram", L"threads", L"resolution", L"textures", L"boot" };
static const wchar_t *const OV_NAME[] = { L"FPS", L"Frame time", L"Frame-time graph", L"GPU load and VRAM", L"CPU load", L"Memory", L"Threads", L"Render resolution", L"Texture decoding", L"Boot status" };
#define N_OV 10
/* game graphics ([game_graphics], applied by the game's own settings code at start-up; -1 = leave the game's choice) */
static const wchar_t *const VQ_L[] = { L"Game setting", L"Peak", L"Very high", L"High", L"Medium", L"Low", L"Very low" };
static const int VQ_V[] = { -1, 0, 1, 2, 3, 4, 5 };
static const wchar_t *const SHQ_L[] = { L"Game setting", L"Low", L"Medium", L"High" };
static const int SHQ_V[] = { -1, 0, 1, 2 };
static const wchar_t *const AA_L[] = { L"Game setting", L"Off", L"On" };
static const int AA_V[] = { -1, 0, 1 };
/* engine settings ([dvars] "<hash>=<value>", kept applied by the game; absent = the game's own value). Value names are
 * the engine's own enum names. Experimental: beyond what the phone presets use. */
static const wchar_t *const LIGHT_L[] = { L"Game setting", L"Normal", L"High", L"Extra", L"Ultra" };
static const int LIGHT_V[] = { -1, 4, 5, 6, 7 };
static const wchar_t *const CASC_L[] = { L"Game setting", L"1 cascade", L"1\x2013" L"2 cascades", L"2\x2013" L"3 cascades" };
static const int CASC_V[] = { -1, 0, 1, 2 };
static const wchar_t *const TF_L[] = { L"Game setting", L"Bilinear", L"2\x00D7 anisotropic", L"4\x00D7 anisotropic", L"8\x00D7 anisotropic", L"16\x00D7 anisotropic" };
static const int TF_V[] = { -1, 1, 2, 3, 4, 5 };
#define DV_LIGHT L"e3f56fe404e467cb"
#define DV_CASC  L"6d194d6c7f21172e"
#define DV_TF    L"c89d1f42b13d341c"
/* the rest of the port's graphics options (same keys and defaults as runtime/gfx_settings.c, the in-game ADVANCED
 * GRAPHICS page). val NULL = remove the key (the game's own value). toggle: labels Off/On, values "0"/"1". */
static const wchar_t *const ONOFF_L[] = { L"Off", L"On" }; static const wchar_t *const ONOFF_V[] = { L"0", L"1" };
static const wchar_t *const FPS_L[] = { L"Game setting", L"30", L"60", L"90", L"120", L"144", L"240", L"Unlimited" };
static const wchar_t *const FPS_V[] = { L"0", L"30", L"60", L"90", L"120", L"144", L"240", L"1000" };
static const wchar_t *const PACE_L[] = { L"Direct when limited", L"Always the game's" };
static const wchar_t *const GFPS_L[] = { L"Game setting", L"Level 1", L"Level 2", L"Level 3", L"Un-capped" };
static const wchar_t *const GFPS_V[] = { L"-1", L"0", L"1", L"2", L"3" };
static const wchar_t *const GRES_L[] = { L"Game setting", L"Low", L"Medium", L"High" };
static const wchar_t *const GRES_V[] = { L"-1", L"0", L"1", L"2" };
static const wchar_t *const GUPS_L[] = { L"Game setting", L"Low", L"High" };
static const wchar_t *const GUPS_V[] = { L"-1", L"0", L"1" };
static const wchar_t *const SHD_L[] = { L"Game setting", L"Default", L"Medium", L"Low" };
static const wchar_t *const SHD_V[] = { NULL, L"0", L"1", L"2" };
static const wchar_t *const ANI_L[] = { L"Off", L"2\x00D7", L"4\x00D7", L"8\x00D7", L"16\x00D7" };
static const wchar_t *const ANI_V[] = { L"0", L"2", L"4", L"8", L"16" };
static const wchar_t *const VIS_L[] = { L"GPU wave ops", L"Plain (fix)" };
static const wchar_t *const SCB_L[] = { L"1", L"16", L"Always lit" }; static const wchar_t *const SCB_V[] = { L"1", L"16", L"1000000" };
static const wchar_t *const DMB_L[] = { L"Off", L"4", L"16", L"64" }; static const wchar_t *const DMB_V[] = { L"0", L"4", L"16", L"64" };
static const wchar_t *const DBS_L[] = { L"0.5\x00D7", L"1\x00D7", L"2\x00D7", L"4\x00D7" }; static const wchar_t *const DBS_V[] = { L"0.5", L"1", L"2", L"4" };
static const wchar_t *const DBA_L[] = { L"-8", L"0", L"+8" }; static const wchar_t *const DBA_V[] = { L"-8", L"0", L"8" };
/* device tier ([game] device_spec): the game's choice, Low (0) or Medium (1 = the game's "Base"); High is not offered */
static const wchar_t *const TIER_L[] = { L"Game setting", L"Low", L"Medium" }; static const wchar_t *const TIER_V[] = { L"-1", L"0", L"1" };
static const wchar_t *const MSENS_L[] = { L"0.25", L"0.5", L"0.75", L"1.0", L"1.25", L"1.5", L"2.0", L"3.0", L"4.0" }; static const wchar_t *const MSENS_V[] = { L"0.25", L"0.5", L"0.75", L"1.0", L"1.25", L"1.5", L"2.0", L"3.0", L"4.0" };
static const wchar_t *const MSY_L[] = { L"0.5\x00D7", L"0.75\x00D7", L"1\x00D7", L"1.25\x00D7", L"1.5\x00D7" }; static const wchar_t *const MSY_V[] = { L"0.5", L"0.75", L"1.0", L"1.25", L"1.5" };
static const wchar_t *const FOV_L[] = { L"Game setting", L"60", L"70", L"80", L"90", L"100", L"110", L"120" }; static const wchar_t *const FOV_V[] = { L"-1", L"60", L"70", L"80", L"90", L"100", L"110", L"120" };
static const wchar_t *const AAM_L[] = { L"Game setting", L"Off", L"SMAA 1x", L"SMAA T2x", L"Filmic SMAA T2x" }; static const wchar_t *const AAM_V[] = { NULL, L"0", L"1", L"2", L"3" };
static const wchar_t *const SMQ_L[] = { L"Game setting", L"Very low", L"Low" }; static const wchar_t *const SMQ_V[] = { NULL, L"0", L"1" };
static const wchar_t *const EUP_L[] = { L"Game setting", L"Off", L"CAS sharpening", L"AMD FSR 1", L"AMD FSR 2" }; static const wchar_t *const EUP_V[] = { NULL, L"0", L"2", L"3", L"4" };
static const wchar_t *const EUQ_L[] = { L"Game setting", L"Ultra performance", L"Performance", L"Balanced", L"Quality", L"Ultra quality", L"Native" }; static const wchar_t *const EUQ_V[] = { NULL, L"0", L"1", L"2", L"3", L"4", L"6" };
static const wchar_t *const AOM_L[] = { L"Game setting", L"Off", L"GTAO", L"MDAO", L"GTAO + MDAO" }; static const wchar_t *const AOM_V[] = { NULL, L"0", L"1", L"2", L"3" };
static const wchar_t *const AOQ_L[] = { L"Game setting", L"Low", L"Medium", L"High", L"Ultra" }; static const wchar_t *const AOQ_V[] = { NULL, L"0", L"1", L"2", L"3" };
static const wchar_t *const REF_L[] = { L"Game setting", L"Off", L"Water depth", L"Water depth + SSR" }; static const wchar_t *const REF_V[] = { NULL, L"0", L"1", L"2" };
static const wchar_t *const CBF_L[] = { L"Off", L"Protanope", L"Deuteranope", L"Tritanope" }; static const wchar_t *const CBF_V[] = { NULL, L"1", L"2", L"3" };
static const wchar_t *const MAIM_L[] = { L"1:1 (direct)", L"Stick emulation" }; static const wchar_t *const MAIM_V[] = { L"direct", L"stick" };
static const wchar_t *const MSM_L[] = { L"Off", L"10 ms", L"25 ms", L"50 ms" }; static const wchar_t *const MSM_V[] = { L"0", L"10", L"25", L"50" };
/* content download: parallel downloads of tools\content_setup.py ([network] download_jobs, 2026-12-07) */
static const wchar_t *const DLJ_L[] = { L"Normal (16)", L"Fast (32)", L"Very fast (48)", L"Maximum (64)" }; static const wchar_t *const DLJ_V[] = { L"16", L"32", L"48", L"64" };
typedef struct { const wchar_t *sec, *key, *name; int n; const wchar_t *const *lab, *const *val; int def, toggle; } LOpt;
#define TOG(sec, key, name, def) { sec, key, name, 2, ONOFF_L, ONOFF_V, def, 1 }
enum { O_FPS, O_VSYNC, O_PACE, O_GFPS, O_GRES, O_GUPS, O_SHADER, O_ANISO,
       O_FIX0, O_FIX_END = O_FIX0 + 11, O_EXP0 = O_FIX_END, O_EXP_TOG_END = O_EXP0 + 6, O_EXP_END = O_EXP_TOG_END + 7,
       O_TIER = O_EXP_TOG_END + 5, O_KBM = O_EXP_END, O_MSENS, O_MSENSY, O_MSMOOTH, O_INVY, O_AIMTOG, O_GFOV, O_MAIM, O_AAM, O_SMQ, O_EUP, O_EUQ, O_AOM, O_AOQ, O_REF, O_CBF, O_TEXDL, O_DLJOBS, N_LOPT };
static const LOpt LOPT[N_LOPT] = {
    { L"graphics", L"fps_limit", L"Frame-rate limit", 8, FPS_L, FPS_V, 0, 0 },
    TOG(L"graphics", L"vsync", L"V-Sync (next start)", 1),
    { L"graphics", L"frame_pacing", L"Frame pacing", 2, PACE_L, ONOFF_V, 0, 0 },
    { L"game_graphics", L"fps_target", L"FPS target", 5, GFPS_L, GFPS_V, 0, 0 },
    { L"game_graphics", L"resolution_mode", L"Resolution", 4, GRES_L, GRES_V, 0, 0 },
    { L"game_graphics", L"upscaling", L"Upscaling quality", 3, GUPS_L, GUPS_V, 0, 0 },
    { L"dvars", L"b96259c923b7ac85", L"Shader quality", 4, SHD_L, SHD_V, 0, 0 },
    { L"graphics", L"anisotropy", L"Anisotropy override", 5, ANI_L, ANI_V, 0, 0 },
    /* fixes (on by default) */
    TOG(L"graphics", L"vt_decode", L"BR terrain tile decode", 1),
    { L"graphics", L"subgroup_size", L"Visibility shader", 2, VIS_L, ONOFF_V, 1, 0 },
    TOG(L"graphics", L"load_sync", L"Loading sync", 1),
    TOG(L"graphics", L"image1d_transition", L"1-D image layout fix", 1),
    TOG(L"graphics", L"invariant_position", L"Invariant positions", 1),
    TOG(L"graphics", L"static_shading_rate", L"Fixed shading rate", 1),
    TOG(L"graphics", L"pipeline_cache", L"Pipeline cache on disk", 1),
    TOG(L"graphics", L"astc_gpu", L"GPU texture decoding", 1),
    TOG(L"graphics", L"half_float_shaders", L"Half-float shaders", 1),
    TOG(L"graphics", L"depth_clamp_fix", L"Depth clamp fix", 1),
    TOG(L"graphics", L"queue_order", L"Second-queue sync", 1),
    /* experimental (earlier tests; off by default) */
    TOG(L"graphics", L"shadow_compare_fix", L"Shadow compare in shader", 0),
    TOG(L"graphics", L"linear_depth32", L"32-bit linear depth", 0),
    TOG(L"graphics", L"depth24_emulation", L"24-bit shadow depth", 0),
    TOG(L"graphics", L"ftou_floor", L"Float-to-uint floor", 0),
    TOG(L"graphics", L"single_queue", L"Single GPU queue", 0),
    TOG(L"graphics", L"depth_bias_live", L"Live depth bias", 0),
    { L"graphics", L"shadow_compare_bias", L"Shadow compare bias", 3, SCB_L, SCB_V, 0, 0 },
    { L"graphics", L"depth_match_bias", L"Depth match tolerance", 4, DMB_L, DMB_V, 0, 0 },
    { L"graphics", L"depth_bias_scale", L"Depth bias scale", 4, DBS_L, DBS_V, 1, 0 },
    { L"graphics", L"depth_slope_scale", L"Depth slope scale", 4, DBS_L, DBS_V, 1, 0 },
    { L"graphics", L"depth_bias_add", L"Depth bias add", 3, DBA_L, DBA_V, 1, 0 },
    { L"game", L"device_spec", L"Device tier", 3, TIER_L, TIER_V, 0, 0 },
    { L"graphics", L"single_queue", NULL, 0, NULL, NULL, 0, 0 },   /* spare (not shown) */
    TOG(L"input", L"keyboard_mouse", L"Keyboard + mouse", 1),
    { L"input", L"mouse_sensitivity", L"Mouse sensitivity", 9, MSENS_L, MSENS_V, 3, 0 },
    { L"input", L"mouse_sensitivity_y", L"Vertical sensitivity", 5, MSY_L, MSY_V, 2, 0 },
    { L"input", L"mouse_smoothing", L"Mouse smoothing", 4, MSM_L, MSM_V, 2, 0 },
    TOG(L"input", L"invert_y", L"Invert vertical", 0),
    TOG(L"input", L"aim_toggle", L"Aim: toggle", 0),
    { L"game_graphics", L"fov", L"Field of view", 8, FOV_L, FOV_V, 0, 0 },
    { L"input", L"mouse_aim", L"Mouse aim", 2, MAIM_L, MAIM_V, 0, 0 },
    /* engine graphics (dvars; first entry = the game's own value, the key is removed) */
    { L"dvars", L"d2a2a59552643885", L"Anti-aliasing", 5, AAM_L, AAM_V, 0, 0 },
    { L"dvars", L"7b374f8d8b8f7d8e", L"SMAA quality", 3, SMQ_L, SMQ_V, 0, 0 },
    { L"dvars", L"fa96a2168c519506", L"Engine upscaler / sharpener", 5, EUP_L, EUP_V, 0, 0 },
    { L"dvars", L"19e76c718fbb7351", L"Upscaling quality", 7, EUQ_L, EUQ_V, 0, 0 },
    { L"dvars", L"a2745f0302a0d8df", L"Ambient occlusion", 5, AOM_L, AOM_V, 0, 0 },
    { L"dvars", L"aea2a028c757852f", L"Ambient occlusion quality", 5, AOQ_L, AOQ_V, 0, 0 },
    { L"dvars", L"96831d6a7b80c1e0", L"Reflections", 4, REF_L, REF_V, 0, 0 },
    { L"dvars", L"3e3a6b203eb7c47a", L"Colour-blind filter", 4, CBF_L, CBF_V, 0, 0 },
    /* streamed texture / model detail: content_setup.py step 4 (read again during the download) and the game's own
     * fetching of missing ones (runtime/shims_io.c); 0 = skipped, the game shows them at lower detail */
    TOG(L"network", L"texture_dl", L"Texture download", 1),
    { L"network", L"download_jobs", L"Download connections", 4, DLJ_L, DLJ_V, 2, 0 },
};
static struct { int backdrop, res, mode, rscale, ups, sharp, ov_on, ov_pos, ov_scale, ov_opac, ov[N_OV], offline, texq, console, vq, shq, aa, light, casc, tf, opt[N_LOPT]; } S;

static wchar_t g_root[MAX_PATH], g_game[MAX_PATH], g_ini[MAX_PATH], g_apks[MAX_PATH];
static volatile LONG g_building; static int g_installed;
static int g_beta, g_have_beta;      /* [launcher] channel = beta; the installed build came from the beta channel */
static int g_beta_unlocked;          /* [launcher] beta_unlocked = 1: the build number was clicked 5 times (Luka 2026-12-16) */
#define BETA_SHOWN (g_beta_unlocked || g_beta || g_have_beta)   /* no sign of the beta until then; a beta install always shows it */
static volatile LONG g_beta_login;   /* "Beta: sign in with Discord" is running */
static wchar_t g_beta_code[16];      /* the code beta_client.py shows, for the card */
static int g_content;            /* content_state.txt: 0 not downloaded, 1 incomplete, 2 complete */
static volatile LONG g_cpct, g_content_only;   /* content download progress (percent), and a download started on its own */
static void path_join(wchar_t *out, const wchar_t *a, const wchar_t *b) { swprintf(out, MAX_PATH, L"%ls\\%ls", a, b); }
static int file_exists(const wchar_t *p) { DWORD a = GetFileAttributesW(p); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
static int ini_int(const wchar_t *s, const wchar_t *k, int d) { return (int)GetPrivateProfileIntW(s, k, d, g_ini); }
static wchar_t g_pname[32];   /* [game] player_name */
static void ini_str(const wchar_t *s, const wchar_t *k, const wchar_t *d, wchar_t *o, int n) { GetPrivateProfileStringW(s, k, d, o, n, g_ini); }
static void ini_set(const wchar_t *s, const wchar_t *k, const wchar_t *v) { WritePrivateProfileStringW(s, k, v, g_ini); }
static void ini_seti(const wchar_t *s, const wchar_t *k, int v) { wchar_t b[32]; swprintf(b, 32, L"%d", v); ini_set(s, k, b); }
static int pick(const wchar_t *v, const wchar_t *const *opts, int n, int def) { for (int i = 0; i < n; i++) if (!wcscmp(v, opts[i])) return i; return def; }
static int pick_int(int v, const int *vals, int n) { for (int i = 0; i < n; i++) if (vals[i] == v) return i; return 0; }
static void ini_set_or_clear(const wchar_t *s, const wchar_t *k, int v) { if (v < 0) WritePrivateProfileStringW(s, k, NULL, g_ini); else ini_seti(s, k, v); }
static void load_settings(void) {
    int w = ini_int(L"display", L"width", 1600), h = ini_int(L"display", L"height", 900); S.res = 1;
    for (int i = 0; i < 5; i++) if (RES_W[i] == w && RES_H[i] == h) S.res = i;
    wchar_t b[MAX_PATH]; ini_str(L"display", L"mode", L"windowed", b, 64); S.mode = !wcscmp(b, L"borderless");
    { int v = ini_int(L"graphics", L"render_scale", 0); S.rscale = 0; for (int i = 0; i < N_RSC; i++) if (RSC_V[i] == v) S.rscale = i; }
    ini_str(L"graphics", L"upscaler", L"fsr1", b, 64); S.ups = pick(b, UPS_V, 2, 0);
    ini_str(L"graphics", L"fsr_sharpness", L"0.25", b, 64); S.sharp = pick(b, SHARP_V, 5, 1);
    S.ov_on = ini_int(L"overlay", L"enabled", 1) != 0;
    ini_str(L"overlay", L"position", L"top-left", b, 64); S.ov_pos = pick(b, POS_V, 4, 0);
    ini_str(L"overlay", L"scale", L"1.0", b, 64); S.ov_scale = pick(b, SCALE_V, 5, 1);
    int op = ini_int(L"overlay", L"opacity", 60); S.ov_opac = 3; for (int i = 0; i < 6; i++) if (OPAC_V[i] == op) S.ov_opac = i;
    for (int i = 0; i < N_OV; i++) S.ov[i] = ini_int(L"overlay", OV_KEY[i], 1) != 0;
    { wchar_t bd[32]; ini_str(L"launcher", L"window_backdrop", L"picture", bd, 32);   /* [theme] new key: the game art by default */
      S.backdrop = !wcscmp(bd, L"picture") ? 2 : !wcscmp(bd, L"mica") ? 1 : 0; }
    { wchar_t chn[16]; ini_str(L"launcher", L"channel", L"stable", chn, 16); g_beta = !_wcsicmp(chn, L"beta"); }
    g_beta_unlocked = ini_int(L"launcher", L"beta_unlocked", 0) != 0;
    S.offline = ini_int(L"launcher", L"offline", 1) != 0; S.console = ini_int(L"launcher", L"console", 1) != 0;
    S.texq = ini_int(L"game", L"texture_quality", 2); if (S.texq < 0 || S.texq > 2) S.texq = 2;
    ini_str(L"launcher", L"apks", L"", g_apks, MAX_PATH);
    ini_str(L"game", L"player_name", L"", g_pname, 32);
    S.vq = pick_int(ini_int(L"game_graphics", L"visual_quality", -1), VQ_V, 7);
    S.shq = pick_int(ini_int(L"game_graphics", L"shadow_quality", -1), SHQ_V, 4);
    S.aa = pick_int(ini_int(L"game_graphics", L"anti_aliasing", -1), AA_V, 3);
    S.light = pick_int(ini_int(L"dvars", DV_LIGHT, -1), LIGHT_V, 5);
    S.casc = pick_int(ini_int(L"dvars", DV_CASC, -1), CASC_V, 4);
    S.tf = pick_int(ini_int(L"dvars", DV_TF, -1), TF_V, 6);
    for (int i = 0; i < N_LOPT; i++) {
        const LOpt *o = &LOPT[i]; S.opt[i] = o->def; if (!o->n) continue;
        ini_str(o->sec, o->key, L"\x01", b, 64);
        if (b[0] == 1) continue;                                   /* not in the ini: the default */
        for (int k = 0; k < o->n; k++) if (o->val[k] && (!wcscmp(b, o->val[k]) || ((iswdigit(b[0]) || b[0] == L'-') && wcstod(b, NULL) == wcstod(o->val[k], NULL)))) { S.opt[i] = k; break; }
    }
}
static void save_settings(void) {
    CreateDirectoryW(g_game, NULL);
    ini_seti(L"display", L"width", RES_W[S.res]); ini_seti(L"display", L"height", RES_H[S.res]);
    ini_set(L"display", L"mode", S.mode ? L"borderless" : L"windowed");
    ini_seti(L"graphics", L"render_scale", RSC_V[S.rscale]);
    ini_set(L"graphics", L"upscaler", UPS_V[S.ups]); ini_set(L"graphics", L"fsr_sharpness", SHARP_V[S.sharp]);
    ini_seti(L"overlay", L"enabled", S.ov_on); ini_set(L"overlay", L"position", POS_V[S.ov_pos]);
    ini_set(L"overlay", L"scale", SCALE_V[S.ov_scale]); ini_seti(L"overlay", L"opacity", OPAC_V[S.ov_opac]);
    for (int i = 0; i < N_OV; i++) ini_seti(L"overlay", OV_KEY[i], S.ov[i]);
    ini_set(L"launcher", L"window_backdrop", S.backdrop == 2 ? L"picture" : S.backdrop == 1 ? L"mica" : L"acrylic");
    ini_set(L"launcher", L"channel", g_beta ? L"beta" : L"stable");
    ini_seti(L"launcher", L"offline", S.offline); ini_seti(L"launcher", L"console", S.console); ini_seti(L"game", L"texture_quality", S.texq);
    ini_set(L"launcher", L"apks", g_apks);
    ini_seti(L"game_graphics", L"visual_quality", VQ_V[S.vq]); ini_seti(L"game_graphics", L"shadow_quality", SHQ_V[S.shq]);
    ini_seti(L"game_graphics", L"anti_aliasing", AA_V[S.aa]);
    for (int i = 0; i < N_LOPT; i++) { const LOpt *o = &LOPT[i]; if (!o->n) continue; const wchar_t *v = o->val[S.opt[i]]; WritePrivateProfileStringW(o->sec, o->key, v, g_ini); }
    ini_set_or_clear(L"dvars", DV_LIGHT, LIGHT_V[S.light]); ini_set_or_clear(L"dvars", DV_CASC, CASC_V[S.casc]); ini_set_or_clear(L"dvars", DV_TF, TF_V[S.tf]);
    wchar_t tqf[MAX_PATH]; swprintf(tqf, MAX_PATH, L"%ls\\fs\\storage\\emulated\\0\\Android\\data\\com.activision.callofduty.wzm310x\\files\\local-texture-quality.txt", g_game);
    if (GetFileAttributesW(tqf) != INVALID_FILE_ATTRIBUTES) { FILE *f = _wfopen(tqf, L"wb"); if (f) { fprintf(f, "%d", S.texq); fclose(f); } }
}
/* [repair] (2026-12-11, ticket #0049) "Repair game content": the content download + check, then the game's own content
 * tables are moved aside (tools\content_setup.py --repair), so its installer rebuilds them at the next start. For
 * DEV ERROR 6036 [/code_reloadable.ff]: after crashes during the first starts the tables can lose a zone that is on disk,
 * and the game closes before the menu every time. The last log is checked for that error (start, focus, after a run);
 * the log a repair was made for is remembered ([launcher] repair_log), so its old error is not shown again. */
static volatile LONG g_repair;   /* the content run in progress is a repair */
static int g_need_repair;        /* the last game log ends in DEV ERROR 6036 (content tables) */
static unsigned long long log_stamp(void) {   /* last write time of wzm_log.txt, 0 if none */
    wchar_t p[MAX_PATH]; path_join(p, g_game, L"wzm_log.txt"); WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExW(p, GetFileExInfoStandard, &d)) return 0;
    return ((unsigned long long)d.ftLastWriteTime.dwHighDateTime << 32) | d.ftLastWriteTime.dwLowDateTime;
}
static void check_log_6036(void) {
    g_need_repair = 0; if (!g_installed) return;
    unsigned long long st = log_stamp(); if (!st) return;
    wchar_t done[40]; ini_str(L"launcher", L"repair_log", L"", done, 40);
    if (done[0] && _wcstoui64(done, NULL, 10) == st) return;
    wchar_t p[MAX_PATH]; path_join(p, g_game, L"wzm_log.txt"); FILE *f = _wfopen(p, L"rb"); if (!f) return;
    static char b[65537]; _fseeki64(f, 0, SEEK_END); long long n = _ftelli64(f); if (n > 65536) _fseeki64(f, n - 65536, SEEK_SET); else _fseeki64(f, 0, SEEK_SET);
    size_t got = fread(b, 1, 65536, f); fclose(f); b[got] = 0;
    for (size_t i = 0; i < got; i++) if (!b[i]) b[i] = ' ';
    g_need_repair = strstr(b, "DEV ERROR 6036 [/code_") != NULL;
}
static void check_installed(void) {
    wchar_t exe[MAX_PATH]; path_join(exe, g_game, L"wzm.exe"); g_installed = file_exists(exe);
    wchar_t cs[MAX_PATH]; path_join(cs, g_game, L"content_state.txt"); g_content = 0;
    FILE *f = _wfopen(cs, L"rb"); if (f) { char b[16] = ""; if (fgets(b, sizeof b, f)) g_content = !strncmp(b, "complete", 8) ? 2 : 1; fclose(f); }
    check_log_6036();
}

/* ---------------- build log (lines from the install thread) ---------------- */
#define LOG_MAX 400
static wchar_t *g_log[LOG_MAX]; static int g_nlog, g_logscroll; static CRITICAL_SECTION g_logcs;
static HWND g_wnd;
static volatile LONG g_step;   /* install step from the builder output, 0 = idle, 1..4 */
static void log_line(const wchar_t *t) {
    EnterCriticalSection(&g_logcs);
    if (g_nlog == LOG_MAX) { free(g_log[0]); memmove(g_log, g_log + 1, (LOG_MAX - 1) * sizeof *g_log); g_nlog--; }
    g_log[g_nlog++] = _wcsdup(t);
    if (!wcsncmp(t, L"Beta sign-in code:", 18)) { const wchar_t *c = t + 18; while (*c == L' ') c++; wcsncpy(g_beta_code, c, 15); g_beta_code[15] = 0; }
    if (!wcsncmp(t, L"=== content ", 12)) { InterlockedExchange(&g_step, 5); InterlockedExchange(&g_cpct, (LONG)wcstol(t + 12, NULL, 10)); }
    else if (!wcsncmp(t, L"=== update ", 11) && iswdigit(t[11])) { InterlockedExchange(&g_step, 6); InterlockedExchange(&g_cpct, (LONG)wcstol(t + 11, NULL, 10)); }
    else { if (!wcsncmp(t, L"=== ", 4) && t[4] >= L'1' && t[4] <= L'4') { int a = t[4] - L'0', b = a; if (t[5] == L'-' && t[6] >= L'1' && t[6] <= L'4') b = t[6] - L'0'; (void)b; InterlockedExchange(&g_step, a); } }
    LeaveCriticalSection(&g_logcs);
    InvalidateRect(g_wnd, NULL, FALSE);
}
static void log_utf8(const char *s) { wchar_t w[1200]; MultiByteToWideChar(CP_UTF8, 0, s, -1, w, 1200); w[1199] = 0; log_line(w); }
static int run_streamed(wchar_t *cmd, const wchar_t *cwd) {
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE }; HANDLE r, w;
    if (!CreatePipe(&r, &w, &sa, 0)) return -1;
    SetHandleInformation(r, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si; ZeroMemory(&si, sizeof si); si.cb = sizeof si; si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = w; si.hStdError = w;
    PROCESS_INFORMATION pi;
    if (!CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, cwd, &si, &pi)) { CloseHandle(r); CloseHandle(w); return -1; }
    CloseHandle(w);
    char buf[4096], line[1100]; size_t ll = 0; DWORD got;
    while (ReadFile(r, buf, sizeof buf, &got, NULL) && got)
        for (DWORD i = 0; i < got; i++) { char ch = buf[i]; if (ch == '\r') continue;
            if (ch == '\n' || ll == sizeof line - 1) { line[ll] = 0; log_utf8(line); ll = 0; } else line[ll++] = ch; }
    if (ll) { line[ll] = 0; log_utf8(line); }
    CloseHandle(r); WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code); CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    return (int)code;
}
#define WM_APP_DONE (WM_APP + 2)
/* content: tools\content_setup.py downloads the game's content (zones and streamed textures / models) from its own CDN
 * once; resumable, and a failure does not undo the install (the game still runs and fetches missing parts in play) */
static int run_content(const wchar_t *tc) {
    wchar_t cmd[4 * MAX_PATH], langs[64]; ini_str(L"launcher", L"content_langs", L"eng", langs, 64);
    swprintf(cmd, 4 * MAX_PATH, L"\"%ls\\python\\python.exe\" -u \"%ls\\tools\\content_setup.py\" --game \"%ls\" --langs \"%ls\"%ls", tc, g_root, g_game, langs, g_repair ? L" --repair" : L"");
    unsigned long long st = g_repair ? log_stamp() : 0;
    int rc = run_streamed(cmd, g_root);
    if (g_repair) { wchar_t v[40]; swprintf(v, 40, L"%llu", st); ini_set(L"launcher", L"repair_log", v);   /* [repair] that log's error is dealt with */
        log_line(L"\x2714 Repair: the game's content list was reset. The next Play rebuilds it \x2014 stay online and let the first start run (it can take several minutes and download a few GB)."); }
    int skipped = 0; { wchar_t cs[MAX_PATH]; path_join(cs, g_game, L"content_state.txt"); FILE *f = _wfopen(cs, L"rb");
        if (f) { char b[200] = ""; if (fgets(b, sizeof b, f)) skipped = strstr(b, "streams=skipped") != NULL; fclose(f); } }
    log_line(rc == 0 ? (skipped ? L"\x2714 Game content complete, without the streamed textures and models (Texture download is off in Game)."
                                : L"\x2714 Game content complete \x2014 the game runs offline with everything.")
                     : L"\x26A0 Game content is not complete (no internet, or the servers did not answer). Press \x201C" L"Download content\x201D to continue later; the game still runs.");
    return rc;
}
static DWORD WINAPI install_thread(LPVOID arg) {
    (void)arg; wchar_t cmd[4 * MAX_PATH], tc[MAX_PATH], out[MAX_PATH];
    path_join(tc, g_root, L"_toolchain"); path_join(out, g_root, L"output");
    log_line(L"\x25B8 Step 1 of 3 \x2014 toolchain (portable Python + llvm-mingw, downloaded once)");
    swprintf(cmd, 4 * MAX_PATH, L"powershell -NoProfile -ExecutionPolicy Bypass -File \"%ls\\tools\\setup_toolchain.ps1\" -Dest \"%ls\"", g_root, tc);
    int rc = run_streamed(cmd, g_root);
    if (rc == 0) {
        log_line(L"\x25B8 Step 2 of 3 \x2014 recompiling the game (the first build takes a while)");
        swprintf(cmd, 4 * MAX_PATH, L"\"%ls\\python\\python.exe\" -u \"%ls\\tools\\builder.py\" \"%ls\" --toolchain \"%ls\\llvm-mingw\" --out \"%ls\" --release", tc, g_root, g_apks, tc, out);
        rc = run_streamed(cmd, g_root);
    }
    if (rc == 0) { log_line(L"\x25B8 Step 3 of 3 \x2014 game content from the game's servers (about 10 GB the first time)"); run_content(tc); }
    log_line(rc == 0 ? L"\x2714 Install finished \x2014 press Play." : L"\x2716 Install failed \x2014 see the messages above (also output\\build_log.txt).");
    PostMessageW(g_wnd, WM_APP_DONE, (WPARAM)rc, 0);
    return 0;
}
static DWORD WINAPI content_thread(LPVOID arg) {
    (void)arg; wchar_t tc[MAX_PATH]; path_join(tc, g_root, L"_toolchain");
    wchar_t py[MAX_PATH]; path_join(py, tc, L"python\\python.exe");
    if (!file_exists(py)) log_line(L"\x2716 The toolchain is missing: run Install first.");
    else { log_line(g_repair ? L"\x25B8 Repairing game content (download + check, then the game's content list is reset)" : L"\x25B8 Downloading game content (continues where it stopped)"); run_content(tc); }
    InterlockedExchange(&g_repair, 0);
    PostMessageW(g_wnd, WM_APP_DONE, 0, 0);
    return 0;
}

/* ---------------- updates from the release server (update.json; tools\update.py does the download and install) ---------------- */
#define DEFAULT_UPDATE_URL L"https://github.com/Warzone-Mobile-Recompiled/wzm-releases/releases/latest/download/"
#define WM_APP_UPDCHECK (WM_APP + 3)
#define WM_APP_UPDATED  (WM_APP + 4)
#define BETA_FILES_URL L"https://ls-releases.duckdns.org/beta/files/windows/"   /* Discord-gated beta channel (tools/beta_client.py) */
#define WM_APP_BETA     (WM_APP + 13)
static volatile LONG g_upd;   /* 0 not checked, 1 checking, 2 newer build on the server, 3 up to date, 4 server not reachable, 5 no update.json,
                               * 6 beta: not signed in / sign-in expired, 7 beta: this Discord account is not a Beta Tester */
static int beta_token(char *o, int n) {   /* %APPDATA%\WZM Recomp\beta_token.txt, written by beta_client.py login */
    wchar_t p[MAX_PATH]; DWORD k = GetEnvironmentVariableW(L"APPDATA", p, MAX_PATH); o[0] = 0;
    if (!k || k >= MAX_PATH - 40) return 0;
    wcscat(p, L"\\WZM Recomp\\beta_token.txt");
    FILE *f = _wfopen(p, L"rb"); if (!f) return 0;
    if (fgets(o, n, f)) o[strcspn(o, "\r\n \t")] = 0;
    fclose(f); return o[0] != 0;
}
static long long g_have_build, g_upd_build; static wchar_t g_have_ver[64], g_upd_ver[64], g_upd_url[512];
static void update_url(wchar_t *o, int n) {
    wchar_t p[MAX_PATH]; path_join(p, g_root, L"update_url.txt"); o[0] = 0;
    FILE *f = _wfopen(p, L"rb");
    if (f) { char b[512] = ""; if (fgets(b, sizeof b, f)) { char *q = b; if ((unsigned char)q[0] == 0xEF && (unsigned char)q[1] == 0xBB && (unsigned char)q[2] == 0xBF) q += 3;
                                                          q[strcspn(q, "\r\n \t")] = 0; MultiByteToWideChar(CP_UTF8, 0, q, -1, o, n); } fclose(f); }
    if (!o[0]) ini_str(L"launcher", L"update_url", L"", o, n);
    if (!o[0]) { wcsncpy(o, DEFAULT_UPDATE_URL, n - 1); o[n - 1] = 0; }
}
static void read_version(void) {   /* version.txt next to the launcher: "<build> <name>" */
    wchar_t p[MAX_PATH]; path_join(p, g_root, L"version.txt"); g_have_build = 0; g_have_ver[0] = 0; g_have_beta = 0;
    FILE *f = _wfopen(p, L"rb"); if (!f) return;
    char b[160] = "", v[64] = "", ch[16] = ""; long long n = 0;
    if (fgets(b, sizeof b, f) && sscanf(b, "%lld %63s %15s", &n, v, ch) >= 1) { g_have_build = n; g_have_beta = !strcmp(ch, "beta"); MultiByteToWideChar(CP_UTF8, 0, v, -1, g_have_ver, 64); }
    fclose(f);
}
static int http_get_h(const wchar_t *url, char *out, int cap, const wchar_t *hdr) {   /* small GET; bytes read, -1, or -<HTTP status> */
    URL_COMPONENTS u; wchar_t host[256], path[1024]; ZeroMemory(&u, sizeof u); u.dwStructSize = sizeof u;
    u.lpszHostName = host; u.dwHostNameLength = 256; u.lpszUrlPath = path; u.dwUrlPathLength = 1024;
    if (!WinHttpCrackUrl(url, 0, 0, &u)) return -1;
    HINTERNET s = WinHttpOpen(L"WZM-Launcher-Update", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) return -1;
    WinHttpSetTimeouts(s, 5000, 5000, 8000, 8000);
    int got = -1;
    HINTERNET c = WinHttpConnect(s, host, u.nPort, 0);
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) : NULL;
    if (r && WinHttpSendRequest(r, hdr ? hdr : L"Cache-Control: no-cache\r\n", (DWORD)-1, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(r, NULL)) {
        DWORD st = 0, sl = sizeof st;
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &st, &sl, WINHTTP_NO_HEADER_INDEX);
        if (st != 200) got = st >= 2 ? -(int)st : -2;
        if (st == 200) { DWORD n = 0; got = 0; while (got < cap - 1 && WinHttpReadData(r, out + got, (DWORD)(cap - 1 - got), &n) && n) got += (int)n; out[got] = 0; }
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    return got;
}
static int http_get(const wchar_t *url, char *out, int cap) { int r = http_get_h(url, out, cap, NULL); return r < -1 ? -2 : r; }   /* -2: not 200 */
static const char *json_val(const char *j, const char *key) {   /* the value after "key": in the flat update.json */
    char k[64]; snprintf(k, sizeof k, "\"%s\"", key); const char *p = strstr(j, k); if (!p) return NULL;
    p = strchr(p + strlen(k), ':'); if (!p) return NULL;
    for (p++; *p == ' ' || *p == '\t' || *p == '\r' || *p == '\n'; p++) ;
    return p;
}
static DWORD WINAPI update_check_thread(LPVOID arg) {
    (void)arg; read_version(); update_url(g_upd_url, 512);
    wchar_t url[600], hdr[320] = L""; size_t L = wcslen(g_upd_url);
    int beta = g_beta && !wcsstr(g_upd_url, L"no-updates");   /* the dev folder's update_url.txt switches off every channel */
    if (beta) {   /* beta channel: the token from "Beta: sign in with Discord" */
        char tok[200]; wchar_t wt[200]; wcscpy(url, BETA_FILES_URL L"update.json");
        if (!beta_token(tok, sizeof tok)) { InterlockedExchange(&g_upd, 6); PostMessageW(g_wnd, WM_APP_UPDCHECK, 0, 0); return 0; }
        MultiByteToWideChar(CP_UTF8, 0, tok, -1, wt, 200); wt[199] = 0;
        swprintf(hdr, 320, L"Authorization: Bearer %ls\r\nCache-Control: no-cache\r\n", wt);
    }
    else if (L >= 5 && !_wcsicmp(g_upd_url + L - 5, L".json")) wcscpy(url, g_upd_url);
    else swprintf(url, 600, L"%ls%lsupdate.json", g_upd_url, L && g_upd_url[L - 1] == L'/' ? L"" : L"/");
    char j[4096]; LONG st = 4; int got = http_get_h(url, j, sizeof j, hdr[0] ? hdr : NULL);
    if (got < -1) st = beta && got == -401 ? 6 : beta && got == -403 ? 7 : 5;   /* 5: server answers, but has no release (update.json) */
    if (got > 0) {
        const char *b = json_val(j, "build"), *v = json_val(j, "version");
        if (b && *b >= '0' && *b <= '9') {
            g_upd_build = _atoi64(b); g_upd_ver[0] = 0;
            if (v && *v == '"') { char t[64]; int i = 0; for (v++; *v && *v != '"' && i < 63; ) t[i++] = *v++; t[i] = 0; MultiByteToWideChar(CP_UTF8, 0, t, -1, g_upd_ver, 64); }
            st = g_upd_build > g_have_build || (g_have_beta != beta && g_upd_build != g_have_build) ? 2 : 3;   /* other channel: always offer it */
        }
    }
    InterlockedExchange(&g_upd, st); PostMessageW(g_wnd, WM_APP_UPDCHECK, 0, 0);
    return 0;
}
static void start_update_check(void) { if (InterlockedExchange(&g_upd, 1) != 1) CreateThread(NULL, 0, update_check_thread, NULL, 0, NULL); }
static DWORD WINAPI update_thread(LPVOID arg) {
    (void)arg; wchar_t cmd[4 * MAX_PATH], tc[MAX_PATH], py[MAX_PATH]; path_join(tc, g_root, L"_toolchain"); path_join(py, tc, L"python\\python.exe");
    int rc = 0;
    if (!file_exists(py)) {
        log_line(L"\x25B8 Toolchain (portable Python + llvm-mingw, downloaded once)");
        swprintf(cmd, 4 * MAX_PATH, L"powershell -NoProfile -ExecutionPolicy Bypass -File \"%ls\\tools\\setup_toolchain.ps1\" -Dest \"%ls\"", g_root, tc);
        rc = run_streamed(cmd, g_root);
    }
    if (rc == 0) {
        wchar_t m[160]; swprintf(m, 160, L"\x25B8 Downloading %ls from the %ls", g_upd_ver[0] ? g_upd_ver : L"the update", g_beta ? L"beta channel" : L"release server"); log_line(m);
        swprintf(cmd, 4 * MAX_PATH, L"\"%ls\" -u \"%ls\\tools\\update.py\" --root \"%ls\" --url \"%ls\" --apply%ls", py, g_root, g_root, g_upd_url,
                 g_beta ? L" --channel beta --platform windows" : L" --channel stable");
        rc = run_streamed(cmd, g_root);
    }
    log_line(rc == 0 || rc == 10 ? L"\x2714 Update installed \x2014 the game is rebuilt next (your settings and content stay)."
                                 : L"\x2716 Update failed \x2014 see the messages above. Nothing was rebuilt; the old version still works.");
    PostMessageW(g_wnd, WM_APP_UPDATED, (WPARAM)rc, 0);
    return 0;
}
static void play(void) {
    save_settings();
    wchar_t exe[MAX_PATH], logp[MAX_PATH], outp[MAX_PATH]; path_join(exe, g_game, L"wzm.exe"); path_join(logp, g_game, L"wzm_log.txt"); path_join(outp, g_game, L"wzm_stdout.txt");
    if (!file_exists(exe)) return;
    SetEnvironmentVariableW(L"WZM_RUN_SECONDS", L"100000000"); SetEnvironmentVariableW(L"WZM_OFFLINE", S.offline ? L"1" : L"0");
    SetEnvironmentVariableW(L"WZM_ZONE_SURVIVE", L"1"); SetEnvironmentVariableW(L"WZM_NET_BLOCK", L"codefusion");
    SetEnvironmentVariableW(L"WZM_APP_TASKS", L"1"); SetEnvironmentVariableW(L"WZM_NO_EXIT", L"1");
    SetEnvironmentVariableW(L"WZM_UNKNOWN_CALL", L"skip"); SetEnvironmentVariableW(L"WZM_DUMP_INDEX", L"0");
    SetEnvironmentVariableW(L"WZM_CONSOLE", S.console ? L"1" : L"0");
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE hl = CreateFileW(logp, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    HANDLE ho = CreateFileW(outp, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    STARTUPINFOW si; ZeroMemory(&si, sizeof si); si.cb = sizeof si; si.dwFlags = STARTF_USESTDHANDLES; si.hStdError = hl; si.hStdOutput = ho;
    PROCESS_INFORMATION pi; wchar_t cmd[2 * MAX_PATH]; swprintf(cmd, 2 * MAX_PATH, L"\"%ls\" libgame.so", exe);
    if (CreateProcessW(NULL, cmd, NULL, NULL, TRUE, S.console ? CREATE_NEW_CONSOLE : CREATE_NO_WINDOW, NULL, g_game, &si, &pi)) { CloseHandle(pi.hProcess); CloseHandle(pi.hThread); }
    else MessageBoxW(g_wnd, L"Could not start wzm.exe.", L"WZM Launcher", MB_ICONERROR);
    if (hl != INVALID_HANDLE_VALUE) CloseHandle(hl); if (ho != INVALID_HANDLE_VALUE) CloseHandle(ho);
}


/* ---------------- CLASSIC MAPS (2026-12-10): maps from an older version of the game, built on this PC ----------------
 * Same recipes as the phone (tools/android/oldmap_recipe.py): oldmaps.json + oldmap_<ref>.bin next to update.json on the
 * release server (test: output\WZM\oldmap\local\oldmaps.json + the packs). A pack = one JSON line {files: [[name, size]],
 * plan: name} + those files. The ops files go to output\WZM\oldmap\, the plan's $W/ $Z/ $R/ become paths relative to
 * output\WZM (no spaces) and wzm.exe --oldmap runs it (runtime/oldmap_tool.c: downloads from the game's CDNs, the game's
 * own Oodle, every output file checked by xxh64). [launcher] oldmap_zone overrides the zone folder (tests). */
#define OM_MAX 16
typedef struct { char ref[64], name[64], pack[128], sha[48], files[16][96]; int nfiles; long long pack_size, download, out, need; } OmMap;
static OmMap g_om[OM_MAX]; static int g_nom, g_om_local, g_om_inst[OM_MAX], g_om_err_k[OM_MAX];
static volatile LONG g_om_state;            /* 0 not loaded, 1 loading, 2 loaded, 3 failed */
static volatile LONG g_om_busy = -1;        /* the map being installed, -1 none */
static volatile LONG g_om_phase, g_om_pm, g_om_stop;   /* 1 recipe, 2 build; progress per mille; stop asked */
static wchar_t g_om_err[220], g_om_msg[OM_MAX][200];
#define WM_APP_OM (WM_APP + 11)
static const char *js_key(const char *b, const char *e, const char *key) {
    char k[64]; int kl = snprintf(k, sizeof k, "\"%s\"", key);
    for (const char *p = b; p + kl < e; p++) if (!memcmp(p, k, (size_t)kl)) { p += kl; while (p < e && (*p == ' ' || *p == ':')) p++; return p; }
    return NULL;
}
static void js_str(const char *p, char *o, int n) { int i = 0; o[0] = 0; if (!p || *p != '"') return; for (p++; *p && *p != '"' && i < n - 1; ) o[i++] = *p++; o[i] = 0; }
static void om_zone_rel(char *o, int n) {   /* the game's zone folder, relative to output\WZM, with '/' */
    wchar_t w[MAX_PATH]; ini_str(L"launcher", L"oldmap_zone", L"", w, MAX_PATH);
    if (w[0]) { WideCharToMultiByte(CP_UTF8, 0, w, -1, o, n, NULL, NULL); for (char *q = o; *q; q++) if (*q == '\\') *q = '/'; size_t L = strlen(o); if (L && o[L - 1] != '/' && L + 1 < (size_t)n) { o[L] = '/'; o[L + 1] = 0; } }
    else snprintf(o, n, "fs/storage/emulated/0/Android/data/com.activision.callofduty.wzm310x/files/zone/");
}
static void om_file_path(wchar_t *o, const char *name) {
    char z[300], r[600]; om_zone_rel(z, sizeof z); snprintf(r, sizeof r, "%s%s", z, name);
    wchar_t w[600]; MultiByteToWideChar(CP_UTF8, 0, r, -1, w, 600); for (wchar_t *q = w; *q; q++) if (*q == L'/') *q = L'\\';
    swprintf(o, MAX_PATH, L"%ls\\%ls", g_game, w);
}
static void om_refresh(void) {
    for (int k = 0; k < g_nom; k++) { int ok = g_om[k].nfiles > 0; for (int i = 0; i < g_om[k].nfiles && ok; i++) { wchar_t p[MAX_PATH]; om_file_path(p, g_om[k].files[i]); ok = file_exists(p); } g_om_inst[k] = ok; }
}
static void om_parse(const char *j) {
    g_nom = 0; const char *e = j + strlen(j), *p = j;
    while (g_nom < OM_MAX && (p = strstr(p, "{\"ref\"")) != NULL) {
        const char *q = strstr(p + 6, "{\"ref\""), *oe = q ? q : e; OmMap *m = &g_om[g_nom]; memset(m, 0, sizeof *m);
        js_str(js_key(p, oe, "ref"), m->ref, 64); js_str(js_key(p, oe, "name"), m->name, 64); js_str(js_key(p, oe, "pack"), m->pack, 128); js_str(js_key(p, oe, "packSha1"), m->sha, 48);
        const char *v; if ((v = js_key(p, oe, "packSize"))) m->pack_size = _atoi64(v); if ((v = js_key(p, oe, "download"))) m->download = _atoi64(v);
        if ((v = js_key(p, oe, "out"))) m->out = _atoi64(v); if ((v = js_key(p, oe, "need"))) m->need = _atoi64(v);
        if ((v = js_key(p, oe, "files")) && *v == '[') { const char *fe = strchr(v, ']'); for (v++; fe && v < fe && m->nfiles < 16; ) { while (v < fe && *v != '"') v++; if (v >= fe) break; js_str(v, m->files[m->nfiles++], 96); v = strchr(v + 1, '"'); if (!v) break; v++; } }
        if (m->ref[0] && m->pack[0]) g_nom++;
        p = oe;
    }
}
static void om_base_url(wchar_t *o, int n) {   /* the folder of update.json on the release server */
    update_url(o, n); size_t L = wcslen(o);
    if (L >= 5 && !_wcsicmp(o + L - 5, L".json")) { wchar_t *s = wcsrchr(o, L'/'); if (s) s[1] = 0; }
    else if (L && o[L - 1] != L'/') wcsncat(o, L"/", n - L - 1);
}
static DWORD WINAPI om_index_thread(LPVOID a) {
    (void)a; wchar_t loc[MAX_PATH]; swprintf(loc, MAX_PATH, L"%ls\\oldmap\\local\\oldmaps.json", g_game);
    char *buf = (char *)malloc(1 << 20); int n = -1; if (!buf) { InterlockedExchange(&g_om_state, 3); return 0; }
    g_om_local = file_exists(loc);
    if (g_om_local) { FILE *f = _wfopen(loc, L"rb"); if (f) { n = (int)fread(buf, 1, (1 << 20) - 1, f); fclose(f); buf[n > 0 ? n : 0] = 0; } }
    else { wchar_t url[700]; om_base_url(url, 600); wcscat(url, L"oldmaps.json"); n = http_get(url, buf, 1 << 20); }
    if (n == -2) { wcscpy(g_om_err, L"No classic maps on the release server yet."); InterlockedExchange(&g_om_state, 3); }
    else if (n <= 0) { wcscpy(g_om_err, L"The release server is not reachable \x2014 check the internet connection."); InterlockedExchange(&g_om_state, 3); }
    else { om_parse(buf); om_refresh(); if (!g_nom) { wcscpy(g_om_err, L"The map list could not be read."); InterlockedExchange(&g_om_state, 3); } else InterlockedExchange(&g_om_state, 2); }
    free(buf); PostMessageW(g_wnd, WM_APP_OM, 0, 0); return 0;
}
static void om_open(void) { if (g_om_state == 0 || g_om_state == 3) { InterlockedExchange(&g_om_state, 1); CreateThread(NULL, 0, om_index_thread, NULL, 0, NULL); } else if (g_om_busy < 0) om_refresh(); }
/* SHA-1 of a buffer (the pack's checksum in oldmaps.json) */
static void om_sha1(const unsigned char *d, size_t n, char *hex) {
    uint32_t h[5] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0 };
    size_t total = ((n + 9 + 63) / 64) * 64; unsigned long long bits = (unsigned long long)n * 8;
    for (size_t off = 0; off < total; off += 64) {
        unsigned char blk[64];
        for (int i = 0; i < 64; i++) { size_t at = off + i; blk[i] = at < n ? d[at] : at == n ? 0x80 : 0; }
        if (off + 64 == total) for (int i = 0; i < 8; i++) blk[56 + i] = (unsigned char)(bits >> (56 - 8 * i));
        uint32_t w[80]; for (int i = 0; i < 16; i++) w[i] = (uint32_t)blk[4 * i] << 24 | (uint32_t)blk[4 * i + 1] << 16 | (uint32_t)blk[4 * i + 2] << 8 | blk[4 * i + 3];
        for (int i = 16; i < 80; i++) { uint32_t t = w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16]; w[i] = t << 1 | t >> 31; }
        uint32_t a = h[0], b = h[1], c = h[2], dd = h[3], e = h[4];
        for (int i = 0; i < 80; i++) { uint32_t f, k; if (i < 20) { f = (b & c) | (~b & dd); k = 0x5a827999; } else if (i < 40) { f = b ^ c ^ dd; k = 0x6ed9eba1; } else if (i < 60) { f = (b & c) | (b & dd) | (c & dd); k = 0x8f1bbcdc; } else { f = b ^ c ^ dd; k = 0xca62c1d6; }
            uint32_t t = (a << 5 | a >> 27) + f + e + k + w[i]; e = dd; dd = c; c = b << 30 | b >> 2; b = a; a = t; }
        h[0] += a; h[1] += b; h[2] += c; h[3] += dd; h[4] += e;
    }
    for (int i = 0; i < 20; i++) sprintf(hex + 2 * i, "%02x", (unsigned)(h[i / 4] >> (24 - 8 * (i % 4))) & 255);
}
static int http_file(const wchar_t *url, const wchar_t *path) {   /* GET into a file; 0 ok */
    URL_COMPONENTS u; wchar_t host[256], up[2048]; ZeroMemory(&u, sizeof u); u.dwStructSize = sizeof u;
    u.lpszHostName = host; u.dwHostNameLength = 256; u.lpszUrlPath = up; u.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(url, 0, 0, &u)) return -1;
    HINTERNET s = WinHttpOpen(L"WZM-Launcher", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0); if (!s) return -1;
    WinHttpSetTimeouts(s, 10000, 10000, 20000, 60000);
    int rc = -1; HINTERNET c = WinHttpConnect(s, host, u.nPort, 0);
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", up, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) : NULL;
    if (r && WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(r, NULL)) {
        DWORD st = 0, sl = sizeof st; WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &st, &sl, WINHTTP_NO_HEADER_INDEX);
        if (st == 200) { FILE *f = _wfopen(path, L"wb"); if (f) { static char b[65536]; DWORD n = 0; rc = 0;
            while (WinHttpReadData(r, b, sizeof b, &n) && n) { if (fwrite(b, 1, n, f) != n) { rc = -1; break; } if (g_om_stop) { rc = -1; break; } } fclose(f); } }
        else rc = -2;
    }
    if (r) WinHttpCloseHandle(r); if (c) WinHttpCloseHandle(c); WinHttpCloseHandle(s);
    return rc;
}
static char *om_replace(const char *src, const char *a, const char *b) {   /* every a -> b, new buffer */
    size_t la = strlen(a), lb = strlen(b), n = 0; for (const char *p = src; (p = strstr(p, a)); p += la) n++;
    char *o = (char *)malloc(strlen(src) + n * (lb > la ? lb - la : 0) + 1), *w = o; if (!o) return NULL;
    for (const char *p = src;;) { const char *q = strstr(p, a); if (!q) { strcpy(w, p); break; } memcpy(w, p, (size_t)(q - p)); w += q - p; memcpy(w, b, lb); w += lb; p = q + la; }
    return o;
}
static void om_fail(int k, const wchar_t *what, const wchar_t *detail) {
    swprintf(g_om_msg[k], 200, L"%ls%ls%ls", what, detail && detail[0] ? L": " : L"", detail ? detail : L""); g_om_err_k[k] = 1;
}
static DWORD WINAPI om_install_thread(LPVOID arg) {
    int k = (int)(INT_PTR)arg; OmMap *m = &g_om[k]; DWORD t0 = GetTickCount();
    wchar_t R[MAX_PATH], W[MAX_PATH], pk[MAX_PATH], tmp[MAX_PATH], exe[MAX_PATH]; char zr[300];
    swprintf(R, MAX_PATH, L"%ls\\oldmap", g_game); swprintf(W, MAX_PATH, L"%ls\\work", R); CreateDirectoryW(R, NULL); CreateDirectoryW(W, NULL);
    path_join(exe, g_game, L"wzm.exe"); om_zone_rel(zr, sizeof zr);
    unsigned char *pack = NULL; size_t plen = 0; char *plan = NULL, *p2 = NULL, *p3 = NULL, *p4 = NULL; double *wt = NULL; int nl = 0;
    wchar_t wname[128]; MultiByteToWideChar(CP_UTF8, 0, m->pack, -1, wname, 128);
    if (!file_exists(exe)) { om_fail(k, L"Install the game first", NULL); goto done; }
    { ULARGE_INTEGER fr; if (GetDiskFreeSpaceExW(g_game, &fr, NULL, NULL) && (long long)fr.QuadPart < m->need) {
        wchar_t d[64]; swprintf(d, 64, L"%lld MB more needed", (m->need - (long long)fr.QuadPart) / 1048576 + 1); om_fail(k, L"Not enough disk space", d); goto done; } }
    /* 1: the recipe pack */
    InterlockedExchange(&g_om_phase, 1); InterlockedExchange(&g_om_pm, 0);
    if (g_om_local) swprintf(pk, MAX_PATH, L"%ls\\local\\%ls", R, wname);
    else { swprintf(pk, MAX_PATH, L"%ls\\%ls", R, wname); wchar_t url[800]; om_base_url(url, 600); wcscat(url, wname);
           int rc = http_file(url, pk); if (rc) { DeleteFileW(pk); om_fail(k, g_om_stop ? L"Stopped" : L"The map's recipe could not be downloaded", rc == -2 ? L"not on the release server" : NULL); goto done; } }
    { FILE *f = _wfopen(pk, L"rb"); if (f) { fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); pack = (unsigned char *)malloc((size_t)n + 1); if (pack && fread(pack, 1, (size_t)n, f) == (size_t)n) { plen = (size_t)n; pack[plen] = 0; } fclose(f); } }
    if (!plen || (m->pack_size && (long long)plen != m->pack_size)) { om_fail(k, L"The map's recipe is incomplete", NULL); goto done; }
    if (m->sha[0] && m->sha[0] != '-') { char hx[41]; om_sha1(pack, plen, hx); if (strcmp(hx, m->sha)) { om_fail(k, L"The map's recipe is damaged (checksum)", NULL); goto done; } }
    { unsigned char *nlp = memchr(pack, '\n', plen); if (!nlp) { om_fail(k, L"Bad recipe", NULL); goto done; }
      *nlp = 0; const char *hd = (const char *)pack, *he = hd + strlen(hd); char pname[128]; js_str(js_key(hd, he, "plan"), pname, 128);
      const char *v = js_key(hd, he, "files"); size_t o = (size_t)(nlp - pack) + 1;
      if (!v || *v != '[' || !pname[0]) { om_fail(k, L"Bad recipe", NULL); goto done; }
      for (v++; *v == '[' || (*v && *v != ']'); ) {
          while (*v && *v != '"' && *v != ']') v++; if (*v != '"') break;
          char nm[160]; js_str(v, nm, 160); v = strchr(v + 1, '"') + 1; while (*v == ',' || *v == ' ') v++;
          long long sz = _atoi64(v); while (*v && *v != ']') v++; if (*v) v++; while (*v == ',' || *v == ' ') v++;
          if (sz < 0 || o + (size_t)sz > plen || strchr(nm, '/') || strchr(nm, '\\') || strstr(nm, "..")) { om_fail(k, L"Bad recipe", NULL); goto done; }
          if (!strcmp(nm, pname)) { plan = (char *)malloc((size_t)sz + 1); if (!plan) goto done; memcpy(plan, pack + o, (size_t)sz); plan[sz] = 0; }
          else { wchar_t wn[160], fp[MAX_PATH]; MultiByteToWideChar(CP_UTF8, 0, nm, -1, wn, 160); swprintf(fp, MAX_PATH, L"%ls\\%ls", R, wn);
                 FILE *f = _wfopen(fp, L"wb"); if (!f || fwrite(pack + o, 1, (size_t)sz, f) != (size_t)sz) { if (f) fclose(f); om_fail(k, L"Cannot write", fp); goto done; } fclose(f); }
          o += (size_t)sz;
      } }
    if (!plan) { om_fail(k, L"Bad recipe (no plan)", NULL); goto done; }
    p2 = om_replace(plan, "$W/", "oldmap/work/"); p3 = p2 ? om_replace(p2, "$Z/", zr) : NULL; p4 = p3 ? om_replace(p3, "$R/", "oldmap/") : NULL;
    if (!p4) goto done;
    { /* step weights for the progress bar (as the phone: bytes of downloads and outputs) */
      for (const char *q = p4; *q; q++) if (*q == '\n') nl++; nl++;
      wt = (double *)calloc((size_t)nl + 1, sizeof *wt); int i = 0;
      for (const char *q = p4; *q && i < nl; i++) { char t[8][32]; int nt = 0; const char *e = strchr(q, '\n'); if (!e) e = q + strlen(q);
          for (const char *c = q; c < e && nt < 6; ) { while (c < e && *c == ' ') c++; int L = 0; while (c < e && *c != ' ') { if (L < 31) t[nt][L++] = *c; c++; } t[nt][L] = 0; if (L) nt++; }
          wt[i] = nt && t[0][0] == 'G' && nt > 3 ? (double)_atoi64(t[3]) : nt && t[0][0] == 'H' && nt > 4 ? (double)_atoi64(t[4]) : nt && t[0][0] == 'A' && nt > 3 ? (double)_atoi64(t[3]) : nt && t[0][0] == 'F' ? 1e6 : 1e4;
          q = *e ? e + 1 : e; } }
    { wchar_t pp[MAX_PATH]; swprintf(pp, MAX_PATH, L"%ls\\plan.txt", R); FILE *f = _wfopen(pp, L"wb"); if (!f) { om_fail(k, L"Cannot write", pp); goto done; } fputs(p4, f); fclose(f); }
    if (!g_om_local) DeleteFileW(pk);
    /* 2: build (wzm.exe --oldmap) */
    InterlockedExchange(&g_om_phase, 2);
    { wchar_t cmd[2 * MAX_PATH], lg[MAX_PATH], stp[MAX_PATH], stf[MAX_PATH]; swprintf(cmd, 2 * MAX_PATH, L"\"%ls\" --oldmap oldmap/plan.txt oldmap/status.txt", exe);
      swprintf(lg, MAX_PATH, L"%ls\\build_log.txt", R); swprintf(stf, MAX_PATH, L"%ls\\status.txt", R); swprintf(stp, MAX_PATH, L"%ls\\status.txt.stop", R); DeleteFileW(stf); DeleteFileW(stp);
      SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE }; HANDLE hl = CreateFileW(lg, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
      STARTUPINFOW si; ZeroMemory(&si, sizeof si); si.cb = sizeof si; si.dwFlags = STARTF_USESTDHANDLES; si.hStdError = hl; si.hStdOutput = hl; PROCESS_INFORMATION pi;
      SetEnvironmentVariableW(L"WZM_CONSOLE", L"0");
      if (!CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, NULL, g_game, &si, &pi)) { if (hl != INVALID_HANDLE_VALUE) CloseHandle(hl); om_fail(k, L"Could not start wzm.exe", NULL); goto done; }
      if (hl != INVALID_HANDLE_VALUE) CloseHandle(hl);
      double tot = 0; for (int i = 0; i < nl; i++) tot += wt[i]; if (tot <= 0) tot = 1;
      long long sv[5] = { 0 }; char er[256] = "";
      for (;;) {
          DWORD wr = WaitForSingleObject(pi.hProcess, 300);
          if (g_om_stop) { FILE *f = _wfopen(stp, L"wb"); if (f) fclose(f); }
          FILE *f = _wfopen(stf, L"rb");
          if (f) { char b[400] = ""; size_t n = fread(b, 1, sizeof b - 1, f); fclose(f); b[n] = 0;
                   if (sscanf(b, "%lld %lld %lld %lld %lld", &sv[0], &sv[1], &sv[2], &sv[3], &sv[4]) == 5) { char *e = strchr(b, '\n'); if (e) { e++; e[strcspn(e, "\r\n")] = 0; snprintf(er, sizeof er, "%s", e); }
                       double w = 0; int st = (int)sv[1]; for (int i = 0; i < st - 1 && i < nl; i++) w += wt[i]; if (st >= 1 && st <= nl) w += (double)sv[3] < wt[st - 1] ? (double)sv[3] : wt[st - 1];
                       InterlockedExchange(&g_om_pm, (LONG)(1000.0 * w / tot)); } }
          if (wr == WAIT_OBJECT_0) break;
      }
      DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code); CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
      if (code == 0 && sv[0] == 2) { DWORD s = (GetTickCount() - t0) / 1000; swprintf(g_om_msg[k], 200, L"Installed in %lu min %lu s \x2014 in the Multiplayer map list from the next start of the game", (unsigned long)(s / 60), (unsigned long)(s % 60)); g_om_err_k[k] = 0; }
      else if (code == 2) om_fail(k, L"This build of the game cannot build classic maps (update or rebuild it)", NULL);
      else { wchar_t we[256]; MultiByteToWideChar(CP_UTF8, 0, er[0] ? er : "failed", -1, we, 256); om_fail(k, g_om_stop ? L"Stopped" : L"Build failed", we); } }
    /* the ops files of this map and the plan are no longer needed */
done:
    if (pack && plen) {   /* remove the files the pack carried (the plan cleans its own work files) */
        const char *hd = (const char *)pack, *v = js_key(hd, hd + strlen(hd), "files");
        const char *fe = v ? strstr(v, "]]") : NULL;
        for (v = v ? v + 1 : NULL; v && fe && v < fe; ) { while (v < fe && *v != '"') v++; if (v >= fe) break; if (!*v) break; char nm[160]; js_str(v, nm, 160); v = strchr(v + 1, '"'); if (!v) break; v++;
            if (!strchr(nm, '/') && !strchr(nm, '\\') && !strstr(nm, "..")) { wchar_t wn[160]; MultiByteToWideChar(CP_UTF8, 0, nm, -1, wn, 160); swprintf(tmp, MAX_PATH, L"%ls\\%ls", R, wn); DeleteFileW(tmp); } }
        swprintf(tmp, MAX_PATH, L"%ls\\plan.txt", R); DeleteFileW(tmp);
    }
    free(pack); free(plan); free(p2); free(p3); free(p4); free(wt);
    om_refresh(); InterlockedExchange(&g_om_stop, 0); InterlockedExchange(&g_om_busy, -1); InterlockedExchange(&g_om_phase, 0);
    PostMessageW(g_wnd, WM_APP_OM, 1, 0);
    return 0;
}
static void om_install(int k) {
    if (g_om_busy >= 0 || k < 0 || k >= g_nom) return;
    g_om_msg[k][0] = 0; g_om_err_k[k] = 0; InterlockedExchange(&g_om_stop, 0); InterlockedExchange(&g_om_pm, 0); InterlockedExchange(&g_om_busy, k);
    SetTimer(g_wnd, 3, 200, NULL); CreateThread(NULL, 0, om_install_thread, (LPVOID)(INT_PTR)k, 0, NULL);
}
static void om_remove(int k) {
    if (g_om_busy >= 0 || k < 0 || k >= g_nom) return;
    int bad = 0; for (int i = 0; i < g_om[k].nfiles; i++) { wchar_t p[MAX_PATH]; om_file_path(p, g_om[k].files[i]); if (file_exists(p) && !DeleteFileW(p)) bad = 1; }
    om_refresh();
    if (bad) om_fail(k, L"Some files are in use \x2014 quit the game and try again", NULL); else { wcscpy(g_om_msg[k], L"Removed"); g_om_err_k[k] = 0; }
}

/* ---------------- look: [theme] (2026-12-12) the WZM look of the Android launcher, the in-game PC menus and the landing page:
 * near-black panels, the game's yellow (#ECEC70) for accents and primary buttons, square corners, upper-case Stratum2
 * (the game's own font, read from the player's base.apk at start), the game's menu art as the backdrop and the lobby
 * PLAY button (yellow with the olive strip). ---------------- */
static float K = 1;                                   /* DPI scale x UI_SCALE: every size drawn in the window */
static float K_WIN = 1;                               /* DPI scale only: the window's own size */
#define UI_SCALE 0.85f                                /* [theme] (user: "make everything smaller") */
#define P(v) ((int)((v) * K + 0.5f))
static Canvas cv;
static HFONT f_logo, f_logo2, f_btn, f_cap, f_note, f_noteh, f_icon, f_icon_s, f_badge, f_tab, f_hero, f_sub, f_h2, f_body, f_small, f_mono, f_stat, f_statl, f_key, f_bar, f_chip,
             f_play, f_strip, f_cardt, f_l1, f_lab;
static const uint32_t C_TEXT = ARGB(255, 255, 255, 255), C_MUTED = ARGB(255, 160, 160, 160), C_DIM = ARGB(255, 112, 112, 112),
                      C_ACC = ARGB(255, 236, 236, 112), C_ACC_HI = ARGB(255, 246, 246, 156), C_ACC_DN = ARGB(255, 205, 206, 74), C_ACC_INK = ARGB(255, 26, 26, 26),
                      C_LINE = ARGB(36, 255, 255, 255), C_LINE_HI = ARGB(80, 255, 255, 255), C_OK = ARGB(255, 236, 236, 112), C_WARN = ARGB(255, 245, 172, 46),
                      C_PANEL = ARGB(238, 24, 24, 26), C_ROW = ARGB(255, 33, 33, 35), C_ROW_HI = ARGB(255, 42, 42, 45), C_BTN = ARGB(255, 38, 38, 40),
                      C_BTN_HI = ARGB(255, 54, 54, 57), C_FIELD = ARGB(255, 17, 17, 17), C_OLIVE = ARGB(255, 92, 92, 58), C_OLIVE_TX = ARGB(255, 241, 241, 68),
                      C_BODY = ARGB(255, 221, 221, 221);
static void create_fonts(void);
static const wchar_t *UP(const wchar_t *s) {   /* upper-case copy (4 rotating buffers) */
    static wchar_t b[4][512]; static int k; k = (k + 1) & 3;
    wcsncpy(b[k], s ? s : L"", 511); b[k][511] = 0; CharUpperBuffW(b[k], (DWORD)wcslen(b[k])); return b[k];
}
enum { PG_PLAY, PG_GRAPHICS, PG_GAME, PG_CONTROLS, PG_ADVANCED, PG_INSTALL, PG_MAPS, N_PG };   /* settings tabs: PG_GRAPHICS .. PG_ADVANCED */
static const wchar_t *const PG_NAME[] = { L"Play", L"Graphics", L"Game", L"Controls", L"Advanced", L"Install", L"Classic maps" };
#define TOPLEVEL(pg) ((pg) == PG_PLAY || (pg) == PG_INSTALL || (pg) == PG_MAPS)   /* pages of the top row (not settings) */
static int g_sscroll[16], g_scontent, g_sview;   /* settings pages scroll inside the panel */
static int g_clip_first = -1, g_clip_t, g_clip_b;   /* hots from g_clip_first on are only clickable inside [t, b) */
static int g_page, g_hot = -1, g_down = -1;

/* clickable things, rebuilt every paint */
enum { H_NAV = 1, H_CLOSE, H_MIN, H_PLAY, H_BROWSE, H_INSTALL, H_FOLDER, H_PREV, H_NEXT, H_TOGGLE, H_LOG, H_OPENLOG, H_OPENINI, H_BG, H_CONTENT,
       H_KB_SET, H_KB_ADD, H_KB_RESET, H_KB_RESETALL, H_UPDATE, H_UPDCHECK, H_SETTINGS, H_NOTES, H_MAX, H_MENU, H_MITEM, H_MCLOSE,
       H_OM_INSTALL, H_OM_REMOVE, H_OM_STOP, H_OM_RELOAD, H_REPAIR, H_BETALOGIN, H_CHANNEL, H_BUILDNO };
typedef struct { RECT r; int kind, arg; } Hot;
static Hot hots[128]; static int nhots;
static void hot(int x, int y, int w, int h, int kind, int arg) { if (nhots < 128) { hots[nhots].r = (RECT){ x, y, x + w, y + h }; hots[nhots].kind = kind; hots[nhots].arg = arg; nhots++; } }
static int hot_at(int x, int y) { for (int i = nhots - 1; i >= 0; i--) if (!(g_clip_first >= 0 && i >= g_clip_first && (y < g_clip_t || y >= g_clip_b)) && x >= hots[i].r.left && x < hots[i].r.right && y >= hots[i].r.top && y < hots[i].r.bottom) return i; return -1; }
static int is_hot(int kind, int arg) { return g_hot >= 0 && g_hot < nhots && hots[g_hot].kind == kind && hots[g_hot].arg == arg; }

/* settings: id -> value */
enum { ST_RES, ST_MODE, ST_RSCALE, ST_UPS, ST_SHARP, ST_OV_ON, ST_OV_POS, ST_OV_SCALE, ST_OV_OPAC, ST_OFFLINE, ST_TEXQ, ST_CONSOLE,
       ST_VQ, ST_SHQ, ST_AA, ST_LIGHT, ST_CASC, ST_TF, ST_PNAME, ST_BACKDROP, ST_OV_ITEM0 = 20, ST_OPT0 = 40 };
static const wchar_t *const BD_L[] = { L"See-through (acrylic)", L"See-through (Mica)", L"Game art / your picture" };
/* player name ([game] player_name, runtime/rt.c hook on the name dvar): edited in place with a small EDIT control */
static int g_pname_dummy; static HWND g_name_edit; static WNDPROC g_name_edit_prev;
static int *st_ptr(int id) {
    if (id >= ST_OPT0 && id < ST_OPT0 + N_LOPT) return &S.opt[id - ST_OPT0];
    switch (id) { case ST_RES: return &S.res; case ST_MODE: return &S.mode; case ST_RSCALE: return &S.rscale; case ST_UPS: return &S.ups; case ST_SHARP: return &S.sharp; case ST_OV_ON: return &S.ov_on; case ST_OV_POS: return &S.ov_pos;
        case ST_OV_SCALE: return &S.ov_scale; case ST_OV_OPAC: return &S.ov_opac; case ST_OFFLINE: return &S.offline; case ST_TEXQ: return &S.texq;
        case ST_CONSOLE: return &S.console; case ST_VQ: return &S.vq; case ST_SHQ: return &S.shq; case ST_AA: return &S.aa;
        case ST_LIGHT: return &S.light; case ST_CASC: return &S.casc; case ST_TF: return &S.tf; case ST_PNAME: return &g_pname_dummy; case ST_BACKDROP: return &S.backdrop; }
    if (id >= ST_OV_ITEM0 && id < ST_OV_ITEM0 + N_OV) return &S.ov[id - ST_OV_ITEM0];
    return NULL;
}
static int st_count(int id) { if (id >= ST_OPT0 && id < ST_OPT0 + N_LOPT) return LOPT[id - ST_OPT0].n; switch (id) { case ST_RES: return 5; case ST_RSCALE: return N_RSC; case ST_UPS: return 2; case ST_SHARP: return 5; case ST_MODE: return 2; case ST_OV_POS: return 4; case ST_OV_SCALE: return 5; case ST_OV_OPAC: return 6; case ST_TEXQ: return 3;
    case ST_BACKDROP: return 3; case ST_VQ: return 7; case ST_SHQ: return 4; case ST_AA: return 3; case ST_LIGHT: return 5; case ST_CASC: return 4; case ST_TF: return 6; } return 2; }
static const wchar_t *st_value(int id) {
    int v = *st_ptr(id);
    if (id >= ST_OPT0 && id < ST_OPT0 + N_LOPT) return LOPT[id - ST_OPT0].lab[v];
    if (id == ST_PNAME) { (void)v; return g_pname[0] ? g_pname : L"androidUser (game default)"; }
    switch (id) { case ST_RES: return RES_L[v]; case ST_MODE: return MODE_L[v]; case ST_RSCALE: return RSC_L[v]; case ST_UPS: return UPS_L[v]; case ST_SHARP: return SHARP_L[v]; case ST_OV_POS: return POS_L[v]; case ST_OV_SCALE: return SCALE_L[v];
        case ST_OV_OPAC: return OPAC_L[v]; case ST_TEXQ: return TEXQ_L[v]; case ST_VQ: return VQ_L[v]; case ST_SHQ: return SHQ_L[v];
        case ST_BACKDROP: return BD_L[v]; case ST_AA: return AA_L[v]; case ST_LIGHT: return LIGHT_L[v]; case ST_CASC: return CASC_L[v]; case ST_TF: return TF_L[v]; }
    return L"";
}

/* the game's own rule (libgame 0x188631c): percent of the window, height and width rounded to multiples of 32,
 * then the width (-32 / as is / +32) that best keeps the window's aspect; >= 100% = native */
static int round32(float v) { float q = v / 32.0f; int lo = (int)floorf(q) * 32, hi = (int)ceilf(q) * 32; if (v < 32) return 32; return fabsf(lo - v) <= fabsf(hi - v) ? lo : hi; }
static void render_size(int ww, int wh, int pct, int *rw, int *rh) {
    if (pct <= 0 || pct >= 100) { *rw = ww; *rh = wh; return; }
    float k = pct / 100.0f; int h = round32(k * wh), w = round32(k * ww);
    float a = (float)ww / wh, d0 = fabsf(a - (float)(w - 32) / h), d1 = fabsf(a - (float)w / h), d2 = fabsf(a - (float)(w + 32) / h);
    if (d0 < d2 && d0 < d1) w -= 32; else if (d2 < d1) w += 32;
    *rw = w; *rh = h;
}
static void window_size(int *w, int *h) {   /* what the game window will be */
    if (S.mode) { *w = GetSystemMetrics(SM_CXSCREEN); *h = GetSystemMetrics(SM_CYSCREEN); }
    else { *w = RES_W[S.res]; *h = RES_H[S.res]; }
}
/* ---------- backdrop: the user's picture (optional), else the game's own menu art (dimmed), else near-black ---------- */
typedef struct { UINT32 ver; void *cb; BOOL no_thread, no_codecs; } GdipIn;
typedef struct { INT X, Y, Width, Height; } GdipRect;
typedef struct { UINT Width, Height; INT Stride; INT PixelFormat; void *Scan0; UINT_PTR Reserved; } GdipData;
typedef int (WINAPI *PF_Startup)(ULONG_PTR *, const GdipIn *, void *);
typedef int (WINAPI *PF_FromFile)(const WCHAR *, void **);
typedef int (WINAPI *PF_Dim)(void *, UINT *);
typedef int (WINAPI *PF_Lock)(void *, const GdipRect *, UINT, INT, GdipData *);
typedef int (WINAPI *PF_Unlock)(void *, GdipData *);
typedef int (WINAPI *PF_Dispose)(void *);
static uint32_t *g_img; static int g_iw, g_ih;          /* background picture, straight ARGB: the user's, else the game's art */
static int g_img_art;                                   /* 1: g_img is the game's art (bg_general.jpg) */
static uint32_t *g_bg, *g_blur; static int g_bw, g_bh;  /* window-sized backdrop (g_blur: kept for old code paths) */
static wchar_t g_bgpath[MAX_PATH];
static wchar_t g_media[MAX_PATH];                       /* output\WZM\launcher_media: the game's fonts and art, from base.apk */
static int g_have_s2;                                   /* the Stratum2 fonts are loaded */
static int load_image(const wchar_t *path, uint32_t **out, int *ow, int *oh) {
    *out = NULL; *ow = *oh = 0;
    if (!path[0] || !file_exists(path)) return 0;
    HMODULE m = LoadLibraryW(L"gdiplus.dll"); if (!m) return 0;
    PF_Startup st = (PF_Startup)GetProcAddress(m, "GdiplusStartup"); PF_FromFile ff = (PF_FromFile)GetProcAddress(m, "GdipCreateBitmapFromFile");
    PF_Dim gw = (PF_Dim)GetProcAddress(m, "GdipGetImageWidth"), gh = (PF_Dim)GetProcAddress(m, "GdipGetImageHeight");
    PF_Lock lk = (PF_Lock)GetProcAddress(m, "GdipBitmapLockBits"); PF_Unlock ul = (PF_Unlock)GetProcAddress(m, "GdipBitmapUnlockBits");
    PF_Dispose dp = (PF_Dispose)GetProcAddress(m, "GdipDisposeImage");
    if (!st || !ff || !gw || !gh || !lk || !ul || !dp) return 0;
    static ULONG_PTR tok; GdipIn in = { 1, NULL, FALSE, FALSE }; if (!tok && st(&tok, &in, NULL)) return 0;
    void *bmp = NULL; if (ff(path, &bmp) || !bmp) return 0;
    UINT w = 0, h = 0; gw(bmp, &w); gh(bmp, &h);
    if (w && h && w <= 16384 && h <= 16384) {
        GdipRect r = { 0, 0, (INT)w, (INT)h }; GdipData d;
        if (!lk(bmp, &r, 1 /* read */, 0x26200A /* 32bpp ARGB */, &d)) {
            *out = (uint32_t *)malloc((size_t)w * h * 4);
            if (*out) { for (UINT y = 0; y < h; y++) memcpy(*out + (size_t)y * w, (uint8_t *)d.Scan0 + (size_t)y * d.Stride, (size_t)w * 4); *ow = (int)w; *oh = (int)h; }
            ul(bmp, &d);
        }
    }
    dp(bmp);
    return *out != NULL;
}
static void load_picture(void) {
    free(g_img); g_img = NULL; g_iw = g_ih = 0; g_bw = g_bh = 0; g_img_art = 0;
    if (load_image(g_bgpath, &g_img, &g_iw, &g_ih)) return;
    wchar_t p[MAX_PATH]; path_join(p, g_media, L"bg_general.jpg");
    if (load_image(p, &g_img, &g_iw, &g_ih)) g_img_art = 1;
}
/* [theme] the game's launcher media from the player's own base.apk (a zip): Stratum2 fonts and the menu art.
 * Copied once into output\WZM\launcher_media; fonts are loaded privately for this process. Nothing is shipped. */
#include "../../runtime/inflate.c"
static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static int read_at(HANDLE f, long long off, void *buf, DWORD n) {
    LARGE_INTEGER o; o.QuadPart = off; DWORD got = 0;
    return SetFilePointerEx(f, o, NULL, FILE_BEGIN) && ReadFile(f, buf, n, &got, NULL) && got == n;
}
static uint8_t *zip_get(const wchar_t *zip, const char *name, DWORD *len) {   /* one stored / deflated entry, or NULL */
    HANDLE f = CreateFileW(zip, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL); if (f == INVALID_HANDLE_VALUE) return NULL;
    uint8_t *res = NULL, *t = NULL, *cd = NULL; LARGE_INTEGER sz; *len = 0;
    if (!GetFileSizeEx(f, &sz) || sz.QuadPart < 22) goto out;
    DWORD tn = sz.QuadPart < 65600 ? (DWORD)sz.QuadPart : 65600; t = (uint8_t *)malloc(tn);
    if (!t || !read_at(f, sz.QuadPart - tn, t, tn)) goto out;
    int e = -1; for (int i = (int)tn - 22; i >= 0; i--) if (rd32(t + i) == 0x06054b50) { e = i; break; }
    if (e < 0) goto out;
    DWORD cds = rd32(t + e + 12), cdo = rd32(t + e + 16); if (!cds || cds > (1u << 26)) goto out;
    cd = (uint8_t *)malloc(cds); if (!cd || !read_at(f, cdo, cd, cds)) goto out;
    size_t nl = strlen(name);
    for (DWORD p = 0; p + 46 <= cds && rd32(cd + p) == 0x02014b50; ) {
        uint16_t meth = rd16(cd + p + 10), fn = rd16(cd + p + 28), xn = rd16(cd + p + 30), cn = rd16(cd + p + 32);
        DWORD cs = rd32(cd + p + 20), us = rd32(cd + p + 24), lo = rd32(cd + p + 42);
        if (fn == nl && p + 46 + fn <= cds && !memcmp(cd + p + 46, name, nl) && us && us < (1u << 26) && cs < (1u << 26)) {
            uint8_t lh[30]; if (!read_at(f, lo, lh, 30) || rd32(lh) != 0x04034b50) goto out;
            uint8_t *c = (uint8_t *)malloc(cs ? cs : 1); if (!c) goto out;
            if (!read_at(f, (long long)lo + 30 + rd16(lh + 26) + rd16(lh + 28), c, cs)) { free(c); goto out; }
            if (meth == 0 && cs == us) { res = c; *len = us; }
            else if (meth == 8) { res = (uint8_t *)malloc(us); if (res && rt_inflate(c, cs, res, us) == (long long)us) *len = us; else { free(res); res = NULL; } free(c); }
            else free(c);
            goto out;
        }
        p += 46 + fn + xn + cn;
    }
out:
    free(t); free(cd); CloseHandle(f); return res;
}
static int find_base_apk(wchar_t *out) {   /* apk_paths.txt (written by the install), else base.apk next to the package folder */
    wchar_t lst[MAX_PATH]; path_join(lst, g_game, L"apk_paths.txt");
    FILE *f = _wfopen(lst, L"rb");
    if (f) { char b[1024]; while (fgets(b, sizeof b, f)) { b[strcspn(b, "\r\n")] = 0; size_t n = strlen(b);
                 if (n >= 8 && !_stricmp(b + n - 8, "base.apk")) { MultiByteToWideChar(CP_UTF8, 0, b, -1, out, MAX_PATH); if (file_exists(out)) { fclose(f); return 1; } } }
             fclose(f); }
    path_join(out, g_root, L"..\\base.apk"); return file_exists(out);
}
static void theme_media(void) {
    static const struct { const wchar_t *file; const char *entry; } M[] = {
        { L"Stratum2-Bold.otf", "assets/bootstrap/media/fonts/Stratum2-Bold.otf" }, { L"Stratum2-Medium.otf", "assets/bootstrap/media/fonts/Stratum2-Medium.otf" },
        { L"Stratum2-Regular.otf", "assets/bootstrap/media/fonts/Stratum2-Regular.otf" }, { L"bg_general.jpg", "assets/bootstrap/media/img/bg_general.jpg" } };
    path_join(g_media, g_game, L"launcher_media");
    wchar_t apk[MAX_PATH]; int have_apk = -1;
    for (unsigned i = 0; i < sizeof M / sizeof M[0]; i++) {
        wchar_t p[MAX_PATH]; path_join(p, g_media, M[i].file); if (file_exists(p)) continue;
        if (have_apk < 0) have_apk = find_base_apk(apk); if (!have_apk) break;
        DWORD n = 0; uint8_t *d = zip_get(apk, M[i].entry, &n); if (!d) continue;
        CreateDirectoryW(g_game, NULL); CreateDirectoryW(g_media, NULL);
        FILE *o = _wfopen(p, L"wb"); if (o) { fwrite(d, 1, n, o); fclose(o); } free(d);
    }
    int n = 0;
    for (int i = 0; i < 3; i++) { wchar_t p[MAX_PATH]; path_join(p, g_media, M[i].file); if (file_exists(p) && AddFontResourceExW(p, FR_PRIVATE, 0) > 0) n++; }
    g_have_s2 = n == 3;
}
static uint32_t px_scale(uint32_t p, float k) {   /* scale rgb of an opaque pixel */
    int r = (int)(((p >> 16) & 255) * k), g = (int)(((p >> 8) & 255) * k), b = (int)((p & 255) * k);
    return ARGB(255, r > 255 ? 255 : r, g > 255 ? 255 : g, b > 255 ? 255 : b);
}
static void build_backdrop(int W, int H) {
    if (g_bg && g_bw == W && g_bh == H) return;
    free(g_bg); free(g_blur); g_blur = NULL;
    g_bg = (uint32_t *)malloc((size_t)W * H * 4);
    if (!g_bg) return;
    g_bw = W; g_bh = H;
    if (g_img) {   /* cover-fit, bilinear */
        float s = fmaxf((float)W / g_iw, (float)H / g_ih), ox = (g_iw * s - W) / 2, oy = (g_ih * s - H) / 2;
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            float sx = (x + ox + 0.5f) / s - 0.5f, sy = (y + oy + 0.5f) / s - 0.5f;
            int ix = (int)floorf(sx), iy = (int)floorf(sy); float fx = sx - ix, fy = sy - iy;
            int x0 = ix < 0 ? 0 : ix >= g_iw ? g_iw - 1 : ix, x1 = ix + 1 >= g_iw ? g_iw - 1 : ix + 1 < 0 ? 0 : ix + 1;
            int y0 = iy < 0 ? 0 : iy >= g_ih ? g_ih - 1 : iy, y1 = iy + 1 >= g_ih ? g_ih - 1 : iy + 1 < 0 ? 0 : iy + 1;
            uint32_t a = g_img[(size_t)y0 * g_iw + x0], b = g_img[(size_t)y0 * g_iw + x1], c = g_img[(size_t)y1 * g_iw + x0], d = g_img[(size_t)y1 * g_iw + x1];
            g_bg[(size_t)y * W + x] = lerp_argb(lerp_argb(a, b, fx), lerp_argb(c, d, fx), fy) | 0xff000000u;
        }
        /* the game's art like the Android launcher (32 % over #0b0b0b); a picture of the user's a little brighter */
        float k0 = g_img_art ? 0.42f : 0.62f;
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            float dx = (x - W * 0.5f) / (W * 0.5f), dy = (y - H * 0.5f) / (H * 0.5f), k = k0 * (1.0f - 0.22f * (dx * dx + dy * dy) * 0.5f);
            uint32_t p = px_scale(g_bg[(size_t)y * W + x], k);
            g_bg[(size_t)y * W + x] = ARGB(255, ((p >> 16) & 255) + 7, ((p >> 8) & 255) + 7, (p & 255) + 7);
        }
    } else for (int y = 0; y < H; y++) {   /* near-black, a touch lighter at the top */
        uint32_t col = lerp_argb(ARGB(255, 20, 20, 21), ARGB(255, 11, 11, 11), (float)y / H);
        for (int x = 0; x < W; x++) g_bg[(size_t)y * W + x] = col;
    }
}
/* ---------- drawing helpers ---------- */
static void tx(HFONT f, const wchar_t *s, int x, int y, uint32_t col, int align) {   /* text with a soft shadow */
    cv_text(&cv, f, s, x + 1, y + 1, ARGB(110, 0, 0, 0), align); cv_text(&cv, f, s, x, y, col, align);
}
static const wchar_t *fit(HFONT f, const wchar_t *s, int maxw) {   /* shorten with an ellipsis to fit maxw */
    static wchar_t b[256]; if (cv_text_size(&cv, f, s).cx <= maxw) return s;
    size_t n = wcslen(s); if (n > 250) n = 250;
    while (n > 0) { swprintf(b, 256, L"%.*ls\x2026", (int)n, s); if (cv_text_size(&cv, f, b).cx <= maxw) return b; n--; }
    return L"";
}
static void panel(int x, int y, int w, int h, int accent_top) {   /* the dark panel; accent_top: the yellow rule along its top */
    cv_rect(&cv, (float)x, (float)y, (float)w, (float)h, C_PANEL);
    if (accent_top) cv_rect(&cv, (float)x, (float)y, (float)w, (float)P(5), C_ACC);
}
/* a button: secondary (dark grey, white text) or primary (the game's yellow, dark text); square, upper case */
static void bar(int x, int y, int w, int h, const wchar_t *t, int kind, int arg, int primary, int enabled) {
    int hov = enabled && is_hot(kind, arg), dn = hov && g_down == g_hot;
    uint32_t f = !enabled ? ARGB(255, 30, 30, 32) : primary ? (dn ? C_ACC_DN : hov ? C_ACC_HI : C_ACC) : (dn ? C_BTN : hov ? C_BTN_HI : C_BTN);
    cv_rect(&cv, (float)x, (float)y, (float)w, (float)h, f);
    const wchar_t *u = fit(f_bar, UP(t), w - P(16)); SIZE sz = cv_text_size(&cv, f_bar, u);
    cv_text(&cv, f_bar, u, x + w / 2, y + (h - sz.cy) / 2, primary && enabled ? C_ACC_INK : enabled ? C_TEXT : C_DIM, 1);
    if (enabled) hot(x, y, w, h, kind, arg);
}
static void draw_toggle(int x, int y, int id) {   /* square switch: yellow when on */
    int on = *st_ptr(id), w = P(44), h = P(22), d = P(14);
    if (on) cv_rect(&cv, (float)x, (float)y, (float)w, (float)h, C_ACC);
    else { cv_rect(&cv, (float)x, (float)y, (float)w, (float)h, C_FIELD); cv_round_outline(&cv, (float)x, (float)y, (float)w, (float)h, 0, 1.0f, C_LINE_HI); }
    int kx = on ? x + w - P(4) - d : x + P(4);
    cv_rect(&cv, (float)kx, (float)(y + (h - d) / 2), (float)d, (float)d, on ? C_ACC_INK : ARGB(255, 150, 150, 150));
}
/* a setting row: label (+ one-line description) at the left, a value selector or a switch at the right.
 * Clicking the row steps the value forward, the left chevron steps it back. */
#define ROW_H P(62)
static int setting_bar(int x, int y, int w, const wchar_t *label, const wchar_t *desc, int id, int toggle) {
    int h = ROW_H;
    int hov = toggle ? is_hot(H_TOGGLE, id) : (is_hot(H_PREV, id) || is_hot(H_NEXT, id));
    cv_rect(&cv, (float)x, (float)y, (float)w, (float)h, hov ? C_ROW_HI : C_ROW);
    if (hov) cv_rect(&cv, (float)x, (float)y, (float)P(4), (float)h, C_ACC);
    int vw = toggle ? P(110) : (w >= P(520) ? P(230) : P(180)), lw = w - P(20) - vw - P(28);
    const wchar_t *lab = UP(label);
    if (desc) { cv_text(&cv, f_lab, fit(f_lab, lab, lw), x + P(20), y + P(11), C_TEXT, 0); cv_text(&cv, f_small, fit(f_small, desc, lw), x + P(20), y + P(35), C_MUTED, 0); }
    else { SIZE ls = cv_text_size(&cv, f_lab, lab); cv_text(&cv, f_lab, fit(f_lab, lab, lw), x + P(20), y + (h - ls.cy) / 2, C_TEXT, 0); }
    if (toggle) {
        int sx = x + w - P(18) - P(44); const wchar_t *st = *st_ptr(id) ? L"ON" : L"OFF"; SIZE ss = cv_text_size(&cv, f_lab, st);
        cv_text(&cv, f_lab, st, sx - P(12), y + (h - ss.cy) / 2, *st_ptr(id) ? C_ACC : C_MUTED, 2);
        draw_toggle(sx, y + (h - P(22)) / 2, id); hot(x, y, w, h, H_TOGGLE, id);
    } else {
        int bh = P(34), vx = x + w - P(16) - vw, by = y + (h - bh) / 2;
        cv_rect(&cv, (float)vx, (float)by, (float)vw, (float)bh, C_FIELD);
        if (is_hot(H_NEXT, id) || is_hot(H_PREV, id)) cv_round_outline(&cv, (float)vx, (float)by, (float)vw, (float)bh, 0, 1.0f, ARGB(140, 236, 236, 112));
        const wchar_t *v = UP(st_value(id)); SIZE sz = cv_text_size(&cv, f_lab, v);
        cv_text(&cv, f_lab, fit(f_lab, v, vw - P(64)), vx + vw / 2, by + (bh - sz.cy) / 2, C_TEXT, 1);
        SIZE az = cv_text_size(&cv, f_icon_s, L"\xE76B");
        if (is_hot(H_PREV, id)) cv_rect(&cv, (float)(vx + P(2)), (float)(by + P(2)), (float)P(28), (float)(bh - P(4)), C_BTN_HI);
        cv_text(&cv, f_icon_s, L"\xE76B", vx + P(16), by + (bh - az.cy) / 2, is_hot(H_PREV, id) ? C_ACC : C_MUTED, 1);
        cv_text(&cv, f_icon_s, L"\xE76C", vx + vw - P(16), by + (bh - az.cy) / 2, is_hot(H_NEXT, id) ? C_ACC : C_MUTED, 1);
        hot(x, y, w, h, H_NEXT, id); hot(vx, y, P(32), h, H_PREV, id);
    }
    return h + P(6);
}
/* settings rows with section headers, one under the other */
static int g_fx, g_fy, g_fw, g_fcols, g_fcol;
static void flow_begin(int x, int y, int w) { g_fx = x; g_fy = y; g_fw = w; g_fcols = 1; g_fcol = 0; }   /* (2026-12-10) one list, not side by side */
static void flow_break(void) { if (g_fcol) { g_fy += ROW_H + P(6); g_fcol = 0; } }
static void flow_section(const wchar_t *t, const wchar_t *sub) {   /* a yellow upper-case heading, like the Android launcher's */
    flow_break(); g_fy += P(14);
    const wchar_t *u = UP(t); SIZE ts = cv_text_size(&cv, f_h2, u); cv_text(&cv, f_h2, u, g_fx, g_fy, C_ACC, 0);
    if (sub) cv_text(&cv, f_small, sub, g_fx + ts.cx + P(14), g_fy + ts.cy - cv_text_size(&cv, f_small, sub).cy - P(3), C_MUTED, 0);
    g_fy += ts.cy + P(10);
}
static void flow_row(const wchar_t *label, const wchar_t *desc, int id, int toggle) {
    int g = P(8), cw = g_fcols == 2 ? (g_fw - g) / 2 : g_fw, x = g_fx;
    if (g_fcol == 1) { x = g_fx + cw + g; cw = g_fw - cw - g; }
    setting_bar(x, g_fy, cw, label, desc, id, toggle);
    if (++g_fcol >= g_fcols) flow_break();
}
/* compact setting tile for grids: label on top, value or switch below */
static __attribute__((unused)) void tile(int x, int y, int w, int h, const wchar_t *label, int id, int toggle) {
    int hov = toggle ? is_hot(H_TOGGLE, id) : (is_hot(H_PREV, id) || is_hot(H_NEXT, id));
    cv_rect(&cv, (float)x, (float)y, (float)w, (float)h, hov ? C_ROW_HI : C_ROW);
    if (toggle) {
        SIZE sz = cv_text_size(&cv, f_lab, label);
        tx(f_lab, UP(label), x + P(16), y + (h - sz.cy) / 2, C_TEXT, 0);
        draw_toggle(x + w - P(16) - P(44), y + (h - P(22)) / 2, id); hot(x, y, w, h, H_TOGGLE, id);
    } else {
        tx(f_small, label, x + P(16), y + P(8), C_MUTED, 0);
        tx(f_bar, UP(st_value(id)), x + w / 2, y + P(28), C_TEXT, 1);
        SIZE az = cv_text_size(&cv, f_icon_s, L"\xE76B");
        cv_text(&cv, f_icon_s, L"\xE76B", x + P(18), y + P(30) + (P(20) - az.cy) / 2, is_hot(H_PREV, id) ? C_ACC : C_MUTED, 1);
        cv_text(&cv, f_icon_s, L"\xE76C", x + w - P(18), y + P(30) + (P(20) - az.cy) / 2, is_hot(H_NEXT, id) ? C_ACC : C_MUTED, 1);
        hot(x, y, w, h, H_NEXT, id); hot(x, y, P(36), h, H_PREV, id);
    }
}
/* ---- keybinds (Controls tab): [keybinds] in wzm_settings.ini, read live by the game (runtime/shims_window.c) ---- */
typedef struct { const wchar_t *key, *name, *def; } KAct;
static const KAct KACT[] = {
    { L"move_forward", L"Move forward", L"W,Up" }, { L"move_back", L"Move back", L"S,Down" }, { L"move_left", L"Move left", L"A,Left" },
    { L"move_right", L"Move right", L"D,Right" }, { L"fire", L"Fire", L"Mouse1" }, { L"aim", L"Aim down sights", L"Mouse2" },
    { L"jump", L"Jump", L"Space" }, { L"crouch", L"Crouch / slide", L"C,Ctrl" }, { L"sprint", L"Sprint", L"Shift" },
    { L"reload", L"Reload / interact", L"R" }, { L"switch_weapon", L"Switch weapon", L"E,1,2,WheelUp,WheelDown" },
    { L"tactical", L"Tactical", L"Q,Mouse4" }, { L"lethal", L"Lethal", L"G,Mouse5" }, { L"melee", L"Melee", L"V,F,Mouse3" },
    { L"menu", L"Menu", L"Escape" }, { L"map", L"Map / scoreboard", L"Tab,M" }, { L"dpad_up", L"D-pad up", L"T" },
    { L"dpad_down", L"D-pad down", L"B" }, { L"dpad_left", L"D-pad left", L"Z" }, { L"dpad_right", L"D-pad right", L"X" },
    { L"free_mouse", L"Free the mouse (hold)", L"Alt" } };
#define N_KACT (int)(sizeof KACT / sizeof KACT[0])
static wchar_t g_kb[N_KACT][96];
static int g_capture = -1, g_capture_add;
static void kb_load(void) { for (int a = 0; a < N_KACT; a++) ini_str(L"keybinds", KACT[a].key, KACT[a].def, g_kb[a], 96); }
static void kb_save(int a) { ini_set(L"keybinds", KACT[a].key, g_kb[a][0] ? g_kb[a] : L"none"); }
static int kb_name(UINT vk, wchar_t *o) {   /* key -> the name the game understands (same list as the runtime) */
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) { o[0] = (wchar_t)vk; o[1] = 0; return 1; }
    if (vk >= VK_F1 && vk <= VK_F12) { swprintf(o, 8, L"F%u", vk - VK_F1 + 1); return 1; }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) { swprintf(o, 8, L"Num%u", vk - VK_NUMPAD0); return 1; }
    static const struct { UINT vk; const wchar_t *n; } T[] = { { VK_SPACE, L"Space" }, { VK_SHIFT, L"Shift" }, { VK_LSHIFT, L"Shift" }, { VK_RSHIFT, L"Shift" },
        { VK_CONTROL, L"Ctrl" }, { VK_LCONTROL, L"Ctrl" }, { VK_RCONTROL, L"Ctrl" }, { VK_MENU, L"Alt" }, { VK_LMENU, L"Alt" }, { VK_RMENU, L"Alt" },
        { VK_TAB, L"Tab" }, { VK_RETURN, L"Enter" }, { VK_BACK, L"Backspace" }, { VK_CAPITAL, L"CapsLock" }, { VK_UP, L"Up" }, { VK_DOWN, L"Down" },
        { VK_LEFT, L"Left" }, { VK_RIGHT, L"Right" }, { VK_INSERT, L"Insert" }, { VK_DELETE, L"Delete" }, { VK_HOME, L"Home" }, { VK_END, L"End" },
        { VK_PRIOR, L"PageUp" }, { VK_NEXT, L"PageDown" }, { VK_OEM_1, L";" }, { VK_OEM_PLUS, L"=" }, { VK_OEM_COMMA, L"," }, { VK_OEM_MINUS, L"-" },
        { VK_OEM_PERIOD, L"." }, { VK_OEM_2, L"/" }, { VK_OEM_3, L"`" }, { VK_OEM_4, L"[" }, { VK_OEM_5, L"\\" }, { VK_OEM_6, L"]" }, { VK_OEM_7, L"'" } };
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) if (T[i].vk == vk) { wcscpy(o, T[i].n); return 1; }
    return 0;
}
static void kb_assign(const wchar_t *name) {   /* finish a capture: replace the action's keys, or add one (at most 4) */
    int a = g_capture; g_capture = -1; if (a < 0 || a >= N_KACT) return;
    if (!g_capture_add || !g_kb[a][0] || !wcscmp(g_kb[a], L"none")) { wcscpy(g_kb[a], name); kb_save(a); return; }
    int n = 1; wchar_t tmp[96]; wcscpy(tmp, g_kb[a]);
    for (wchar_t *p = tmp; *p; p++) if (*p == L',') n++;
    for (wchar_t *t = tmp; *t; ) { wchar_t *e = wcschr(t, L','); if (e) *e = 0; if (!_wcsicmp(t, name)) return; if (!e) break; t = e + 1; }   /* already there */
    if (n >= 4) return;
    if (wcslen(g_kb[a]) + wcslen(name) + 2 < 96) { wcscat(g_kb[a], L","); wcscat(g_kb[a], name); kb_save(a); }
}
static void minibtn(int x, int y, int w, int h, const wchar_t *t, int kind, int arg, int on) {
    int hov = is_hot(kind, arg);
    cv_rect(&cv, (float)x, (float)y, (float)w, (float)h, on ? C_ACC : hov ? C_BTN_HI : C_BTN);
    if (t[0] == 0x21BA && !t[1]) {   /* "restore the default": the icon font has it, Stratum2 not */
        SIZE sz = cv_text_size(&cv, f_icon_s, L"\xE72C"); cv_text(&cv, f_icon_s, L"\xE72C", x + w / 2, y + (h - sz.cy) / 2, on ? C_ACC_INK : C_TEXT, 1);
    } else { const wchar_t *u = fit(f_chip, UP(t), w - P(8)); SIZE sz = cv_text_size(&cv, f_chip, u); cv_text(&cv, f_chip, u, x + w / 2, y + (h - sz.cy) / 2, on ? C_ACC_INK : C_TEXT, 1); }
    hot(x, y, w, h, kind, arg);
}
static __attribute__((unused)) void chip(int x, int y, const wchar_t *t, uint32_t fill) {
    SIZE sz = cv_text_size(&cv, f_chip, t); int w = sz.cx + P(22), h = P(26);
    cv_rect(&cv, (float)x, (float)y, (float)w, (float)h, fill);
    cv_text(&cv, f_chip, t, x + w / 2, y + (h - sz.cy) / 2, C_TEXT, 1);
}
static int header(int x, int y, const wchar_t *chiptext, const wchar_t *title, const wchar_t *sub) {   /* page title: upper case, white */
    (void)chiptext; y -= P(30);
    cv_text(&cv, f_hero, UP(title), x - P(1), y + P(30), C_TEXT, 0);
    if (sub) cv_text(&cv, f_sub, sub, x, y + P(78), C_MUTED, 0);
    return y + (sub ? P(114) : P(88));
}
static __attribute__((unused)) void stat_tile(int x, int y, const wchar_t *label, const wchar_t *value, uint32_t col) {
    tx(f_statl, label, x, y, C_MUTED, 0); tx(f_stat, value, x, y + P(22), col, 0);
}
static void keycap(int *x, int y, const wchar_t *key, const wchar_t *label) {   /* right-aligned hints, drawn leftwards */
    const wchar_t *lab = UP(label); SIZE ls = cv_text_size(&cv, f_chip, lab), ks = cv_text_size(&cv, f_key, key);
    int kw = ks.cx + P(16), kh = P(24);
    *x -= ls.cx; cv_text(&cv, f_chip, lab, *x, y + (kh - ls.cy) / 2, C_MUTED, 0);
    *x -= P(8) + kw;
    cv_rect(&cv, (float)*x, (float)y, (float)kw, (float)kh, C_BTN);
    cv_text(&cv, f_key, key, *x + kw / 2, y + (kh - ks.cy) / 2, C_ACC, 1);
    *x -= P(28);
}

/* install progress, from the builder's step lines ("=== 2-3/4 ...") */
static float progress_frac(void) {
    if (g_step == 6) return g_cpct / 100.0f;   /* update download / install */
    if (g_step == 5) return g_content_only ? g_cpct / 100.0f : 0.8f + 0.2f * g_cpct / 100.0f;   /* content step */
    return g_step <= 0 ? 0 : 0.8f * (g_step - 1) / 4.0f + 0.02f;
}
static void progress(int x, int y, int w, const wchar_t *text) {
    tx(f_bar, UP(text), x, y, C_TEXT, 0);
    int ty = y + P(30), th = P(6);
    cv_rect(&cv, (float)x, (float)ty, (float)w, (float)th, ARGB(255, 51, 51, 51));
    float f = g_building ? progress_frac() : (g_installed ? 1.0f : 0.0f);
    if (f > 0) cv_rect(&cv, (float)x, (float)ty, w * f, (float)th, C_ACC);
    if (g_building) {   /* moving shimmer while a step runs */
        float p = (GetTickCount() % 1600) / 1600.0f, sx = x + (w * f) * p;
        cv_glow(&cv, sx, ty + th / 2.0f, (float)P(40), (float)P(6), ARGB(160, 255, 255, 210));
    }
}
/* ---------------- home page: patch notes + the game's own PLAY button style ---------------- */
#define NOTES_MAX 160
static wchar_t *g_notes[NOTES_MAX]; static int g_note_kind[NOTES_MAX], g_nnotes, g_notes_scroll, g_notes_h, g_notes_view;   /* kind: 0 text, 1 bullet, 2 heading */
static int g_last_settings = 1;   /* PG_GRAPHICS */
static void load_notes(void) {   /* RELEASE-NOTES.txt next to the launcher, from "This build" on (the install steps are on the Install page) */
    for (int i = 0; i < g_nnotes; i++) free(g_notes[i]); g_nnotes = 0;
    wchar_t p[MAX_PATH]; path_join(p, g_root, L"RELEASE-NOTES.txt"); FILE *f = _wfopen(p, L"rb"); if (!f) return;
    char b[1200]; int on = 0, first = 1;
    while (fgets(b, sizeof b, f) && g_nnotes < NOTES_MAX) {
        b[strcspn(b, "\r\n")] = 0;
        if (first) { first = 0; continue; }                          /* "WZM PC port - release candidate X" (shown as the title) */
        if (!strncmp(b, "This build", 10)) on = 1;
        else if (!strncmp(b, "Install", 7) && !strchr(b, ':')) on = 0;
        if (!on || !b[0]) continue;
        wchar_t w[1200]; MultiByteToWideChar(CP_UTF8, 0, b, -1, w, 1200); w[1199] = 0;
        int ind = 0; while (w[ind] == L' ') ind++;
        if (ind && g_nnotes && g_note_kind[g_nnotes - 1] != 2) {        /* continuation of the item above */
            size_t a = wcslen(g_notes[g_nnotes - 1]), c = wcslen(w + ind); wchar_t *m = realloc(g_notes[g_nnotes - 1], (a + c + 2) * sizeof(wchar_t));
            if (m) { m[a] = L' '; wcscpy(m + a + 1, w + ind); g_notes[g_nnotes - 1] = m; } continue; }
        if (w[ind] == L'-' && w[ind + 1] == L' ') { g_note_kind[g_nnotes] = 1; g_notes[g_nnotes++] = _wcsdup(w + ind + 2); continue; }
        wchar_t *colon = wcschr(w, L':');
        if (!wcscmp(w, L"This build")) continue;   /* the panel is titled "What's new" */
        if (colon && colon - w < 24) {                                 /* "Updates: ..." -> heading + paragraph */
            *colon = 0; wchar_t h[64]; wcsncpy(h, w, 63); h[63] = 0; _wcsupr(h);
            g_note_kind[g_nnotes] = 2; g_notes[g_nnotes++] = _wcsdup(h);
            const wchar_t *r = colon + 1; while (*r == L' ') r++;
            if (*r && g_nnotes < NOTES_MAX) { g_note_kind[g_nnotes] = 0; g_notes[g_nnotes] = _wcsdup(r); if (g_notes[g_nnotes]) g_notes[g_nnotes][0] = towupper(g_notes[g_nnotes][0]); g_nnotes++; } continue; }
        if (g_nnotes && g_note_kind[g_nnotes - 1] == 0) {             /* wrapped paragraph line: join */
            size_t a = wcslen(g_notes[g_nnotes - 1]), c = wcslen(w); wchar_t *m = realloc(g_notes[g_nnotes - 1], (a + c + 2) * sizeof(wchar_t));
            if (m) { m[a] = L' '; wcscpy(m + a + 1, w); g_notes[g_nnotes - 1] = m; } continue; }
        g_note_kind[g_nnotes] = 0; g_notes[g_nnotes++] = _wcsdup(w);
    }
    fclose(f);
}
static int wrap_text(HFONT f, const wchar_t *s, int x, int y, int w, int lh, uint32_t col, int ytop, int ybot) {   /* word-wrapped, drawn only inside [ytop, ybot) */
    wchar_t line[1024] = L"", trial[1100]; int n = 0, lines = 0; const wchar_t *p = s;
    while (*p) {
        const wchar_t *q = p; while (*q && *q != L' ') q++;
        int wl = (int)(q - p); if (wl > 500) wl = 500;
        if (n) swprintf(trial, 1100, L"%ls %.*ls", line, wl, p); else swprintf(trial, 1100, L"%.*ls", wl, p);
        if (n && cv_text_size(&cv, f, trial).cx > w) {
            int ly = y + lines * lh; if (ly >= ytop && ly + lh <= ybot) cv_text(&cv, f, line, x, ly, col, 0);
            lines++; swprintf(line, 1024, L"%.*ls", wl, p); n = wl;
        } else { wcsncpy(line, trial, 1023); line[1023] = 0; n = (int)wcslen(line); }
        p = q; while (*p == L' ') p++;
    }
    if (n) { int ly = y + lines * lh; if (ly >= ytop && ly + lh <= ybot) cv_text(&cv, f, line, x, ly, col, 0); lines++; }
    return lines * lh;
}
/* ---- home (like the Android launcher): PATCH NOTES at the left; RECOMP MOD / GAME CONTENT / CLASSIC MAPS cards and the
 *      lobby PLAY button at the right; the "..." flyout hangs from the top bar ---- */
static int g_menu;   /* the "..." flyout is open */
enum { MI_UPDATE, MI_CHECK, MI_CHANNEL, MI_BETA, MI_CONTENT, MI_REPAIR, MI_FOLDER, MI_LOG, MI_INI, MI_BG, MI_DEFENDER, MI_INSTALL, MI_SETTINGS, N_MI };
static void icon_text(HFONT fi, const wchar_t *ic, HFONT ft, const wchar_t *t, int x, int y, int h, uint32_t col) {   /* icon + label, vertically centred in [y, y+h) */
    SIZE is = cv_text_size(&cv, fi, ic), ts = cv_text_size(&cv, ft, t);
    cv_text(&cv, fi, ic, x, y + (h - is.cy) / 2, col, 0); cv_text(&cv, ft, t, x + is.cx + P(12), y + (h - ts.cy) / 2, col, 0);
}
static int g_glass;   /* 1: the window shows the Windows 11 backdrop (acrylic / Mica) through its see-through parts */
static int g_menu_x, g_menu_y, g_menu_w;   /* anchor: the "..." button (the flyout opens below it, right-aligned) */
static RECT g_card_l2;   /* where the last card() drew its second line (the build number on the Recomp mod card) */
static void card(int x, int y, int w, int h, const wchar_t *title, const wchar_t *l1, uint32_t l1c, const wchar_t *l2,
                 const wchar_t *btn, int kind, int arg, int primary, int enabled, float prog) {
    panel(x, y, w, h, 0); cv_rect(&cv, (float)x, (float)y, (float)P(6), (float)h, C_ACC);
    int bw = btn ? P(150) : 0, X = x + P(28), tw = w - P(28) - (btn ? bw + P(40) : P(24));
    const wchar_t *t = UP(title), *a = l1 ? UP(l1) : NULL;
    SIZE ts = cv_text_size(&cv, f_cardt, t), as = a ? cv_text_size(&cv, f_l1, a) : (SIZE){ 0, 0 }, bs = l2 ? cv_text_size(&cv, f_small, l2) : (SIZE){ 0, 0 };
    int ch = ts.cy + (a ? P(4) + as.cy : 0) + (l2 ? P(3) + bs.cy : 0), Y = y + (h - ch) / 2;
    cv_text(&cv, f_cardt, fit(f_cardt, t, tw), X, Y, C_ACC, 0); Y += ts.cy + P(4);
    if (a) { cv_text(&cv, f_l1, fit(f_l1, a, tw), X, Y, l1c, 0); Y += as.cy + P(3); }
    if (l2) { cv_text(&cv, f_small, fit(f_small, l2, tw), X, Y, C_MUTED, 0); g_card_l2 = (RECT){ X, Y, X + (bs.cx < tw ? bs.cx : tw), Y + bs.cy }; }
    else SetRectEmpty(&g_card_l2);
    if (prog >= 0) { int px = X, pw = w - P(28) - P(24), py = y + h - P(12);
        cv_rect(&cv, (float)px, (float)py, (float)pw, (float)P(5), ARGB(255, 51, 51, 51)); if (prog > 0) cv_rect(&cv, (float)px, (float)py, pw * prog, (float)P(5), C_ACC); }
    if (btn) bar(x + w - P(24) - bw, y + (h - P(46)) / 2, bw, P(46), btn, kind, arg, primary, enabled);
}
static void paint_home(int W, int TOP, int BY) {
    int M = P(28), G = P(22), top = TOP + P(22), bot = BY - P(4);
    int LW = (W - 2 * M - G) * 46 / 96, RX = M + LW + G, RW = W - M - RX;
    /* ---- PATCH NOTES (left) ---- */
    panel(M, top, LW, bot - top, 1);
    int x = M + P(28), w = LW - P(56), y = top + P(26);
    cv_text(&cv, f_h2, L"PATCH NOTES", x, y, C_ACC, 0);
    { const wchar_t *v = g_have_ver[0] ? UP(g_have_ver) : L"VERSION UNKNOWN"; SIZE hs = cv_text_size(&cv, f_h2, L"PATCH NOTES"), vs = cv_text_size(&cv, f_chip, v);
      cv_text(&cv, f_chip, v, M + LW - P(26), y + hs.cy - vs.cy - P(3), C_DIM, 2); y += hs.cy + P(16); }
    int vtop = y, vbot = bot - P(18); g_notes_view = vbot - vtop;
    hot(M, vtop, LW, vbot - vtop, H_NOTES, 0);
    int cy = vtop - g_notes_scroll, lh = P(23);
    if (!g_nnotes) cv_text(&cv, f_note, L"No patch notes in this folder (RELEASE-NOTES.txt).", x, cy, C_DIM, 0);
    for (int i = 0; i < g_nnotes; i++) {
        if (g_note_kind[i] == 2) { if (i) cy += P(10); int hh = P(26); if (cy >= vtop && cy + hh <= vbot) cv_text(&cv, f_noteh, UP(g_notes[i]), x, cy, C_ACC, 0); cy += hh + P(2); }
        else if (g_note_kind[i] == 1) {
            if (cy >= vtop && cy + lh <= vbot) cv_rect(&cv, (float)(x + P(1)), (float)(cy + P(9)), (float)P(6), (float)P(6), C_ACC);   /* only with its first line */
            cy += wrap_text(f_note, g_notes[i], x + P(20), cy, w - P(20), lh, C_BODY, vtop, vbot) + P(8); }
        else cy += wrap_text(f_note, g_notes[i], x, cy, w, lh, C_MUTED, vtop, vbot) + P(8);
    }
    g_notes_h = cy + g_notes_scroll - vtop;
    if (g_notes_h > g_notes_view) {   /* thin yellow scroll bar */
        float f = (float)g_notes_view / g_notes_h, pos = (float)g_notes_scroll / (g_notes_h - g_notes_view);
        int th = (int)(g_notes_view * f), sx = M + LW - P(10);
        cv_rect(&cv, (float)sx, (float)(vtop + (g_notes_view - th) * pos), (float)P(4), (float)th, C_ACC);
    }

    /* ---- the cards (right) ---- */
    /* PLAY takes ~26 % of the column like the Android launcher's (user: "the play button is way too large"),
     * the cards share the rest (no empty gap between them) */
    int CG = P(14), ncard = 3, avail = bot - top, phw = avail * 26 / 100;
    if (phw < P(120)) phw = P(120); if (phw > P(190)) phw = P(190);
    int CH = (avail - phw - ncard * CG) / ncard;
    if (CH < P(90)) { ncard = 2; CH = (avail - phw - ncard * CG) / ncard; }
    if (CH > P(170)) CH = P(170); if (CH < P(80)) CH = P(80);
    int cy2 = top; wchar_t l1[160], l2[200];
    {   /* RECOMP MOD */
        const wchar_t *b = NULL; int kind = 0, arg = 0, prim = 0, bn = 0; uint32_t c1 = C_TEXT; float pr = -1;
        if (g_beta_login) { wcscpy(l1, L"Beta sign-in");
                            if (g_beta_code[0]) swprintf(l2, 200, L"Code %ls \x00B7 confirm it in your browser, or /beta link in Discord", g_beta_code);
                            else wcscpy(l2, L"Opening your browser\x2026"); }
        else if (g_building && g_step == 6) { swprintf(l1, 160, L"Updating to %ls", g_upd_ver); swprintf(l2, 200, L"%d %%", (int)g_cpct); pr = g_cpct / 100.0f; }
        else if (g_building && g_step != 5) { swprintf(l1, 160, L"Installing \x2014 step %d of 4", (int)g_step); wcscpy(l2, L"Building the game for this PC"); pr = progress_frac(); }
        else if (g_upd == 2) { swprintf(l1, 160, L"%ls available", g_upd_ver); swprintf(l2, 200, L"Installed: %ls", g_have_ver[0] ? g_have_ver : L"unknown"); b = L"Update"; kind = H_UPDATE; prim = 1; }
        else if (!g_installed) { wcscpy(l1, L"Not installed"); wcscpy(l2, L"Drop your Warzone Mobile .apks on this window"); b = L"Install"; kind = H_NAV; arg = 100 + PG_INSTALL; prim = 1; c1 = C_WARN; }
        else { wcscpy(l1, g_upd == 1 ? L"Checking for updates\x2026" : g_upd == 3 ? L"Up to date" : g_upd == 4 ? L"Release server not reachable" : g_upd == 5 ? L"No release on the server yet"
                          : g_upd == 6 ? L"Beta: key and Discord sign-in" : g_upd == 7 ? L"Not a Beta Tester" : L"Installed");
               if (g_have_ver[0]) swprintf(l2, 200, L"%ls \x00B7 build %lld", g_have_ver, g_have_build); else wcscpy(l2, L"Version unknown");
               bn = 1;
               if (g_beta) wcscat(l2, L" \x00B7 beta channel");
               b = L"Check"; kind = H_UPDCHECK;
               if (g_upd == 6) { b = L"Sign in"; kind = H_BETALOGIN; c1 = C_WARN; } else if (g_upd == 7) { b = L"Use Stable"; kind = H_CHANNEL; c1 = C_WARN; } }
        card(RX, cy2, RW, CH, L"Recomp mod", l1, c1, l2, b, kind, arg, prim, !g_building, pr);
        if (bn && !IsRectEmpty(&g_card_l2)) hot(g_card_l2.left, g_card_l2.top - P(4), g_card_l2.right - g_card_l2.left, g_card_l2.bottom - g_card_l2.top + P(8), H_BUILDNO, 0);   /* no look, no hand cursor */
        cy2 += CH + CG;
    }
    {   /* GAME CONTENT */
        const wchar_t *b = NULL; int kind = 0, prim = 0; uint32_t c1 = C_TEXT; float pr = -1;
        if (g_building && g_step == 5) { swprintf(l1, 160, g_repair ? L"Repairing \x2014 %d %%" : L"Downloading \x2014 %d %%", (int)g_cpct); wcscpy(l2, L"Zones of every map plus the streamed detail"); pr = g_cpct / 100.0f; }
        else if (!g_installed) { wcscpy(l1, L"After the install"); wcscpy(l2, L"Zones of every map plus the streamed detail (about 10 GB)"); }
        else if (g_need_repair) { wcscpy(l1, L"Repair needed"); wcscpy(l2, L"The game closed with DEV ERROR 6036"); b = L"Repair"; kind = H_REPAIR; prim = 1; c1 = C_WARN; }
        else if (g_content == 2) { wcscpy(l1, L"All content installed"); wcscpy(l2, L"Zones and streamed detail are on this PC"); b = L"Update"; kind = H_CONTENT; }
        else { wcscpy(l1, g_content ? L"Incomplete" : L"Not downloaded"); wcscpy(l2, g_content ? L"Continue the download where it stopped" : L"Download it once, then the game runs offline");
               b = g_content ? L"Continue" : L"Download"; kind = H_CONTENT; prim = 1; c1 = C_WARN; }
        card(RX, cy2, RW, CH, L"Game content", l1, c1, l2, b, kind, 0, prim, !g_building, pr); cy2 += CH + CG;
    }
    if (ncard > 2) {   /* CLASSIC MAPS */
        int ni = 0; for (int k = 0; k < g_nom; k++) ni += g_om_inst[k] != 0;
        if (g_om_state == 2 && g_nom) swprintf(l1, 160, L"%d of %d installed", ni, g_nom); else wcscpy(l1, L"Shipment, Luxury");
        card(RX, cy2, RW, CH, L"Classic maps", l1, C_TEXT, L"Maps from an older version, rebuilt on this PC", L"Maps", H_NAV, 100 + PG_MAPS, 0, 1, -1); cy2 += CH + CG;
    }

    /* ---- PLAY: the game's lobby button (yellow, olive strip) ---- */
    int ph = bot - cy2; if (ph < P(96)) ph = P(96);
    int py = bot - ph, strip = P(40), fh = ph - strip;
    { int kind = H_PLAY, arg = 0; const wchar_t *lab = L"PLAY"; wchar_t sub[200]; float prog = 0;
      if (g_building) { kind = H_NAV; arg = 100 + PG_INSTALL; lab = L"WORKING"; prog = progress_frac();
          if (g_step == 6) swprintf(sub, 200, L"UPDATING TO %ls \x2014 %d%%", UP(g_upd_ver), (int)g_cpct); else if (g_step == 5) swprintf(sub, 200, L"%ls GAME CONTENT \x2014 %d%%", g_repair ? L"REPAIRING" : L"DOWNLOADING", (int)g_cpct);
          else swprintf(sub, 200, L"INSTALLING \x2014 STEP %d OF 4 \x00B7 %d%%", (int)g_step, (int)(prog * 100)); }
      else if (!g_installed) { kind = H_NAV; arg = 100 + PG_INSTALL; lab = L"INSTALL"; wcscpy(sub, L"BUILD THE PC VERSION FROM YOUR .APKS"); }
      else swprintf(sub, 200, L"%ls \x00B7 RECOMP MOD%ls%ls", S.offline ? L"OFFLINE" : L"ONLINE", g_have_ver[0] ? L" \x00B7 " : L"", g_have_ver[0] ? UP(g_have_ver) : L"");
      int hv = is_hot(kind, arg), dn = hv && g_down == g_hot;
      cv_rect(&cv, (float)RX, (float)py, (float)RW, (float)fh, g_building ? C_ACC : dn ? C_ACC_DN : hv ? C_ACC_HI : C_ACC);
      SIZE ls = cv_text_size(&cv, f_play, lab);
      cv_text(&cv, f_play, lab, RX + RW / 2, py + (fh - ls.cy) / 2, g_building ? C_OLIVE : C_ACC_INK, 1);
      cv_rect(&cv, (float)RX, (float)(py + fh), (float)RW, (float)strip, C_OLIVE);
      if (g_building && prog > 0) cv_rect(&cv, (float)RX, (float)(py + fh), RW * prog, (float)strip, ARGB(255, 124, 124, 66));
      const wchar_t *s2 = fit(f_strip, sub, RW - P(24)); SIZE ss = cv_text_size(&cv, f_strip, s2);
      cv_text(&cv, f_strip, s2, RX + RW / 2, py + fh + (strip - ss.cy) / 2, C_OLIVE_TX, 1);
      hot(RX, py, RW, ph, kind, arg); }
}
/* the "..." flyout: drawn last, and while it is open it owns all clicks (a click outside closes it) */
static void paint_menu(int W, int H) {
    static const wchar_t *const IC[N_MI] = { L"\xE896", L"\xE72C", L"\xE8AB", L"\xE77B", L"\xE753", L"\xE90F", L"\xE838", L"\xE9F9", L"\xE70F", L"\xE91B", L"\xEA18", L"\xE90F", L"\xE713" };
    wchar_t lab[N_MI][96]; int show[N_MI] = { 0 };
    if (g_upd == 2) { swprintf(lab[MI_UPDATE], 96, L"Install update %ls", g_upd_ver); show[MI_UPDATE] = !g_building; }
    wcscpy(lab[MI_CHECK], L"Check for updates"); show[MI_CHECK] = !g_building && g_upd != 2;
    wcscpy(lab[MI_CHANNEL], g_beta ? L"Update channel: Beta \x2014 back to Stable" : L"Update channel: Stable \x2014 join the Beta\x2026");
    show[MI_CHANNEL] = BETA_SHOWN && !g_building && !g_beta_login;
    { char tk[8]; wcscpy(lab[MI_BETA], beta_token(tk, sizeof tk) ? L"Beta: sign in again (key, Discord)\x2026" : L"Beta: enter key and sign in\x2026");
      show[MI_BETA] = g_beta && !g_building && !g_beta_login; }
    wcscpy(lab[MI_CONTENT], g_content == 2 ? L"Update game content" : L"Download game content"); show[MI_CONTENT] = g_installed && !g_building;
    wcscpy(lab[MI_REPAIR], L"Repair game content\x2026"); show[MI_REPAIR] = g_installed && !g_building;   /* [repair] */
    wcscpy(lab[MI_FOLDER], L"Open game folder"); show[MI_FOLDER] = 1;
    wcscpy(lab[MI_LOG], L"Open last log"); show[MI_LOG] = 1;
    wcscpy(lab[MI_INI], L"Open settings file"); show[MI_INI] = 1;
    wcscpy(lab[MI_BG], g_bgpath[0] ? L"Background picture (yours)\x2026" : L"Background picture\x2026"); show[MI_BG] = 1;
    wcscpy(lab[MI_DEFENDER], L"Faster loading (Defender exclusion)\x2026"); show[MI_DEFENDER] = 1;
    wcscpy(lab[MI_INSTALL], g_installed ? L"Rebuild / install\x2026" : L"Install\x2026"); show[MI_INSTALL] = 1;
    wcscpy(lab[MI_SETTINGS], L"Settings"); show[MI_SETTINGS] = 1;
    int n = 0, mw = P(340); for (int i = 0; i < N_MI; i++) n += show[i];
    int ih = P(40), pad = P(4), mh = n * ih + 2 * pad + P(9) + P(3), mx = g_menu_x + g_menu_w - mw, my = g_menu_y + P(6);
    if (mx + mw > W - P(8)) mx = W - P(8) - mw; if (mx < P(8)) mx = P(8); if (my + mh > H - P(8)) my = H - P(8) - mh; if (my < P(8)) my = P(8);
    nhots = 0; hot(0, 0, W, H, H_MCLOSE, 0);   /* outside: close */
    for (int s = 0; s < 4; s++) cv_rect(&cv, (float)(mx - s * P(2)), (float)(my - s * P(2) + P(4)), (float)(mw + s * P(4)), (float)(mh + s * P(4)), ARGB(26, 0, 0, 0));   /* shadow */
    cv_rect(&cv, (float)mx, (float)my, (float)mw, (float)mh, ARGB(252, 28, 28, 30));
    cv_rect(&cv, (float)mx, (float)my, (float)mw, (float)P(3), C_ACC);
    int y = my + P(3) + pad, k = 0;
    for (int i = 0; i < N_MI; i++) { if (!show[i]) continue;
        if (i == MI_FOLDER || i == MI_INSTALL) { if (k) { cv_rect(&cv, (float)(mx + P(12)), (float)(y + P(4)), (float)(mw - P(24)), 1, C_LINE); y += P(9) / 2 + P(1); } }
        int hv = is_hot(H_MITEM, i);
        if (hv) { cv_rect(&cv, (float)(mx + pad), (float)y, (float)(mw - 2 * pad), (float)ih, C_BTN_HI); cv_rect(&cv, (float)(mx + pad), (float)y, (float)P(4), (float)ih, C_ACC); }
        icon_text(f_icon_s, IC[i], f_lab, UP(lab[i]), mx + P(20), y, ih, i == MI_UPDATE ? C_ACC : hv ? C_TEXT : ARGB(255, 225, 225, 225));
        hot(mx + pad, y, mw - 2 * pad, ih, H_MITEM, i); y += ih; k++; }
}
/* CLASSIC MAPS page */
static int paint_maps(int X, int y, int CW) {
    y = header(X, y, NULL, L"Classic maps", L"Maps from an older version of the game, rebuilt on this PC from the game's own servers.");
    if (g_om_state <= 1) { cv_text(&cv, f_lab, L"LOADING THE MAP LIST\x2026", X, y, C_MUTED, 0); return y + P(30); }
    if (g_om_state == 3) { cv_text(&cv, f_body, g_om_err, X, y + P(4), C_WARN, 0); bar(X, y + P(36), P(160), P(44), L"Try again", H_OM_RELOAD, 0, 0, 1); return y + P(90); }
    if (g_om_local) { cv_text(&cv, f_small, L"Test mode: recipes from output\\WZM\\oldmap\\local", X, y, C_WARN, 0); y += P(26); }
    for (int k = 0; k < g_nom; k++) {
        OmMap *m = &g_om[k]; int busy = g_om_busy == k, h = P(busy || g_om_msg[k][0] ? 108 : 84), ins = g_om_inst[k] && !busy;
        cv_rect(&cv, (float)X, (float)y, (float)CW, (float)h, C_ROW);
        cv_rect(&cv, (float)X, (float)y, (float)P(6), (float)h, ins || busy ? C_ACC : ARGB(255, 85, 85, 85));
        wchar_t nm[64], sub[160]; MultiByteToWideChar(CP_UTF8, 0, m->name, -1, nm, 64);
        cv_text(&cv, f_l1, UP(nm), X + P(26), y + P(14), C_TEXT, 0);
        if (ins) swprintf(sub, 160, L"Installed \x00B7 uses %lld MB", m->out / 1048576);
        else swprintf(sub, 160, L"Download %lld MB \x00B7 uses %lld MB \x00B7 needs %lld MB free while it builds", m->download / 1048576, m->out / 1048576, m->need / 1048576);
        cv_text(&cv, f_small, sub, X + P(26), y + P(46), ins ? C_ACC : C_MUTED, 0);
        int bw = P(150), bx = X + CW - P(18) - bw, by = y + P(19);
        if (busy) bar(bx, by, bw, P(46), L"Stop", H_OM_STOP, k, 0, !g_om_stop);
        else if (g_om_inst[k]) bar(bx, by, bw, P(46), L"Remove", H_OM_REMOVE, k, 0, g_om_busy < 0);
        else bar(bx, by, bw, P(46), L"Install", H_OM_INSTALL, k, 1, g_om_busy < 0);
        if (busy) {
            float f = g_om_pm / 1000.0f; int ty = y + P(76), tw = CW - P(44), th = P(5);
            wchar_t t[120]; swprintf(t, 120, g_om_phase == 1 ? L"Getting the recipe\x2026" : L"Downloading and building \x2014 %d%%", (int)(g_om_pm / 10));
            cv_text(&cv, f_small, g_om_stop ? L"Stopping\x2026" : t, X + P(26), y + P(66), C_ACC, 0);
            cv_rect(&cv, (float)(X + P(26)), (float)(ty + P(12)), (float)tw, (float)th, ARGB(255, 51, 51, 51));
            if (f > 0) cv_rect(&cv, (float)(X + P(26)), (float)(ty + P(12)), tw * f, (float)th, C_ACC);
        } else if (g_om_msg[k][0]) cv_text(&cv, f_small, fit(f_small, g_om_msg[k], CW - P(44)), X + P(26), y + P(74), g_om_err_k[k] ? C_WARN : C_ACC, 0);
        y += h + P(8);
    }
    y += P(6);
    cv_text(&cv, f_small, L"An installed map is in the Multiplayer map list from the next start of the game. One install at a time.", X, y, C_MUTED, 0);
    return y + P(28);
}
/* ---------------- controller / arrow keys: a focus ring that moves between the clickable items ---------------- */
static int g_pad, g_fkind, g_farg;   /* g_pad: last input was a controller or the arrow keys (the ring is shown) */
static int focusable(int k) { return k && k != H_LOG && k != H_NOTES && k != H_BUILDNO && k != H_NEXT && k != H_CLOSE && k != H_MIN && k != H_MAX && k != H_MCLOSE; }
static int hot_find(int kind, int arg) { for (int i = 0; i < nhots; i++) if (hots[i].kind == kind && hots[i].arg == arg) return i; return -1; }
static RECT focus_rect(int i) {   /* a setting's prev / next halves are one item */
    RECT r = hots[i].r;
    if (hots[i].kind == H_PREV) { int j = hot_find(H_NEXT, hots[i].arg); if (j >= 0) UnionRect(&r, &r, &hots[j].r); }
    return r;
}
static int focus_index(void) {
    int i = g_fkind ? hot_find(g_fkind, g_farg) : -1;
    if (i >= 0) return i;
    int pref[][2] = { { H_PLAY, 0 }, { H_NAV, 100 + PG_INSTALL }, { H_INSTALL, 0 } };   /* default: the big button */
    if (g_menu) { for (int j = 0; j < nhots; j++) if (hots[j].kind == H_MITEM) { i = j; break; } }
    else if (g_page == PG_PLAY) for (int k = 0; k < 3; k++) { int j = hot_find(pref[k][0], pref[k][1]); if (j >= 0 && hots[j].r.top > P(90)) { i = j; break; } }
    if (i < 0) for (int j = 0; j < nhots; j++) if (focusable(hots[j].kind) && hots[j].r.top > P(90)) { i = j; break; }   /* first item below the top bar */
    if (i >= 0) { g_fkind = hots[i].kind; g_farg = hots[i].arg; }
    return i;
}
static void focus_draw(void) {
    if (!g_pad) return;
    int i = focus_index(); if (i < 0) return;
    RECT r = focus_rect(i); float g = (float)P(4), w = (float)(r.right - r.left), h = (float)(r.bottom - r.top);
    cv_round_outline(&cv, r.left - g - P(2), r.top - g - P(2), w + 2 * g + P(4), h + 2 * g + P(4), 0, (float)P(6), ARGB(150, 0, 0, 0));
    cv_round_outline(&cv, r.left - g, r.top - g, w + 2 * g, h + 2 * g, 0, (float)P(3), C_ACC);
}
static void focus_move(int dx, int dy) {
    int cur = focus_index(); if (cur < 0) return;
    RECT c = focus_rect(cur); int cx = (c.left + c.right) / 2, cy = (c.top + c.bottom) / 2, best = -1; long bs = 0x7fffffff;
    for (int i = 0; i < nhots; i++) {
        if (i == cur || !focusable(hots[i].kind)) continue;
        if (hots[i].kind == hots[cur].kind && hots[i].arg == hots[cur].arg) continue;
        RECT r = focus_rect(i); int x = (r.left + r.right) / 2, y = (r.top + r.bottom) / 2;
        long along = dx ? (long)(x - cx) * dx : (long)(y - cy) * dy, perp = dx ? labs((long)(y - cy)) : labs((long)(x - cx));
        int overlap = dx ? (r.top < c.bottom && r.bottom > c.top) : (r.left < c.right && r.right > c.left);   /* same row / column: preferred */
        if (along <= P(4)) continue;
        long sc = along + perp * (overlap ? 1 : 3);
        if (sc < bs) { bs = sc; best = i; }
    }
    if (best >= 0) { g_fkind = hots[best].kind; g_farg = hots[best].arg; }
}
static void click(int i);
static void name_edit_end(int keep);
static void set_page(int p);
static void focus_activate(void) {
    int i = focus_index(); if (i < 0) return;
    if (hots[i].kind == H_PREV) { int j = hot_find(H_NEXT, hots[i].arg); if (j >= 0) i = j; }
    click(i);
}
static void scroll_by(int notches) { if (g_name_edit) name_edit_end(1);   /* patch notes (home) / build log (Install) */
    if (g_page == PG_PLAY) { g_notes_scroll += notches * P(60); int mx = g_notes_h - g_notes_view; if (g_notes_scroll > mx) g_notes_scroll = mx; if (g_notes_scroll < 0) g_notes_scroll = 0; }
    else if (g_page != PG_INSTALL) { int *s = &g_sscroll[g_page]; *s += notches * P(60); int mx = g_scontent - g_sview; if (*s > mx) *s = mx; if (*s < 0) *s = 0; }
    else if (g_page == PG_INSTALL) { g_logscroll -= notches * 3; if (g_logscroll < 0) g_logscroll = 0; if (g_logscroll > g_nlog) g_logscroll = g_nlog; }
    InvalidateRect(g_wnd, NULL, FALSE);
}
static void go_home(void) { g_menu = 0; set_page(PG_PLAY); g_fkind = 0; }
static void tab_step(int d) {
    if (TOPLEVEL(g_page)) { set_page(g_last_settings); g_fkind = 0; return; }
    int p = g_page + d; if (p < PG_GRAPHICS) p = PG_INSTALL - 1; if (p >= PG_INSTALL) p = PG_GRAPHICS; set_page(p); g_fkind = 0;
}
/* XInput, loaded at run time (xinput1_4 on Windows 8+, else xinput9_1_0) */
typedef struct { WORD wButtons; BYTE bLeftTrigger, bRightTrigger; SHORT sThumbLX, sThumbLY, sThumbRX, sThumbRY; } XPad;
typedef struct { DWORD dwPacketNumber; XPad Gamepad; } XState;
typedef DWORD (WINAPI *XGetState)(DWORD, XState *);
static XGetState g_xget; static WORD g_xprev; static DWORD g_xrep_t; static int g_xrep_dir, g_xslot = -1; static DWORD g_xscan_t;
enum { XB_UP = 0x1, XB_DOWN = 0x2, XB_LEFT = 0x4, XB_RIGHT = 0x8, XB_START = 0x10, XB_BACK = 0x20, XB_LB = 0x100, XB_RB = 0x200, XB_A = 0x1000, XB_B = 0x2000, XB_X = 0x4000, XB_Y = 0x8000 };
static void pad_init(void) {
    HMODULE m = LoadLibraryW(L"xinput1_4.dll"); if (!m) m = LoadLibraryW(L"xinput9_1_0.dll"); if (!m) m = LoadLibraryW(L"xinput1_3.dll");
    if (m) g_xget = (XGetState)GetProcAddress(m, "XInputGetState");
}
static void pad_poll(void) {
    if (!g_xget || GetForegroundWindow() != g_wnd) { g_xprev = 0xffff; return; }   /* 0xffff: ignore buttons held while the window was in the back */
    XState st; DWORD now = GetTickCount();
    if (g_xslot < 0) { if (now - g_xscan_t < 2000) return; g_xscan_t = now;   /* look for a pad every 2 s (a missing slot is slow to query) */
        for (int i = 0; i < 4; i++) { ZeroMemory(&st, sizeof st); if (g_xget(i, &st) == 0) { g_xslot = i; break; } } if (g_xslot < 0) return; }
    ZeroMemory(&st, sizeof st);
    if (g_xget(g_xslot, &st) != 0) { g_xslot = -1; return; }
    WORD b = st.Gamepad.wButtons;
    int dir = 0;   /* 1 up 2 down 3 left 4 right, d-pad or left stick */
    if (b & XB_UP || st.Gamepad.sThumbLY > 16000) dir = 1; else if (b & XB_DOWN || st.Gamepad.sThumbLY < -16000) dir = 2;
    else if (b & XB_LEFT || st.Gamepad.sThumbLX < -16000) dir = 3; else if (b & XB_RIGHT || st.Gamepad.sThumbLX > 16000) dir = 4;
    if (g_xprev == 0xffff) { g_xprev = b; g_xrep_dir = dir; g_xrep_t = now + 100000; return; }
    WORD pressed = b & ~g_xprev; g_xprev = b;
    int act = 0;
    if (dir && (dir != g_xrep_dir || (int)(now - g_xrep_t) >= 0)) {
        int first = dir != g_xrep_dir; g_xrep_dir = dir; g_xrep_t = now + (first ? 380 : 130);
        int fi = (g_pad ? focus_index() : -1);
        g_pad = 1;
        if (fi < 0) ;   /* first touch only shows the ring */
        else if ((dir == 3 || dir == 4) && hots[fi].kind == H_PREV) { int j = dir == 3 ? fi : hot_find(H_NEXT, hots[fi].arg); if (j >= 0) click(j); }
        else focus_move(dir == 3 ? -1 : dir == 4 ? 1 : 0, dir == 1 ? -1 : dir == 2 ? 1 : 0);
        act = 1;
    } else if (!dir) g_xrep_dir = 0;
    if (pressed) {
        g_pad = 1; act = 1;
        if (g_capture >= 0) { if (pressed & XB_B) g_capture = -1; }      /* Controls tab: a key on the keyboard is expected */
        else if (pressed & XB_A) focus_activate();
        else if (g_menu && (pressed & (XB_B | XB_X | XB_BACK | XB_START | XB_LB | XB_RB | XB_Y))) { g_menu = 0; g_fkind = H_MENU; g_farg = 0; }
        else if (pressed & XB_B) { if (g_page != PG_PLAY) go_home(); }
        else if (pressed & XB_X) { if (g_page == PG_PLAY) { g_menu = 1; g_fkind = 0; } }
        else if (pressed & XB_RB) tab_step(1);
        else if (pressed & XB_LB) tab_step(-1);
        else if (pressed & XB_BACK) { if (g_page == PG_PLAY) tab_step(1); else go_home(); }
        else if (pressed & XB_START) { if (g_installed && !g_building) play(); else { set_page(PG_INSTALL); g_fkind = 0; } }
        else if (pressed & XB_Y) { if (g_page == PG_PLAY && !g_building) { if (g_upd == 2) { int j = hot_find(H_UPDATE, 0); if (j >= 0) click(j); } else start_update_check(); } }
    }
    int ry = st.Gamepad.sThumbRY, trig = (int)st.Gamepad.bRightTrigger - (int)st.Gamepad.bLeftTrigger;   /* right stick / triggers scroll */
    static DWORD scroll_t;
    if ((ry > 12000 || ry < -12000 || trig > 60 || trig < -60) && now - scroll_t > 90) { scroll_t = now; scroll_by(ry < -12000 || trig > 60 ? 1 : -1); }
    if (act) InvalidateRect(g_wnd, NULL, FALSE);
}
static void paint(HDC hdc) {
    RECT rc; GetClientRect(g_wnd, &rc); int W = rc.right, H = rc.bottom;
    if (W <= 0 || H <= 0) return;
    cv_resize(&cv, hdc, W, H); nhots = 0; g_clip_first = -1;
    if (g_glass) cv_clear(&cv, ARGB(64, 6, 6, 8));   /* premultiplied: a light dark tint over the system backdrop */
    else { build_backdrop(W, H);
    if (g_bg && g_bw == W) memcpy(cv.px, g_bg, (size_t)W * H * 4); else cv_clear(&cv, ARGB(255, 40, 36, 33)); }

    /* ---- [theme] top bar: the game's name in yellow, upper-case tabs with a yellow underline, version, "...", cog, caption buttons ---- */
    int CAPH = P(34), TOP = P(76);
    cv_rect(&cv, 0, 0, (float)W, (float)TOP, ARGB(205, 0, 0, 0));
    { int bw = P(46), bh = CAPH, x = W - bw;   /* close, maximise, minimise: flush with the window edge like Windows 11 */
      if (is_hot(H_CLOSE, 0)) cv_rect(&cv, (float)x, 0, (float)bw, (float)bh, ARGB(255, 196, 43, 28));
      { SIZE s = cv_text_size(&cv, f_icon_s, L"\xE8BB"); cv_text(&cv, f_icon_s, L"\xE8BB", x + bw / 2, (bh - s.cy) / 2, C_TEXT, 1); } hot(x, 0, bw, bh, H_CLOSE, 0);
      x -= bw; if (is_hot(H_MAX, 0)) cv_rect(&cv, (float)x, 0, (float)bw, (float)bh, C_BTN_HI);
      { const wchar_t *g = IsZoomed(g_wnd) ? L"\xE923" : L"\xE922"; SIZE s = cv_text_size(&cv, f_icon_s, g); cv_text(&cv, f_icon_s, g, x + bw / 2, (bh - s.cy) / 2, C_TEXT, 1); } hot(x, 0, bw, bh, H_MAX, 0);
      x -= bw; if (is_hot(H_MIN, 0)) cv_rect(&cv, (float)x, 0, (float)bw, (float)bh, C_BTN_HI);
      { SIZE s = cv_text_size(&cv, f_icon_s, L"\xE921"); cv_text(&cv, f_icon_s, L"\xE921", x + bw / 2, (bh - s.cy) / 2, C_TEXT, 1); } hot(x, 0, bw, bh, H_MIN, 0); }
    int tabx = P(26);
    { SIZE ls = cv_text_size(&cv, f_logo, L"WARZONE MOBILE"); cv_text(&cv, f_logo, L"WARZONE MOBILE", tabx, (TOP - ls.cy) / 2, C_ACC, 0); tabx += ls.cx + P(30); }
    #define TAB(label, kind, arg, sel) do { \
        const wchar_t *l_ = UP(label); SIZE ts_ = cv_text_size(&cv, f_tab, l_); int w_ = ts_.cx + P(28), hv_ = is_hot(kind, arg); \
        cv_text(&cv, f_tab, l_, tabx + P(14), (TOP - ts_.cy) / 2, (sel) || hv_ ? C_TEXT : C_MUTED, 0); \
        if (sel) cv_rect(&cv, (float)(tabx + P(14)), (float)(TOP - P(4)), (float)ts_.cx, (float)P(4), C_ACC); \
        hot(tabx, CAPH / 3, w_, TOP - CAPH / 3, kind, arg); tabx += w_; } while (0)
    if (TOPLEVEL(g_page)) {
        TAB(L"Play", H_NAV, 100 + PG_PLAY, g_page == PG_PLAY);
        TAB(L"Classic maps", H_NAV, 100 + PG_MAPS, g_page == PG_MAPS);
        TAB(L"Install", H_NAV, 100 + PG_INSTALL, g_page == PG_INSTALL);
    } else {
        { int hv = is_hot(H_NAV, 100 + PG_PLAY), bw = P(40), bh = P(38), by = (TOP - bh) / 2;   /* back */
          if (hv) cv_rect(&cv, (float)tabx, (float)by, (float)bw, (float)bh, C_BTN_HI);
          SIZE bs = cv_text_size(&cv, f_icon_s, L"\xE72B"); cv_text(&cv, f_icon_s, L"\xE72B", tabx + bw / 2, by + (bh - bs.cy) / 2, hv ? C_ACC : C_TEXT, 1);
          hot(tabx, by, bw, bh, H_NAV, 100 + PG_PLAY); tabx += bw + P(4); }
        for (int i = PG_GRAPHICS; i < PG_INSTALL; i++) TAB(PG_NAME[i], H_NAV, 100 + i, g_page == i);
    }
    #undef TAB
    { int cw = P(42), chh = P(40), cx = W - 3 * P(46) - P(14) - cw, cy = (TOP - chh) / 2, on = !TOPLEVEL(g_page), hv = is_hot(H_SETTINGS, 0);   /* cog */
      if (hv || on) cv_rect(&cv, (float)cx, (float)cy, (float)cw, (float)chh, C_BTN_HI);
      SIZE gs = cv_text_size(&cv, f_icon, L"\xE713"); cv_text(&cv, f_icon, L"\xE713", cx + cw / 2, cy + (chh - gs.cy) / 2, on || hv ? C_ACC : C_TEXT, 1);
      hot(cx, cy, cw, chh, H_SETTINGS, 0);
      int lx = cx;
      if (g_page == PG_PLAY) {   /* "..." (more): the flyout opens below it */
          int mx = cx - P(6) - cw, mhv = is_hot(H_MENU, 0) || g_menu;
          if (mhv) cv_rect(&cv, (float)mx, (float)cy, (float)cw, (float)chh, C_BTN_HI);
          SIZE ds = cv_text_size(&cv, f_icon_s, L"\xE712"); cv_text(&cv, f_icon_s, L"\xE712", mx + cw / 2, cy + (chh - ds.cy) / 2, mhv ? C_ACC : C_TEXT, 1);
          hot(mx, cy, cw, chh, H_MENU, 0); g_menu_x = mx; g_menu_y = cy + chh; g_menu_w = cw; lx = mx; }
      wchar_t v[160]; if (g_have_ver[0]) swprintf(v, 160, L"RECOMP MOD | %ls", UP(g_have_ver)); else wcscpy(v, L"RECOMP MOD");
      SIZE vs = cv_text_size(&cv, f_chip, v);
      if (lx - P(18) - vs.cx > tabx + P(16)) cv_text(&cv, f_chip, v, lx - P(18), (TOP - vs.cy) / 2, C_DIM, 2); }

    /* ---- bottom: controller / key hints at the right ---- */
    int BY = H - P(36);
    { int hx = W - P(26), hy = BY + (P(36) - P(24)) / 2;   /* keycap() draws leftwards from hx */
      if (g_pad) { if (g_page == PG_INSTALL || g_page == PG_MAPS) { keycap(&hx, hy, L"RB", L"Settings"); keycap(&hx, hy, L"B", L"Back"); keycap(&hx, hy, L"A", L"Select"); }
                   else if (g_page == PG_PLAY) { keycap(&hx, hy, L"RB", L"Settings"); keycap(&hx, hy, L"X", L"More"); keycap(&hx, hy, L"A", L"Select"); }
                   else { keycap(&hx, hy, L"LB RB", L"Tabs"); keycap(&hx, hy, L"B", L"Back"); keycap(&hx, hy, L"A", L"Select"); } } }
    if (g_page == PG_PLAY) { paint_home(W, TOP, BY); if (g_menu) paint_menu(W, H); focus_draw(); BitBlt(hdc, 0, 0, W, H, cv.dc, 0, 0, SRCCOPY); return; }

    int CY = TOP + P(12), CB = BY;
    /* ---- detail panel ---- */
    int PX = P(22), PW = W - PX - P(22), PY = CY, PH = CB - CY;
    panel(PX, PY, PW, PH, 1);
    int X = PX + P(34), CW = PW - P(68), Y = PY + P(28), YB = PY + PH - P(28);
    if (g_page != PG_INSTALL && CW > P(980)) { X += (CW - P(980)) / 2; CW = P(980); }   /* settings / maps: one centred list */
    wchar_t stepline[96];
    if (g_building && g_step == 6) swprintf(stepline, 96, L"Updating to %ls \x2014 %d%%\x2026", g_upd_ver, (int)g_cpct);
    else if (g_building && g_step == 5) swprintf(stepline, 96, L"Downloading game content \x2014 %d%%\x2026", (int)g_cpct);
    else if (g_building) swprintf(stepline, 96, L"Installing \x2014 step %d of 4\x2026", (int)g_step);
    else wcscpy(stepline, g_installed ? L"Ready to play" : L"Not installed yet");
    int scrolling = g_page != PG_INSTALL, nh0 = nhots, clipT = PY + P(5), clipB = PY + PH - P(1);   /* [theme] below the yellow rule */
    uint32_t *snap = NULL; int yend = 0;
    if (scrolling) {
        g_sview = PH; { int mx = g_scontent - g_sview; if (g_sscroll[g_page] > mx) g_sscroll[g_page] = mx > 0 ? mx : 0; }
        Y -= g_sscroll[g_page];
        snap = (uint32_t *)malloc((size_t)W * H * 4); if (snap) memcpy(snap, cv.px, (size_t)W * H * 4);
    }
    if (g_page == PG_GRAPHICS) {
        int y = header(X, Y, NULL, L"Graphics", NULL);
        flow_begin(X, y, CW);
        flow_section(L"Display", NULL);
        flow_row(L"Resolution", L"Window size (borderless uses the whole monitor)", ST_RES, 0);
        flow_row(L"Display mode", L"Windowed, or borderless over the whole screen", ST_MODE, 0);
        flow_row(L"Frame-rate cap", L"Over 60 fps needs frame pacing \x201C" L"direct\x201D", ST_OPT0 + O_FPS, 0);
        flow_row(L"V-Sync", L"Applies at the next start", ST_OPT0 + O_VSYNC, 1);
        flow_row(L"Frame pacing", L"Direct lets a cap or V-Sync off pass 60 fps", ST_OPT0 + O_PACE, 0);
        flow_section(L"Resolution and upscaling", NULL);
        { int ww, wh, rw, rh; window_size(&ww, &wh); static wchar_t d[160];
          if (RSC_V[S.rscale]) { render_size(ww, wh, RSC_V[S.rscale], &rw, &rh); swprintf(d, 160, L"Renders %d \x00D7 %d, scaled to %d \x00D7 %d", rw, rh, ww, wh); }
          else swprintf(d, 160, L"The game's own choice (from its graphics preset)");
          flow_row(L"Render resolution", d, ST_RSCALE, 0); }
        flow_row(L"Upscaler", L"The port's, when rendering below the window size", ST_UPS, 0);
        flow_row(L"FSR sharpening", L"For the port's FSR 1 upscaler", ST_SHARP, 0);
        flow_row(L"Engine upscaler / sharpener", L"The game's own: CAS sharpening, FSR 1, FSR 2", ST_OPT0 + O_EUP, 0);
        flow_row(L"Upscaling quality", L"For the engine upscaler", ST_OPT0 + O_EUQ, 0);
        flow_section(L"Anti-aliasing and colour", NULL);
        flow_row(L"Anti-aliasing", NULL, ST_OPT0 + O_AAM, 0);
        flow_row(L"SMAA quality", NULL, ST_OPT0 + O_SMQ, 0);
        flow_row(L"Colour-blind filter", L"Over the whole picture", ST_OPT0 + O_CBF, 0);
        flow_section(L"Detail", NULL);
        flow_row(L"Render preset", L"The game's visual quality preset", ST_VQ, 0);
        flow_row(L"Texture quality", L"Applies at the next start", ST_TEXQ, 0);
        flow_row(L"Detail level", L"Ultra: about +0.5 GB video memory", ST_LIGHT, 0);
        flow_row(L"Shader quality", L"Applies at the next start", ST_OPT0 + O_SHADER, 0);
        flow_row(L"Texture filtering", NULL, ST_TF, 0);
        flow_row(L"Anisotropy override", L"Applies at the next start", ST_OPT0 + O_ANISO, 0);
        flow_row(L"Shadow quality", NULL, ST_SHQ, 0);
        flow_row(L"Shadow cascades", NULL, ST_CASC, 0);
        flow_row(L"Ambient occlusion", NULL, ST_OPT0 + O_AOM, 0);
        flow_row(L"Ambient occlusion quality", NULL, ST_OPT0 + O_AOQ, 0);
        flow_row(L"Reflections", L"Water", ST_OPT0 + O_REF, 0);
        flow_break(); y = g_fy + P(4);
        cv_text(&cv, f_small, L"Also in game: Settings \x203A Graphics \x203A ADVANCED GRAPHICS (PC), or F10.", X, y, C_MUTED, 0); yend = y + P(24);
    } else if (g_page == PG_GAME) {
        int y = header(X, Y, NULL, L"Game", NULL);
        flow_begin(X, y, CW);
        flow_section(L"General", NULL);
        flow_row(L"Player name", L"Your name in matches \x00B7 click to change \x00B7 next start", ST_PNAME, 0);
        flow_row(L"Offline mode", L"Content from the local cache; no Activision servers", ST_OFFLINE, 1);
        flow_row(L"Texture download", L"High-detail textures and models (several GB). Off: skipped, lower detail", ST_OPT0 + O_TEXDL, 1);
        flow_row(L"Download connections", L"Parallel downloads for the game content; higher is faster on fast internet", ST_OPT0 + O_DLJOBS, 0);
        flow_row(L"Device tier", L"Content level: the game's choice, Low or Medium", ST_OPT0 + O_TIER, 0);
        flow_row(L"Field of view", L"60\x2013" L"120; the game's default is 80", ST_OPT0 + O_GFOV, 0);
        flow_row(L"Live log window", L"A console next to the game with the important lines", ST_CONSOLE, 1);
        flow_section(L"Performance overlay", L"Shift+F12 toggles it in game");
        flow_row(L"Show overlay", L"Drawn over the game window, like RTSS / MangoHud", ST_OV_ON, 1);
        flow_row(L"Corner", NULL, ST_OV_POS, 0);
        flow_row(L"Size", NULL, ST_OV_SCALE, 0);
        flow_row(L"Backdrop", NULL, ST_OV_OPAC, 0);
        flow_section(L"Lines shown", NULL);
        for (int i = 0; i < N_OV; i++) flow_row(OV_NAME[i], NULL, ST_OV_ITEM0 + i, 1);
        flow_section(L"Launcher", NULL);
        flow_row(L"Window backdrop", g_glass || S.backdrop == 2 ? L"The game's menu art (or your picture), or see-through like Windows 11" : L"See-through needs Windows 11 (22H2 or newer)", ST_BACKDROP, 0);
        flow_break(); y = g_fy + P(4);
        yend = y;
    } else if (g_page == PG_ADVANCED) {
        int y = header(X, Y, NULL, L"Advanced", NULL);
        flow_begin(X, y, CW);
        for (int part = 0; part < 2; part++) {
            int a = part ? O_EXP0 : O_FIX0, b = part ? O_EXP_END : O_FIX_END;
            flow_section(part ? L"Experimental" : L"PC port fixes", part ? L"earlier test switches \x00B7 off / default is recommended" : L"on is recommended; turn one off only to test");
            for (int pass = 0; pass < 2; pass++)   /* switches first, then selectors */
                for (int i = a; i < b; i++) { if (!LOPT[i].n || !LOPT[i].name || i == O_TIER || LOPT[i].toggle != !pass) continue; flow_row(LOPT[i].name, NULL, ST_OPT0 + i, LOPT[i].toggle); }
        }
        flow_break(); y = g_fy + P(4);
        cv_text(&cv, f_small, L"These apply at the next start (BR terrain decode and depth clamp fix also live from the in-game page).", X, y, C_MUTED, 0); yend = y + P(24);
    } else if (g_page == PG_CONTROLS) {
        int y = header(X, Y, NULL, L"Controls", L"In matches keyboard + mouse act as a controller; in menus the mouse taps.");
        flow_begin(X, y, CW);
        flow_section(L"Keyboard & mouse", NULL);
        flow_row(L"Keyboard + mouse", L"Off: only controllers in matches", ST_OPT0 + O_KBM, 1);
        flow_row(L"Mouse aim", L"1:1 turns the view like a PC shooter; stick emulation is the old way", ST_OPT0 + O_MAIM, 0);
        flow_row(L"Mouse sensitivity", L"1:1: 1.0 = 0.1\x00B0 per mouse count", ST_OPT0 + O_MSENS, 0);
        flow_row(L"Vertical sensitivity", L"Relative to the horizontal one", ST_OPT0 + O_MSENSY, 0);
        flow_row(L"Mouse smoothing", L"Stick emulation only", ST_OPT0 + O_MSMOOTH, 0);
        flow_row(L"Invert vertical", NULL, ST_OPT0 + O_INVY, 1);
        flow_row(L"Aim: toggle", L"Press once to aim, again to stop", ST_OPT0 + O_AIMTOG, 1);
        flow_section(L"Keys", L"Set replaces, Add adds one (up to 4), \x21BA restores the default \x00B7 applies live");
        minibtn(X + CW - P(130), g_fy - P(40), P(130), P(28), L"Reset all keys", H_KB_RESETALL, 0, 0);
        y = g_fy;
        int cols = 1, rows = N_KACT, colw = cols == 2 ? (CW - P(8)) / 2 : CW, rh = P(44);
        for (int a = 0; a < N_KACT; a++) {
            int col = a / rows, row = a % rows, x0 = X + col * (colw + P(8)), y0 = y + row * rh, bh = rh - P(6);
            int cap = g_capture == a;
            cv_rect(&cv, (float)x0, (float)y0, (float)colw, (float)bh, cap ? ARGB(255, 58, 58, 34) : C_ROW);
            if (cap) cv_rect(&cv, (float)x0, (float)y0, (float)P(4), (float)bh, C_ACC);
            int lw = colw * 34 / 100, bw = P(46), kx = x0 + lw, kw = colw - lw - 3 * (bw + P(4)) - P(10);
            SIZE ls = cv_text_size(&cv, f_body, KACT[a].name);
            cv_text(&cv, f_lab, fit(f_lab, UP(KACT[a].name), lw - P(18)), x0 + P(18), y0 + (bh - cv_text_size(&cv, f_lab, L"A").cy) / 2, C_TEXT, 0);
            const wchar_t *kt = cap ? (g_capture_add ? L"Press a key / button to add (Esc cancels)" : L"Press a key / button (Esc cancels)") : (g_kb[a][0] && wcscmp(g_kb[a], L"none") ? g_kb[a] : L"\x2014");
            cv_text(&cv, f_body, fit(f_body, kt, kw), kx, y0 + (bh - ls.cy) / 2, cap ? C_TEXT : C_MUTED, 0);
            int bx = x0 + colw - 3 * (bw + P(4)) - P(2), by = y0 + P(5), bb = bh - P(10);
            minibtn(bx, by, bw, bb, L"Set", H_KB_SET, a, cap && !g_capture_add);
            minibtn(bx + bw + P(4), by, bw, bb, L"Add", H_KB_ADD, a, cap && g_capture_add);
            minibtn(bx + 2 * (bw + P(4)), by, bw, bb, L"\x21BA", H_KB_RESET, a, 0);
        }
        yend = y + rows * rh + P(4);
    } else if (g_page == PG_MAPS) {
        yend = paint_maps(X, Y, CW);
    } else if (g_page == PG_INSTALL) {
        int y = header(X, Y, g_installed ? L"INSTALLED" : L"SETUP", g_installed ? L"REBUILD" : L"INSTALL", L"Build the PC version from your Warzone Mobile .apks.");
        int dh = P(64);
        cv_rect(&cv, (float)X, (float)y, (float)CW, (float)dh, C_ROW); cv_rect(&cv, (float)X, (float)y, (float)P(6), (float)dh, g_apks[0] ? C_ACC : ARGB(255, 85, 85, 85));
        tx(f_l1, g_apks[0] ? L"SELECTED FILE" : L"DROP YOUR .APKS FILE HERE", X + P(26), y + P(10), C_TEXT, 0);
        { wchar_t shown[MAX_PATH + 8]; const wchar_t *p = g_apks[0] ? g_apks : L"\x2026or choose it with Browse";
          size_t L = wcslen(p); swprintf(shown, MAX_PATH + 8, L > 80 ? L"\x2026%ls" : L"%ls", L > 80 ? p + L - 78 : p);
          tx(f_small, shown, X + P(26), y + P(38), C_MUTED, 0); }
        bar(X + CW - P(150), y + P(12), P(136), P(40), L"Browse\x2026", H_BROWSE, 0, 0, !g_building);
        y += dh + P(10);
        if (g_installed) { int w2 = (CW - P(10)) / 2;
            bar(X, y, w2, P(50), L"Rebuild", H_INSTALL, 0, 1, !g_building && g_apks[0]);
            bar(X + w2 + P(10), y, CW - w2 - P(10), P(50), g_content == 2 ? L"Update game content" : L"Download game content", H_CONTENT, 0, g_content != 2, !g_building); }
        else bar(X, y, CW, P(50), L"Install", H_INSTALL, 0, 1, !g_building && g_apks[0]);
        y += P(62);
        { wchar_t t[220]; const wchar_t *hv = g_have_ver[0] ? g_have_ver : L"unknown";
          switch (g_upd) {
          case 1: swprintf(t, 220, L"Version %ls \x00B7 checking the release server\x2026", hv); break;
          case 2: swprintf(t, 220, L"Version %ls \x00B7 %ls is available on the release server", hv, g_upd_ver); break;
          case 3: swprintf(t, 220, L"Version %ls \x00B7 up to date (click to check again)", hv); break;
          case 4: swprintf(t, 220, L"Version %ls \x00B7 release server not reachable (click to try again)", hv); break;
          case 5: swprintf(t, 220, L"Version %ls \x00B7 no release published on the server yet (click to check again)", hv); break;
          case 6: swprintf(t, 220, L"Version %ls \x00B7 beta channel: enter your beta key and sign in (\x2026 menu)", hv); break;
          case 7: swprintf(t, 220, L"Version %ls \x00B7 this Discord account is not a Beta Tester (\x2026 menu: back to Stable)", hv); break;
          default: swprintf(t, 220, L"Version %ls", hv); }
          if (g_upd == 2) { tx(f_body, t, X, y + P(12), C_WARN, 0); bar(X + CW - P(200), y, P(200), P(44), L"Update", H_UPDATE, 0, 1, !g_building); y += P(56); }
          else { tx(f_small, t, X, y, C_MUTED, 0); hot(X, y, CW, P(22), H_UPDCHECK, 0); y += P(30); } }
        { int g = P(8), bw = (CW - 3 * g) / 4, bh = P(34);
          minibtn(X, y, bw, bh, L"Game folder", H_FOLDER, 0, 0); minibtn(X + bw + g, y, bw, bh, L"Last log", H_OPENLOG, 0, 0);
          minibtn(X + 2 * (bw + g), y, bw, bh, L"Settings file", H_OPENINI, 0, 0);
          minibtn(X + 3 * (bw + g), y, CW - 3 * (bw + g), bh, g_bgpath[0] ? L"Background: yours" : L"Background picture", H_BG, 0, 0); y += bh + P(10); }
        int lh = YB - P(52) - y;
        if (lh > P(40)) {
            cv_rect(&cv, (float)X, (float)y, (float)CW, (float)lh, ARGB(255, 12, 12, 12));
            hot(X, y, CW, lh, H_LOG, 0);
            EnterCriticalSection(&g_logcs);
            int lines = (lh - P(16)) / P(17), first = g_nlog - lines - g_logscroll; if (first < 0) first = 0;
            for (int i = 0; i < lines && first + i < g_nlog; i++) {
                const wchar_t *t = g_log[first + i];
                uint32_t col = (t[0] == 0x25B8) ? C_ACC : (t[0] == 0x2714) ? C_OK : (t[0] == 0x2716 || wcsstr(t, L"error") || wcsstr(t, L"FAILED")) ? ARGB(255, 255, 110, 96) : ARGB(255, 206, 198, 188);
                cv_text(&cv, f_mono, t, X + P(12), y + P(8) + i * P(17), col, 0);
            }
            if (!g_nlog) cv_text(&cv, f_mono, L"Build output appears here.", X + P(12), y + P(8), C_DIM, 0);
            LeaveCriticalSection(&g_logcs);
        }
        progress(X, YB - P(36), CW, stepline);
    }
    if (scrolling) {
        g_scontent = yend - Y + P(28);
        if (snap) { memcpy(cv.px, snap, (size_t)W * clipT * 4); memcpy(cv.px + (size_t)W * clipB, snap + (size_t)W * clipB, (size_t)W * (H - clipB) * 4); free(snap); }
        g_clip_first = nh0; g_clip_t = clipT; g_clip_b = clipB;
        if (g_scontent > g_sview) {
            float f = (float)g_sview / g_scontent, pos = (float)g_sscroll[g_page] / (g_scontent - g_sview);
            int vt = PY + P(10), vh = PH - P(20), th = (int)(vh * f);
            cv_rect(&cv, (float)(PX + PW - P(10)), vt + (vh - th) * pos, (float)P(4), (float)th, C_ACC);
        }
        if (g_pad) { int fi = focus_index();
            if (fi >= nh0) { RECT r = focus_rect(fi); int s0 = g_sscroll[g_page], *s = &g_sscroll[g_page];
                if (r.top < clipT + P(12)) *s -= clipT + P(20) - r.top; else if (r.bottom > clipB - P(12)) *s += r.bottom - (clipB - P(20));
                int mx = g_scontent - g_sview; if (*s > mx) *s = mx; if (*s < 0) *s = 0;
                if (*s != s0) InvalidateRect(g_wnd, NULL, FALSE); } }
    }
    focus_draw();
    BitBlt(hdc, 0, 0, W, H, cv.dc, 0, 0, SRCCOPY);
}

/* ---------------- window ---------------- */
static void open_file(const wchar_t *name) { wchar_t p[MAX_PATH]; path_join(p, g_game, name); if (file_exists(p)) ShellExecuteW(g_wnd, L"open", p, NULL, NULL, SW_SHOWNORMAL); }
static void om_open(void);
static void set_page(int p) { if (g_name_edit) name_edit_end(1); g_page = (p % N_PG + N_PG) % N_PG; g_capture = -1; if (g_page >= PG_GRAPHICS && g_page < PG_INSTALL) g_last_settings = g_page;
    if (g_page == PG_MAPS) om_open(); }
/* beta key (Luka 2026-12-16: "nobody that is not given a key should have the beta"): staff give each tester a personal
 * key (WZMK-XXXX-XXXX-XXXX, /beta key in Discord). Asked in a small dialog (in-memory template, no .rc change), saved
 * next to the token; beta_client.py login sends it and deletes it again if the server refuses it for good. */
static wchar_t g_key_buf[40];
static int beta_file(wchar_t *p, const wchar_t *name) {
    DWORD k = GetEnvironmentVariableW(L"APPDATA", p, MAX_PATH); if (!k || k >= MAX_PATH - 40) return 0;
    wcscat(p, L"\\WZM Recomp"); CreateDirectoryW(p, NULL); wcscat(p, L"\\"); wcscat(p, name); return 1;
}
static int key_norm(const wchar_t *in, wchar_t *out) {   /* 12 letters / digits, the WZMK- prefix optional -> WZMK-XXXX-XXXX-XXXX */
    wchar_t c[40]; int n = 0;
    for (const wchar_t *s = in; *s && n < 39; s++) if (*s < 128 && iswalnum(*s)) c[n++] = (wchar_t)towupper(*s);
    c[n] = 0; const wchar_t *k = c;
    if (n == 16 && !wcsncmp(c, L"WZMK", 4)) { k += 4; n = 12; }
    if (n != 12) return 0;
    swprintf(out, 20, L"WZMK-%.4ls-%.4ls-%.4ls", k, k + 4, k + 8); return 1;
}
static INT_PTR CALLBACK key_dlg_proc(HWND d, UINT m, WPARAM w, LPARAM l) {
    (void)l;
    if (m == WM_INITDIALOG) { SetDlgItemTextW(d, 101, g_key_buf); SendDlgItemMessageW(d, 101, EM_LIMITTEXT, 32, 0);
                              SendDlgItemMessageW(d, 101, EM_SETSEL, 0, -1); SetFocus(GetDlgItem(d, 101)); return FALSE; }
    if (m == WM_COMMAND && LOWORD(w) == IDOK) { GetDlgItemTextW(d, 101, g_key_buf, 40); EndDialog(d, 1); return TRUE; }
    if (m == WM_COMMAND && LOWORD(w) == IDCANCEL) { EndDialog(d, 0); return TRUE; }
    return FALSE;
}
static WORD *dlg_str(WORD *p, const wchar_t *s) { do *p++ = *s; while (*s++); return p; }
static WORD *dlg_item(WORD *p, DWORD style, short x, short y, short cx, short cy, WORD id, WORD cls, const wchar_t *text) {
    p = (WORD *)(((ULONG_PTR)p + 3) & ~(ULONG_PTR)3);   /* items start DWORD-aligned */
    DLGITEMTEMPLATE *it = (DLGITEMTEMPLATE *)p;
    it->style = style | WS_CHILD | WS_VISIBLE; it->dwExtendedStyle = 0; it->x = x; it->y = y; it->cx = cx; it->cy = cy; it->id = id;
    p = (WORD *)(it + 1); *p++ = 0xFFFF; *p++ = cls;   /* 0x80 button, 0x81 edit, 0x82 static */
    p = dlg_str(p, text); *p++ = 0; return p;          /* no creation data */
}
static int ask_beta_key(void) {   /* 1: a well-formed key was typed and saved */
    wchar_t kp[MAX_PATH], k[20];
    g_key_buf[0] = 0;
    if (beta_file(kp, L"beta_key.txt")) { FILE *f = _wfopen(kp, L"rb"); char b[64] = "";
        if (f) { if (fgets(b, sizeof b, f)) { b[strcspn(b, "\r\n")] = 0; MultiByteToWideChar(CP_UTF8, 0, b, -1, g_key_buf, 40); } fclose(f); } }
    for (;;) {
        DWORD buf[600]; memset(buf, 0, sizeof buf);
        DLGTEMPLATE *t = (DLGTEMPLATE *)buf;
        t->style = DS_MODALFRAME | DS_CENTER | DS_SETFONT | WS_POPUP | WS_CAPTION | WS_SYSMENU; t->cdit = 4; t->cx = 268; t->cy = 96;
        WORD *p = (WORD *)(t + 1); *p++ = 0; *p++ = 0;   /* no menu, default class */
        p = dlg_str(p, L"WZM Recomp beta key"); *p++ = 9; p = dlg_str(p, L"Segoe UI");
        p = dlg_item(p, SS_LEFT, 8, 8, 252, 36, 0xFFFF, 0x82, L"Type the personal beta key the WZM Recomp staff gave you (WZMK-XXXX-XXXX-XXXX). "
                     L"Then sign in with Discord as the account that received it; it also needs the Beta Tester role.");
        p = dlg_item(p, ES_AUTOHSCROLL | ES_UPPERCASE | WS_BORDER | WS_TABSTOP, 8, 50, 252, 14, 101, 0x81, L"");
        p = dlg_item(p, BS_DEFPUSHBUTTON | WS_TABSTOP, 148, 74, 54, 15, IDOK, 0x80, L"Sign in");
        p = dlg_item(p, BS_PUSHBUTTON | WS_TABSTOP, 206, 74, 54, 15, IDCANCEL, 0x80, L"Cancel");
        if (DialogBoxIndirectParamW(GetModuleHandleW(NULL), t, g_wnd, key_dlg_proc, 0) != 1) return 0;
        if (key_norm(g_key_buf, k)) break;
        MessageBoxW(g_wnd, L"That is not a beta key. It looks like WZMK-XXXX-XXXX-XXXX (letters and digits).", L"WZM Recomp beta key", MB_OK | MB_ICONWARNING);
    }
    FILE *f = beta_file(kp, L"beta_key.txt") ? _wfopen(kp, L"wb") : NULL;
    if (!f) { log_line(L"\x2716 Could not save the beta key."); return 0; }
    fprintf(f, "%ls\n", k); fclose(f); return 1;
}
/* beta channel: "Beta: enter key and sign in" runs tools\beta_client.py login (it opens the browser and prints the code) */
static DWORD WINAPI beta_login_thread(LPVOID arg) {
    (void)arg; wchar_t cmd[4 * MAX_PATH], py[MAX_PATH]; path_join(py, g_root, L"_toolchain\\python\\python.exe"); int rc = -1;
    if (!file_exists(py)) log_line(L"\x2716 Beta sign-in needs the toolchain \x2014 install the game first.");
    else {
        log_line(L"\x25B8 Beta sign-in with Discord \x2014 your browser opens: sign in with Discord and confirm the code below.");
        swprintf(cmd, 4 * MAX_PATH, L"\"%ls\" -u \"%ls\\tools\\beta_client.py\" login --platform windows", py, g_root);
        rc = run_streamed(cmd, g_root);
        log_line(rc == 0 ? L"\x2714 Signed in to the beta channel \x2014 checking for beta builds."
               : rc == 3 ? L"\x2716 This Discord account is not a Beta Tester. The update channel is back on Stable."
               : rc == 6 ? L"\x2716 The beta key was not accepted (see the message above). Try again from the \x2026 menu: Beta: enter key and sign in."
                         : L"\x2716 Beta sign-in did not finish \x2014 see the messages above. Try again from the \x2026 menu.");
    }
    PostMessageW(g_wnd, WM_APP_BETA, (WPARAM)rc, 0);
    return 0;
}
static void start_beta_login(void) {
    if (g_building || g_beta_login) return;
    if (!ask_beta_key()) { log_line(L"\x25B8 Beta sign-in cancelled: no beta key entered."); InvalidateRect(g_wnd, NULL, FALSE); return; }
    if (InterlockedExchange(&g_beta_login, 1)) return;
    g_beta_code[0] = 0; set_page(PG_INSTALL);
    CreateThread(NULL, 0, beta_login_thread, NULL, 0, NULL);
}
static void set_channel(int beta) {
    if (g_building || g_beta_login) return;
    g_beta = beta; save_settings(); InterlockedExchange(&g_upd, 0);
    if (!g_beta_unlocked) { g_beta_unlocked = 1; ini_seti(L"launcher", L"beta_unlocked", 1); }   /* back on Stable the entries stay */
    log_line(beta ? L"\x25B8 Update channel: Beta (personal beta key + Discord Beta Tester role)" : L"\x25B8 Update channel: Stable");
    char tk[8];
    if (beta && !beta_token(tk, sizeof tk)) start_beta_login(); else start_update_check();
    InvalidateRect(g_wnd, NULL, FALSE);
}
/* [cpucheck] (#0084, 2026-12-16) The game needs AVX2, FMA and BMI2 (runtime/main.c stops without them). Say so before the
 * build and the ~16 GB download, not after. WZM_TEST_OLD_CPU=1 shows the message on any PC. */
static int cpu_ok(void) {
    __builtin_cpu_init();
    if (_wgetenv(L"WZM_TEST_OLD_CPU")) return 0;
    return __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma") && __builtin_cpu_supports("bmi2");
}
static void start_install(void) {
    if (!file_exists(g_apks)) { set_page(PG_INSTALL); return; }
    if (!cpu_ok()) {
        set_page(PG_INSTALL);
        log_line(L"\x2716 This PC's processor is too old for the game: it needs AVX2, FMA and BMI2 (Intel Core 4th generation / AMD Ryzen or newer). Nothing was installed.");
        MessageBoxW(g_wnd, L"This PC's processor is too old for the game.\n\nIt needs AVX2, FMA and BMI2: an Intel Core processor of the 4th generation (Haswell, 2013) or newer, or an AMD Ryzen. "
                    L"No setting or driver can change this, so the install was not started.", L"WZM Launcher", MB_OK | MB_ICONERROR);
        return;
    }
    save_settings(); InterlockedExchange(&g_building, 1); InterlockedExchange(&g_step, 1);
    SetTimer(g_wnd, 1, 40, NULL);
    CreateThread(NULL, 0, install_thread, NULL, 0, NULL);
}
/* after an update: rebuild the game from the .apks (also after a restart when the update replaced the launcher) */
static void rebuild_after_update(void) {
    wchar_t mk[MAX_PATH]; path_join(mk, g_game, L"update_rebuild.txt"); DeleteFileW(mk);
    check_installed(); set_page(PG_INSTALL);
    if (!g_installed) { log_line(L"\x25B8 Updated. Drop your .apks here and press Install."); return; }
    if (file_exists(g_apks)) { log_line(L"\x25B8 Rebuilding the game with the update"); start_install(); }
    else log_line(L"\x26A0 Updated, but the .apks used for the last build is gone: choose it with Browse and press Rebuild.");
}
#define WM_APP_NAMEDONE (WM_APP + 9)
static void name_edit_end(int keep) {
    if (!g_name_edit) return;
    if (keep) {
        wchar_t b[64] = L"", o[32]; int n = 0; GetWindowTextW(g_name_edit, b, 64);
        for (wchar_t *q = b; *q && n < 24; q++) if (*q >= 0x20 && *q < 0x7f && *q != L'^' && *q != L'"' && *q != L'\\') o[n++] = *q;
        while (n && o[n - 1] == L' ') n--;
        o[n] = 0; { wchar_t *f = o; while (*f == L' ') f++; wcscpy(g_pname, f); }
        WritePrivateProfileStringW(L"game", L"player_name", g_pname[0] ? g_pname : NULL, g_ini);
    }
    HWND e = g_name_edit; g_name_edit = NULL; DestroyWindow(e); SetFocus(g_wnd); InvalidateRect(g_wnd, NULL, FALSE);
}
static LRESULT CALLBACK name_edit_proc(HWND e, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_KEYDOWN && (w == VK_RETURN || w == VK_ESCAPE || w == VK_TAB)) { PostMessageW(g_wnd, WM_APP_NAMEDONE, w != VK_ESCAPE, 0); return 0; }
    if (m == WM_CHAR) { if (w == L'\r' || w == 27 || w == L'\t') return 0; if (w >= 0x20 && (w >= 0x7f || w == L'^' || w == L'"' || w == L'\\')) { MessageBeep(MB_OK); return 0; } }
    if (m == WM_KILLFOCUS) PostMessageW(g_wnd, WM_APP_NAMEDONE, 1, 0);
    return CallWindowProcW(g_name_edit_prev, e, m, w, l);
}
static void name_edit_begin(const RECT *row) {
    if (g_name_edit) return;
    int w = row->right - row->left, vw = w >= P(520) ? P(210) : P(170), bh = P(32);
    int vx = row->left + w - P(16) - vw, by = row->top + (ROW_H - bh) / 2;
    g_name_edit = CreateWindowExW(0, L"EDIT", g_pname, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_CENTER,
                                  vx + P(10), by + (bh - P(22)) / 2, vw - P(20), P(22), g_wnd, (HMENU)(INT_PTR)900, GetModuleHandleW(NULL), NULL);
    if (!g_name_edit) return;
    SendMessageW(g_name_edit, WM_SETFONT, (WPARAM)f_body, TRUE);
    SendMessageW(g_name_edit, EM_LIMITTEXT, 24, 0);
    SendMessageW(g_name_edit, EM_SETSEL, 0, -1);
    g_name_edit_prev = (WNDPROC)SetWindowLongPtrW(g_name_edit, GWLP_WNDPROC, (LONG_PTR)name_edit_proc);
    SetFocus(g_name_edit);
}
/* "Faster loading": add the port's folder as a Windows Defender exclusion. Windows scans every content file the first
 * time the game opens it (tens of ms each, thousands of files at boot); excluded, the boot and the builds are faster.
 * Needs administrator rights (Windows asks), done with PowerShell's Add-MpPreference. */
static void defender_exclude(void) {
    wchar_t msg[MAX_PATH + 400];
    swprintf(msg, sizeof msg / sizeof *msg, L"Windows Defender checks every game file the first time it is opened, which makes the game load slowly.\n\n"
             L"This adds the folder\n%ls\nas a Defender exclusion, so those checks are skipped for it. Windows will ask for administrator rights.\n\n"
             L"Only do this if you trust the files in this folder. Continue?", g_root);
    if (MessageBoxW(g_wnd, msg, L"Faster loading", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    wchar_t q[2 * MAX_PATH]; int k = 0;   /* PowerShell single quotes: ' becomes '' */
    for (const wchar_t *c = g_root; *c && k < 2 * MAX_PATH - 2; c++) { if (*c == L'\'') q[k++] = L'\''; q[k++] = *c; }
    q[k] = 0;
    wchar_t args[3 * MAX_PATH];
    swprintf(args, sizeof args / sizeof *args, L"-NoProfile -WindowStyle Hidden -Command \"Add-MpPreference -ExclusionPath '%ls'\"", q);
    SHELLEXECUTEINFOW se; ZeroMemory(&se, sizeof se); se.cbSize = sizeof se; se.fMask = SEE_MASK_NOCLOSEPROCESS; se.hwnd = g_wnd;
    se.lpVerb = L"runas"; se.lpFile = L"powershell.exe"; se.lpParameters = args; se.nShow = SW_HIDE;
    if (!ShellExecuteExW(&se)) { MessageBoxW(g_wnd, L"The exclusion was not added (administrator rights were refused).", L"Faster loading", MB_OK | MB_ICONINFORMATION); return; }
    DWORD rc = 1; if (se.hProcess) { WaitForSingleObject(se.hProcess, 30000); GetExitCodeProcess(se.hProcess, &rc); CloseHandle(se.hProcess); }
    MessageBoxW(g_wnd, rc == 0 ? L"Done: the game folder is now excluded from Windows Defender. The next start loads faster."
                               : L"Windows Defender did not accept the exclusion (another antivirus may be in charge, or Defender settings are managed).",
                L"Faster loading", MB_OK | (rc == 0 ? MB_ICONINFORMATION : MB_ICONWARNING));
}

/* (2026-12-10) see-through window: the Windows 11 system backdrop (DWMWA_SYSTEMBACKDROP_TYPE: 3 acrylic, 2 Mica) shows
 * through the transparent parts of the canvas (the frame is extended over the whole window). Windows 10 and older
 * Windows 11 builds keep the picture backdrop. [launcher] backdrop = acrylic | mica | picture. */
static DWORD win_build(void) {
    typedef LONG (WINAPI *RGV)(OSVERSIONINFOW *); static DWORD b; if (b) return b;
    HMODULE n = GetModuleHandleW(L"ntdll.dll"); RGV f = n ? (RGV)GetProcAddress(n, "RtlGetVersion") : NULL;
    OSVERSIONINFOW v; ZeroMemory(&v, sizeof v); v.dwOSVersionInfoSize = sizeof v; if (f && !f(&v)) b = v.dwBuildNumber; return b;
}
static void apply_backdrop(void) {
    g_glass = S.backdrop < 2 && win_build() >= 22621;
    int type = !g_glass ? 1 : S.backdrop == 0 ? 3 : 2;
    DwmSetWindowAttribute(g_wnd, 38 /* DWMWA_SYSTEMBACKDROP_TYPE */, &type, sizeof type);
    MARGINS mg; mg.cxLeftWidth = mg.cxRightWidth = mg.cyTopHeight = mg.cyBottomHeight = g_glass ? -1 : 0;
    DwmExtendFrameIntoClientArea(g_wnd, &mg);
    g_bw = 0; InvalidateRect(g_wnd, NULL, FALSE);
}
/* hidden beta (Luka 2026-12-16): 5 clicks on the build number within 3 s show the beta entries of the "..." menu,
 * remembered in [launcher] beta_unlocked. Before that nothing in the launcher mentions the beta. */
static void build_number_click(void) {
    static DWORD t0; static int n; DWORD now = GetTickCount();
    if (BETA_SHOWN) return;
    if (!n || now - t0 > 3000) { n = 0; t0 = now; }
    if (++n < 5) return;
    n = 0; g_beta_unlocked = 1; CreateDirectoryW(g_game, NULL); ini_seti(L"launcher", L"beta_unlocked", 1);
    log_line(L"\x25B8 Beta options unlocked: \x2026 menu \x2192 Update channel: join the Beta (needs your personal beta key).");
    g_menu = 1; g_fkind = 0; InvalidateRect(g_wnd, NULL, FALSE);   /* open the menu so the new entry is seen */
}
static void click(int i) {
    Hot *h = &hots[i];
    if (h->kind != H_MENU && h->kind != H_MITEM) g_menu = 0;
    switch (h->kind) {
    case H_MCLOSE: break;
    case H_MENU: g_menu = !g_menu; g_fkind = g_menu ? 0 : H_MENU; g_farg = 0; break;
    case H_MITEM: {
        int it = h->arg; g_menu = 0; g_fkind = H_MENU; g_farg = 0;
        int j = -1;   /* the menu entries do what the matching buttons do */
        switch (it) {
        case MI_UPDATE: nhots = 0; hot(0, 0, 1, 1, H_UPDATE, 0); j = 0; break;
        case MI_CHECK: if (!g_building) start_update_check(); break;
        case MI_CHANNEL: set_channel(!g_beta); break;
        case MI_BETA: start_beta_login(); break;
        case MI_CONTENT: nhots = 0; hot(0, 0, 1, 1, H_CONTENT, 0); j = 0; break;
        case MI_REPAIR: nhots = 0; hot(0, 0, 1, 1, H_REPAIR, 0); j = 0; break;
        case MI_FOLDER: nhots = 0; hot(0, 0, 1, 1, H_FOLDER, 0); j = 0; break;
        case MI_LOG: open_file(L"wzm_log.txt"); break;
        case MI_INI: save_settings(); open_file(L"wzm_settings.ini"); break;
        case MI_BG: nhots = 0; hot(0, 0, 1, 1, H_BG, 0); j = 0; break;
        case MI_DEFENDER: defender_exclude(); break;
        case MI_INSTALL: set_page(PG_INSTALL); g_fkind = 0; break;
        case MI_SETTINGS: set_page(g_last_settings); g_fkind = 0; break;
        }
        if (j >= 0) { click(j); return; }
        break; }
    case H_MAX: ShowWindow(g_wnd, IsZoomed(g_wnd) ? SW_RESTORE : SW_MAXIMIZE); break;
    case H_NAV: set_page(h->arg - 100); if (g_pad && h->arg - 100 != PG_PLAY && h->r.top > P(70)) g_fkind = 0; break;
    case H_SETTINGS: set_page(TOPLEVEL(g_page) ? g_last_settings : PG_PLAY); g_fkind = 0; break;
    case H_CLOSE: PostMessageW(g_wnd, WM_CLOSE, 0, 0); break;
    case H_MIN: ShowWindow(g_wnd, SW_MINIMIZE); break;
    case H_PLAY: play(); break;
    case H_FOLDER: ShellExecuteW(g_wnd, L"open", g_game, NULL, NULL, SW_SHOWNORMAL); break;
    case H_OPENLOG: open_file(L"wzm_log.txt"); break;
    case H_OPENINI: save_settings(); open_file(L"wzm_settings.ini"); break;
    case H_BG: { g_bw = 0;
        wchar_t p[MAX_PATH] = L""; OPENFILENAMEW of; ZeroMemory(&of, sizeof of); of.lStructSize = sizeof of; of.hwndOwner = g_wnd;
        of.lpstrFilter = L"Pictures (*.jpg;*.jpeg;*.png;*.bmp)\0*.jpg;*.jpeg;*.png;*.bmp\0All files\0*.*\0"; of.lpstrFile = p; of.nMaxFile = MAX_PATH; of.Flags = OFN_FILEMUSTEXIST;
        of.lpstrTitle = L"Background picture (Cancel = painted background)";
        if (GetOpenFileNameW(&of)) wcscpy(g_bgpath, p); else g_bgpath[0] = 0;
        ini_set(L"launcher", L"background", g_bgpath); load_picture(); break; }
    case H_BROWSE: {
        wchar_t p[MAX_PATH] = L""; OPENFILENAMEW of; ZeroMemory(&of, sizeof of); of.lStructSize = sizeof of; of.hwndOwner = g_wnd;
        of.lpstrFilter = L"Android app bundle (*.apks;*.apk)\0*.apks;*.apk\0All files\0*.*\0"; of.lpstrFile = p; of.nMaxFile = MAX_PATH; of.Flags = OFN_FILEMUSTEXIST;
        if (GetOpenFileNameW(&of)) { wcscpy(g_apks, p); save_settings(); }
        break; }
    case H_INSTALL: start_install(); break;
    case H_UPDATE: if (!g_building && g_upd == 2) { save_settings(); InterlockedExchange(&g_building, 1); InterlockedExchange(&g_step, 6); InterlockedExchange(&g_cpct, 0);
                                                    SetTimer(g_wnd, 1, 40, NULL); set_page(PG_INSTALL); CreateThread(NULL, 0, update_thread, NULL, 0, NULL); } break;
    case H_UPDCHECK: if (!g_building) start_update_check(); break;
    case H_BETALOGIN: start_beta_login(); break;
    case H_CHANNEL: set_channel(!g_beta); break;
    case H_BUILDNO: build_number_click(); break;
    case H_CONTENT: if (!g_building) { save_settings(); InterlockedExchange(&g_building, 1); InterlockedExchange(&g_content_only, 1); InterlockedExchange(&g_step, 5); InterlockedExchange(&g_cpct, 0);
                                       SetTimer(g_wnd, 1, 40, NULL); set_page(PG_INSTALL); CreateThread(NULL, 0, content_thread, NULL, 0, NULL); } break;
    case H_REPAIR: if (!g_building && MessageBoxW(g_wnd,   /* [repair] */
            L"Repair game content?\n\nThis downloads and checks the game content like \x201CUpdate game content\x201D, then resets the game's own content list "
            L"(the old files are kept in an old_tables folder, nothing is deleted).\n\nUse it when the game closes at start with DEV ERROR 6036. "
            L"Afterwards stay online and let the next start run: the game rebuilds its list, which can take several minutes and download a few GB.",
            L"WZM Launcher", MB_OKCANCEL | MB_ICONQUESTION) == IDOK) {
            save_settings(); InterlockedExchange(&g_repair, 1); InterlockedExchange(&g_building, 1); InterlockedExchange(&g_content_only, 1); InterlockedExchange(&g_step, 5); InterlockedExchange(&g_cpct, 0);
            SetTimer(g_wnd, 1, 40, NULL); set_page(PG_INSTALL); CreateThread(NULL, 0, content_thread, NULL, 0, NULL); } break;
    case H_KB_SET: case H_KB_ADD: g_capture = h->arg; g_capture_add = h->kind == H_KB_ADD; break;
    case H_KB_RESET: if (h->arg >= 0 && h->arg < N_KACT) { wcscpy(g_kb[h->arg], KACT[h->arg].def); kb_save(h->arg); } g_capture = -1; break;
    case H_KB_RESETALL: for (int a = 0; a < N_KACT; a++) { wcscpy(g_kb[a], KACT[a].def); kb_save(a); } g_capture = -1; break;
    case H_PREV: case H_NEXT: if (h->arg == ST_PNAME) { name_edit_begin(&h->r); break; } { int *v = st_ptr(h->arg), n = st_count(h->arg); *v = (*v + (h->kind == H_NEXT ? 1 : n - 1)) % n; save_settings(); if (h->arg == ST_BACKDROP) apply_backdrop(); break; }
    case H_TOGGLE: { int *v = st_ptr(h->arg); *v = !*v; save_settings(); break; }
    case H_OM_INSTALL: om_install(h->arg); break;
    case H_OM_REMOVE: om_remove(h->arg); break;
    case H_OM_STOP: InterlockedExchange(&g_om_stop, 1); break;
    case H_OM_RELOAD: InterlockedExchange(&g_om_state, 0); om_open(); break;
    }
    InvalidateRect(g_wnd, NULL, FALSE);
}
/* [theme] test: WZM_LAUNCHER_SHOTS=<folder> paints every page into <folder>\page_<n>.bmp and quits (no clicks needed) */
static void save_bmp(const wchar_t *path) {
    FILE *f = _wfopen(path, L"wb"); if (!f) return;
    BITMAPFILEHEADER fh; BITMAPINFOHEADER ih; ZeroMemory(&fh, sizeof fh); ZeroMemory(&ih, sizeof ih);
    DWORD n = (DWORD)cv.w * cv.h * 4; fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof ih; fh.bfSize = fh.bfOffBits + n;
    ih.biSize = sizeof ih; ih.biWidth = cv.w; ih.biHeight = -cv.h; ih.biPlanes = 1; ih.biBitCount = 32; ih.biCompression = BI_RGB;
    fwrite(&fh, sizeof fh, 1, f); fwrite(&ih, sizeof ih, 1, f); fwrite(cv.px, 1, n, f); fclose(f);
}
static void shots(const wchar_t *dir) {
    static const int PG[] = { PG_PLAY, PG_PLAY, PG_GRAPHICS, PG_GAME, PG_CONTROLS, PG_ADVANCED, PG_INSTALL, PG_MAPS, PG_PLAY };
    CreateDirectoryW(dir, NULL); HDC dc = GetDC(g_wnd);
    for (int i = 0; i < (int)(sizeof PG / sizeof PG[0]); i++) {
        set_page(PG[i]); g_menu = i == 1; g_pad = i == 8; g_fkind = 0;
        if (PG[i] == PG_MAPS) for (int t = 0; t < 60 && g_om_state == 1; t++) Sleep(100);
        paint(dc); if (g_menu) paint(dc);   /* the flyout needs the anchor of the first paint */
        wchar_t p[MAX_PATH]; swprintf(p, MAX_PATH, L"%ls\\page_%d.bmp", dir, i); save_bmp(p);
    }
    ReleaseDC(g_wnd, dc);
}
static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (g_capture >= 0) {   /* Controls tab: the next key / mouse button / wheel step is the new binding */
        const wchar_t *mb = NULL; wchar_t kn[16];
        switch (m) {
        case WM_KEYDOWN: case WM_SYSKEYDOWN:
            if (w == VK_ESCAPE) { g_capture = -1; InvalidateRect(h, NULL, FALSE); return 0; }
            if (kb_name((UINT)w, kn)) { kb_assign(kn); InvalidateRect(h, NULL, FALSE); }
            return 0;
        case WM_KEYUP: case WM_SYSKEYUP: case WM_CHAR: case WM_SYSCHAR: return 0;
        case WM_LBUTTONDOWN: mb = L"Mouse1"; break; case WM_RBUTTONDOWN: mb = L"Mouse2"; break; case WM_MBUTTONDOWN: mb = L"Mouse3"; break;
        case WM_XBUTTONDOWN: mb = GET_XBUTTON_WPARAM(w) == XBUTTON1 ? L"Mouse4" : L"Mouse5"; break;
        case WM_MOUSEWHEEL: mb = GET_WHEEL_DELTA_WPARAM(w) > 0 ? L"WheelUp" : L"WheelDown"; break;
        case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP: case WM_XBUTTONUP: return 0;
        }
        if (mb) { kb_assign(mb); g_down = -1; InvalidateRect(h, NULL, FALSE); return m == WM_XBUTTONDOWN ? TRUE : 0; }
    }
    switch (m) {
    case WM_NCCALCSIZE: if (w) {                                  /* client area = whole window (custom title bar) */
        if (IsZoomed(h)) { NCCALCSIZE_PARAMS *np = (NCCALCSIZE_PARAMS *)l; int f = GetSystemMetrics(SM_CXSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                           np->rgrc[0].left += f; np->rgrc[0].top += f; np->rgrc[0].right -= f; np->rgrc[0].bottom -= f; }
        return 0; } break;
    case WM_NCHITTEST: {
        POINT p = { GET_X_LPARAM(l), GET_Y_LPARAM(l) }; ScreenToClient(h, &p);
        RECT r; GetClientRect(h, &r); int e = P(6);
        if (!IsZoomed(h)) { if (p.x >= r.right - e && p.y >= r.bottom - e) return HTBOTTOMRIGHT; if (p.x >= r.right - e) return HTRIGHT; if (p.y >= r.bottom - e) return HTBOTTOM; if (p.x < e) return HTLEFT; if (p.y < e / 2) return HTTOP; }
        int i = hot_at(p.x, p.y);
        if ((i < 0 || hots[i].kind == H_MCLOSE) && !g_menu && p.y < P(76)) return HTCAPTION;   /* drag by the caption / tab row */
        if (i >= 0 && hots[i].kind == H_MAX) return HTMAXBUTTON;   /* Windows 11 snap layouts */
        return HTCLIENT; }
    case WM_GETMINMAXINFO: { MINMAXINFO *mm = (MINMAXINFO *)l; mm->ptMinTrackSize.x = (int)(980 * K_WIN); mm->ptMinTrackSize.y = (int)(640 * K_WIN); return 0; }
    case WM_SIZE: if (g_name_edit) name_edit_end(1); if (w == SIZE_MAXIMIZED || w == SIZE_RESTORED) { RECT rr; GetClientRect(h, &rr); if (rr.right != g_bw || rr.bottom != g_bh) g_menu = 0; } InvalidateRect(h, NULL, FALSE); return 0;
    case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); paint(dc); EndPaint(h, &ps); return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_TIMER: if (w == 2) { pad_poll(); return 0; }
        if (w == 3) { if (g_om_busy < 0) KillTimer(h, 3); InvalidateRect(h, NULL, FALSE); return 0; } if (g_building) InvalidateRect(h, NULL, FALSE); else KillTimer(h, 1); return 0;
    case WM_MOUSEMOVE: {
        { static LPARAM last = -1; if (l != last) { if (last != -1 && g_pad) { g_pad = 0; InvalidateRect(h, NULL, FALSE); } last = l; } }
        int i = hot_at(GET_X_LPARAM(l), GET_Y_LPARAM(l));
        if (i != g_hot) { g_hot = i; InvalidateRect(h, NULL, FALSE); }
        TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 }; TrackMouseEvent(&t);
        SetCursor(LoadCursor(NULL, i >= 0 && hots[i].kind != H_LOG && hots[i].kind != H_NOTES && hots[i].kind != H_BUILDNO ? IDC_HAND : IDC_ARROW)); return 0; }
    case WM_MOUSELEAVE: g_hot = -1; InvalidateRect(h, NULL, FALSE); return 0;
    case WM_SETCURSOR: if (LOWORD(l) == HTCLIENT) return TRUE; break;
    case WM_LBUTTONDOWN: g_down = hot_at(GET_X_LPARAM(l), GET_Y_LPARAM(l)); SetCapture(h); InvalidateRect(h, NULL, FALSE); return 0;
    case WM_LBUTTONUP: { int i = hot_at(GET_X_LPARAM(l), GET_Y_LPARAM(l)); ReleaseCapture(); int d = g_down; g_down = -1; if (i >= 0 && i == d) click(i); else InvalidateRect(h, NULL, FALSE); return 0; }
    case WM_KEYDOWN:
        if (w == VK_TAB) g_menu = 0, tab_step((GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1);
        else if (w == VK_ESCAPE) { if (g_menu) { g_menu = 0; g_fkind = H_MENU; g_farg = 0; } else go_home(); }
        else if (w == VK_UP || w == VK_DOWN || w == VK_LEFT || w == VK_RIGHT) {
            int fi = g_pad ? focus_index() : -1; g_pad = 1;
            if (fi >= 0 && (w == VK_LEFT || w == VK_RIGHT) && hots[fi].kind == H_PREV) { int j = w == VK_LEFT ? fi : hot_find(H_NEXT, hots[fi].arg); if (j >= 0) click(j); }
            else if (fi >= 0) focus_move(w == VK_LEFT ? -1 : w == VK_RIGHT ? 1 : 0, w == VK_UP ? -1 : w == VK_DOWN ? 1 : 0); }
        else if (w == VK_RETURN || w == VK_SPACE) { if (g_pad && focus_index() >= 0) focus_activate(); else if (w == VK_RETURN && g_installed && !g_building) play(); }
        else if (w == VK_PRIOR || w == VK_NEXT) scroll_by(w == VK_NEXT ? 3 : -3);
        else break;
        InvalidateRect(h, NULL, FALSE); return 0;
    case WM_MOUSEWHEEL: if (g_name_edit) name_edit_end(1);
        if (g_page == PG_PLAY && !g_menu) { g_notes_scroll -= GET_WHEEL_DELTA_WPARAM(w) / 120 * P(60); int mx = g_notes_h - g_notes_view; if (g_notes_scroll > mx) g_notes_scroll = mx; if (g_notes_scroll < 0) g_notes_scroll = 0; InvalidateRect(h, NULL, FALSE); return 0; }
        if (g_page != PG_INSTALL) { scroll_by(-GET_WHEEL_DELTA_WPARAM(w) / 120); return 0; }
        if (g_page == PG_INSTALL) { g_logscroll += GET_WHEEL_DELTA_WPARAM(w) > 0 ? 3 : -3; if (g_logscroll < 0) g_logscroll = 0; if (g_logscroll > g_nlog) g_logscroll = g_nlog; InvalidateRect(h, NULL, FALSE); } return 0;
    case WM_DROPFILES: { wchar_t p[MAX_PATH]; if (DragQueryFileW((HDROP)w, 0, p, MAX_PATH)) { wcscpy(g_apks, p); save_settings(); set_page(PG_INSTALL); } DragFinish((HDROP)w); InvalidateRect(h, NULL, FALSE); return 0; }
    case WM_APP_UPDCHECK: InvalidateRect(h, NULL, FALSE); return 0;
    case WM_APP_BETA: InterlockedExchange(&g_beta_login, 0); g_beta_code[0] = 0;
        if ((int)w == 3) { g_beta = 0; save_settings(); }   /* not a Beta Tester: back to Stable */
        InterlockedExchange(&g_upd, 0); start_update_check(); InvalidateRect(h, NULL, FALSE); return 0;
    case WM_APP_OM: InvalidateRect(h, NULL, FALSE); return 0;
    case WM_APP_NAMEDONE: name_edit_end((int)w); return 0;
    case WM_CTLCOLOREDIT: { static HBRUSH br; if (!br) br = CreateSolidBrush(RGB(17, 17, 17));
        SetTextColor((HDC)w, RGB(255, 255, 255)); SetBkColor((HDC)w, RGB(17, 17, 17)); return (LRESULT)br; }
    case WM_APP_UPDATED: {
        InterlockedExchange(&g_building, 0); InterlockedExchange(&g_step, 0);
        int rc = (int)w;
        if (rc == 0 || rc == 10) {
            wchar_t mk[MAX_PATH]; path_join(mk, g_game, L"update_rebuild.txt");
            CreateDirectoryW(g_game, NULL); FILE *f = _wfopen(mk, L"wb"); if (f) { fputs("rebuild after update\n", f); fclose(f); }
            read_version(); load_notes(); InterlockedExchange(&g_upd, 3);
            if (rc == 10) {   /* update.py replaced the launcher: start the new one, it does the rebuild */
                wchar_t exe[MAX_PATH], cmd[MAX_PATH + 4]; path_join(exe, g_root, L"WZM Launcher.exe"); swprintf(cmd, MAX_PATH + 4, L"\"%ls\"", exe);
                STARTUPINFOW si; ZeroMemory(&si, sizeof si); si.cb = sizeof si; PROCESS_INFORMATION pi;
                if (CreateProcessW(NULL, cmd, NULL, NULL, FALSE, 0, NULL, g_root, &si, &pi)) { CloseHandle(pi.hProcess); CloseHandle(pi.hThread); save_settings(); DestroyWindow(h); return 0; }
            }
            rebuild_after_update();
        }
        InvalidateRect(h, NULL, FALSE); return 0; }
    case WM_APP_DONE: InterlockedExchange(&g_building, 0); InterlockedExchange(&g_step, 0); InterlockedExchange(&g_content_only, 0); check_installed();
        if (!g_have_s2) { theme_media(); if (g_have_s2) create_fonts(); if (!g_bgpath[0]) load_picture(); }   /* [theme] after a first install: the game's fonts and art */
        InvalidateRect(h, NULL, FALSE); return 0;
    case WM_ACTIVATE: if (LOWORD(w) == WA_INACTIVE) g_menu = 0; else if (!g_building) check_log_6036(); InvalidateRect(h, NULL, FALSE); break;
    case WM_CLOSE: save_settings();
        if (g_om_busy >= 0) { wchar_t sp[MAX_PATH]; swprintf(sp, MAX_PATH, L"%ls\\oldmap\\status.txt.stop", g_game); FILE *f = _wfopen(sp, L"wb"); if (f) fclose(f); }   /* a classic-map build stops with the launcher */
        DestroyWindow(h); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static int CALLBACK font_found(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD type, LPARAM l) { (void)lf; (void)tm; (void)type; *(int *)l = 1; return 0; }
static int font_exists(const wchar_t *face) {
    HDC dc = GetDC(NULL); LOGFONTW lf; ZeroMemory(&lf, sizeof lf); wcsncpy(lf.lfFaceName, face, LF_FACESIZE - 1); lf.lfCharSet = DEFAULT_CHARSET;
    int found = 0; EnumFontFamiliesExW(dc, &lf, font_found, (LPARAM)&found, 0); ReleaseDC(NULL, dc); return found;
}
static HFONT font(int pt10, int weight, const wchar_t *face) { return CreateFontW(-P(pt10 / 10.0f * 96 / 72), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, face); }
/* [theme] Stratum2 (the game's font, from base.apk) when present; else Bahnschrift (Windows 10/11), else Segoe UI */
static void create_fonts(void) {
    HFONT *all[] = { &f_logo, &f_logo2, &f_btn, &f_cap, &f_note, &f_noteh, &f_icon, &f_icon_s, &f_badge, &f_tab, &f_hero, &f_sub, &f_h2, &f_body, &f_small, &f_mono,
                     &f_stat, &f_statl, &f_key, &f_bar, &f_chip, &f_play, &f_strip, &f_cardt, &f_l1, &f_lab };
    for (unsigned i = 0; i < sizeof all / sizeof all[0]; i++) if (*all[i]) { DeleteObject(*all[i]); *all[i] = NULL; }
    const wchar_t *fb, *fm, *fr; int wb, wm, wr; float k = 1.0f;
    if (g_have_s2) { fb = L"Stratum2 Bold"; fm = L"Stratum2 Medium"; fr = L"Stratum2 Regular"; wb = wm = wr = FW_NORMAL; k = 1.08f; }
    else if (font_exists(L"Bahnschrift")) { fb = font_exists(L"Bahnschrift SemiBold") ? L"Bahnschrift SemiBold" : L"Bahnschrift"; wb = font_exists(L"Bahnschrift SemiBold") ? FW_NORMAL : FW_BOLD;
                                            fm = L"Bahnschrift"; wm = FW_NORMAL; fr = font_exists(L"Segoe UI Variable Text") ? L"Segoe UI Variable Text" : L"Segoe UI"; wr = FW_NORMAL; }
    else { fb = fm = fr = L"Segoe UI"; wb = FW_BOLD; wm = FW_SEMIBOLD; wr = FW_NORMAL; }
    #define FB(s) font((int)((s) * k), wb, fb)
    #define FM(s) font((int)((s) * k), wm, fm)
    #define FR(s) font((int)((s) * k), wr, fr)
    const wchar_t *ico = font_exists(L"Segoe Fluent Icons") ? L"Segoe Fluent Icons" : L"Segoe MDL2 Assets";   /* Windows 11 / 10 */
    f_logo = FB(205); f_logo2 = FM(150); f_tab = FM(118); f_hero = FB(285); f_sub = FR(108); f_h2 = FB(150);
    f_body = FR(104); f_small = FR(96); f_lab = FM(108); f_bar = FB(116); f_btn = FB(124); f_chip = FM(92); f_key = FB(92);
    f_cap = FR(92); f_note = FM(104); f_noteh = FB(112); f_badge = FB(120); f_stat = FB(170); f_statl = FM(100);
    f_play = FB(340); f_strip = FM(116); f_cardt = FB(116); f_l1 = FB(138);
    f_mono = font(90, FW_NORMAL, L"Cascadia Mono");
    f_icon = font(150, FW_NORMAL, ico); f_icon_s = font(100, FW_NORMAL, ico);
    #undef FB
    #undef FM
    #undef FR
}
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmdline, int show) {
    (void)prev; (void)cmdline;
    GetModuleFileNameW(NULL, g_root, MAX_PATH); wchar_t *sl = wcsrchr(g_root, L'\\'); if (sl) *sl = 0;
    path_join(g_game, g_root, L"output\\WZM"); path_join(g_ini, g_game, L"wzm_settings.ini");
    InitializeCriticalSection(&g_logcs);
    load_settings(); kb_load(); check_installed();
    ini_str(L"launcher", L"background", L"", g_bgpath, MAX_PATH);
    if (!g_bgpath[0]) { wchar_t d[MAX_PATH]; path_join(d, g_root, L"launcher_background.jpg"); if (file_exists(d)) wcscpy(g_bgpath, d);
                        else { path_join(d, g_root, L"launcher_background.png"); if (file_exists(d)) wcscpy(g_bgpath, d); } }
    theme_media(); load_picture();
    UINT dpi = 96; { HMODULE u = GetModuleHandleW(L"user32.dll"); typedef UINT (WINAPI *PFN)(void); PFN f = u ? (PFN)GetProcAddress(u, "GetDpiForSystem") : NULL; if (f) dpi = f(); }
    K_WIN = dpi / 96.0f; K = K_WIN * UI_SCALE;
    create_fonts();
    WNDCLASSW wc; ZeroMemory(&wc, sizeof wc); wc.lpfnWndProc = wndproc; wc.hInstance = inst; wc.lpszClassName = L"WZMLauncher3";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH); wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    RegisterClassW(&wc);
    RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int ww = (int)(1200 * K_WIN), wh = (int)(740 * K_WIN), aw = wa.right - wa.left, ah = wa.bottom - wa.top;
    if (ww > aw * 95 / 100) ww = aw * 95 / 100; if (wh > ah * 95 / 100) wh = ah * 95 / 100;
    int sx = wa.left + (aw - ww) / 2, sy = wa.top + (ah - wh) / 2;
    g_wnd = CreateWindowExW(WS_EX_ACCEPTFILES | WS_EX_APPWINDOW, L"WZMLauncher3", L"WZM Launcher", WS_POPUP | WS_CAPTION | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_THICKFRAME | WS_CLIPCHILDREN,   /* no WS_SYSMENU: DWM would draw its own caption buttons */
                            sx, sy, ww, wh, NULL, NULL, inst, NULL);
    BOOL dark = TRUE; DwmSetWindowAttribute(g_wnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    int corner = 1; DwmSetWindowAttribute(g_wnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE: square (our theme) */, &corner, sizeof corner);
    apply_backdrop();
    SetWindowPos(g_wnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    if (!g_installed) g_page = g_apks[0] ? PG_INSTALL : PG_PLAY;
    ShowWindow(g_wnd, show); UpdateWindow(g_wnd);
    read_version(); load_notes(); pad_init(); SetTimer(g_wnd, 2, 16, NULL);
    { wchar_t mk[MAX_PATH]; path_join(mk, g_game, L"update_rebuild.txt"); if (file_exists(mk)) rebuild_after_update(); }
    start_update_check();
    { wchar_t sd[MAX_PATH]; if (GetEnvironmentVariableW(L"WZM_LAUNCHER_SHOTS", sd, MAX_PATH)) { Sleep(2500); shots(sd); return 0; } }
    MSG msg; while (GetMessageW(&msg, NULL, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return 0;
}
