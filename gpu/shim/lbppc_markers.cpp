// SPDX-License-Identifier: GPL-2.0-or-later
#include "lbppc_markers.h"

#include <algorithm>
#ifndef _WIN32
#include <cxxabi.h>
#include <dlfcn.h>
#endif
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace LbppcMarkers {
namespace {
const char* skip_file = std::getenv("LBPPC_SKIP_MARKER_FILE");
const bool pass_stats = std::getenv("LBPPC_PASS_STATS") != nullptr;
const bool extra_skip = [] {
    const char* value = std::getenv("LBPPC_EXTRA_FRAME_SKIP");
#ifdef __APPLE__
    return !(value && value[0] == '0');
#else
    return value && value[0] == '1';
#endif
}();
const bool enabled = (skip_file && *skip_file) || pass_stats || extra_skip;
std::atomic<bool> extra_pass{false}; // set by the game's thread (lbp3gpu_extra_pass)
bool extra_frame = false;            // GPU command thread
// LBP3's volume lighting, drawn again for every frame of the same simulation step; the rain wetness map, a
// simulation step of its own (2048x2048, drawn and dried again by every frame: an M4 2.5 ms of 13.7 a present at
// High Stakes Heist's start, and dried twice as fast at 60).
constexpr std::string_view ExtraFrameSkips[] = {"ToneMapSpriteLights", "RenderSpriteLights", "DynamicAO",
                                                "UpdateWindVolume", "DrawDynamicWetness", "DryOutDynamicWetness"};

struct Scope {
    std::string name;
    bool skipped;
};
std::vector<Scope> scopes; // GPU command thread only
int skipped_depth = 0;
std::vector<std::string> skip_names;
std::chrono::steady_clock::time_point skip_read{};

void ReadSkipFile() {
    const auto now = std::chrono::steady_clock::now();
    if (!skip_file || now - skip_read < std::chrono::seconds(1)) {
        return;
    }
    skip_read = now;
    skip_names.clear();
    if (std::FILE* f = std::fopen(skip_file, "r")) {
        char text[512] = {};
        const size_t n = std::fread(text, 1, sizeof(text) - 1, f);
        std::fclose(f);
        const std::string all(text, n);
        for (size_t at = 0; at <= all.size();) {
            size_t end = all.find_first_of(",\n", at);
            if (end == std::string::npos) {
                end = all.size();
            }
            if (end > at) {
                skip_names.push_back(all.substr(at, end - at));
            }
            at = end + 1;
        }
    }
}

bool Skipped(std::string_view name) {
    if (extra_frame && extra_skip &&
        std::any_of(std::begin(ExtraFrameSkips), std::end(ExtraFrameSkips),
                    [&](std::string_view s) { return name.find(s) != std::string_view::npos; })) {
        return true;
    }
    return std::any_of(skip_names.begin(), skip_names.end(),
                       [&](const std::string& s) { return name.find(s) != std::string_view::npos; });
}
} // namespace

bool Enabled() {
    return enabled;
}

void SetExtraPass(bool on) {
    extra_pass.store(on, std::memory_order_release);
}

bool ExtraPass() {
    return extra_pass.load(std::memory_order_acquire);
}

void SetExtraFrame(bool on) {
    extra_frame = on;
}

void Push(std::string_view label) {
    if (!enabled) {
        return;
    }
    if (scopes.size() > 256) { // pushes without pops: start over
        scopes.clear();
        skipped_depth = 0;
    }
    label = label.substr(0, label.find('\0'));
    ReadSkipFile();
    const bool skipped = Skipped(label);
    scopes.push_back({std::string(label), skipped});
    skipped_depth += skipped;
}

void Pop() {
    if (!enabled || scopes.empty()) {
        return;
    }
    skipped_depth -= scopes.back().skipped;
    scopes.pop_back();
}

bool SkipDraw() {
    return enabled && skipped_depth > 0;
}

void NotePass(std::uint32_t width, std::uint32_t height, std::uint32_t colors, bool depth, bool same_targets,
              const void* caller) {
    if (!pass_stats) {
        return;
    }
    static std::map<std::string, std::pair<std::uint64_t, std::uint64_t>> passes;
    static auto window = std::chrono::steady_clock::now();
    std::string key;
    for (size_t i = 0; i < scopes.size(); ++i) {
        key += (i ? "/" : "") + scopes[i].name;
    }
    char size[64];
    std::snprintf(size, sizeof(size), " [%ux%u c%u%s]", width, height, colors, depth ? " d" : "");
    key += size;
#ifndef _WIN32
    if (scopes.empty() && caller) { // outside the game's markers: who began the pass
        Dl_info info{};
        if (dladdr(caller, &info) && info.dli_sname) {
            int status = 0;
            char* name = abi::__cxa_demangle(info.dli_sname, nullptr, nullptr, &status);
            key += " from ";
            key += std::string(status == 0 && name ? name : info.dli_sname).substr(0, 90);
            std::free(name);
        }
    }
#else
    (void)caller;
#endif
    auto& e = passes[key];
    ++e.first;
    e.second += same_targets;
    const auto now = std::chrono::steady_clock::now();
    if (now - window > std::chrono::seconds(5)) {
        const double seconds = std::chrono::duration<double>(now - window).count();
        std::vector<std::pair<std::uint64_t, std::string>> v;
        for (const auto& [k, n] : passes) {
            v.emplace_back(n.first, k);
        }
        std::sort(v.rbegin(), v.rend());
        for (size_t i = 0; i < v.size() && i < 40; ++i) {
            std::printf("Passes: %6.1f/s (same targets again %5.1f/s) %s\n", v[i].first / seconds,
                        passes[v[i].second].second / seconds, v[i].second.c_str());
        }
        passes.clear();
        window = now;
    }
}
} // namespace LbppcMarkers
