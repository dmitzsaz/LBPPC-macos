// SPDX-License-Identifier: GPL-2.0-or-later
// lbppc (macOS): the small POSIX/Linux helpers the renderer uses for diagnostics and thread
// identity. Force-included into the GPU library on macOS only (CMakeLists.txt).
#pragma once
#ifdef __APPLE__
#include <pthread.h>
#include <stdint.h>
#include <sys/types.h>
#ifdef __cplusplus
extern "C" {
#endif
/// The calling thread's system-wide id (truncated: used as a thread label, as on Linux).
static inline pid_t bb_mac_gettid(void) {
    uint64_t id = 0;
    pthread_threadid_np(NULL, &id);
    return (pid_t)id;
}
#ifdef __cplusplus
}
#endif
#define gettid() bb_mac_gettid()
#endif
