// SPDX-License-Identifier: GPL-2.0-or-later
// lbppc (macOS, diagnostics): LBPPC_MAC_PROF=<ms> samples the threads that registered themselves
// (LbppcMacProf::RegisterThisThread: the GPU command thread) every <ms> milliseconds (1 when empty):
// the thread is suspended, its RIP and frame-pointer chain read, and every 5 s the busiest functions
// are printed ("PROF" lines: self = the sampled function, incl = anywhere on the chain). Rosetta 2
// gives the x86-64 state of its threads; `sample` and Instruments do not see inside the translation.
#ifdef __APPLE__
#include <cxxabi.h>
#include <dlfcn.h>
#include <mach/mach.h>
#include <pthread.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "lbppc_mac_prof.h"

namespace LbppcMacProf {
namespace {

struct Target {
    thread_act_t port;
    std::string name;
    std::unordered_map<uintptr_t, unsigned> self, incl, wait; // wait: anywhere on the chain while not running
    std::map<std::pair<uintptr_t, uintptr_t>, unsigned> callers; // (leaf, the frame above it)
    unsigned samples = 0, idle = 0;
};

std::mutex mutex;
std::vector<Target*> targets;
std::once_flag started;
int interval_ms = 0;

bool ReadWord(uintptr_t address, uintptr_t* out) {
    vm_size_t got = 0;
    return vm_read_overwrite(mach_task_self(), address, sizeof(*out), reinterpret_cast<vm_address_t>(out),
                             &got) == KERN_SUCCESS &&
           got == sizeof(*out);
}

std::string Name(uintptr_t address) {
    Dl_info info{};
    if (!dladdr(reinterpret_cast<void*>(address), &info) || !info.dli_sname) {
        char text[64];
        const char* module = info.dli_fname ? std::strrchr(info.dli_fname, '/') : nullptr;
        std::snprintf(text, sizeof(text), "%s+%#lx", module ? module + 1 : "?",
                      static_cast<unsigned long>(address - reinterpret_cast<uintptr_t>(info.dli_fbase)));
        return text;
    }
    int status = 0;
    char* demangled = abi::__cxa_demangle(info.dli_sname, nullptr, nullptr, &status);
    std::string name = status == 0 && demangled ? demangled : info.dli_sname;
    std::free(demangled);
    // A name far from its symbol is a guess (code without symbols): the module and offset say where.
    if (address - reinterpret_cast<uintptr_t>(info.dli_saddr) > 0x10000) {
        const char* module = info.dli_fname ? std::strrchr(info.dli_fname, '/') : nullptr;
        char text[96];
        std::snprintf(text, sizeof(text), "%s+%#lx (near ", module ? module + 1 : "?",
                      static_cast<unsigned long>(address - reinterpret_cast<uintptr_t>(info.dli_fbase)));
        name = text + name.substr(0, 40) + ")";
    }
    if (name.size() > 110) {
        name.resize(110);
    }
    return name;
}

void Report(Target& t) {
    if (!t.samples) {
        return;
    }
    // Symbolized per function (many addresses fall into one function).
    std::map<std::string, unsigned> self, incl;
    for (const auto& [pc, n] : t.self) {
        self[Name(pc)] += n;
    }
    for (const auto& [pc, n] : t.incl) {
        incl[Name(pc)] += n;
    }
    const auto top = [](const std::map<std::string, unsigned>& m, size_t count) {
        std::vector<std::pair<unsigned, std::string>> v;
        for (const auto& [name, n] : m) {
            v.emplace_back(n, name);
        }
        std::sort(v.rbegin(), v.rend());
        v.resize(std::min(v.size(), count));
        return v;
    };
    std::printf("PROF %s: %u samples, %.0f%% running\n", t.name.c_str(), t.samples,
                100.0 * (t.samples - t.idle) / t.samples);
    for (const auto& [n, name] : top(self, 30)) {
        std::printf("PROF   self %5.1f%% %s\n", 100.0 * n / t.samples, name.c_str());
    }
    { // the hottest addresses as they are (module + offset)
        std::vector<std::pair<unsigned, uintptr_t>> raw;
        for (const auto& [pc, n] : t.self) {
            raw.emplace_back(n, pc);
        }
        std::sort(raw.rbegin(), raw.rend());
        for (size_t i = 0; i < raw.size() && i < 12; ++i) {
            Dl_info info{};
            dladdr(reinterpret_cast<void*>(raw[i].second), &info);
            std::printf("PROF   addr %5.1f%% %#lx %s+%#lx\n", 100.0 * raw[i].first / t.samples,
                        static_cast<unsigned long>(raw[i].second), info.dli_fname ? info.dli_fname : "?",
                        static_cast<unsigned long>(raw[i].second - reinterpret_cast<uintptr_t>(info.dli_fbase)));
        }
    }
    { // who calls the five hottest functions
        const auto hot = top(self, 5);
        std::map<std::pair<std::string, std::string>, unsigned> by;
        for (const auto& [key, n] : t.callers) {
            const bool second = false;
            (void)second;
            by[{Name(key.first & ~uintptr_t(0)), Name(key.second)}] += n;
        }
        for (const auto& [hn, hname] : hot) {
            std::vector<std::pair<unsigned, std::string>> v;
            for (const auto& [k, n] : by) {
                if (k.first == hname) {
                    v.emplace_back(n, k.second);
                }
            }
            std::sort(v.rbegin(), v.rend());
            for (size_t i = 0; i < v.size() && i < 6; ++i) {
                std::printf("PROF   from %5.1f%% %s <- %s\n", 100.0 * v[i].first / t.samples, hname.substr(0, 40).c_str(),
                            v[i].second.c_str());
            }
        }
        t.callers.clear();
    }
    for (const auto& [n, name] : top(incl, 40)) {
        std::printf("PROF   incl %5.1f%% %s\n", 100.0 * n / t.samples, name.c_str());
    }
    std::map<std::string, unsigned> wait;
    for (const auto& [pc, n] : t.wait) {
        wait[Name(pc)] += n;
    }
    for (const auto& [n, name] : top(wait, 30)) {
        std::printf("PROF   wait %5.1f%% %s\n", 100.0 * n / t.samples, name.c_str());
    }
    t.wait.clear();
    std::fflush(stdout);
    t.self.clear();
    t.incl.clear();
    t.samples = t.idle = 0;
}

void Sampler() {
    pthread_setname_np("lbppc:prof");
    auto next_report = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    for (;;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(interval_ms));
        std::scoped_lock lock{mutex};
        for (Target* t : targets) {
            thread_basic_info_data_t basic{};
            mach_msg_type_number_t basic_count = THREAD_BASIC_INFO_COUNT;
            if (thread_info(t->port, THREAD_BASIC_INFO, reinterpret_cast<thread_info_t>(&basic), &basic_count) !=
                KERN_SUCCESS) {
                continue;
            }
            ++t->samples;
            const bool waiting = basic.run_state != TH_STATE_RUNNING;
            if (waiting) {
                ++t->idle;
            }
            if (thread_suspend(t->port) != KERN_SUCCESS) {
                continue;
            }
            x86_thread_state64_t state{};
            mach_msg_type_number_t count = x86_THREAD_STATE64_COUNT;
            const bool ok = thread_get_state(t->port, x86_THREAD_STATE64, reinterpret_cast<thread_state_t>(&state),
                                             &count) == KERN_SUCCESS;
            uintptr_t chain[48];
            int depth = 0;
            if (ok) {
                chain[depth++] = state.__rip;
                uintptr_t fp = state.__rbp;
                while (depth < 48 && fp && (fp & 7) == 0) {
                    uintptr_t next = 0, ret = 0;
                    if (!ReadWord(fp, &next) || !ReadWord(fp + 8, &ret) || !ret || next <= fp) {
                        break;
                    }
                    chain[depth++] = ret - 1;
                    fp = next;
                }
            }
            thread_resume(t->port);
            if (!depth) {
                continue;
            }
            if (waiting) { // where it waits: every frame on the chain, once
                for (int i = 0; i < depth; ++i) {
                    bool seen = false;
                    for (int j = 0; j < i && !seen; ++j) {
                        seen = chain[j] == chain[i];
                    }
                    if (!seen) {
                        ++t->wait[chain[i]];
                    }
                }
                continue;
            }
            ++t->self[chain[0]];
            if (depth > 2) {
                // A dylib stub or a libc++ / pthread leaf has no frame of its own: the caller is the next frame
                // (chain[1] is the frame-pointer frame of whoever called through the stub).
                ++t->callers[{chain[0], chain[1]}];
                ++t->callers[{chain[0] ^ 1, chain[2]}];
            }
            for (int i = 0; i < depth; ++i) {
                bool seen = false;
                for (int j = 0; j < i && !seen; ++j) {
                    seen = chain[j] == chain[i];
                }
                if (!seen) {
                    ++t->incl[chain[i]];
                }
            }
        }
        if (std::chrono::steady_clock::now() >= next_report) {
            next_report += std::chrono::seconds(5);
            for (Target* t : targets) {
                Report(*t);
            }
        }
    }
}

} // namespace

void RegisterThisThread(const char* name) {
    static const int ms = [] {
        const char* env = std::getenv("LBPPC_MAC_PROF");
        return env ? std::max(1, std::atoi(env)) : 0;
    }();
    if (!ms) {
        return;
    }
    {
        std::scoped_lock lock{mutex};
        interval_ms = ms;
        targets.push_back(new Target{mach_thread_self(), name});
    }
    std::call_once(started, [] { std::thread(Sampler).detach(); });
    std::printf("PROF: sampling thread '%s' every %d ms (LBPPC_MAC_PROF)\n", name, ms);
}

} // namespace LbppcMacProf
#endif
