/* Linux: the small part of the Windows API the runtime uses (files, threads, clocks, fibers,
 * waveOut), so its source stays the same for both systems. Included in front of every runtime
 * file (-include). Implemented in compat.c; what is really different (text, PNG, movies, the
 * update check, system information) has its own #ifdef _WIN32 in the file concerned. */
#ifndef SR_LINUX_H
#define SR_LINUX_H
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>
#include <pthread.h>
#include <fcntl.h>
#include <sched.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int32_t BOOL, INT, LONG;         /* Windows' long has 32 bits */
typedef uint32_t DWORD, UINT, ULONG, UINT32;
typedef uint16_t WORD; typedef uint8_t BYTE; typedef int16_t SHORT;
typedef int64_t LONGLONG, LONG64; typedef uint64_t ULONGLONG, UINT64;
typedef uintptr_t UINT_PTR, ULONG_PTR, DWORD_PTR; typedef intptr_t INT_PTR, LONG_PTR;
typedef size_t SIZE_T;
typedef wchar_t WCHAR; typedef char *LPSTR; typedef void *LPVOID; typedef const char *LPCSTR;
typedef union { struct { DWORD LowPart; LONG HighPart; }; LONGLONG QuadPart; } LARGE_INTEGER;
#define WINAPI
#define CALLBACK
#define TRUE 1
#define FALSE 0
#define MAX_PATH 1024
#define INFINITE 0xFFFFFFFFu
#define __declspec(x) __attribute__((visibility("default")))

#define _stricmp strcasecmp
#define _strnicmp strncasecmp
#define _fileno fileno
#define _commit fsync
#define _fseeki64 fseeko
#define _ftelli64 ftello
int sr_putenv(const char *e);
#define _putenv sr_putenv

/* ---- files: "\" works like "/", names match in any case (saves and discs made on a PC), and
 * font/ and assets/ come from the program's own folder when the data folder has none ---- */
FILE *sr_fopen(const char *path, const char *mode);
const char *sr_share_dir(void);          /* <AppImage>/usr/share/t3b */
#ifndef SR_LINUX_IMPL
#define fopen sr_fopen
/* clock() is the time the program used on Linux, the time that went by on Windows */
clock_t sr_clock(void);
#define clock sr_clock
#endif

typedef void *HANDLE; typedef HANDLE HMODULE;
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFFu
#define FILE_ATTRIBUTE_DIRECTORY 0x10u
#define FILE_ATTRIBUTE_NORMAL 0x80u
#define ERROR_FILE_NOT_FOUND 2u
#define ERROR_DIR_NOT_EMPTY 145u
#define ERROR_ALREADY_EXISTS 183u
#define MOVEFILE_REPLACE_EXISTING 1u
#define MOVEFILE_WRITE_THROUGH 8u
typedef struct { DWORD dwLowDateTime, dwHighDateTime; } FILETIME;
typedef struct { WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; } SYSTEMTIME;
typedef struct { DWORD dwFileAttributes; FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime; DWORD nFileSizeHigh, nFileSizeLow; } WIN32_FILE_ATTRIBUTE_DATA;
typedef struct { DWORD dwFileAttributes; FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime; DWORD nFileSizeHigh, nFileSizeLow; char cFileName[256]; } WIN32_FIND_DATAA;
enum { GetFileExInfoStandard };
DWORD GetFileAttributesA(const char *p);
BOOL GetFileAttributesExA(const char *p, int level, void *out);
BOOL CreateDirectoryA(const char *p, void *sa);
BOOL RemoveDirectoryA(const char *p);
BOOL DeleteFileA(const char *p);
BOOL MoveFileExA(const char *from, const char *to, DWORD flags);
BOOL CopyFileA(const char *from, const char *to, BOOL fail_if_exists);
HANDLE FindFirstFileA(const char *pattern, WIN32_FIND_DATAA *fd);   /* sorted by name, as on NTFS */
BOOL FindNextFileA(HANDLE h, WIN32_FIND_DATAA *fd);
BOOL FindClose(HANDLE h);
#define _mkdir(p) (CreateDirectoryA((p), NULL) ? 0 : -1)
DWORD GetLastError(void);

/* ---- clocks ---- */
void Sleep(DWORD ms);
DWORD GetTickCount(void);
ULONGLONG GetTickCount64(void);
BOOL QueryPerformanceCounter(LARGE_INTEGER *t);
BOOL QueryPerformanceFrequency(LARGE_INTEGER *f);
void GetLocalTime(SYSTEMTIME *st);
void GetSystemTimeAsFileTime(FILETIME *ft);
BOOL FileTimeToLocalFileTime(const FILETIME *utc, FILETIME *local);
BOOL FileTimeToSystemTime(const FILETIME *ft, SYSTEMTIME *st);
LONG CompareFileTime(const FILETIME *a, const FILETIME *b);
#define timeBeginPeriod(ms) ((void)0)

/* ---- threads ---- */
#define THREAD_PRIORITY_BELOW_NORMAL (-1)
#define THREAD_PRIORITY_TIME_CRITICAL 15
HANDLE CreateThread(void *sa, SIZE_T stack, DWORD (*fn)(LPVOID), LPVOID arg, DWORD flags, DWORD *id);
#define SetThreadPriority(t, p) ((void)(t))     /* needs rights a player doesn't have */
HANDLE CreateEventA(void *sa, BOOL manual, BOOL set, const char *name);
BOOL SetEvent(HANDLE h);
DWORD WaitForSingleObject(HANDLE h, DWORD ms);
BOOL CloseHandle(HANDLE h);
typedef pthread_mutex_t CRITICAL_SECTION, SRWLOCK; typedef pthread_cond_t CONDITION_VARIABLE;
#define SRWLOCK_INIT PTHREAD_MUTEX_INITIALIZER
#define CONDITION_VARIABLE_INIT PTHREAD_COND_INITIALIZER
void InitializeCriticalSection(CRITICAL_SECTION *c);   /* recursive */
#define EnterCriticalSection pthread_mutex_lock
#define LeaveCriticalSection pthread_mutex_unlock
#define AcquireSRWLockExclusive pthread_mutex_lock
#define ReleaseSRWLockExclusive pthread_mutex_unlock
#define SleepConditionVariableSRW(cv, l, ms, f) pthread_cond_wait((cv), (l))
#define WakeConditionVariable pthread_cond_signal
#define InterlockedExchange(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedIncrement(p) __atomic_add_fetch((p), 1, __ATOMIC_SEQ_CST)
#define InterlockedIncrement64 InterlockedIncrement
#define InterlockedDecrement(p) __atomic_sub_fetch((p), 1, __ATOMIC_SEQ_CST)
#define InterlockedOr(p, v) __atomic_fetch_or((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedCompareExchange(p, v, old) __sync_val_compare_and_swap((p), (old), (v))

/* ---- fibers (sched.c) ---- */
void *ConvertThreadToFiber(void *arg);
void *CreateFiberEx(SIZE_T commit, SIZE_T reserve, DWORD flags, void (*fn)(void *), void *arg);
void SwitchToFiber(void *f);
void DeleteFiber(void *f);

/* ---- messages, text ---- */
#define MB_OK 0u
#define MB_YESNO 4u
#define MB_ICONERROR 0x10u
#define MB_ICONWARNING 0x30u
#define MB_ICONINFORMATION 0x40u
#define MB_DEFBUTTON2 0x100u
#define IDOK 1
#define IDYES 6
#define IDNO 7
int MessageBoxA(void *owner, const char *text, const char *title, UINT flags);
#define CP_ACP 0u
#define CP_UTF8 65001u
#define MB_ERR_INVALID_CHARS 8u
int MultiByteToWideChar(UINT cp, DWORD flags, const char *s, int n, WCHAR *out, int cap);   /* to UTF-32 */
WORD GetUserDefaultUILanguage(void);     /* from LANGUAGE / LC_ALL / LC_MESSAGES / LANG */
#define PRIMARYLANGID(l) ((WORD)(l) & 0x3FF)
#define LANG_CHINESE 4

/* ---- waveOut (audio.c), on SDL3 ---- */
typedef struct WAVEHDR { LPSTR lpData; DWORD dwBufferLength; volatile DWORD dwFlags; struct WAVEHDR *next; } WAVEHDR;
typedef struct { WORD wFormatTag, nChannels; DWORD nSamplesPerSec, nAvgBytesPerSec; WORD nBlockAlign, wBitsPerSample, cbSize; } WAVEFORMATEX;
typedef struct WaveOut *HWAVEOUT;
#define WAVE_FORMAT_PCM 1
#define WAVE_MAPPER 0xFFFFFFFFu
#define CALLBACK_EVENT 0x50000u
#define WHDR_DONE 1u
#define MMSYSERR_NOERROR 0u
UINT waveOutOpen(HWAVEOUT *w, UINT dev, const WAVEFORMATEX *wf, DWORD_PTR event, DWORD_PTR inst, DWORD flags);
UINT waveOutWrite(HWAVEOUT w, WAVEHDR *h, UINT size);
UINT waveOutReset(HWAVEOUT w);
UINT waveOutClose(HWAVEOUT w);
#define waveOutPrepareHeader(w, h, n) ((void)0)
#define waveOutUnprepareHeader(w, h, n) ((void)0)

/* ---- sockets (ctrl_server.c) ---- */
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
typedef int SOCKET; typedef struct { int unused; } WSADATA;
#define MAKEWORD(a, b) 0
#define WSAStartup(v, w) ((void)(w), 0)
#define INVALID_SOCKET (-1)
#define closesocket close

/* ---- text drawing for the menus and the start window (text_ft.c, FreeType) ---- */
int  sr_text_width(const wchar_t *t, int n, int px, int bold);
/* Draw n letters with their line's top left corner at x, y into BGRX pixels; returns the new x. */
int  sr_text_draw(uint32_t *p, int w, int h, int x, int y, const wchar_t *t, int n, int px, int bold, uint32_t rgb);
int  sr_text_height(int px);

#ifdef __cplusplus
}
#endif
#endif
