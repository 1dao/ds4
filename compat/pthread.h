/* ds4 MinGW/MSVC shim: <pthread.h> mapped onto Win32 primitives.
 *
 * Covers exactly the surface ds4 uses: thread create/join/detach, mutexes,
 * condition variables, and pthread_once. Requires _WIN32_WINNT >= 0x0600
 * (CONDITION_VARIABLE / InitOnceExecuteOnce), which ds4_compat.h sets.
 *
 * Note: pthread_join's retval is reported as NULL — ds4's worker threads
 * return NULL, so this is sufficient.
 */
#ifndef DS4_COMPAT_PTHREAD_H
#define DS4_COMPAT_PTHREAD_H

#include <ds4_compat.h> /* winsock2/windows.h, _WIN32_WINNT */
#include <process.h>    /* _beginthreadex */
#include <stdlib.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- types ---- */
typedef void          *pthread_t;          /* a Win32 thread HANDLE */
typedef int            pthread_attr_t;      /* attributes are ignored */
typedef int            pthread_mutexattr_t;
typedef int            pthread_condattr_t;
/* SRWLOCK (not CRITICAL_SECTION) so a static PTHREAD_MUTEX_INITIALIZER works.
 * SRWLOCK is non-recursive, matching a default pthread mutex. */
typedef SRWLOCK            pthread_mutex_t;
typedef CONDITION_VARIABLE pthread_cond_t;
typedef INIT_ONCE          pthread_once_t;

#define PTHREAD_ONCE_INIT          INIT_ONCE_STATIC_INIT
#define PTHREAD_MUTEX_INITIALIZER  SRWLOCK_INIT
#define PTHREAD_COND_INITIALIZER   CONDITION_VARIABLE_INIT

/* ---- threads ---- */
struct ds4_pthread_start { void *(*start)(void *); void *arg; };

static unsigned __stdcall ds4_pthread_trampoline(void *p) {
    struct ds4_pthread_start s = *(struct ds4_pthread_start *)p;
    free(p);
    s.start(s.arg);
    return 0;
}

static inline int pthread_create(pthread_t *thread, const pthread_attr_t *attr,
                                 void *(*start)(void *), void *arg) {
    (void)attr;
    struct ds4_pthread_start *s =
        (struct ds4_pthread_start *)malloc(sizeof(*s));
    if (!s) return -1;
    s->start = start;
    s->arg = arg;
    uintptr_t h = _beginthreadex(NULL, 0, ds4_pthread_trampoline, s, 0, NULL);
    if (h == 0) {
        free(s);
        return -1;
    }
    if (thread) *thread = (pthread_t)h;
    return 0;
}

static inline int pthread_join(pthread_t thread, void **retval) {
    if (!thread) return -1;
    WaitForSingleObject((HANDLE)thread, INFINITE);
    CloseHandle((HANDLE)thread);
    if (retval) *retval = NULL;
    return 0;
}

static inline int pthread_detach(pthread_t thread) {
    if (thread) CloseHandle((HANDLE)thread);
    return 0;
}

/* ---- mutexes (SRWLOCK, exclusive mode) ---- */
static inline int pthread_mutex_init(pthread_mutex_t *m, const pthread_mutexattr_t *a) {
    (void)a;
    InitializeSRWLock(m);
    return 0;
}
static inline int pthread_mutex_destroy(pthread_mutex_t *m) {
    (void)m; /* SRWLOCK needs no teardown */
    return 0;
}
static inline int pthread_mutex_lock(pthread_mutex_t *m) {
    AcquireSRWLockExclusive(m);
    return 0;
}
static inline int pthread_mutex_trylock(pthread_mutex_t *m) {
    return TryAcquireSRWLockExclusive(m) ? 0 : 16 /* EBUSY */;
}
static inline int pthread_mutex_unlock(pthread_mutex_t *m) {
    ReleaseSRWLockExclusive(m);
    return 0;
}

/* ---- condition variables ---- */
static inline int pthread_cond_init(pthread_cond_t *c, const pthread_condattr_t *a) {
    (void)a;
    InitializeConditionVariable(c);
    return 0;
}
static inline int pthread_cond_destroy(pthread_cond_t *c) {
    (void)c; /* CONDITION_VARIABLE needs no teardown */
    return 0;
}
static inline int pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m) {
    return SleepConditionVariableSRW(c, m, INFINITE, 0) ? 0 : -1;
}
static inline int pthread_cond_signal(pthread_cond_t *c) {
    WakeConditionVariable(c);
    return 0;
}
static inline int pthread_cond_broadcast(pthread_cond_t *c) {
    WakeAllConditionVariable(c);
    return 0;
}

/* ---- one-time init ---- */
static BOOL CALLBACK ds4_pthread_once_cb(PINIT_ONCE io, PVOID param, PVOID *ctx) {
    (void)io; (void)ctx;
    ((void (*)(void))param)();
    return TRUE;
}
static inline int pthread_once(pthread_once_t *once, void (*init)(void)) {
    InitOnceExecuteOnce(once, ds4_pthread_once_cb, (PVOID)init, NULL);
    return 0;
}

#ifdef __cplusplus
}
#endif

#endif /* DS4_COMPAT_PTHREAD_H */
