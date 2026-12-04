// SPDX-License-Identifier: GPL-2.0-or-later
// lbppc (macOS, diagnostics): LBPPC_MAC_PROF, a sampling profiler for chosen threads (lbppc_mac_prof.cpp).
#pragma once

namespace LbppcMacProf {
#ifdef __APPLE__
void RegisterThisThread(const char* name);
#else
inline void RegisterThisThread(const char*) {}
#endif
} // namespace LbppcMacProf
