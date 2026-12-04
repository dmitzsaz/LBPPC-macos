// SPDX-License-Identifier: GPL-2.0-or-later
// lbppc: the game's debug-marker scopes as the graphics stream opens and closes them (GPU command thread), and
// the draws skipped inside some of them:
//  - LBPPC_SKIP_MARKER_FILE=<file> (diagnostics): the file holds names (comma or line separated), read once a
//    second; draws inside a scope whose name contains one are dropped. Measures what a phase of the frame costs.
//  - LBPPC_PASS_STATS=1 (diagnostics): new render passes a second per marker path and target size, every 5 s.
//  - 60 fps extra frames (LBPPC_EXTRA_FRAME_SKIP, on by default on macOS, =0 off): the frame drawn between two
//    simulation steps does not draw LBP3's volume lighting again (sprite lights, dynamic AO, the wind volume): those
//    textures hold what the real frame drew for the same step.
#pragma once
#include <cstdint>
#include <string_view>

namespace LbppcMarkers {
bool Enabled();                     ///< any of the above is on (markers are followed)
void SetExtraPass(bool on);         ///< the game builds an extra frame now (its submissions are tagged)
bool ExtraPass();                   ///< the tag for a submission made now
void SetExtraFrame(bool on);        ///< GPU command thread: the submission it runs is an extra frame's
void Push(std::string_view label);  ///< DebugMarkerPush
void Pop();                         ///< DebugMarkerPop
bool SkipDraw();                    ///< the draw at hand is inside a skipped scope
void NotePass(std::uint32_t width, std::uint32_t height, std::uint32_t colors, bool depth, bool same_targets,
              const void* caller = nullptr);
} // namespace LbppcMarkers
