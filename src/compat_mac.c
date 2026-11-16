/* macOS counterparts of Linux and Win32 calls (compat_mac.h). */
#ifdef __APPLE__
#include "runtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <pthread.h>
#include <sys/mman.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <mach/thread_info.h>
#include <sys/resource.h>

/* exit() for the runtime's sources (compiled with -Dexit=bb_exit): output flushed, then the process
 * ends at once, without static destructors that would pull mutexes from under running threads. */
void bb_exit(int code) {
    fflush(NULL);
    _exit(code);
}

void compat_sleep_until_monotonic(const struct timespec *deadline) {
    const uint64_t end = (uint64_t)deadline->tv_sec * 1000000000u + (uint64_t)deadline->tv_nsec;
    for (;;) {
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        const uint64_t at = (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_nsec;
        if (at >= end) return;
        const uint64_t left = end - at;
        struct timespec wait = { (time_t)(left / 1000000000u), (long)(left % 1000000000u) };
        nanosleep(&wait, NULL);
    }
}

static int past(const struct timespec *deadline) {
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    return now.tv_sec > deadline->tv_sec || (now.tv_sec == deadline->tv_sec && now.tv_nsec >= deadline->tv_nsec);
}
/* Polls with a growing pause (50 us up to 1 ms): these locks are rarely contended for long. */
#define TIMED(try_call) do { \
        if (deadline->tv_nsec < 0 || deadline->tv_nsec >= 1000000000) return EINVAL; \
        for (useconds_t pause = 50;; pause = pause < 1000 ? pause * 2 : 1000) { \
            int e = (try_call); \
            if (e != EBUSY) return e; \
            if (past(deadline)) return ETIMEDOUT; \
            usleep(pause); \
        } \
    } while (0)
int compat_mutex_timedlock(pthread_mutex_t *mutex, const struct timespec *deadline) { TIMED(pthread_mutex_trylock(mutex)); }
int compat_rwlock_timedwrlock(pthread_rwlock_t *lock, const struct timespec *deadline) { TIMED(pthread_rwlock_trywrlock(lock)); }
int compat_rwlock_timedrdlock(pthread_rwlock_t *lock, const struct timespec *deadline) { TIMED(pthread_rwlock_tryrdlock(lock)); }

int compat_cpu_times(int who, int64_t *user_us, int64_t *kernel_us) {
    if (who == 0) {
        struct rusage r;
        if (getrusage(RUSAGE_SELF, &r)) return -1;
        *user_us = (int64_t)r.ru_utime.tv_sec * 1000000 + r.ru_utime.tv_usec;
        *kernel_us = (int64_t)r.ru_stime.tv_sec * 1000000 + r.ru_stime.tv_usec;
        return 0;
    }
    thread_basic_info_data_t info;
    mach_msg_type_number_t count = THREAD_BASIC_INFO_COUNT;
    mach_port_t self = mach_thread_self();
    kern_return_t kr = thread_info(self, THREAD_BASIC_INFO, (thread_info_t)&info, &count);
    mach_port_deallocate(mach_task_self(), self);
    if (kr != KERN_SUCCESS) return -1;
    *user_us = (int64_t)info.user_time.seconds * 1000000 + info.user_time.microseconds;
    *kernel_us = (int64_t)info.system_time.seconds * 1000000 + info.system_time.microseconds;
    return 0;
}

size_t compat_safe_read(const void *address, void *out, size_t size) {
    mach_vm_size_t got = 0;
    if (mach_vm_read_overwrite(mach_task_self(), (mach_vm_address_t)(uintptr_t)address, size,
                               (mach_vm_address_t)(uintptr_t)out, &got) != KERN_SUCCESS) return 0;
    return (size_t)got;
}

#endif
#ifdef __APPLE__
/* The guest's address ranges, reserved as zerofill segments placed by the linker
 * (-segaddr GUEST_LOW 0x400000, GUEST_USER 0x7000000000; see compat_mac.h). */
__asm__(".zerofill GUEST_LOW,GUEST_LOW,__guest_low,0x7FFBFC000");
__asm__(".zerofill GUEST_USER,GUEST_USER,__guest_user,0x8C00000000");
#endif
