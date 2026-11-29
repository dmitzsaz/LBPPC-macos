// SPDX-License-Identifier: GPL-2.0-or-later
// lbppc: the PC section of LBP3's own Settings screen (scripts/settings_menu.py adds it to the game's
// script; the game draws it like its other sections). Every text the section shows and every press
// reaches us as a LAMS.Translate key (probe.c, quit_menu_translate): the title, line n's label, and a
// press of line n, which changes that setting and saves it as the in-game overlay does.
//
// The lines are fixed in the script (settings_menu.py LINES): change both together.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>

#include "../bbgpu.h"
#include "bbport_settings.h"

namespace {

constexpr int32_t Title = 0x4C425053;  // 'LBPS'
constexpr int32_t Label = 0x4C424C00;  // 'LBL' + line
constexpr int32_t Action = 0x4C424100; // 'LBA' + line
constexpr int Lines = 7;

std::mutex mutex;
std::u16string texts[Lines + 1]; // what each label last returned (the game copies it at once)

std::u16string Utf16(const std::string& text) {
    return std::u16string(text.begin(), text.end()); // labels are ASCII
}

const char* OnOff(bool on) {
    return on ? "On" : "Off";
}

bool DlssFrameGen() {
    return BbSettings::Get().dlssg_max_multiplier > 1;
}

const char* FrameGenName(int provider) {
    switch (provider) {
    case BbSettings::FrameGenOff: return "Off";
    case BbSettings::FrameGenFsr3: return "FSR 3.1";
    case BbSettings::FrameGenDlss: return "DLSS";
    default: return "AMD ML-FG"; // the launcher's experimental choices: shown, left by a press
    }
}

std::string LineText(int line) {
    auto& s = BbSettings::Get();
    char text[96];
    switch (line) {
    case 0:
        std::snprintf(text, sizeof(text), "Frame generation: %s", FrameGenName(s.frame_gen));
        break;
    case 1: {
        const bool more = s.frame_gen == BbSettings::FrameGenDlss && s.dlssg_max_multiplier > 2;
        std::snprintf(text, sizeof(text), "Frame generation multiplier: %dx%s",
                      s.frame_gen == BbSettings::FrameGenOff ? 2 : std::min<int>(s.frame_gen_multiplier, more ? s.dlssg_max_multiplier.load() : 2),
                      more ? "" : " (DLSS on RTX 50 for more)");
        break;
    }
    case 2: std::snprintf(text, sizeof(text), "FPS counter: %s", OnOff(s.show_fps)); break;
    case 3: std::snprintf(text, sizeof(text), "Frame times: %s", OnOff(s.show_frame_times)); break;
    case 4: std::snprintf(text, sizeof(text), "Frame time graph: %s", OnOff(s.show_fps_graph)); break;
    case 5: std::snprintf(text, sizeof(text), "GPU usage: %s", OnOff(s.show_gpu)); break;
    case 6: std::snprintf(text, sizeof(text), "Mute when in the background: %s", OnOff(s.mute_unfocused)); break;
    default: text[0] = 0; break;
    }
    return text;
}

// A press of line `line`: the next value, saved (lbppc.ini) as the overlay saves its changes.
void Press(int line) {
    auto& s = BbSettings::Get();
    switch (line) {
    case 0: {
        const int now = s.frame_gen;
        const int next = now == BbSettings::FrameGenOff  ? BbSettings::FrameGenFsr3
                         : now == BbSettings::FrameGenFsr3 && DlssFrameGen() ? BbSettings::FrameGenDlss
                                                                             : BbSettings::FrameGenOff;
        BbSettings::SelectFrameGen(next);
        break;
    }
    case 1: {
        if (s.frame_gen != BbSettings::FrameGenDlss || s.dlssg_max_multiplier <= 2) return; // only 2x here
        const int next = s.frame_gen_multiplier >= s.dlssg_max_multiplier ? 2 : s.frame_gen_multiplier + 1;
        s.frame_gen_multiplier = next;
        break;
    }
    case 2: s.show_fps = !s.show_fps; break;
    case 3: s.show_frame_times = !s.show_frame_times; break;
    case 4: s.show_fps_graph = !s.show_fps_graph; break;
    case 5: s.show_gpu = !s.show_gpu; break;
    case 6: s.mute_unfocused = !s.mute_unfocused; break;
    default: return;
    }
    BbSettings::Save();
    std::printf("PC settings (game menu): %s\n", LineText(line).c_str());
    std::fflush(stdout);
}

} // namespace

extern "C" const uint16_t* bbgpu_settings_menu_text(int32_t key) {
    static const char16_t empty[] = u"";
    std::scoped_lock lock{mutex};
    if (key == Title) {
        texts[Lines] = u"PC";
        return reinterpret_cast<const uint16_t*>(texts[Lines].c_str());
    }
    if (key >= Label && key < Label + Lines) {
        texts[key - Label] = Utf16(LineText(key - Label));
        return reinterpret_cast<const uint16_t*>(texts[key - Label].c_str());
    }
    if (key >= Action && key < Action + Lines) {
        Press(key - Action);
        return reinterpret_cast<const uint16_t*>(empty);
    }
    return nullptr; // not ours
}
