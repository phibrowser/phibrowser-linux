// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#include "client/tab_move.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "client/tab_state.h"
#include "client/test/fake_tab_backend.h"
#include "gtest/gtest.h"

namespace phi_client {
namespace {

constexpr int64_t kWindow = 7;

// A strip that carries out the anchored moves as phi_framework_api.h says
// (MoveTabBefore / MoveTabAfter): the unit is the tab's whole split, the
// anchor's unit likewise, an anchor inside the moving unit changes nothing, and
// a tagged tab joins no group.
class StripBackend : public FakeTabBackend {
 public:
  TabsSnapshot strip;

  bool MoveTabBefore(int64_t window, int32_t tab, int32_t anchor) override {
    return Move(window, tab, anchor, false, "");
  }
  bool MoveTabBeforeInGroup(int64_t window,
                            int32_t tab,
                            int32_t anchor,
                            const std::string& group) override {
    return Move(window, tab, anchor, false, group);
  }
  bool MoveTabAfter(int64_t window,
                    int32_t tab,
                    int32_t anchor,
                    const std::string& group) override {
    return Move(window, tab, anchor, true, group);
  }
  bool MoveTabToEnd(int64_t window, int32_t tab) override {
    return Move(window, tab, 0, false, "");
  }

  int moves = 0;

 private:
  bool Move(int64_t window,
            int32_t tab,
            int32_t anchor,
            bool after,
            const std::string& group) {
    ++moves;
    EXPECT_EQ(kWindow, window);
    std::vector<TabItem>& items = strip.items;
    const auto find = [&items](int32_t id) {
      return std::ranges::find(items, id, &TabItem::id);
    };
    const auto moving = find(tab);
    if (moving == items.end() || (anchor != 0 && find(anchor) == items.end())) {
      ADD_FAILURE() << "unknown tab " << tab << " or anchor " << anchor;
      return false;
    }
    const auto same_unit = [](const TabItem& a, const TabItem& b) {
      return a.id == b.id || (!a.split_id.empty() && a.split_id == b.split_id);
    };
    const TabItem mover = *moving;
    std::vector<TabItem> unit;
    std::vector<TabItem> rest;
    for (const TabItem& item : items) {
      (same_unit(item, mover) ? unit : rest).push_back(item);
    }
    size_t at = rest.size();
    if (anchor != 0) {
      const TabItem to = *find(anchor);
      if (same_unit(to, mover)) {
        return true;
      }
      at = 0;
      while (!same_unit(rest[at], to)) {
        ++at;
      }
      while (after && at < rest.size() && same_unit(rest[at], to)) {
        ++at;
      }
    }
    for (TabItem& item : unit) {
      item.group_id = item.tag.empty() ? group : "";
    }
    rest.insert(rest.begin() + static_cast<std::ptrdiff_t>(at), unit.begin(),
                unit.end());
    items = std::move(rest);
    return true;
  }
};

TabItem Tab(int32_t id, const char* group = "", const char* split = "") {
  TabItem item;
  item.id = id;
  item.group_id = group;
  item.split_id = split;
  return item;
}

TabItem Bound(int32_t id) {
  TabItem item = Tab(id);
  item.tag = "record";
  return item;
}

// The strip after one press with `active` in front: "1 g:2 3" is the tab 1,
// the tab 2 in the group g and the tab 3.
std::string Press(std::vector<TabItem> items,
                  int32_t active,
                  bool forward,
                  bool collapsed = false) {
  StripBackend backend;
  for (TabItem& item : items) {
    item.active = item.id == active;
  }
  backend.strip.items = std::move(items);
  for (const char* id : {"g", "h"}) {
    TabGroup group;
    group.id = id;
    group.collapsed = collapsed;
    backend.strip.groups.push_back(group);
  }
  // A copy: the strip changes under the call.
  const TabsSnapshot before = backend.strip;
  MoveActiveTab(backend, kWindow, before, forward);
  EXPECT_LE(backend.moves, 1);
  std::string text;
  for (const TabItem& item : backend.strip.items) {
    text += (text.empty() ? "" : " ") +
            (item.group_id.empty() ? "" : item.group_id + ":") +
            std::to_string(item.id);
  }
  return text;
}

constexpr bool kRight = true;
constexpr bool kLeft = false;
constexpr bool kCollapsed = true;

TEST(TabMoveTest, TheActiveTabChangesPlaceWithItsNeighbour) {
  EXPECT_EQ("1 3 2", Press({Tab(1), Tab(2), Tab(3)}, 2, kRight));
  EXPECT_EQ("2 1 3", Press({Tab(1), Tab(2), Tab(3)}, 2, kLeft));
  EXPECT_EQ("2 1", Press({Tab(1), Tab(2)}, 1, kRight));
  EXPECT_EQ("2 1", Press({Tab(1), Tab(2)}, 2, kLeft));
}

TEST(TabMoveTest, NothingMovesPastTheEndsOfTheStrip) {
  EXPECT_EQ("1 2 3", Press({Tab(1), Tab(2), Tab(3)}, 3, kRight));
  EXPECT_EQ("1 2 3", Press({Tab(1), Tab(2), Tab(3)}, 1, kLeft));
}

TEST(TabMoveTest, NothingMovesWithoutANeighbourOrAnActiveTab) {
  EXPECT_EQ("", Press({}, 1, kRight));
  EXPECT_EQ("1", Press({Tab(1)}, 1, kRight));
  EXPECT_EQ("1 2", Press({Tab(1), Tab(2)}, 9, kRight));
}

TEST(TabMoveTest, ASplitMovesWholeFromEitherPane) {
  const std::vector<TabItem> strip = {Tab(1), Tab(2, "", "s"), Tab(3, "", "s"),
                                      Tab(4)};
  for (const int32_t pane : {2, 3}) {
    EXPECT_EQ("1 4 2 3", Press(strip, pane, kRight)) << pane;
    EXPECT_EQ("2 3 1 4", Press(strip, pane, kLeft)) << pane;
  }
}

TEST(TabMoveTest, ASplitIsPassedWhole) {
  EXPECT_EQ("2 3 1",
            Press({Tab(1), Tab(2, "", "s"), Tab(3, "", "s")}, 1, kRight));
  EXPECT_EQ("3 1 2",
            Press({Tab(1, "", "s"), Tab(2, "", "s"), Tab(3)}, 3, kLeft));
  // Two splits next to each other.
  EXPECT_EQ("3 4 1 2", Press({Tab(1, "", "s"), Tab(2, "", "s"), Tab(3, "", "t"),
                              Tab(4, "", "t")},
                             1, kRight));
}

TEST(TabMoveTest, AMoveInsideAGroupKeepsTheGroup) {
  const std::vector<TabItem> strip = {Tab(1, "g"), Tab(2, "g"), Tab(3, "g")};
  EXPECT_EQ("g:1 g:3 g:2", Press(strip, 2, kRight));
  EXPECT_EQ("g:2 g:1 g:3", Press(strip, 2, kLeft));
  // The neighbour is the strip's first tab, a split among them.
  EXPECT_EQ("g:3 g:1 g:2",
            Press({Tab(1, "g", "s"), Tab(2, "g", "s"), Tab(3, "g")}, 3, kLeft));
}

TEST(TabMoveTest, AtTheEdgeOfItsGroupATabLeavesItAndKeepsItsPlace) {
  const std::vector<TabItem> strip = {Tab(1), Tab(2, "g"), Tab(3, "g"), Tab(4)};
  EXPECT_EQ("1 g:2 3 4", Press(strip, 3, kRight));
  EXPECT_EQ("1 2 g:3 4", Press(strip, 2, kLeft));
  // The group's edge is the strip's.
  EXPECT_EQ("g:1 2", Press({Tab(1, "g"), Tab(2, "g")}, 2, kRight));
  EXPECT_EQ("1 g:2", Press({Tab(1, "g"), Tab(2, "g")}, 1, kLeft));
  // The neighbour is another group: out of this one first.
  EXPECT_EQ("g:1 2 h:3",
            Press({Tab(1, "g"), Tab(2, "g"), Tab(3, "h")}, 2, kRight));
  // The only tab: Chromium has no slot to move it to and ungroups it.
  EXPECT_EQ("1", Press({Tab(1, "g")}, 1, kRight));
  EXPECT_EQ("1", Press({Tab(1, "g")}, 1, kLeft));
  // A split that is the whole strip.
  EXPECT_EQ("1 2", Press({Tab(1, "g", "s"), Tab(2, "g", "s")}, 1, kRight));
}

TEST(TabMoveTest, NextToAnExpandedGroupATabJoinsItAndKeepsItsPlace) {
  EXPECT_EQ("g:1 g:2 g:3",
            Press({Tab(1), Tab(2, "g"), Tab(3, "g")}, 1, kRight));
  EXPECT_EQ("g:1 g:2 g:3", Press({Tab(1, "g"), Tab(2, "g"), Tab(3)}, 3, kLeft));
  EXPECT_EQ("1 g:2 g:3", Press({Tab(1), Tab(2), Tab(3, "g")}, 2, kRight));
  // A split joins whole.
  EXPECT_EQ("g:1 g:2 g:3",
            Press({Tab(1, "", "s"), Tab(2, "", "s"), Tab(3, "g")}, 2, kRight));
}

TEST(TabMoveTest, ACollapsedGroupIsPassedWhole) {
  EXPECT_EQ("g:2 g:3 1 4", Press({Tab(1), Tab(2, "g"), Tab(3, "g"), Tab(4)}, 1,
                                 kRight, kCollapsed));
  EXPECT_EQ("1 4 g:2 g:3", Press({Tab(1), Tab(2, "g"), Tab(3, "g"), Tab(4)}, 4,
                                 kLeft, kCollapsed));
  // Only that group, not the one behind it.
  EXPECT_EQ("g:2 1 h:3",
            Press({Tab(1), Tab(2, "g"), Tab(3, "h")}, 1, kRight, kCollapsed));
}

TEST(TabMoveTest, ABoundTabIsANeighbourLikeAnyOther) {
  EXPECT_EQ("2 1 3", Press({Tab(1), Bound(2), Tab(3)}, 1, kRight));
  EXPECT_EQ("1 3 2", Press({Tab(1), Bound(2), Tab(3)}, 3, kLeft));
}

TEST(TabMoveTest, ABoundTabNeverJoinsAGroup) {
  EXPECT_EQ("1 g:2", Press({Bound(1), Tab(2, "g")}, 1, kRight));
  EXPECT_EQ("g:1 2", Press({Tab(1, "g"), Bound(2)}, 2, kLeft));
  // It moves among ungrouped tabs and past a collapsed group.
  EXPECT_EQ("2 1", Press({Bound(1), Tab(2)}, 1, kRight));
  EXPECT_EQ("g:2 1", Press({Bound(1), Tab(2, "g")}, 1, kRight, kCollapsed));
}

}  // namespace
}  // namespace phi_client
