// SPDX-License-Identifier: GPL-2.0-or-later
// bbport: helper thread sizing. Counts follow the hardware threads this process may run on
// (the affinity mask, so `taskset` can emulate a Steam Deck), and speculative helpers run as
// SCHED_IDLE: they use cores the game leaves idle and never take time from its threads.

#pragma once

#include <algorithm>
#include <cstdlib>
#include <thread>
#ifdef _WIN32
#include <bit>
#include <windows.h>
#elif defined(__APPLE__)
#include <pthread.h>
#include <pthread/qos.h>
#else
#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace BbThreads {
#ifdef _WIN32
/// Hardware threads available to the process (its affinity mask).
inline unsigned Available() {
    DWORD_PTR process = 0, system = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &process, &system) && process) {
        return std::max(1, std::popcount(static_cast<unsigned long long>(process)));
    }
    return std::max(1u, std::thread::hardware_concurrency());
}

/// The calling thread only runs when cores are otherwise idle (lowest Windows priority).
inline void MakeBackground() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_IDLE);
}
#elif defined(__APPLE__)
/// Hardware threads available to the process (macOS has no affinity masks).
inline unsigned Available() {
    return std::max(1u, std::thread::hardware_concurrency());
}

/// The calling thread yields to the game's threads (utility QoS: still on performance cores
/// when they are free, unlike the background class, which keeps to the efficiency cores).
inline void MakeBackground() {
    pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
}

/// lbppc: a thread every frame waits for (the GPU command thread, the recorder): user-interactive QoS, so macOS
/// keeps it on the performance cores. At the default class an M5 MacBook's GPU thread took 15-19 us a draw where
/// an M4 Mac mini's took 4.6 (likely on efficiency cores). LBPPC_THREAD_QOS=0: left as it is.
inline void MakeInteractive() {
    static const bool on = [] {
        const char* env = std::getenv("LBPPC_THREAD_QOS");
        return !(env && env[0] == '0');
    }();
    if (on) {
        pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    }
}
#else

/// Hardware threads available to the process.
inline unsigned Available() {
    cpu_set_t set;
    CPU_ZERO(&set);
    if (sched_getaffinity(0, sizeof(set), &set) == 0) {
        return std::max(1, CPU_COUNT(&set));
    }
    return std::max(1u, std::thread::hardware_concurrency());
}

/// The calling thread only runs on otherwise idle cores (falls back to the lowest nice level).
inline void MakeBackground() {
    sched_param param{};
    if (sched_setscheduler(0, SCHED_IDLE, &param) != 0) {
        setpriority(PRIO_PROCESS, static_cast<id_t>(gettid()), 19);
    }
}
#endif

#ifndef __APPLE__
/// lbppc: see the macOS version (nothing to do elsewhere).
inline void MakeInteractive() {}
#endif

} // namespace BbThreads
