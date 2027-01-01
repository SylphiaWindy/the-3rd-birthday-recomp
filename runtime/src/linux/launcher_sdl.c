/* The start window of the Linux version (the AppImage runs this): choose the disc image, build the
 * game from it once ("Prepare game"), play. Works with a controller, keyboard, mouse and touch, in
 * a desktop session and in Steam's game mode. The settings are in the game's own Esc menu.
 *
 *   the-3rd-birthday [<game.iso>]              the window
 *   the-3rd-birthday --prepare <game.iso>      only build the game, without a window
 *   the-3rd-birthday --play                    start the prepared game at once
 *
 * Everything the player has (the prepared game, saves, settings, mods) is in the data folder,
 * $XDG_DATA_HOME/the-3rd-birthday (~/.local/share/the-3rd-birthday); SR_DATA names another one. */
#include <SDL3/SDL.h>
#include <dlfcn.h>
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include "../rt/lang.h"
extern char **environ;

static const struct { const char *id, *umd, *en, *zh; } k_disc[] = {
    { "ULUS10567", "ULUS-10567", "US", "美版" }, { "ULJM05798", "ULJM-05798", "Japan / Chinese", "日版 / 汉化版" } };
#define NDISC 2
#define L(en, zh) (sr_lang_zh() ? (zh) : (en))

static char s_data[MAX_PATH], s_share[MAX_PATH], s_iso[MAX_PATH], s_status[300];
static int s_disc = -1;

/* ---- files ------------------------------------------------------------------------------- */

static int exists(const char *p) { return !access(p, F_OK); }
static void mkdirs(const char *path) {
    char t[MAX_PATH]; snprintf(t, sizeof(t), "%s", path);
    for (char *p = t + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(t, 0755); *p = '/'; }
    mkdir(t, 0755);
}
static int cfg_read(const char *file, const char *key, char *out, size_t cap) {
    FILE *f = fopen(file, "r"); char l[MAX_PATH + 64]; const size_t n = strlen(key); int hit = 0; out[0] = 0;
    while (f && fgets(l, sizeof(l), f)) if (!strncmp(l, key, n) && l[n] == '=') { l[strcspn(l, "\r\n")] = 0; snprintf(out, cap, "%s", l + n + 1); hit = 1; }
    if (f) fclose(f);
    return hit;
}
static void iso_save(void) {             /* launch.cfg iso=, the other lines stay */
    static char keep[32][MAX_PATH + 64]; int n = 0;
    FILE *f = fopen("launch.cfg", "r");
    while (f && n < 32 && fgets(keep[n], sizeof(keep[n]), f)) if (strncmp(keep[n], "iso=", 4)) n++;
    if (f) fclose(f);
    if (!(f = fopen("launch.cfg", "w"))) return;
    for (int i = 0; i < n; i++) fputs(keep[i], f);
    fprintf(f, "iso=%s\n", s_iso); fclose(f);
}
/* Which release: "ULUS-10567" is in UMD_DATA.BIN near the start of the disc. */
static int disc_of(const char *path) {
    FILE *f = fopen(path, "rb"); static char b[(1 << 20) + 16]; int d = -1; size_t keep = 0;
    for (int i = 0; f && i < 8 && d < 0; i++) {
        const size_t n = fread(b + keep, 1, 1 << 20, f); if (!n) break;
        for (int k = 0; k < NDISC; k++) if (memmem(b, keep + n, k_disc[k].umd, 10)) d = k;
        const size_t all = keep + n; keep = all > 9 ? 9 : all; memmove(b, b + all - keep, keep);   /* it may be split between two reads */
    }
    if (f) fclose(f);
    return d;
}
/* A file of the disc (PSP_GAME/PIC1.PNG: the picture behind the window). */
static void *disc_file(const char *iso, const char *path, size_t *size) {
    FILE *f = fopen(iso, "rb"); unsigned char pvd[2048]; void *out = NULL;
    if (!f) return NULL;
    if (fseeko(f, 16 * 2048, SEEK_SET) || fread(pvd, 1, 2048, f) != 2048 || memcmp(pvd + 1, "CD001", 5)) { fclose(f); return NULL; }
    uint32_t lba, n; memcpy(&lba, pvd + 158, 4); memcpy(&n, pvd + 166, 4);
    for (const char *p = path; ; ) {
        unsigned char *d = n && n <= 16u << 20 ? malloc(n) : NULL;
        if (!d || fseeko(f, (off_t)lba * 2048, SEEK_SET) || fread(d, 1, n, f) != n) { free(d); break; }
        if (!*p) { out = d; *size = n; break; }
        const size_t len = strcspn(p, "/"); int hit = 0;
        for (uint32_t o = 0; o + 33 < n && !hit; ) {
            if (!d[o]) { o = (o / 2048 + 1) * 2048; continue; }
            const size_t m = d[o + 32];
            if (o + 33 + m <= n && m >= len && !strncasecmp((char *)d + o + 33, p, len) && (m == len || d[o + 33 + len] == ';')) {
                memcpy(&lba, d + o + 2, 4); memcpy(&n, d + o + 10, 4); hit = 1;
            } else o += d[o];
        }
        free(d); if (!hit) break;
        p += len; while (*p == '/') p++;
    }
    fclose(f);
    return out;
}
static int is_iso(const char *n) { const size_t k = strlen(n); return k > 4 && !strcasecmp(n + k - 4, ".iso"); }
static int iso_in(const char *dir) {     /* the first one there that is this game */
    char pat[MAX_PATH + 8]; WIN32_FIND_DATAA fd; snprintf(pat, sizeof(pat), "%s/*.iso", dir);
    HANDLE h = FindFirstFileA(pat, &fd); int hit = 0;
    if (h == INVALID_HANDLE_VALUE) return 0;
    do { char p[MAX_PATH + 300]; snprintf(p, sizeof(p), "%s/%s", dir, fd.cFileName);
         if (strlen(p) < MAX_PATH && disc_of(p) >= 0) { snprintf(s_iso, sizeof(s_iso), "%s", p); hit = 1; } } while (!hit && FindNextFileA(h, &fd));
    FindClose(h);
    return hit;
}
static void iso_find(void) {
    char v[MAX_PATH]; const char *app = getenv("APPIMAGE");
    if (cfg_read("launch.cfg", "iso", v, sizeof(v)) && exists(v)) { snprintf(s_iso, sizeof(s_iso), "%s", v); return; }
    if (iso_in(s_data)) return;
    if (app && *app) { snprintf(v, sizeof(v), "%s", app); char *s = strrchr(v, '/'); if (s) { *s = 0; iso_in(*v ? v : "/"); } }
}
static int game_ready(void) {            /* built by this version's kit, from the chosen release */
    char p[MAX_PATH + 32], kit[64] = "", built[64], game[64]; snprintf(p, sizeof(p), "%s/kit/kit_id.txt", s_share);
    FILE *f = fopen(p, "r"); if (f) { if (fgets(kit, sizeof(kit), f)) kit[strcspn(kit, "\r\n")] = 0; fclose(f); }
    return exists("game.so") && exists("image.bin") && cfg_read("game_build.txt", "kit", built, sizeof(built)) && !strcmp(kit, built) &&
           cfg_read("game_build.txt", "game", game, sizeof(game)) && s_disc >= 0 && !strcmp(game, k_disc[s_disc].id);
}

/* The data folder, and only one of us in it (a game that runs keeps the lock: the file stays open). */
static int data_open(void) {
    const char *e = getenv("SR_DATA"), *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
    if (e && *e) snprintf(s_data, sizeof(s_data), "%s", e);
    else if (x && *x == '/') snprintf(s_data, sizeof(s_data), "%s/the-3rd-birthday", x);
    else snprintf(s_data, sizeof(s_data), "%s/.local/share/the-3rd-birthday", h ? h : ".");
    mkdirs(s_data);
    char abs[PATH_MAX]; if (realpath(s_data, abs)) snprintf(s_data, sizeof(s_data), "%s", abs);
    if (chdir(s_data)) { fprintf(stderr, "cannot use %s: %s\n", s_data, strerror(errno)); return -1; }
    mkdir("patches", 0755); mkdir("textures", 0755);
    if (!mkdir("mods", 0755)) {          /* the first start: what a mod looks like */
        static const char *const k[] = { "mods/README.md", "mods/example_wider_fov/mod.toml", "mods/example_wider_fov/fov.c" };
        mkdir("mods/example_wider_fov", 0755);
        for (int i = 0; i < 3; i++) { char a[MAX_PATH + 64]; snprintf(a, sizeof(a), "%s/%s", s_share, k[i]); CopyFileA(a, k[i], TRUE); chmod(k[i], 0644); }
    }
    const int fd = open(".lock", O_RDWR | O_CREAT, 0644);
    return fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) && errno == EWOULDBLOCK ? 0 : 1;
}

/* ---- prepare ----------------------------------------------------------------------------- */

static volatile int s_pct = -1, s_end;   /* -1 not running; s_end 1 done, 2 failed */
static pid_t s_pid;
static char s_step[200], s_log[4000];
static SDL_Mutex *s_lock;
static const char *step_text(const char *t, char *b, size_t cap) {
    int a, n;
    if (!sr_lang_zh()) return t;
    if (sscanf(t, "Compiling the game (%d/%d)", &a, &n) == 2) { snprintf(b, cap, strstr(t, "minutes") ? "编译游戏（%d/%d），需要几分钟" : "编译游戏（%d/%d）", a, n); return b; }
    static const char *const k[][2] = { { "Reading the", "从光盘镜像读取游戏程序" }, { "Translating the game program to C", "把游戏程序转换为 C 代码" },
        { "Translating", "转换游戏程序" }, { "Linking", "链接游戏程序" }, { "Finishing", "收尾" }, { "Done", "完成" } };
    for (int i = 0; i < 6; i++) if (!strncmp(t, k[i][0], strlen(k[i][0]))) return k[i][1];
    return t;
}
static int prepare_run(int cli) {        /* 0 = the game is ready */
    char py[MAX_PATH + 64], sc[MAX_PATH + 64]; int p[2];
    snprintf(py, sizeof(py), "%s/kit/python/bin/python3", s_share); snprintf(sc, sizeof(sc), "%s/kit/tools/prepare.py", s_share);
    unsetenv("PYTHONHOME"); unsetenv("PYTHONPATH"); setenv("PYTHONUTF8", "1", 1); setenv("PYTHONDONTWRITEBYTECODE", "1", 1);
    char *const argv[] = { py, sc, "--iso", s_iso, "--game-dir", s_data, NULL };
    s_log[0] = 0;
    if (pipe2(p, O_CLOEXEC)) return 1;
    posix_spawn_file_actions_t a; posix_spawn_file_actions_init(&a);
    posix_spawn_file_actions_adddup2(&a, p[1], 1); posix_spawn_file_actions_adddup2(&a, p[1], 2);
    posix_spawnattr_t at; posix_spawnattr_init(&at);      /* its own group: closing the window stops the compilers too */
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETPGROUP); posix_spawnattr_setpgroup(&at, 0);
    const int bad = posix_spawn(&s_pid, py, &a, &at, argv, environ);
    posix_spawn_file_actions_destroy(&a); posix_spawnattr_destroy(&at); close(p[1]);
    if (bad) { snprintf(s_log, sizeof(s_log), "%s: %s", py, strerror(bad)); close(p[0]); return 1; }
    FILE *f = fdopen(p[0], "r"); char l[1000];
    while (f && fgets(l, sizeof(l), f)) {
        int pct, at2 = 0; l[strcspn(l, "\r\n")] = 0;
        if (cli) { puts(l); fflush(stdout); }
        SDL_LockMutex(s_lock);
        if (sscanf(l, "PROGRESS %d %n", &pct, &at2) == 1 && at2) { s_pct = pct; snprintf(s_step, sizeof(s_step), "%s", l + at2); }
        else if (*l) {
            const size_t n = strlen(s_log), m = strlen(l);   /* the end of it says what went wrong */
            if (n + m + 2 > sizeof(s_log)) { const size_t cut = n / 2; memmove(s_log, s_log + cut, n - cut + 1); }
            strcat(strcat(s_log, l), "\n");
        }
        SDL_UnlockMutex(s_lock);
    }
    if (f) fclose(f);
    int st = 1; while (waitpid(s_pid, &st, 0) < 0 && errno == EINTR) {}
    s_pid = 0;
    if (!st) { s_disc = disc_of(s_iso); iso_save(); }
    return st || !game_ready();
}
static int SDLCALL prepare_thread(void *u) { (void)u; s_end = prepare_run(0) ? 2 : 1; return 0; }

static int play(void) {                  /* only returns when it can't */
    char exe[MAX_PATH + 32]; snprintf(exe, sizeof(exe), "%s/../../bin/t3b-game", s_share);
    void *vk = dlopen("libvulkan.so.1", RTLD_NOW);
    if (!vk) { snprintf(s_status, sizeof(s_status), "%s", L("Vulkan is missing: install your graphics card's Vulkan driver.", "缺少 Vulkan：请安装显卡的 Vulkan 驱动。")); return 1; }
    iso_save(); SDL_Quit();
    execl(exe, "t3b-game", (char *)NULL);
    fprintf(stderr, "cannot start %s: %s\n", exe, strerror(errno));
    return 1;
}

/* The US release's system data with everything unlocked (unlocks/, see the launcher on Windows). */
static void unlock_all(void) {
    char from[MAX_PATH + 64], to[200], a[MAX_PATH * 2], b[700]; WIN32_FIND_DATAA fd; SYSTEMTIME st; GetLocalTime(&st);
    const char *const sd = "memstick/PSP/SAVEDATA/ULUS10567SYSDATA";
    snprintf(to, sizeof(to), "memstick/BACKUP/ULUS10567SYSDATA/%04u%02u%02u-%02u%02u%02u-before-unlock", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    snprintf(from, sizeof(from), "%s/unlocks/ULUS10567SYSDATA", s_share);
    for (int pass = exists(sd) ? 0 : 1; pass < 2; pass++) {   /* the player's own first, to the backup */
        const char *src = pass ? from : sd, *dst = pass ? sd : to;
        mkdirs(dst); snprintf(a, sizeof(a), "%s/*", src);
        HANDLE h = FindFirstFileA(a, &fd); int ok = h != INVALID_HANDLE_VALUE;
        if (ok) { do if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                      snprintf(a, sizeof(a), "%s/%s", src, fd.cFileName); snprintf(b, sizeof(b), "%s/%s", dst, fd.cFileName); ok &= CopyFileA(a, b, FALSE);
                  } while (FindNextFileA(h, &fd)); FindClose(h); }
        if (!ok) { snprintf(s_status, sizeof(s_status), "%s", L("Not unlocked: the files could not be copied.", "未解锁：无法复制文件。")); return; }
    }
    snprintf(s_status, sizeof(s_status), "%s", L("Done. Load your save: the briefing menu announces the unlocks. (The old system data is in memstick/BACKUP.)",
        "完成。读取存档后，简报菜单会提示已解锁的内容。（原系统数据在 memstick/BACKUP。）"));
}

/* ---- window ------------------------------------------------------------------------------ */

enum { PAGE_MAIN, PAGE_FILES, PAGE_UNLOCK };
enum { M_PLAY, M_ISO, M_LANG, M_UNLOCK, M_FOLDER, M_QUIT, M_COUNT };
static SDL_Window *s_win; static SDL_Renderer *s_ren; static SDL_Texture *s_tex; static SDL_Surface *s_art, *s_buf;
static int s_page, s_sel, s_w, s_h, s_px = 20, s_dirty = 1;
typedef struct { char name[300]; int dir; } Ent;
static Ent *s_ent; static int s_nent, s_top; static char s_cwd[MAX_PATH];
static SDL_Rect s_row[64]; static int s_nrow, s_row0;

static int put(const char *t, int x, int y, int px, int bold, uint32_t rgb, int maxw) {
    wchar_t w[600]; int n = MultiByteToWideChar(CP_UTF8, 0, t, -1, w, 600) - 1, cut = 0; if (n <= 0) return x;
    while (maxw > 0 && n > 4 && sr_text_width(w, n, px, bold) > maxw) { memmove(w, w + 1, (size_t)n * sizeof(*w)); n--; cut = 1; }   /* a long path: its end */
    if (cut) w[0] = 0x2026;
    return sr_text_draw(s_buf->pixels, s_w, s_h, x, y, w, n, px, bold, rgb);
}
static void box(int x, int y, int w, int h, uint32_t rgb, int alpha) {
    uint32_t *p = s_buf->pixels;
    for (int j = y < 0 ? 0 : y; j < y + h && j < s_h; j++) for (int i = x < 0 ? 0 : x; i < x + w && i < s_w; i++) {
        const uint32_t d = p[j * s_w + i]; uint32_t o = 0;
        for (int k = 0; k < 24; k += 8) o |= (((rgb >> k & 255) * (uint32_t)alpha + (d >> k & 255) * (uint32_t)(255 - alpha)) / 255) << k;
        p[j * s_w + i] = o;
    }
}
static void wrap(const char *t, int x, int y, int px, uint32_t rgb, int maxw, int lines) {
    wchar_t w[1200]; int n = MultiByteToWideChar(CP_UTF8, 0, t, -1, w, 1200) - 1, i = 0;
    while (i < n && lines-- > 0) {
        int e = i, sp = -1;
        while (e < n && w[e] != L'\n' && sr_text_width(w + i, e - i + 1, px, 0) <= maxw) { if (w[e] == L' ') sp = e; e++; }
        if (e < n && w[e] != L'\n' && sp > i && w[e] < 0x2E80) e = sp;
        if (e == i && w[e] != L'\n') e++;
        sr_text_draw(s_buf->pixels, s_w, s_h, x, y, w + i, e - i, px, 0, rgb);
        y += px * 3 / 2; i = e; if (i < n && (w[i] == L' ' || w[i] == L'\n')) i++;
    }
}
static void row(int i, const char *label, const char *value, int off) {
    const int x = s_px * 2, w = s_w - s_px * 4, h = s_px * 2 + s_px / 2, y = s_px * 5 + s_nrow * (h + s_px / 4), on = i == s_sel;
    if (s_nrow >= 64) return;
    s_row[s_nrow++] = (SDL_Rect){ x, y, w, h };
    box(x, y, w, h, on ? 0x00284A6Eu : 0x00101418u, on ? 235 : 190);
    if (on) box(x, y, s_px / 4 + 1, h, 0x00E08A2Eu, 255);
    const int ty = y + (h - sr_text_height(s_px)) / 2, e = put(label, x + s_px, ty, s_px, 0, off ? 0x00788088u : on ? 0x00FFFFFFu : 0x00D2D6DAu, value ? 0 : w - 2 * s_px);
    if (value) { const int vx = e + s_px > x + w * 2 / 5 ? e + s_px : x + w * 2 / 5; put(value, vx, ty, s_px, 0, off ? 0x00788088u : 0x00A8C4E0u, x + w - s_px - vx); }
}
static int visible(void) { const int h = s_px * 2 + s_px / 2 + s_px / 4, n = (s_h - s_px * 8) / h; return n < 3 ? 3 : n > 60 ? 60 : n; }
static void draw(void) {
    int w, h; SDL_GetWindowSizeInPixels(s_win, &w, &h);
    if (w < 64 || h < 64) return;
    if (!s_buf || w != s_w || h != s_h) {
        SDL_DestroySurface(s_buf); SDL_DestroyTexture(s_tex); s_w = w; s_h = h;
        s_buf = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_XRGB8888);
        s_tex = SDL_CreateTexture(s_ren, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
        if (!s_buf || !s_tex) return;
        s_px = (h < w * 5 / 8 ? h : w * 5 / 8) / 27; if (s_px < 11) s_px = 11;
    }
    SDL_FillSurfaceRect(s_buf, NULL, 0x0014181Cu);
    if (s_art) {                          /* fills the window, cut at the edges */
        const float k = SDL_max((float)w / (float)s_art->w, (float)h / (float)s_art->h);
        SDL_Rect r = { 0, 0, (int)((float)s_art->w * k), (int)((float)s_art->h * k) }; r.x = (w - r.w) / 2; r.y = (h - r.h) / 2;
        SDL_BlitSurfaceScaled(s_art, NULL, s_buf, &r, SDL_SCALEMODE_LINEAR);
        box(0, 0, w, h, 0x000A0D10u, 120);
    }
    char t[MAX_PATH + 200], b[200]; s_nrow = 0; s_row0 = 0;
    snprintf(t, sizeof(t), L("The 3rd Birthday  -  PC port v%s", "第三次生日  -  PC 移植版 v%s"), SR_VERSION);
    put(t, s_px * 2, s_px * 3 / 2, s_px * 3 / 2, 1, 0x00F0963Cu, 0);
    const char *help = L("Enter / A: choose", "Enter / A：选择");
    if (s_page == PAGE_MAIN) {
        row(M_PLAY, s_pct >= 0 ? L("Preparing...", "正在准备…") : game_ready() ? L("Play", "开始游戏") : L("Prepare game", "准备游戏"), NULL, s_pct >= 0 || s_disc < 0);
        if (s_iso[0]) snprintf(t, sizeof(t), "%s  (%s)", s_iso, s_disc < 0 ? L("not a release the port knows", "不是支持的版本") : sr_lang_zh() ? k_disc[s_disc].zh : k_disc[s_disc].en);
        row(M_ISO, L("Disc image", "光盘镜像"), s_iso[0] ? t : L("choose your .iso of the game", "选择你的游戏 .iso"), s_pct >= 0);
        const char *const ln[3] = { L("Auto (as the system)", "自动（跟随系统）"), "English", "简体中文" };
        row(M_LANG, L("Language", "语言 (Language)"), ln[sr_lang_get()], 0);
        row(M_UNLOCK, L("Unlock all extras (US release)", "解锁全部内容（仅美版）"), NULL, s_disc != 0 || s_pct >= 0);
        row(M_FOLDER, L("Data folder", "数据文件夹"), s_data, 0);
        row(M_QUIT, L("Quit", "退出"), NULL, 0);
        const int y = s_row[s_nrow - 1].y + s_row[s_nrow - 1].h + s_px;
        if (s_pct >= 0) {
            SDL_LockMutex(s_lock); snprintf(t, sizeof(t), "%s", step_text(s_step, b, sizeof(b))); SDL_UnlockMutex(s_lock);
            put(t, s_px * 2, y, s_px, 0, 0x00FFFFFFu, s_w - s_px * 4);
            box(s_px * 2, y + s_px * 2, s_w - s_px * 4, s_px / 2, 0x00303840u, 255);
            box(s_px * 2, y + s_px * 2, (s_w - s_px * 4) * s_pct / 100, s_px / 2, 0x00E08A2Eu, 255);
        } else {
            const char *m = s_status[0] ? s_status : !s_iso[0] ? L("You need your own copy of the game: the US release (ULUS10567) or the Japanese one with the Chinese translation (ULJM05798), as an .iso file.",
                "你需要自己的游戏镜像（.iso）：美版（ULUS10567）或带汉化的日版（ULJM05798）。") : s_disc >= 0 && !game_ready() ?
                L("\"Prepare game\" builds the game once from your disc image, on this PC (about 3-10 minutes). Nothing is downloaded.",
                  "“准备游戏”会用你的光盘镜像在这台电脑上生成一次游戏程序（约 3-10 分钟），不会下载任何内容。") :
                L("In the game: Esc, or Back + Start on a controller, opens the settings.", "游戏内按 Esc 键，或手柄的 Back + Start 打开设置。");
            box(s_px * 2, y - s_px / 2, s_w - s_px * 4, s_px * 5, 0x00101418u, 190);
            wrap(m, s_px * 3, y, s_px, 0x00D2D6DAu, s_w - s_px * 6, 3);
        }
    } else if (s_page == PAGE_UNLOCK) {
        row(0, L("No", "否"), NULL, 0); row(1, L("Yes, unlock everything", "是，解锁全部内容"), NULL, 0);
        const int y = s_row[1].y + s_row[1].h + s_px;
        box(s_px * 2, y - s_px / 2, s_w - s_px * 4, s_px * 8, 0x00101418u, 190);
        wrap(L("Unlock every costume, weapon, DNA board and the cheat codes?\nThis replaces the system data (the game's Config goes back to defaults). Saves and progress are kept, and the current system data is backed up first.",
               "要解锁全部服装、武器、DNA 板和作弊码吗？\n这会替换系统数据（游戏内 Config 的设置会恢复默认）。存档和进度会保留，并且会先备份当前的系统数据。"),
             s_px * 3, y, s_px, 0x00D2D6DAu, s_w - s_px * 6, 5);
    } else {
        const int vis = visible();
        if (s_sel < s_top) s_top = s_sel;
        if (s_sel >= s_top + vis) s_top = s_sel - vis + 1;
        s_row0 = s_top;
        put(s_cwd, s_px * 2, s_px * 7 / 2, s_px, 0, 0x00A8C4E0u, s_w - s_px * 4);
        for (int i = s_top; i < s_nent && i < s_top + vis; i++) { snprintf(t, sizeof(t), "%s%s", s_ent[i].name, s_ent[i].dir && strcmp(s_ent[i].name, "..") ? "/" : ""); row(i, t, NULL, 0); }
        help = L("Enter / A: open    Esc / B: back", "Enter / A：打开    Esc / B：返回");
    }
    put(help, s_px * 2, s_h - s_px * 2, s_px * 4 / 5, 0, 0x00A0A6ACu, 0);
    SDL_UpdateTexture(s_tex, NULL, s_buf->pixels, s_buf->pitch);
    SDL_RenderTexture(s_ren, s_tex, NULL, NULL); SDL_RenderPresent(s_ren);
    const char *shot = getenv("SR_STARTSHOT"); if (shot) SDL_SavePNG(s_buf, shot);   /* tests */
}

static void iso_set(const char *p) {
    snprintf(s_iso, sizeof(s_iso), "%s", p); s_disc = disc_of(s_iso); s_status[0] = 0;
    SDL_DestroySurface(s_art); s_art = NULL;
    size_t n; void *d = s_iso[0] ? disc_file(s_iso, "PSP_GAME/PIC1.PNG", &n) : NULL;
    if (d) { s_art = SDL_LoadPNG_IO(SDL_IOFromConstMem(d, n), true); free(d); }
    if (s_disc >= 0) iso_save();
}
static int ent_cmp(const void *a, const void *b) { const Ent *x = a, *y = b; return x->dir != y->dir ? y->dir - x->dir : strcasecmp(x->name, y->name); }
static void files_open(const char *dir) {
    static const char *const places[] = { "/run/media", "/media", "/mnt" };
    char d[PATH_MAX]; if (!realpath(dir, d) || access(d, R_OK | X_OK) || strlen(d) >= sizeof(s_cwd)) return;
    snprintf(s_cwd, sizeof(s_cwd), "%s", d); s_nent = s_sel = s_top = 0;
    int cap = 256; s_ent = realloc(s_ent, sizeof(Ent) * (size_t)cap); if (!s_ent) return;
    if (strcmp(s_cwd, "/")) s_ent[s_nent++] = (Ent){ "..", 1 };
    const int first = s_nent; char pat[MAX_PATH + 4]; WIN32_FIND_DATAA fd; snprintf(pat, sizeof(pat), "%s/*", strcmp(s_cwd, "/") ? s_cwd : "");
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            const int dr = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (fd.cFileName[0] == '.' || (!dr && !is_iso(fd.cFileName))) continue;
            if (s_nent == cap) { Ent *q = realloc(s_ent, sizeof(Ent) * (size_t)(cap *= 2)); if (!q) break; s_ent = q; }
            snprintf(s_ent[s_nent].name, sizeof(s_ent[0].name), "%s", fd.cFileName); s_ent[s_nent++].dir = dr;
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    qsort(s_ent + first, (size_t)(s_nent - first), sizeof(Ent), ent_cmp);
    const char *home = getenv("HOME");    /* memory cards and other disks, from the home folder */
    if (home && !strcmp(s_cwd, home)) for (int i = 0; i < 3 && s_nent < cap; i++)
        if (exists(places[i])) { snprintf(s_ent[s_nent].name, sizeof(s_ent[0].name), "%s", places[i]); s_ent[s_nent++].dir = 1; }
    s_page = PAGE_FILES;
}
static void back(void) { if (s_page != PAGE_MAIN) { s_sel = s_page == PAGE_FILES ? M_ISO : M_UNLOCK; s_page = PAGE_MAIN; } }
static int s_quit;
static void choose(void) {
    if (s_page == PAGE_UNLOCK) { const int yes = s_sel; back(); if (yes) unlock_all(); return; }
    if (s_page == PAGE_FILES) {
        if (s_sel >= s_nent) return;
        char p[MAX_PATH + 310]; const Ent e = s_ent[s_sel];
        if (e.name[0] == '/') snprintf(p, sizeof(p), "%s", e.name); else snprintf(p, sizeof(p), "%s/%s", strcmp(s_cwd, "/") ? s_cwd : "", e.name);
        if (e.dir) { files_open(p); return; }
        if (strlen(p) < MAX_PATH) { iso_set(p); back(); s_sel = s_disc >= 0 ? M_PLAY : M_ISO; }
        return;
    }
    if (s_pct >= 0 && s_sel != M_LANG && s_sel != M_FOLDER && s_sel != M_QUIT) return;
    switch (s_sel) {
        case M_PLAY:
            if (s_disc < 0) { s_sel = M_ISO; break; }
            if (game_ready()) { play(); break; }
            s_status[0] = s_step[0] = 0; s_pct = 0; s_end = 0;
            SDL_DetachThread(SDL_CreateThread(prepare_thread, "prepare", NULL));
            break;
        case M_ISO: {
            char d[MAX_PATH]; snprintf(d, sizeof(d), "%s", s_iso); char *s = strrchr(d, '/'); if (s) *s = 0;
            const char *home = getenv("HOME"); files_open(s && *d && exists(d) ? d : home ? home : "/"); break; }
        case M_LANG: sr_lang_set((sr_lang_get() + 1) % 3); break;
        case M_UNLOCK: if (s_disc == 0) { s_page = PAGE_UNLOCK; s_sel = 0; } break;
        case M_FOLDER: { char u[MAX_PATH + 16]; snprintf(u, sizeof(u), "file://%s", s_data); SDL_OpenURL(u); break; }
        case M_QUIT: s_quit = 1; break;
    }
}
static void move(int d) {
    const int n = s_page == PAGE_MAIN ? M_COUNT : s_page == PAGE_UNLOCK ? 2 : s_nent;
    if (n > 0) s_sel = d == 1 || d == -1 ? (s_sel + d + n) % n : SDL_clamp(s_sel + d, 0, n - 1);
}
static int at(float x, float y) {
    const float k = SDL_GetWindowPixelDensity(s_win); const int px = (int)(x * k), py = (int)(y * k);
    for (int i = 0; i < s_nrow; i++) if (px >= s_row[i].x && px < s_row[i].x + s_row[i].w && py >= s_row[i].y && py < s_row[i].y + s_row[i].h) return s_row0 + i;
    return -1;
}
static void event(const SDL_Event *e) {
    static int stick; int i;
    switch (e->type) {
        case SDL_EVENT_QUIT: s_quit = 1; break;
        case SDL_EVENT_GAMEPAD_ADDED: SDL_OpenGamepad(e->gdevice.which); return;
        case SDL_EVENT_DROP_FILE: if (s_pct < 0 && e->drop.data) { iso_set(e->drop.data); s_page = PAGE_MAIN; s_sel = M_PLAY; } break;
        case SDL_EVENT_KEY_DOWN:
            switch (e->key.key) {
                case SDLK_UP: move(-1); break; case SDLK_DOWN: move(1); break; case SDLK_PAGEUP: move(-8); break; case SDLK_PAGEDOWN: move(8); break;
                case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: if (!e->key.repeat) choose(); break;
                case SDLK_ESCAPE: case SDLK_BACKSPACE: back(); break;
            } break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            switch (e->gbutton.button) {
                case SDL_GAMEPAD_BUTTON_DPAD_UP: move(-1); break; case SDL_GAMEPAD_BUTTON_DPAD_DOWN: move(1); break;
                case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: move(-8); break; case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: move(8); break;
                case SDL_GAMEPAD_BUTTON_SOUTH: case SDL_GAMEPAD_BUTTON_START: choose(); break; case SDL_GAMEPAD_BUTTON_EAST: back(); break;
            } break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            if (e->gaxis.axis != SDL_GAMEPAD_AXIS_LEFTY) return;
            i = e->gaxis.value > 20000 ? 1 : e->gaxis.value < -20000 ? -1 : abs(e->gaxis.value) < 10000 ? 0 : stick;
            if (i == stick) return;
            stick = i; if (i) move(i); break;
        case SDL_EVENT_MOUSE_MOTION: if ((i = at(e->motion.x, e->motion.y)) < 0 || i == s_sel) return; s_sel = i; break;
        case SDL_EVENT_MOUSE_WHEEL: move(e->wheel.y > 0 ? -3 : 3); break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN: if (e->button.button == SDL_BUTTON_LEFT && (i = at(e->button.x, e->button.y)) >= 0) { s_sel = i; choose(); } break;
        case SDL_EVENT_WINDOW_EXPOSED: case SDL_EVENT_WINDOW_RESIZED: case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: break;
        default: return;
    }
    s_dirty = 1;
}

int main(int argc, char **argv) {
    char arg[PATH_MAX] = ""; const char *mode = argc > 1 && argv[1][0] == '-' ? argv[1] : "", *file = argc > 1 ? argv[*mode ? 2 : 1] : NULL;
    if (file && !realpath(file, arg)) { fprintf(stderr, "%s: %s\n", file, strerror(errno)); return 1; }
    if (*mode && strcmp(mode, "--prepare") && strcmp(mode, "--play")) {
        printf("The 3rd Birthday, PC port v%s\n  [<game.iso>]             start window\n  --prepare <game.iso>     build the game, no window\n  --play                   start the prepared game\n", SR_VERSION);
        return strcmp(mode, "--help") && strcmp(mode, "--version");
    }
    snprintf(s_share, sizeof(s_share), "%s", sr_share_dir());
    { char a[PATH_MAX]; if (realpath(s_share, a)) snprintf(s_share, sizeof(s_share), "%s", a); }
    SDL_SetAppMetadata("The 3rd Birthday", SR_VERSION, "the-3rd-birthday");
    s_lock = SDL_CreateMutex();
    const int d = data_open();
    if (d <= 0) { MessageBoxA(NULL, d < 0 ? "The data folder can't be written." : "The game or its start window is already running.", "The 3rd Birthday", MB_ICONERROR); return 1; }
    iso_find(); if (*arg) snprintf(s_iso, sizeof(s_iso), "%s", arg);
    s_disc = s_iso[0] ? disc_of(s_iso) : -1;
    if (!strcmp(mode, "--prepare")) {
        if (s_disc < 0) { fprintf(stderr, "no disc image of ULUS10567 or ULJM05798: %s\n", s_iso); return 1; }
        const int r = prepare_run(1); printf(r ? "failed\n" : "ready\n"); return r;
    }
    if (!strcmp(mode, "--play")) {
        if (game_ready()) play(); else fprintf(stderr, "the game is not prepared yet\n");
        return 1;
    }
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) { fprintf(stderr, "no window: %s\n(--prepare and --play work without the start window)\n", SDL_GetError()); return 1; }
    s_win = SDL_CreateWindow("The 3rd Birthday", 960, 600, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    s_ren = s_win ? SDL_CreateRenderer(s_win, NULL) : NULL;
    if (!s_ren) { fprintf(stderr, "no window: %s\n", SDL_GetError()); return 1; }
    { char p[MAX_PATH]; snprintf(p, sizeof(p), "%s", s_iso); iso_set(p); }
    s_sel = s_disc >= 0 ? M_PLAY : M_ISO;
    while (!s_quit) {
        SDL_Event e;
        if (SDL_WaitEventTimeout(&e, s_pct >= 0 ? 250 : 1000)) do event(&e); while (SDL_PollEvent(&e));
        if (s_end) {
            if (s_end == 2) { char *l = s_log + strlen(s_log); while (l > s_log && l[-1] == '\n') *--l = 0; while (l > s_log && l[-1] != '\n') l--;
                FILE *f = fopen("prepare.log", "w"); if (f) { fputs(s_log, f); fputc('\n', f); fclose(f); }
                snprintf(s_status, sizeof(s_status), L("Preparing the game failed (prepare.log in the data folder says more): %.180s", "准备游戏失败（详见数据文件夹中的 prepare.log）：%.180s"), l); }
            else snprintf(s_status, sizeof(s_status), "%s", L("The game is ready. Press Play.", "游戏已准备好，可以开始了。"));
            s_end = 0; s_pct = -1; s_dirty = 1;
        }
        if (s_dirty || s_pct >= 0) { s_dirty = 0; draw(); }
    }
    if (s_pid > 0) kill(-s_pid, SIGTERM);
    SDL_Quit();
    return 0;
}
