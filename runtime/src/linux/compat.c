/* The Windows calls of sr_linux.h, on Linux. */
#include "sr_linux.h"
#include <SDL3/SDL.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>

static __thread DWORD s_err;
DWORD GetLastError(void) { return s_err; }
static BOOL result(int ok) {
    s_err = ok ? 0 : errno == EEXIST ? ERROR_ALREADY_EXISTS : errno == ENOTEMPTY ? ERROR_DIR_NOT_EMPTY : ERROR_FILE_NOT_FOUND;
    return ok;
}
int sr_putenv(const char *e) {
    char k[64]; const char *eq = strchr(e, '='); if (!eq || eq - e >= (int)sizeof(k)) return -1;
    memcpy(k, e, (size_t)(eq - e)); k[eq - e] = 0;
    return setenv(k, eq + 1, 1);
}

/* ---- files ------------------------------------------------------------------------------- */

const char *sr_share_dir(void) {
    static char d[MAX_PATH];
    if (!d[0]) {
        const char *e = getenv("SR_SHARE"); char exe[MAX_PATH]; ssize_t n;
        if (e && *e) snprintf(d, sizeof(d), "%s", e);
        else if ((n = readlink("/proc/self/exe", exe, sizeof(exe) - 1)) > 0) {
            exe[n] = 0; char *s = strrchr(exe, '/'); if (s) *s = 0;
            snprintf(d, sizeof(d), "%.900s/../share/t3b", exe);
        } else snprintf(d, sizeof(d), ".");
    }
    return d;
}

/* The path as it is on the disk; a part that doesn't exist stays as given. */
static const char *real(const char *in, char *out, size_t cap) {
    snprintf(out, cap, "%s", in);
    for (char *p = out; *p; p++) if (*p == '\\') *p = '/';
    if (!access(out, F_OK)) return out;
    if (!strncmp(out, "font/", 5) || !strncmp(out, "assets/", 7)) {
        char t[MAX_PATH]; snprintf(t, sizeof(t), "%s/%s", sr_share_dir(), out);
        if (!access(t, F_OK)) { snprintf(out, cap, "%s", t); return out; }
    }
    for (char *p = out; *p; ) {                  /* part by part, in any case */
        while (*p == '/') p++;
        char *e = strchrnul(p, '/'); const char was = *e; *e = 0;
        if (*p && access(out, F_OK)) {
            const char c = *p; *p = 0;
            DIR *d = opendir(*out ? out : "."); *p = c;
            if (!d) { *e = was; return out; }
            struct dirent *de; int hit = 0;
            while (!hit && (de = readdir(d))) if (!strcasecmp(de->d_name, p)) { memcpy(p, de->d_name, strlen(p)); hit = 1; }
            closedir(d);
            if (!hit) { *e = was; return out; }
        }
        *e = was; p = e;
    }
    return out;
}
#define REAL(p) real((p), (char[MAX_PATH * 2]){0}, MAX_PATH * 2)

FILE *sr_fopen(const char *path, const char *mode) { FILE *f = fopen(REAL(path), mode); result(f != NULL); return f; }
static FILETIME to_ft(const struct timespec *t) {
    const uint64_t v = (uint64_t)(t->tv_sec + 11644473600ll) * 10000000ull + (uint64_t)t->tv_nsec / 100;
    return (FILETIME){ (DWORD)v, (DWORD)(v >> 32) };
}
static int fill(const char *p, WIN32_FILE_ATTRIBUTE_DATA *a) {
    struct stat st; if (stat(p, &st)) return 0;
    a->dwFileAttributes = S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    a->ftCreationTime = a->ftLastWriteTime = to_ft(&st.st_mtim); a->ftLastAccessTime = to_ft(&st.st_atim);
    a->nFileSizeLow = (DWORD)st.st_size; a->nFileSizeHigh = (DWORD)((uint64_t)st.st_size >> 32);
    return 1;
}
BOOL GetFileAttributesExA(const char *p, int level, void *out) { (void)level; return result(fill(REAL(p), out)); }
DWORD GetFileAttributesA(const char *p) { WIN32_FILE_ATTRIBUTE_DATA a; return GetFileAttributesExA(p, 0, &a) ? a.dwFileAttributes : INVALID_FILE_ATTRIBUTES; }
BOOL CreateDirectoryA(const char *p, void *sa) { (void)sa; return result(mkdir(REAL(p), 0755) == 0); }
BOOL RemoveDirectoryA(const char *p) { return result(rmdir(REAL(p)) == 0); }
BOOL DeleteFileA(const char *p) { return result(unlink(REAL(p)) == 0); }
BOOL MoveFileExA(const char *from, const char *to, DWORD flags) {
    const char *t = REAL(to);
    if (!(flags & MOVEFILE_REPLACE_EXISTING) && !access(t, F_OK)) { s_err = ERROR_ALREADY_EXISTS; return FALSE; }
    if (!result(rename(REAL(from), t) == 0)) return FALSE;
    if (flags & MOVEFILE_WRITE_THROUGH) {        /* the new name is on the disk too */
        char d[MAX_PATH * 2]; snprintf(d, sizeof(d), "%s", t);
        char *s = strrchr(d, '/'); if (s) *s = 0;
        const int fd = open(s ? d : ".", O_RDONLY | O_DIRECTORY); if (fd >= 0) { fsync(fd); close(fd); }
    }
    return TRUE;
}
BOOL CopyFileA(const char *from, const char *to, BOOL keep) {
    FILE *a = fopen(REAL(from), "rb"), *b = a ? fopen(REAL(to), keep ? "wbx" : "wb") : NULL;
    int ok = a && b;
    if (ok) { char t[65536]; size_t n; while ((n = fread(t, 1, sizeof(t), a)) > 0) ok &= fwrite(t, 1, n, b) == n; ok &= !ferror(a); }
    if (a) fclose(a);
    if (b) ok &= fclose(b) == 0;
    return result(ok);
}

typedef struct { char dir[MAX_PATH * 2]; char (*name)[256]; int n, i; } Find;
static int name_cmp(const void *a, const void *b) { const int c = strcasecmp(a, b); return c ? c : strcmp(a, b); }
static int wild(const char *p, const char *s) {
    for (; *p; p++, s++) {
        if (*p == '*') { do if (wild(p + 1, s)) return 1; while (*s++); return 0; }
        if (!*s || (*p != '?' && tolower((unsigned char)*p) != tolower((unsigned char)*s))) return 0;
    }
    return !*s;
}
BOOL FindNextFileA(HANDLE h, WIN32_FIND_DATAA *fd) {
    Find *f = h;
    while (f->i < f->n) {
        const char *nm = f->name[f->i++]; char p[MAX_PATH * 2 + 300]; WIN32_FILE_ATTRIBUTE_DATA a;
        snprintf(p, sizeof(p), "%s/%s", f->dir, nm);
        if (!fill(p, &a)) continue;              /* gone, or a link to nothing */
        memset(fd, 0, sizeof(*fd)); memcpy(fd, &a, sizeof(a)); snprintf(fd->cFileName, sizeof(fd->cFileName), "%s", nm);
        return TRUE;
    }
    return FALSE;
}
HANDLE FindFirstFileA(const char *pattern, WIN32_FIND_DATAA *fd) {
    char pat[MAX_PATH * 2]; snprintf(pat, sizeof(pat), "%s", pattern);
    for (char *p = pat; *p; p++) if (*p == '\\') *p = '/';
    char *s = strrchr(pat, '/'), *m = s ? s + 1 : pat; if (s) *s = 0;
    Find *f = calloc(1, sizeof(*f)); if (!f) return INVALID_HANDLE_VALUE;
    real(s ? (*pat ? pat : "/") : ".", f->dir, sizeof(f->dir));
    DIR *d = opendir(f->dir); struct dirent *de; int cap = 0;
    while (d && (de = readdir(d))) {
        if (!wild(m, de->d_name)) continue;
        if (f->n == cap) { void *q = realloc(f->name, (size_t)(cap = cap ? cap * 2 : 32) * 256); if (!q) break; f->name = q; }
        snprintf(f->name[f->n++], 256, "%s", de->d_name);
    }
    if (d) closedir(d);
    if (f->n) qsort(f->name, (size_t)f->n, 256, name_cmp);
    if (FindNextFileA(f, fd)) return f;
    FindClose(f); errno = ENOENT; result(0); return INVALID_HANDLE_VALUE;
}
BOOL FindClose(HANDLE h) { Find *f = h; if (!f || h == INVALID_HANDLE_VALUE) return FALSE; free(f->name); free(f); return TRUE; }

/* ---- clocks ------------------------------------------------------------------------------ */

static uint64_t now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }
void Sleep(DWORD ms) { struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000 }; if (!ms) sched_yield(); else while (nanosleep(&t, &t) && errno == EINTR) {} }
ULONGLONG GetTickCount64(void) { return now_ns() / 1000000; }
DWORD GetTickCount(void) { return (DWORD)GetTickCount64(); }
BOOL QueryPerformanceCounter(LARGE_INTEGER *t) { t->QuadPart = (LONGLONG)now_ns(); return TRUE; }
BOOL QueryPerformanceFrequency(LARGE_INTEGER *f) { f->QuadPart = 1000000000ll; return TRUE; }
clock_t sr_clock(void) { static uint64_t t0; if (!t0) t0 = now_ns(); return (clock_t)((now_ns() - t0) / 1000u) * (CLOCKS_PER_SEC / 1000000); }
void GetSystemTimeAsFileTime(FILETIME *ft) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); *ft = to_ft(&t); }
static uint64_t ft64(const FILETIME *f) { return ((uint64_t)f->dwHighDateTime << 32) | f->dwLowDateTime; }
BOOL FileTimeToLocalFileTime(const FILETIME *utc, FILETIME *local) {
    const time_t t = (time_t)(ft64(utc) / 10000000ull) - 11644473600ll; struct tm tm; localtime_r(&t, &tm);
    const uint64_t v = ft64(utc) + (uint64_t)((int64_t)tm.tm_gmtoff * 10000000ll);
    local->dwLowDateTime = (DWORD)v; local->dwHighDateTime = (DWORD)(v >> 32); return TRUE;
}
BOOL FileTimeToSystemTime(const FILETIME *ft, SYSTEMTIME *st) {
    const uint64_t v = ft64(ft); const time_t t = (time_t)(v / 10000000ull) - 11644473600ll; struct tm tm;
    if (v >> 63 || !gmtime_r(&t, &tm)) return FALSE;
    *st = (SYSTEMTIME){ (WORD)(tm.tm_year + 1900), (WORD)(tm.tm_mon + 1), (WORD)tm.tm_wday, (WORD)tm.tm_mday, (WORD)tm.tm_hour,
                        (WORD)tm.tm_min, (WORD)tm.tm_sec, (WORD)(v / 10000 % 1000) };
    return TRUE;
}
void GetLocalTime(SYSTEMTIME *st) { FILETIME u, l; GetSystemTimeAsFileTime(&u); FileTimeToLocalFileTime(&u, &l); FileTimeToSystemTime(&l, st); }
LONG CompareFileTime(const FILETIME *a, const FILETIME *b) { const uint64_t x = ft64(a), y = ft64(b); return x < y ? -1 : x > y; }

/* ---- threads and events ------------------------------------------------------------------ */

typedef struct { int thread; pthread_mutex_t m; pthread_cond_t c; int set, manual; } Obj;   /* thread: only a token, never waited for */
typedef struct { DWORD (*fn)(LPVOID); LPVOID arg; } Start;
static void *thread_main(void *p) { Start s = *(Start *)p; free(p); s.fn(s.arg); return NULL; }
HANDLE CreateThread(void *sa, SIZE_T stack, DWORD (*fn)(LPVOID), LPVOID arg, DWORD flags, DWORD *id) {
    (void)sa; (void)stack; (void)flags; (void)id;
    Start *s = malloc(sizeof(*s)); Obj *o = calloc(1, sizeof(*o)); pthread_t t;
    if (!s || !o) { free(s); free(o); return NULL; }
    s->fn = fn; s->arg = arg; o->thread = 1;
    if (pthread_create(&t, NULL, thread_main, s)) { free(s); free(o); return NULL; }
    pthread_detach(t); return o;
}
HANDLE CreateEventA(void *sa, BOOL manual, BOOL set, const char *name) {
    (void)sa; (void)name;
    Obj *o = calloc(1, sizeof(*o)); if (!o) return NULL;
    pthread_condattr_t a; pthread_condattr_init(&a); pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_mutex_init(&o->m, NULL); pthread_cond_init(&o->c, &a); o->manual = manual; o->set = set;
    return o;
}
BOOL SetEvent(HANDLE h) { Obj *o = h; pthread_mutex_lock(&o->m); o->set = 1; pthread_cond_signal(&o->c); pthread_mutex_unlock(&o->m); return TRUE; }
DWORD WaitForSingleObject(HANDLE h, DWORD ms) {
    Obj *o = h; if (!o || o->thread) return 0xFFFFFFFFu;
    const uint64_t at = now_ns() + (uint64_t)ms * 1000000ull; const struct timespec t = { (time_t)(at / 1000000000ull), (long)(at % 1000000000ull) };
    pthread_mutex_lock(&o->m);
    int r = 0;
    while (!o->set && !r) r = ms == INFINITE ? pthread_cond_wait(&o->c, &o->m) : pthread_cond_timedwait(&o->c, &o->m, &t);
    const int got = o->set; if (got && !o->manual) o->set = 0;
    pthread_mutex_unlock(&o->m);
    return got ? 0 : 258;
}
BOOL CloseHandle(HANDLE h) { Obj *o = h; if (!o) return FALSE; if (!o->thread) { pthread_cond_destroy(&o->c); pthread_mutex_destroy(&o->m); } free(o); return TRUE; }
void InitializeCriticalSection(CRITICAL_SECTION *c) {
    pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(c, &a);
}

/* ---- fibers ------------------------------------------------------------------------------ */

typedef struct Fiber { void *sp, *stack; size_t size; void (*fn)(void *); void *arg; } Fiber;
static __thread Fiber *s_fiber;
void sr_fiber_swap(void **save, void *to);        /* the registers a call keeps, and the stack */
void sr_fiber_entry(void);
__asm__(".text\n.globl sr_fiber_swap\n.type sr_fiber_swap,@function\nsr_fiber_swap:\n"
        "  pushq %rbp\n  pushq %rbx\n  pushq %r12\n  pushq %r13\n  pushq %r14\n  pushq %r15\n"
        "  subq $8, %rsp\n  stmxcsr (%rsp)\n  fnstcw 4(%rsp)\n"
        "  movq %rsp, (%rdi)\n  movq %rsi, %rsp\n"
        "  ldmxcsr (%rsp)\n  fldcw 4(%rsp)\n  addq $8, %rsp\n"
        "  popq %r15\n  popq %r14\n  popq %r13\n  popq %r12\n  popq %rbx\n  popq %rbp\n  ret\n"
        ".size sr_fiber_swap,.-sr_fiber_swap\n"
        ".globl sr_fiber_entry\n.type sr_fiber_entry,@function\nsr_fiber_entry:\n  xorl %ebp, %ebp\n  call sr_fiber_main\n  ud2\n"
        ".size sr_fiber_entry,.-sr_fiber_entry\n");
__attribute__((used, visibility("hidden"))) void sr_fiber_main(void) { Fiber *f = s_fiber; f->fn(f->arg); _exit(3); }   /* sched.c's never return */
void *ConvertThreadToFiber(void *arg) { Fiber *f = calloc(1, sizeof(*f)); if (f) f->arg = arg; return s_fiber = f; }
void *CreateFiberEx(SIZE_T commit, SIZE_T reserve, DWORD flags, void (*fn)(void *), void *arg) {
    (void)commit; (void)flags;
    Fiber *f = calloc(1, sizeof(*f)); if (!f) return NULL;
    f->size = reserve; f->fn = fn; f->arg = arg;
    f->stack = mmap(NULL, reserve, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_STACK, -1, 0);
    if (f->stack == MAP_FAILED) { free(f); return NULL; }
    mprotect(f->stack, 65536, PROT_NONE);         /* too deep: a crash here, not somebody else's memory */
    uint64_t *sp = (uint64_t *)((char *)f->stack + reserve) - 2;   /* a 16-byte aligned stack once "ret" took the entry */
    *--sp = (uint64_t)(uintptr_t)sr_fiber_entry;
    for (int i = 0; i < 6; i++) *--sp = 0;
    sp--; uint32_t mx; uint16_t cw; __asm__("stmxcsr %0\n fnstcw %1" : "=m"(mx), "=m"(cw));
    ((uint32_t *)sp)[0] = mx; ((uint32_t *)sp)[1] = cw;
    f->sp = sp; return f;
}
void SwitchToFiber(void *p) { Fiber *from = s_fiber, *to = p; s_fiber = to; sr_fiber_swap(&from->sp, to->sp); }
void DeleteFiber(void *p) { Fiber *f = p; if (f->stack) munmap(f->stack, f->size); free(f); }

/* ---- messages and text ------------------------------------------------------------------- */

int MessageBoxA(void *owner, const char *text, const char *title, UINT flags) {
    (void)owner;
    fprintf(stderr, "%s: %s\n", title, text);
    const int yn = (flags & 0xF) == MB_YESNO, second = (flags & MB_DEFBUTTON2) != 0;
    const SDL_MessageBoxButtonData b[2] = { { second ? 0 : SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, IDYES, "Yes" },
        { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT | (second ? SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT : 0), IDNO, "No" } },
        ok = { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, IDOK, "OK" };
    const SDL_MessageBoxData d = { (flags & 0x70) == MB_ICONERROR ? SDL_MESSAGEBOX_ERROR : (flags & 0x70) == MB_ICONWARNING ?
        SDL_MESSAGEBOX_WARNING : SDL_MESSAGEBOX_INFORMATION, NULL, title, text, yn ? 2 : 1, yn ? b : &ok, NULL };
    int r = yn ? IDNO : IDOK;
    SDL_ShowMessageBox(&d, &r);
    return r == -1 ? (yn ? IDNO : IDOK) : r;
}
int MultiByteToWideChar(UINT cp, DWORD flags, const char *str, int n, WCHAR *out, int cap) {
    (void)flags; const unsigned char *s = (const unsigned char *)str; const size_t len = n < 0 ? strlen(str) + 1 : (size_t)n; int k = 0;
    for (size_t i = 0; i < len; ) {
        uint32_t c = s[i++]; const int more = c < 0x80 ? 0 : cp != CP_UTF8 ? -1 : c >= 0xC2 && c < 0xE0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -2;
        if (more == -2) return 0;
        if (more == -1) c = '?';
        if (more > 0) {
            c &= 0x3Fu >> more;
            for (int j = 0; j < more; j++) { if (i >= len || (s[i] & 0xC0) != 0x80) return 0; c = c << 6 | (s[i++] & 0x3Fu); }
            if (c < (more == 2 ? 0x800u : more == 3 ? 0x10000u : 0x80u) || (c >= 0xD800 && c < 0xE000) || c > 0x10FFFF) return 0;
        }
        if (cap) { if (k >= cap) return 0; out[k] = (WCHAR)c; }
        k++;
    }
    return k;
}
WORD GetUserDefaultUILanguage(void) {
    static const char *const v[] = { "LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG" };
    for (int i = 0; i < 4; i++) {
        const char *e = getenv(v[i]); if (!e || !*e) continue;
        if (strncasecmp(e, "zh", 2)) return 0x0409;
        return strcasestr(e, "TW") || strcasestr(e, "HK") || strcasestr(e, "Hant") ? 0x0404 : 0x0804;
    }
    return 0x0409;
}

/* ---- waveOut ----------------------------------------------------------------------------- */
/* audio.c hands over blocks; SDL's audio thread takes the next one whenever the device runs low
 * and the block is "done" then. SDL moves the stream to the new default device by itself. */
struct WaveOut { SDL_AudioStream *st; HANDLE event; WAVEHDR *head, *tail; };
static void SDLCALL wave_more(void *user, SDL_AudioStream *st, int more, int total) {
    struct WaveOut *w = user; (void)total;
    int took = 0;
    while (more > 0 && w->head) {                 /* SDL holds the stream's lock here */
        WAVEHDR *h = w->head; if (!(w->head = h->next)) w->tail = NULL;
        SDL_PutAudioStreamData(st, h->lpData, (int)h->dwBufferLength); more -= (int)h->dwBufferLength;
        __atomic_fetch_or(&h->dwFlags, WHDR_DONE, __ATOMIC_SEQ_CST); took = 1;
    }
    if (took) SetEvent(w->event);
}
UINT waveOutOpen(HWAVEOUT *out, UINT dev, const WAVEFORMATEX *wf, DWORD_PTR event, DWORD_PTR inst, DWORD flags) {
    (void)dev; (void)inst; (void)flags;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return 1;
    struct WaveOut *w = calloc(1, sizeof(*w)); if (!w) return 1;
    const SDL_AudioSpec sp = { SDL_AUDIO_S16LE, wf->nChannels, (int)wf->nSamplesPerSec };
    w->event = (HANDLE)event;
    w->st = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &sp, wave_more, w);
    if (!w->st) { fprintf(stderr, "audio: %s\n", SDL_GetError()); free(w); SDL_QuitSubSystem(SDL_INIT_AUDIO); return 1; }
    SDL_ResumeAudioStreamDevice(w->st);
    *out = w; return MMSYSERR_NOERROR;
}
UINT waveOutWrite(HWAVEOUT w, WAVEHDR *h, UINT size) {
    (void)size; SDL_LockAudioStream(w->st);
    h->next = NULL; if (w->tail) w->tail->next = h; else w->head = h;
    w->tail = h; SDL_UnlockAudioStream(w->st);
    return MMSYSERR_NOERROR;
}
UINT waveOutReset(HWAVEOUT w) { SDL_LockAudioStream(w->st); w->head = w->tail = NULL; SDL_UnlockAudioStream(w->st); return MMSYSERR_NOERROR; }
UINT waveOutClose(HWAVEOUT w) { SDL_DestroyAudioStream(w->st); free(w); SDL_QuitSubSystem(SDL_INIT_AUDIO); return MMSYSERR_NOERROR; }
