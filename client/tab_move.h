// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#ifndef CLIENT_TAB_MOVE_H_
#define CLIENT_TAB_MOVE_H_

#include <cstdint>

#include "client/tab_backend.h"
#include "client/tab_state.h"

namespace phi_client {

// Moves the active tab of `window` one place towards the end of the strip
// (`forward`) or the start: Chromium's Move Tab Right and Left, by the rules of
// TabStripModel::MoveTabRelative, whose result Mac's sidebar shows
// (BrowserState.swift:7020-7048). Chromium disables both commands where the
// client draws the tab list. `tabs` is the window's state in strip order,
// the tabs bound to a pinned tab or a bookmark included: such a tab is a
// neighbour like any other, though the sidebar shows no change for that press.
//
// What moves is the active tab, or its whole split; a split it passes counts
// as one place. At the edge of its group it leaves the group and keeps its
// place; next to an expanded group it joins that and keeps its place; a
// collapsed group is passed whole. A bound tab never joins a group. At either
// end of the strip a grouped tab, the only tab too, leaves its group and an
// ungrouped one stays. Nothing happens without exactly one active tab.
void MoveActiveTab(TabBackend& backend,
                   int64_t window,
                   const TabsSnapshot& tabs,
                   bool forward);

}  // namespace phi_client

#endif  // CLIENT_TAB_MOVE_H_
