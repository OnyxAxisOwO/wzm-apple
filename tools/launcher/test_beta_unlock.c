/* test_beta_unlock.c - automated check of the hidden beta entries of wzm_launcher.c (Luka 2026-12-16: the beta key
 * input appears only after 5 clicks on the build number). Builds the real launcher with a test thread that clicks
 * through the window with mouse messages and checks the "..." menu, the ini and the key dialog.
 *
 *   tools/launcher/test_beta_unlock.sh   (builds into _logs/beta_unlock_test/ and runs the four phases)
 *
 * Phases (argument): fresh (hidden -> 4+4 slow clicks do nothing -> 5 fast clicks unlock -> join the Beta -> key dialog
 * -> back to Stable keeps the entries), persist (second start: still unlocked), betainstall (version.txt "... beta":
 * entries shown without clicks), betachannel ([launcher] channel = beta: channel + key entries shown).
 * Everything happens in the folder of the test exe; APPDATA is pointed into it, so no real key or token is touched. */
#define wWinMain launcher_wWinMain
#include "wzm_launcher.c"
#undef wWinMain

#define WM_TESTCALL (WM_APP + 77)
static WNDPROC g_orig; static FILE *g_out; static int g_fails;
static wchar_t g_troot[MAX_PATH];
static void ok(int c, const char *m) { fprintf(g_out, "%s %s\n", c ? "ok  " : "FAIL", m); fflush(g_out); if (!c) g_fails++; }
static LRESULT CALLBACK test_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_TESTCALL) { ((void (*)(void *))w)((void *)l); return 0; }
    return CallWindowProcW(g_orig, h, m, w, l);
}
static void gui(void (*f)(void *), void *a) { SendMessageW(g_wnd, WM_TESTCALL, (WPARAM)f, (LPARAM)a); }   /* runs f on the window's thread */
typedef struct { int kind, arg, idx; RECT r; } Q;
static void q_find(void *p) { Q *q = p; InvalidateRect(g_wnd, NULL, FALSE); UpdateWindow(g_wnd); q->idx = -1;
    for (int i = 0; i < nhots; i++) if (hots[i].kind == q->kind && hots[i].arg == q->arg) { q->idx = i; q->r = hots[i].r; } }
static int find(int kind, int arg, RECT *r) { Q q = { kind, arg, -1, { 0 } }; gui(q_find, &q); if (r) *r = q.r; return q.idx >= 0; }
static int click_hot(int kind, int arg, int async) {   /* a real left click (down + up) in the middle of the hot rectangle */
    RECT r; if (!find(kind, arg, &r)) return 0;
    LPARAM xy = MAKELPARAM((r.left + r.right) / 2, (r.top + r.bottom) / 2);
    if (async) { PostMessageW(g_wnd, WM_LBUTTONDOWN, MK_LBUTTON, xy); PostMessageW(g_wnd, WM_LBUTTONUP, 0, xy); }
    else { SendMessageW(g_wnd, WM_LBUTTONDOWN, MK_LBUTTON, xy); SendMessageW(g_wnd, WM_LBUTTONUP, 0, xy); }
    return 1;
}
static void q_home(void *p) { (void)p; if (g_page != PG_PLAY) go_home(); }
static int menu_has(int item) {   /* opens the "..." menu (home page only), looks for the entry, closes it again */
    if (!g_menu) gui(q_home, NULL);
    if (!g_menu) click_hot(H_MENU, 0, 0);
    int has = find(H_MITEM, item, NULL);
    click_hot(H_MCLOSE, 0, 0);
    return has;
}
static void q_logbeta(void *p) { int *n = p; *n = 0; EnterCriticalSection(&g_logcs);
    for (int i = 0; i < g_nlog; i++) { wchar_t t[512]; wcsncpy(t, g_log[i], 511); t[511] = 0; _wcslwr(t); if (wcsstr(t, L"beta")) ++*n; }
    LeaveCriticalSection(&g_logcs); }
static int ini_unlocked(void) { return (int)GetPrivateProfileIntW(L"launcher", L"beta_unlocked", 0, g_ini); }
static void file_in(const wchar_t *rel, const char *text) {
    wchar_t p[MAX_PATH]; path_join(p, g_troot, rel); FILE *f = _wfopen(p, L"wb"); if (f) { fputs(text, f); fclose(f); }
}

static const wchar_t *g_phase;
static DWORD WINAPI test_thread(LPVOID arg) {
    (void)arg;
    for (int i = 0; i < 100 && !g_wnd; i++) Sleep(50);
    while (!IsWindowVisible(g_wnd)) Sleep(50);
    g_orig = (WNDPROC)SetWindowLongPtrW(g_wnd, GWLP_WNDPROC, (LONG_PTR)test_proc);
    Sleep(1500);   /* the update check (unreachable server) settles */
    char m[200];
    if (!wcscmp(g_phase, L"fresh")) {
        ok(g_installed && g_page == PG_PLAY, "installed, home page");
        ok(find(H_BUILDNO, 0, NULL), "build number is clickable on the Recomp mod card");
        ok(!menu_has(MI_CHANNEL) && !menu_has(MI_BETA), "menu: no beta entries before the unlock");
        ok(menu_has(MI_CHECK), "menu: normal entries are there (Check for updates)");
        { int n; gui(q_logbeta, &n); ok(n == 0, "log: no line mentions the beta"); }
        ok(g_upd != 6 && g_upd != 7, "status: not a beta status");
        for (int i = 0; i < 4; i++) { click_hot(H_BUILDNO, 0, 0); Sleep(120); }
        ok(!g_beta_unlocked, "4 clicks: still hidden");
        Sleep(3200);
        for (int i = 0; i < 4; i++) { click_hot(H_BUILDNO, 0, 0); Sleep(120); }
        ok(!g_beta_unlocked && !ini_unlocked(), "4 more clicks after a 3 s pause: still hidden (counter restarts)");
        click_hot(H_BUILDNO, 0, 0); Sleep(150);
        ok(g_beta_unlocked && ini_unlocked(), "5th click within 3 s: unlocked, [launcher] beta_unlocked = 1");
        ok(g_menu, "the menu opens by itself");
        ok(find(H_MITEM, MI_CHANNEL, NULL), "menu: Update channel: join the Beta");
        ok(!find(H_MITEM, MI_BETA, NULL), "menu: no key entry while on Stable (it comes with the channel)");
        /* join the Beta: the key dialog is modal, so this click is posted */
        ok(click_hot(H_MITEM, MI_CHANNEL, 1), "click: join the Beta");
        HWND d = NULL; for (int i = 0; i < 100 && !d; i++) { Sleep(50); d = FindWindowW(NULL, L"WZM Recomp beta key"); }
        ok(d != NULL, "key dialog opens");
        if (d) {
            SetDlgItemTextW(d, 101, L"wzmk abcd efgh jk12"); PostMessageW(d, WM_COMMAND, IDOK, 0);
            for (int i = 0; i < 100 && IsWindow(d); i++) Sleep(50);
            ok(!IsWindow(d), "key dialog closes on Sign in");
            wchar_t kp[MAX_PATH]; char b[64] = ""; beta_file(kp, L"beta_key.txt"); FILE *f = _wfopen(kp, L"rb");
            if (f) { fgets(b, sizeof b, f); fclose(f); } b[strcspn(b, "\r\n")] = 0;
            snprintf(m, sizeof m, "key saved normalised (%s)", b); ok(!strcmp(b, "WZMK-ABCD-EFGH-JK12"), m);
        }
        for (int i = 0; i < 100 && g_beta_login; i++) Sleep(50);   /* no toolchain here: the sign-in ends at once */
        { wchar_t c[16]; GetPrivateProfileStringW(L"launcher", L"channel", L"", c, 16, g_ini); ok(g_beta && !wcscmp(c, L"beta"), "channel is Beta"); }
        ok(menu_has(MI_BETA), "menu on Beta: Beta: enter key and sign in");
        gui(q_home, NULL); click_hot(H_MENU, 0, 0); click_hot(H_MITEM, MI_CHANNEL, 0);   /* back to Stable */
        { wchar_t c[16]; GetPrivateProfileStringW(L"launcher", L"channel", L"", c, 16, g_ini); ok(!g_beta && !wcscmp(c, L"stable"), "back on Stable"); }
        ok(menu_has(MI_CHANNEL) && !menu_has(MI_BETA), "Stable after the beta: channel entry stays, key entry gone");
    } else if (!wcscmp(g_phase, L"persist")) {
        ok(g_beta_unlocked, "second start: still unlocked");
        ok(menu_has(MI_CHANNEL), "menu: Update channel entry without new clicks");
    } else if (!wcscmp(g_phase, L"betainstall")) {
        ok(g_have_beta && !g_beta_unlocked, "beta build installed, never unlocked");
        ok(menu_has(MI_CHANNEL), "menu: Update channel entry (way back to Stable)");
        for (int i = 0; i < 5; i++) click_hot(H_BUILDNO, 0, 0);
        ok(!g_menu && !ini_unlocked(), "clicks on the build number do nothing here");
    } else if (!wcscmp(g_phase, L"betachannel")) {
        ok(g_beta && !g_beta_unlocked, "channel = beta in the ini, never unlocked");
        ok(menu_has(MI_CHANNEL) && menu_has(MI_BETA), "menu: channel + key entries");
    } else ok(0, "unknown phase");
    fprintf(g_out, "%s %ls\n", g_fails ? "FAILED" : "PASSED", g_phase); fclose(g_out);
    ExitProcess(g_fails ? 1 : 0);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmdline, int show) {
    (void)show;
    int argc; wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc); g_phase = argc > 1 ? argv[1] : L"fresh";
    GetModuleFileNameW(NULL, g_troot, MAX_PATH); wchar_t *sl = wcsrchr(g_troot, L'\\'); if (sl) *sl = 0;
    wchar_t p[MAX_PATH]; path_join(p, g_troot, L"appdata"); CreateDirectoryW(p, NULL); SetEnvironmentVariableW(L"APPDATA", p);
    path_join(p, g_troot, L"output"); CreateDirectoryW(p, NULL); path_join(p, g_troot, L"output\\WZM"); CreateDirectoryW(p, NULL);
    file_in(L"output\\WZM\\wzm.exe", "not a game\n");
    file_in(L"update_url.txt", "http://127.0.0.1:9/no-updates\n");   /* nothing reachable, no real server asked */
    file_in(L"version.txt", wcscmp(g_phase, L"betainstall") ? "202612150930 WZM-RC59\n" : "202612160930 WZM-B1 beta\n");
    if (wcscmp(g_phase, L"persist")) { path_join(p, g_troot, L"output\\WZM\\wzm_settings.ini"); DeleteFileW(p);
        path_join(p, g_troot, L"appdata\\WZM Recomp\\beta_key.txt"); DeleteFileW(p); }
    if (!wcscmp(g_phase, L"betachannel")) file_in(L"output\\WZM\\wzm_settings.ini", "[launcher]\r\nchannel=beta\r\n");
    path_join(p, g_troot, L"test_result.txt"); g_out = _wfopen(p, wcscmp(g_phase, L"fresh") ? L"a" : L"w");
    CreateThread(NULL, 0, test_thread, NULL, 0, NULL);
    return launcher_wWinMain(inst, prev, cmdline, SW_SHOWNOACTIVATE);
}
