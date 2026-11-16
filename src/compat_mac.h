/* macOS (x86-64, run under Rosetta 2 on Apple Silicon) counterparts of the Linux-only calls the
 * runtime uses. Included through runtime.h after the C library headers, so the macros below only
 * replace calls in this project's own sources. (probe.c's Win32 calls come from compat_posix.h.) */
#ifndef BB_COMPAT_MAC_H
#define BB_COMPAT_MAC_H
#ifdef __APPLE__
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <errno.h>
#include <sched.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/mman.h>

/* ---- Linux and glibc names ---- */
#ifndef PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP
#define PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP PTHREAD_RECURSIVE_MUTEX_INITIALIZER
#endif
#ifndef CLOCK_REALTIME_COARSE
#define CLOCK_REALTIME_COARSE CLOCK_REALTIME
#endif
/* struct stat keeps its times in st_*timespec. */
#define st_atim st_atimespec
#define st_mtim st_mtimespec
#define st_ctim st_ctimespec
/* Darwin has no MAP_NORESERVE semantics to ask for: memory is always overcommitted. */
#ifndef MAP_NORESERVE
#define MAP_NORESERVE 0
#endif
/* Cryptographic random bytes (getrandom on Linux). */
void arc4random_buf(void *buffer, size_t size);
#define getrandom(buffer, size, flags) (arc4random_buf((buffer), (size)), (ssize_t)(size))
/* The calling thread's system-wide id (gettid on Linux). */
static inline unsigned long compat_thread_id(void) {
    uint64_t id = 0;
    pthread_threadid_np(NULL, &id);
    return (unsigned long)id;
}
#define gettid() ((pid_t)compat_thread_id())
/* Sleeps until a CLOCK_MONOTONIC deadline (clock_nanosleep(..., TIMER_ABSTIME) on Linux). */
void compat_sleep_until_monotonic(const struct timespec *deadline);
/* Timed locks Darwin's pthreads lack (CLOCK_REALTIME deadlines, like POSIX). */
int compat_mutex_timedlock(pthread_mutex_t *mutex, const struct timespec *deadline);
int compat_rwlock_timedwrlock(pthread_rwlock_t *lock, const struct timespec *deadline);
int compat_rwlock_timedrdlock(pthread_rwlock_t *lock, const struct timespec *deadline);
#define pthread_mutex_timedlock compat_mutex_timedlock
#define pthread_rwlock_timedwrlock compat_rwlock_timedwrlock
#define pthread_rwlock_timedrdlock compat_rwlock_timedrdlock
/* User and kernel CPU time of the process (who=0) or calling thread (who=1), microseconds. */
int compat_cpu_times(int who, int64_t *user_us, int64_t *kernel_us);
/* Reads memory that may be unmapped without faulting: bytes read, 0 when unreadable. */
size_t compat_safe_read(const void *address, void *out, size_t size);

/* Guest address space. Under Rosetta 2 the commpage (0xfc0000000) and a GPU carveout
 * (0x1000000000-0x6fffffffff) take the bottom of the PS4 user range, so it starts at 0x7000000000
 * (as in shadPS4). Both guest ranges are reserved as zerofill segments of the executable
 * (compat_mac.c, linked with -segaddr), so nothing else lands there before the runtime maps them
 * with MAP_FIXED: low memory for the image, stacks and trampolines, and the user range. */
#define BB_MAC_LOW_MIN UINT64_C(0x400000)
#define BB_MAC_LOW_END UINT64_C(0x7ffffc000)
#define BB_MAC_USER_MIN UINT64_C(0x7000000000)
#define BB_MAC_USER_END UINT64_C(0xfc00000000)

#endif
#endif
