// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#include "client/tab_move.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "client/tab_backend.h"
#include "client/tab_state.h"

namespace phi_client {

void MoveActiveTab(TabBackend& backend,
                   int64_t window,
                   const TabsSnapshot& tabs,
                   bool forward) {
  const std::vector<TabItem>& items = tabs.items;
  if (std::ranges::count(items, true, &TabItem::active) != 1) {
    return;
  }
  // What moves is [first, end): the active tab or its split.
  size_t first = static_cast<size_t>(
      std::ranges::find(items, true, &TabItem::active) - items.begin());
  size_t end = first + 1;
  if (const std::string& split = items[first].split_id; !split.empty()) {
    while (first > 0 && items[first - 1].split_id == split) {
      --first;
    }
    while (end < items.size() && items[end].split_id == split) {
      ++end;
    }
  }
  const int32_t tab = items[first].id;
  const std::string& group = items[first].group_id;

  // The same place, in the group `target`. An anchor inside the moving split
  // would change nothing, so the place is named by the tab beside it.
  const auto stay_in = [&](const std::string& target) {
    if (first > 0) {
      backend.MoveTabAfter(window, tab, items[first - 1].id, target);
    } else if (end < items.size()) {
      backend.MoveTabBeforeInGroup(window, tab, items[end].id, target);
    } else {
      backend.MoveTabToEnd(window, tab);  // Ungrouped: nothing else is there.
    }
  };

  if (forward ? end == items.size() : first == 0) {
    if (!group.empty()) {
      stay_in("");
    }
    return;
  }
  const TabItem& neighbour = items[forward ? end : first - 1];
  if (neighbour.group_id == group) {
    if (forward) {
      backend.MoveTabAfter(window, tab, neighbour.id, group);
    } else {
      backend.MoveTabBeforeInGroup(window, tab, neighbour.id, group);
    }
    return;
  }
  if (!group.empty()) {
    stay_in("");
    return;
  }
  const auto joined =
      std::ranges::find(tabs.groups, neighbour.group_id, &TabGroup::id);
  if (joined != tabs.groups.end() && joined->collapsed) {
    // Past the group's far member. Chromium keeps the members together.
    if (forward) {
      size_t last = end;
      while (last + 1 < items.size() &&
             items[last + 1].group_id == neighbour.group_id) {
        ++last;
      }
      backend.MoveTabAfter(window, tab, items[last].id, "");
    } else {
      const auto member =
          std::ranges::find(items, neighbour.group_id, &TabItem::group_id);
      backend.MoveTabBefore(window, tab, member->id);
    }
    return;
  }
  const bool bound =
      std::any_of(items.begin() + static_cast<std::ptrdiff_t>(first),
                  items.begin() + static_cast<std::ptrdiff_t>(end),
                  [](const TabItem& item) { return !item.tag.empty(); });
  if (!bound) {
    stay_in(neighbour.group_id);
  }
}

}  // namespace phi_client
