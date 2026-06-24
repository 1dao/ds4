/* ds4_compat.h — Windows / MinGW64 compatibility shim for DwarfStar.
 *
 * This header is force-included (gcc -include ds4_compat.h) on Windows builds.
 * It supplies the POSIX pieces MinGW-w64 lacks so the CPU build of ds4 compiles
 * and the single-machine engine + HTTP server work:
 *
 *   - <sys/mman.h>  mmap/munmap/mlock/munlock/msync via Win32 file mappings
 *   - <sys/file.h>  flock via LockFileEx
 *   - sysconf/getpagesize/usleep
 *   - <fcntl.h>     O_NONBLOCK / F_GETFL etc. + a no-op fcntl()
 *   - Winsock2 in place of the BSD socket headers plus ds4_sock_* helpers
 *     (sys/socket.h, netinet, arpa/inet.h, netdb.h, poll.h) used by the server
 *   - process / wait / termios stubs for the parts that are compiled but
 *     unsupported on Windows (distributed inference, the Chrome web tool)
 *
 * On non-Windows targets this header is a no-op, so it is harmless if included
 * (or force-included) anywhere.
 */
#ifndef DS4_COMPAT_H
#define DS4_COMPAT_H

#ifdef _WIN32

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601 /* Windows 7: WSAPoll, inet_pton/inet_ntop */
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

/* MSVC: provide ssize_t and force 64-bit off_t BEFORE any CRT header defines
 * them (MSVC ignores _FILE_OFFSET_BITS). MinGW already has these. */
#if defined(_MSC_VER)
#ifndef _SSIZE_T_DEFINED
#define _SSIZE_T_DEFINED
typedef __int64 ssize_t;
#endif
#ifndef _OFF_T_DEFINED
#define _OFF_T_DEFINED
typedef __int64 _off_t;
typedef __int64 off_t;
#endif
/* GCC thread-local keyword used in ds4.c -> MSVC equivalent. */
#define __thread __declspec(thread)
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <process.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <errno.h>
#include <time.h>
#include <signal.h>
#include <direct.h>
#include <sys/types.h>
#include <sys/stat.h>

/* MSVC: route stat()/fstat() and ftello()/fseeko() to their 64-bit forms so
 * >2GB GGUF files map and seek correctly. Defined AFTER <sys/stat.h> so the
 * header's own (32-bit) struct/function declarations stay intact; subsequent
 * source-level uses of `struct stat`/stat/fstat then pick up `_stat64`. */
#if defined(_MSC_VER)
#define stat   _stat64
#define fstat  _fstat64
#define ftello _ftelli64
#define fseeko _fseeki64
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ===================================================================== */
/* <sys/mman.h>                                                           */
/* ===================================================================== */
#define PROT_NONE  0x0
#define PROT_READ  0x1
#define PROT_WRITE 0x2
#define PROT_EXEC  0x4

#define MAP_FILE      0x00
#define MAP_SHARED    0x01
#define MAP_PRIVATE   0x02
#define MAP_ANONYMOUS 0x20
#define MAP_ANON      MAP_ANONYMOUS
#define MAP_NORESERVE 0x40
#define MAP_FAILED    ((void *)-1)

/* Both file-backed and anonymous mappings go through CreateFileMapping so a
 * single munmap (UnmapViewOfFile) works for either. The mapping handle is
 * closed immediately; the live view keeps the section alive. */
static inline void *mmap(void *addr, size_t length, int prot, int flags,
                         int fd, long long offset) {
    (void)addr;
    DWORD fl_protect, dw_access;

    if (prot & PROT_WRITE) {
        if (flags & MAP_PRIVATE) {
            fl_protect = PAGE_WRITECOPY;
            dw_access  = FILE_MAP_COPY;
        } else {
            fl_protect = PAGE_READWRITE;
            dw_access  = FILE_MAP_WRITE;
        }
    } else {
        fl_protect = PAGE_READONLY;
        dw_access  = FILE_MAP_READ;
    }

    HANDLE h = (flags & MAP_ANONYMOUS) ? INVALID_HANDLE_VALUE
                                       : (HANDLE)_get_osfhandle(fd);
    if (!(flags & MAP_ANONYMOUS) && h == INVALID_HANDLE_VALUE) {
        errno = EBADF;
        return MAP_FAILED;
    }

    unsigned long long maxsize = (unsigned long long)offset + (unsigned long long)length;
    HANDLE fm = CreateFileMappingA(h, NULL, fl_protect,
                                   (DWORD)(maxsize >> 32),
                                   (DWORD)(maxsize & 0xFFFFFFFFu), NULL);
    if (fm == NULL) {
        errno = ENOMEM;
        return MAP_FAILED;
    }

    void *map = MapViewOfFile(fm, dw_access,
                              (DWORD)((unsigned long long)offset >> 32),
                              (DWORD)((unsigned long long)offset & 0xFFFFFFFFu),
                              length);
    CloseHandle(fm);
    if (map == NULL) {
        errno = ENOMEM;
        return MAP_FAILED;
    }
    return map;
}

static inline int munmap(void *addr, size_t length) {
    (void)length;
    return UnmapViewOfFile(addr) ? 0 : -1;
}

static inline int mlock(const void *addr, size_t len) {
    return VirtualLock((LPVOID)addr, len) ? 0 : -1;
}

static inline int munlock(const void *addr, size_t len) {
    return VirtualUnlock((LPVOID)addr, len) ? 0 : -1;
}

static inline int msync(void *addr, size_t len, int flags) {
    (void)flags;
    return FlushViewOfFile(addr, len) ? 0 : -1;
}
#define MS_ASYNC      1
#define MS_SYNC       2
#define MS_INVALIDATE 4

/* posix_madvise is intentionally NOT provided and POSIX_MADV_WILLNEED is left
 * undefined, so the guarded prefetch blocks in ds4.c compile out. */

/* ===================================================================== */
/* <sys/file.h>  flock                                                   */
/* ===================================================================== */
#define LOCK_SH 1
#define LOCK_EX 2
#define LOCK_NB 4
#define LOCK_UN 8

static inline int flock(int fd, int operation) {
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    if (h == INVALID_HANDLE_VALUE) {
        errno = EBADF;
        return -1;
    }
    OVERLAPPED ov;
    memset(&ov, 0, sizeof(ov));
    if (operation & LOCK_UN) {
        return UnlockFileEx(h, 0, MAXDWORD, MAXDWORD, &ov) ? 0 : -1;
    }
    DWORD f = 0;
    if (operation & LOCK_EX) f |= LOCKFILE_EXCLUSIVE_LOCK;
    if (operation & LOCK_NB) f |= LOCKFILE_FAIL_IMMEDIATELY;
    if (!LockFileEx(h, f, 0, MAXDWORD, MAXDWORD, &ov)) {
        errno = EWOULDBLOCK;
        return -1;
    }
    return 0;
}

/* ===================================================================== */
/* sysconf / page size / usleep                                          */
/* ===================================================================== */
#ifndef _SC_PAGESIZE
#define _SC_PAGESIZE 1
#endif
#ifndef _SC_PAGE_SIZE
#define _SC_PAGE_SIZE _SC_PAGESIZE
#endif
#ifndef _SC_NPROCESSORS_ONLN
#define _SC_NPROCESSORS_ONLN 2
#endif
#ifndef _SC_NPROCESSORS_CONF
#define _SC_NPROCESSORS_CONF 3
#endif
#ifndef _SC_PHYS_PAGES
#define _SC_PHYS_PAGES 4
#endif

static inline long sysconf(int name) {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    switch (name) {
        case _SC_PAGESIZE:
            return (long)si.dwPageSize;
        case _SC_NPROCESSORS_ONLN:
        case _SC_NPROCESSORS_CONF:
            return (long)si.dwNumberOfProcessors;
        case _SC_PHYS_PAGES: {
            MEMORYSTATUSEX ms;
            ms.dwLength = sizeof(ms);
            if (GlobalMemoryStatusEx(&ms))
                return (long)(ms.ullTotalPhys / si.dwPageSize);
            return -1;
        }
        default:
            return -1;
    }
}

static inline int getpagesize(void) {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    return (int)si.dwPageSize;
}

/* POSIX file-permission bits are meaningless on Windows; accept and ignore. */
static inline int fchmod(int fd, int mode) { (void)fd; (void)mode; return 0; }

static inline int usleep(unsigned int usec) {
    /* Round up to the nearest millisecond. */
    Sleep((usec + 999u) / 1000u);
    return 0;
}

/* ===================================================================== */
/* Positional / fd I/O and temp files (large-file aware)                 */
/* ===================================================================== */
/* ReadFile/WriteFile with an explicit OVERLAPPED offset do not disturb the
 * file pointer, matching pread/pwrite semantics, and take a 64-bit offset. */
static inline ssize_t pread(int fd, void *buf, size_t count, long long offset) {
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    if (h == INVALID_HANDLE_VALUE) { errno = EBADF; return -1; }
    OVERLAPPED ov;
    memset(&ov, 0, sizeof(ov));
    ov.Offset     = (DWORD)((unsigned long long)offset & 0xFFFFFFFFu);
    ov.OffsetHigh = (DWORD)((unsigned long long)offset >> 32);
    DWORD got = 0;
    if (!ReadFile(h, buf, (DWORD)count, &got, &ov)) {
        if (GetLastError() == ERROR_HANDLE_EOF) return 0;
        errno = EIO;
        return -1;
    }
    return (ssize_t)got;
}

static inline ssize_t pwrite(int fd, const void *buf, size_t count, long long offset) {
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    if (h == INVALID_HANDLE_VALUE) { errno = EBADF; return -1; }
    OVERLAPPED ov;
    memset(&ov, 0, sizeof(ov));
    ov.Offset     = (DWORD)((unsigned long long)offset & 0xFFFFFFFFu);
    ov.OffsetHigh = (DWORD)((unsigned long long)offset >> 32);
    DWORD put = 0;
    if (!WriteFile(h, buf, (DWORD)count, &put, &ov)) {
        errno = EIO;
        return -1;
    }
    return (ssize_t)put;
}

static inline int dprintf(int fd, const char *fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n < 0) return -1;
    if (n >= (int)sizeof(buf)) n = (int)sizeof(buf) - 1;
    return (int)_write(fd, buf, (unsigned)n);
}

/* mkstemp: provided by MinGW-w64's stdlib.h; MSVC needs a shim. */
#if defined(_MSC_VER)
static inline int mkstemp(char *tmpl) {
    if (_mktemp_s(tmpl, strlen(tmpl) + 1) != 0) {
        errno = EINVAL;
        return -1;
    }
    return _open(tmpl, _O_RDWR | _O_CREAT | _O_EXCL | _O_BINARY,
                 _S_IREAD | _S_IWRITE);
}
#endif

/* macOS-only clock id used by ds4_eval; fall back to the monotonic clock. */
#ifndef CLOCK_UPTIME_RAW
#define CLOCK_UPTIME_RAW CLOCK_MONOTONIC
#endif

/* localtime_r via the CRT's localtime_s (note its reversed argument order). */
static inline struct tm *localtime_r(const time_t *timep, struct tm *result) {
    if (!timep || !result) return NULL;
    if (localtime_s(result, timep) != 0) return NULL;
    return result;
}

#ifndef PATH_MAX
#define PATH_MAX 1024
#endif
#ifndef SSIZE_MAX
#define SSIZE_MAX ((ssize_t)(((size_t)-1) >> 1))
#endif

#if defined(_MSC_VER)
typedef unsigned int useconds_t;
#ifndef _MODE_T_DEFINED
#define _MODE_T_DEFINED
typedef unsigned short mode_t;
#endif
#ifndef umask
#define umask(m) _umask(m)
#endif
/* POSIX permission bits (Windows only honors user read/write). Values exist so
 * umask()/fchmod() calls compile; the group/other bits are effectively ignored. */
#ifndef S_IRUSR
#define S_IRUSR 0400
#define S_IWUSR 0200
#define S_IXUSR 0100
#define S_IRWXU 0700
#define S_IRGRP 0040
#define S_IWGRP 0020
#define S_IXGRP 0010
#define S_IRWXG 0070
#define S_IROTH 0004
#define S_IWOTH 0002
#define S_IXOTH 0001
#define S_IRWXO 0007
#endif
#endif /* _MSC_VER */

/* MSVC has no clock_gettime/gettimeofday/CLOCK_*; MinGW provides them. */
#if defined(_MSC_VER)
#ifndef CLOCK_REALTIME
#define CLOCK_REALTIME  0
#define CLOCK_MONOTONIC 1
typedef int clockid_t;
#endif

static inline int clock_gettime(int clk_id, struct timespec *ts) {
    if (!ts) return -1;
    if (clk_id == CLOCK_MONOTONIC) {
        static LARGE_INTEGER freq;
        LARGE_INTEGER now;
        if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&now);
        ts->tv_sec  = (time_t)(now.QuadPart / freq.QuadPart);
        ts->tv_nsec = (long)(((now.QuadPart % freq.QuadPart) * 1000000000LL) / freq.QuadPart);
    } else {
        FILETIME ft;
        ULARGE_INTEGER u;
        GetSystemTimeAsFileTime(&ft);
        u.LowPart = ft.dwLowDateTime;
        u.HighPart = ft.dwHighDateTime;
        unsigned long long t = u.QuadPart - 116444736000000000ULL; /* FILETIME -> Unix, 100ns */
        ts->tv_sec  = (time_t)(t / 10000000ULL);
        ts->tv_nsec = (long)((t % 10000000ULL) * 100);
    }
    return 0;
}

static inline int nanosleep(const struct timespec *req, struct timespec *rem) {
    (void)rem;
    if (!req) return -1;
    Sleep((DWORD)((unsigned long long)req->tv_sec * 1000ULL +
                  (unsigned long long)req->tv_nsec / 1000000ULL));
    return 0;
}

struct timezone { int tz_minuteswest; int tz_dsttime; };
static inline int gettimeofday(struct timeval *tv, void *tz) {
    (void)tz;
    if (!tv) return -1;
    FILETIME ft;
    ULARGE_INTEGER u;
    GetSystemTimeAsFileTime(&ft);
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    unsigned long long t = u.QuadPart - 116444736000000000ULL;
    tv->tv_sec  = (long)(t / 10000000ULL);
    tv->tv_usec = (long)((t % 10000000ULL) / 10);
    return 0;
}
#endif /* _MSC_VER */

/* ===================================================================== */
/* <fcntl.h>  flags + no-op fcntl()                                      */
/* ===================================================================== */
#ifndef O_NONBLOCK
#define O_NONBLOCK 0x4000
#endif
#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif
#ifndef F_GETFD
#define F_GETFD 1
#endif
#ifndef F_SETFD
#define F_SETFD 2
#endif
#ifndef F_GETFL
#define F_GETFL 3
#endif
#ifndef F_SETFL
#define F_SETFL 4
#endif
#ifndef FD_CLOEXEC
#define FD_CLOEXEC 1
#endif

/* No-op: real non-blocking sockets use ioctlsocket(FIONBIO) at the server
 * call sites (see ds4_sock_set_nonblocking). */
static inline int fcntl(int fd, int cmd, ...) {
    (void)fd;
    (void)cmd;
    return 0;
}

/* ===================================================================== */
/* Sockets (Winsock2)                                                    */
/* ===================================================================== */
#ifndef SHUT_RD
#define SHUT_RD SD_RECEIVE
#endif
#ifndef SHUT_WR
#define SHUT_WR SD_SEND
#endif
#ifndef SHUT_RDWR
#define SHUT_RDWR SD_BOTH
#endif
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif
#ifndef MSG_DONTWAIT
#define MSG_DONTWAIT 0
#endif

typedef int socklen_t_compat;
#ifndef nfds_t
typedef unsigned long nfds_t;
#endif

/* poll() -> WSAPoll(). winsock2 supplies struct pollfd and POLLIN/POLLOUT
 * when _WIN32_WINNT >= 0x0600. */
#ifndef poll
#define poll(fds, nfds, timeout) WSAPoll((fds), (ULONG)(nfds), (INT)(timeout))
#endif

/* <sys/un.h> placeholder so references compile (AF_UNIX is unsupported). */
#ifndef AF_UNIX
#define AF_UNIX 1
#endif
struct sockaddr_un {
    short sun_family;
    char  sun_path[108];
};

/* Winsock keeps socket errors out of errno; ds4_sock_errno() unifies them. */
static inline int ds4_sock_errno(void) {
    return WSAGetLastError();
}

static inline int ds4_sock_would_block(void) {
    int e = WSAGetLastError();
    return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS || e == WSAEINTR;
}

static inline int ds4_closesocket(int fd) {
    return closesocket((SOCKET)fd);
}

static inline int ds4_sock_set_nonblocking(int fd) {
    unsigned long mode = 1;
    return ioctlsocket((SOCKET)fd, FIONBIO, &mode);
}

static inline int ds4_sock_set_blocking(int fd) {
    unsigned long mode = 0;
    return ioctlsocket((SOCKET)fd, FIONBIO, &mode);
}

static inline int ds4_net_init(void) {
    WSADATA wsa;
    return WSAStartup(MAKEWORD(2, 2), &wsa);
}

static inline void ds4_net_cleanup(void) {
    WSACleanup();
}

/* Run WSAStartup before main() in every binary, so the HTTP server's socket
 * calls work without editing any main(). The hook is registered per
 * translation unit with internal linkage (each TU that includes this header
 * gets its own); WSAStartup is reference-counted and the OS releases
 * everything at process exit, so the duplicate calls are harmless. */
static void ds4_winsock_autostart(void) {
    WSADATA wsa;
    (void)WSAStartup(MAKEWORD(2, 2), &wsa);
}
#if defined(_MSC_VER)
#pragma section(".CRT$XCU", read)
__declspec(allocate(".CRT$XCU"))
static void (*ds4_winsock_autostart_ptr)(void) = ds4_winsock_autostart;
#elif defined(__GNUC__)
__attribute__((constructor))
static void ds4_winsock_autostart_ctor(void) { ds4_winsock_autostart(); }
#endif

/* ===================================================================== */
/* <sys/wait.h>  (process control unsupported on Windows)                */
/* ===================================================================== */
#ifndef WNOHANG
#define WNOHANG 1
#endif
#ifndef WIFEXITED
#define WIFEXITED(s)   (1)
#define WEXITSTATUS(s) ((s) & 0xff)
#define WIFSIGNALED(s) (0)
#define WTERMSIG(s)    (0)
#endif

static inline int ds4_waitpid_stub(int pid, int *status, int options) {
    (void)pid;
    (void)options;
    if (status) *status = 0;
    errno = ENOSYS;
    return -1;
}
#ifndef waitpid
#define waitpid(pid, status, options) ds4_waitpid_stub((pid), (status), (options))
#endif

/* ===================================================================== */
/* <signal.h> extras                                                     */
/* ===================================================================== */
#ifndef SIGPIPE
#define SIGPIPE 13
#endif
#ifndef SIGKILL
#define SIGKILL 9
#endif

/* sigaction(2) mapped onto the CRT signal(). Enough for the CLI's SIGINT
 * handler; the signal mask is ignored (Windows delivers on its own thread). */
#ifndef SA_RESTART
#define SA_RESTART 0
#endif
#ifndef SA_RESETHAND
#define SA_RESETHAND 0
#endif
struct sigaction {
    void (*sa_handler)(int);
    unsigned long sa_mask;
    int sa_flags;
};
static inline int sigemptyset(unsigned long *set) { if (set) *set = 0; return 0; }
static inline int sigfillset(unsigned long *set) { if (set) *set = ~0UL; return 0; }
static inline int sigaddset(unsigned long *set, int signo) { (void)signo; if (set) *set = 0; return 0; }
static inline int sigaction(int signum, const struct sigaction *act,
                            struct sigaction *oldact) {
    void (*prev)(int) = signal(signum, act ? act->sa_handler : SIG_DFL);
    if (prev == SIG_ERR) return -1;
    if (oldact) {
        oldact->sa_handler = prev;
        oldact->sa_mask = 0;
        oldact->sa_flags = 0;
    }
    return 0;
}

/* ===================================================================== */
/* mkdir / terminal size (<sys/ioctl.h>)                                 */
/* ===================================================================== */
/* POSIX mkdir(path, mode) -> _mkdir(path). Defined after <sys/stat.h> was
 * pulled in above, so MinGW's own 1-arg mkdir declaration is left intact. */
#define mkdir(path, mode) _mkdir(path)

struct winsize {
    unsigned short ws_row, ws_col, ws_xpixel, ws_ypixel;
};
#ifndef TIOCGWINSZ
#define TIOCGWINSZ 0x5413
#endif
static inline int ioctl(int fd, unsigned long request, ...) {
    if (request == TIOCGWINSZ) {
        va_list ap;
        va_start(ap, request);
        struct winsize *ws = va_arg(ap, struct winsize *);
        va_end(ap);
        HANDLE h = (HANDLE)_get_osfhandle(fd);
        if (h == INVALID_HANDLE_VALUE) h = GetStdHandle(STD_OUTPUT_HANDLE);
        CONSOLE_SCREEN_BUFFER_INFO csbi;
        if (GetConsoleScreenBufferInfo(h, &csbi)) {
            if (ws) {
                ws->ws_col = (unsigned short)(csbi.srWindow.Right - csbi.srWindow.Left + 1);
                ws->ws_row = (unsigned short)(csbi.srWindow.Bottom - csbi.srWindow.Top + 1);
                ws->ws_xpixel = ws->ws_ypixel = 0;
            }
            return 0;
        }
        return -1;
    }
    return -1;
}

#ifdef __cplusplus
}
#endif

#endif /* _WIN32 */
#endif /* DS4_COMPAT_H */
