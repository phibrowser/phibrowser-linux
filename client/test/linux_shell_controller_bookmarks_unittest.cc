// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// The bookmark section through the controller: what the page is told, what
// a press, a menu choice, a rename, a delete and Ctrl+D do. Driven through
// the public interface with
// fake stores and a fake tab backend.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include "client/auto_archive.h"
#include "client/bookmark_store.h"
#include "client/pinned_tabs.h"

#include "chrome/browser/phinomenon/phi_framework/phi_framework_api.h"
#include "chrome/browser/phinomenon/phi_framework/phi_linux_shell_api.h"
#include "client/linux_shell_controller.h"
#include "client/overlay_content.h"
#include "client/overlay_json.h"
#include "client/tab_state.h"
#include "client/test/fake_command_host.h"
#include "client/test/fake_overlay_port.h"
#include "client/test/fake_shell_host.h"
#include "client/test/fake_space_host.h"
#include "client/test/fake_tab_backend.h"
#include "client/test/framework_driver.h"
#include "client/test/json_equal.h"
#include "client/test/json_member.h"
#include "client/test/overlay_message.h"
#include "gtest/gtest.h"

namespace phi_client {
namespace {

using phi_framework::ShellId;

class BookmarkTest : public testing::Test {
 protected:
  BookmarkTest() : controller_(&host_, &NoResource, 10, 10) {
    source_.spaces = {StyledSpace("default-space"), StyledSpace("s2"),
                      StyledSpace("s3", "Work")};
    controller_.SetSpaces(&source_, &instances_);
    controller_.SetTabBackend(&tabs_);
    controller_.SetCommandHost(&commands_);
    controller_.SetOverlayPort(&port_);
  }
  void TearDown() override { host_.RunTasks(); }

  // The first window, showing default-space with Browser 100 and three tabs.
  ShellId Start() {
    if (tabs_.windows.count(100) == 0) {
      tabs_.windows[100] = ThreeTabs();
    }
    controller_.OnProfileLoaded();
    first_ = host_.shows.empty() ? 0 : host_.shows[0];
    controller_.OnOverlayReady(first_);
    framework_.ChromiumBrowser(100);
    host_.RunTasks();
    return first_;
  }
  // Switches `shell` to `space` and answers the Browser request that causes
  // (token = the number of requests so far), as `window`.
  void Visit(ShellId shell,
             const char* space,
             int64_t window,
             const char* profile = "Default") {
    const size_t before = instances_.requested_profiles.size();
    Page(shell,
         std::string("{\"v\":1,\"type\":\"space_select\",\"space_id\":\"") +
             space + "\"}");
    ASSERT_EQ(instances_.requested_profiles.size(), before + 1);
    tabs_.windows[window] = ThreeTabs();
    framework_.RequestedBrowser(window, before + 1, profile);
    host_.RunTasks();
  }
  // A second Phi window (Ctrl+N): it shows the Space of the window used
  // last, with `window` as that Space's Browser.
  ShellId SecondWindow(int64_t window) {
    tabs_.windows[window] = ThreeTabs();
    const ShellId shell = framework_.ChromiumBrowser(window);
    EXPECT_NE(shell, 0);
    controller_.OnShellPageReady(shell);
    host_.RunTasks();
    return shell;
  }
  void Page(ShellId shell, const std::string& json) {
    controller_.OnShellPageMessage(shell, json.c_str());
    host_.RunTasks();
  }
  void RightClickTab(ShellId shell, int tab, int x = 30, int y = 40) {
    Page(shell, "{\"v\":1,\"type\":\"tab_menu\",\"id\":" + std::to_string(tab) +
                    ",\"x\":" + std::to_string(x) +
                    ",\"y\":" + std::to_string(y) + "}");
  }
  void RightClickArea(ShellId shell, int x = 50, int y = 600) {
    Page(shell, "{\"v\":1,\"type\":\"area_menu\",\"x\":" + std::to_string(x) +
                    ",\"y\":" + std::to_string(y) + "}");
  }

  // The last "open" the overlay was told of for `shell`: its JSON, "" for none.
  std::string LastOpen(ShellId shell, const char* kind) {
    for (size_t i = port_.posts.size(); i-- > 0;) {
      const std::string& json = port_.posts[i].json;
      if (port_.posts[i].shell == shell &&
          json.find("\"type\":\"open\"") != std::string::npos &&
          json.find(std::string("\"kind\":\"") + kind + "\"") !=
              std::string::npos) {
        return json;
      }
    }
    return "";
  }
  static uint32_t IdOf(const std::string& open) { return OverlayId(open); }
  void Choose(ShellId shell, const char* item) {
    const std::string open = LastOpen(shell, "menu");
    ASSERT_FALSE(open.empty());
    controller_.OnOverlayMessage(
        shell, ("{\"v\":1,\"type\":\"choose\",\"id\":" +
                std::to_string(IdOf(open)) + ",\"item\":\"" + item + "\"}")
                   .c_str());
    host_.RunTasks();
  }
  void Press(ShellId shell, const char* button, const char* text = nullptr) {
    const std::string open = LastOpen(shell, "dialog");
    ASSERT_FALSE(open.empty());
    std::string json =
        "{\"v\":1,\"type\":\"button\",\"id\":" + std::to_string(IdOf(open)) +
        ",\"button\":\"" + button + "\"";
    if (text) {
      json += std::string(",\"text\":\"") + text + "\"";
    }
    controller_.OnOverlayMessage(shell, (json + "}").c_str());
    host_.RunTasks();
  }
  void Dismiss(ShellId shell, const char* reason, const char* kind) {
    const std::string open = LastOpen(shell, kind);
    ASSERT_FALSE(open.empty());
    controller_.OnOverlayMessage(
        shell, ("{\"v\":1,\"type\":\"dismiss\",\"id\":" +
                std::to_string(IdOf(open)) + ",\"reason\":\"" + reason + "\"}")
                   .c_str());
    host_.RunTasks();
  }
  size_t PostsWith(ShellId shell, const std::string& needle) {
    size_t count = 0;
    for (const FakeShellHost::Post& post : host_.posts) {
      if (post.shell == shell && post.json.find(needle) != std::string::npos) {
        ++count;
      }
    }
    return count;
  }
  // The framework tells what the strip of `window` holds now.
  void ReportTabs(int64_t window) {
    const TabsSnapshot now = tabs_.windows[window];
    controller_.OnWindowChanged(ViewOf(window, now).view,
                                phi_framework::WindowChangeReason::kTabs);
    host_.RunTasks();
  }
  std::string LastPage(ShellId shell, const std::string& needle) {
    for (size_t i = host_.posts.size(); i-- > 0;) {
      if (host_.posts[i].shell == shell &&
          host_.posts[i].json.find(needle) != std::string::npos) {
        return host_.posts[i].json;
      }
    }
    return "";
  }

  FakeShellHost host_;
  FakeSpaceSource source_;
  FakeInstanceHost instances_;
  FakeTabBackend tabs_;
  FakeCommandHost commands_;
  FakeOverlayPort port_;
  LinuxShellController controller_;
  FrameworkDriver framework_{&controller_, &host_};
  ShellId first_ = 0;
};

// --- The section
// --------------------------------------------------------------

BookmarkNode Mark(const char* guid, const char* parent, const char* url) {
  BookmarkNode n;
  n.guid = guid;
  n.parent = parent;
  n.title = std::string("t-") + guid;
  n.url = url;
  return n;
}

BookmarkNode Folder(const char* guid, const char* parent) {
  BookmarkNode n;
  n.guid = guid;
  n.parent = parent;
  n.title = std::string("f-") + guid;
  n.folder = true;
  return n;
}

void Retag(FakeTabBackend& tabs, int64_t window, int32_t id, const char* tag) {
  for (TabItem& t : tabs.windows[window].items) {
    if (t.id == id) {
      t.tag = tag;
    }
  }
}

constexpr uint32_t kCtrl = phi_framework::kShellKeyCtrl;

TEST_F(BookmarkTest, ASpaceWithNothingSavedIsToldToShowNoSection) {
  const ShellId shell = Start();
  controller_.OnShellPageReady(shell);
  EXPECT_NE(LastPage(shell, "\"bookmarks\"").find("\"shown\":false"),
            std::string::npos);
}

TEST_F(BookmarkTest, TheSectionHasTheSpacesNameAndItsRowsInOrder) {
  source_.bookmarks.Tree("default-space") = {Folder("f", ""),
                                             Mark("a", "f", "https://a/"),
                                             Mark("b", "", "https://b/")};
  source_.bookmarks.expanded = {"f"};
  const ShellId shell = Start();
  const std::string state = LastPage(shell, "\"bookmarks\"");
  EXPECT_NE(state.find("\"shown\":true,\"title\":\"Name default-space\""),
            std::string::npos)
      << state;
  const size_t f = state.find("\"guid\":\"f\"");
  const size_t a = state.find("\"guid\":\"a\"");
  const size_t b = state.find("\"guid\":\"b\"");
  ASSERT_NE(f, std::string::npos);
  EXPECT_LT(f, a);
  EXPECT_LT(a, b);
}

TEST_F(BookmarkTest, AnotherSpaceShowsItsOwnTreeAndAnEmptyOneNoSection) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  source_.bookmarks.Tree("s2") = {Mark("z", "", "https://z/")};
  const ShellId shell = Start();
  Visit(shell, "s2", 200);
  std::string state = LastPage(shell, "\"bookmarks\"");
  EXPECT_NE(state.find("\"guid\":\"z\""), std::string::npos) << state;
  EXPECT_EQ(state.find("\"guid\":\"a\""), std::string::npos);
  Visit(shell, "s3", 300, "Work");
  state = LastPage(shell, "\"bookmarks\"");
  EXPECT_NE(state.find("\"shown\":false"), std::string::npos) << state;
}

TEST_F(BookmarkTest, ABoundTabLeavesTheNormalListAndOpensItsRow) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 2, "a");
  const ShellId shell = Start();
  const std::string tabs = LastPage(shell, "\"tabs\"");
  EXPECT_EQ(tabs.find("\"id\":2,"), std::string::npos);
  EXPECT_NE(tabs.find("\"id\":1,"), std::string::npos);
  EXPECT_NE(LastPage(shell, "\"bookmarks\"").find("\"tab\":2"),
            std::string::npos);
}

TEST_F(BookmarkTest, AMarkOfABookmarkIsNotClearedButAStaleOneIs) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 2, "a");
  Retag(tabs_, 100, 3, "gone");
  Start();
  EXPECT_EQ(tabs_.CountCalls("tag 100 2 "), 0);
  EXPECT_EQ(tabs_.CountCalls("tag 100 3 "), 1);
}

TEST_F(BookmarkTest,
       APressOnAClosedBookmarkOpensItBindsItAndKeepsItUnloadable) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  const ShellId shell = Start();
  tabs_.calls.clear();
  Page(shell, "{\"v\":1,\"type\":\"bm_click\",\"guid\":\"a\"}");
  EXPECT_EQ(tabs_.calls, (std::vector<std::string>{"open 100 https://a/",
                                                   "tag 100 9000 a"}));
}

// No split of a bookmark's tab for now (Mac would
// unbind the tab and split it, BrowserState+Split.swift:1667-1675).
TEST_F(BookmarkTest, SplitWithNewTabDoesNothingOnABookmarksTab) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 1, "a");  // The active tab.
  const ShellId shell = Start();
  tabs_.calls.clear();
  bool handled = false;
  controller_.OnShellKey(shell, 100, 0xDC,
                         kCtrl | phi_framework::kShellKeyShift, &handled);
  host_.RunTasks();
  EXPECT_EQ(tabs_.CountCalls("open"), 0);
  EXPECT_EQ(tabs_.CountCalls("split"), 0);
}

TEST_F(BookmarkTest, APressOnAnOpenBookmarkOnlySwitchesToItsTab) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 2, "a");
  const ShellId shell = Start();
  tabs_.calls.clear();
  Page(shell, "{\"v\":1,\"type\":\"bm_click\",\"guid\":\"a\"}");
  EXPECT_EQ(tabs_.calls, (std::vector<std::string>{"activate 100 2"}));
}

TEST_F(BookmarkTest, APressOnARowThatIsNotInTheSectionIsIgnored) {
  source_.bookmarks.Tree("s2") = {Mark("z", "", "https://z/")};
  const ShellId shell = Start();
  tabs_.calls.clear();
  Page(shell, "{\"v\":1,\"type\":\"bm_click\",\"guid\":\"z\"}");
  EXPECT_TRUE(tabs_.calls.empty());
  // A row hidden by a folded folder is not pressable either.
  source_.bookmarks.Tree("default-space") = {Folder("f", ""),
                                             Mark("h", "f", "https://h/")};
  controller_.OnShellPageReady(shell);
  Page(shell, "{\"v\":1,\"type\":\"bm_click\",\"guid\":\"h\"}");
  EXPECT_TRUE(tabs_.calls.empty());
}

TEST_F(BookmarkTest, APressOnAFolderOpensItsRowsInEveryPhiWindowOfTheSpace) {
  source_.bookmarks.Tree("default-space") = {Folder("f", ""),
                                             Mark("a", "f", "https://a/")};
  const ShellId first = Start();
  const ShellId second = SecondWindow(101);
  EXPECT_EQ(LastPage(second, "\"bookmarks\"").find("\"guid\":\"a\""),
            std::string::npos);
  Page(first, "{\"v\":1,\"type\":\"bm_click\",\"guid\":\"f\"}");
  EXPECT_EQ(source_.bookmarks.expanded, (std::set<std::string>{"f"}));
  EXPECT_NE(LastPage(first, "\"bookmarks\"").find("\"guid\":\"a\""),
            std::string::npos);
  EXPECT_NE(LastPage(second, "\"bookmarks\"").find("\"guid\":\"a\""),
            std::string::npos);
  Page(first, "{\"v\":1,\"type\":\"bm_click\",\"guid\":\"f\"}");
  EXPECT_EQ(LastPage(second, "\"bookmarks\"").find("\"guid\":\"a\""),
            std::string::npos);
}

// The guids of the rows a `bookmarks` slice lists, in order.
std::vector<std::string> RowsOf(const std::string& state) {
  std::vector<std::string> rows;
  const std::string key = "\"guid\":\"";
  for (size_t at = state.find(key); at != std::string::npos;
       at = state.find(key, at)) {
    at += key.size();
    rows.push_back(state.substr(at, state.find('"', at) - at));
  }
  return rows;
}

std::string BmMove(const std::string& guid,
                   const std::string& parent,
                   const std::string& before) {
  return R"({"v":1,"type":"bm_move","guid":")" + guid + R"(","parent":")" +
         parent + R"(","before_guid":")" + before + "\"}";
}

// A drag in the section: every Phi window that shows the Space gets the new
// rows, another Space's window none.
TEST_F(BookmarkTest, AMovedRowStandsAtItsPlaceInEveryPhiWindowOfTheSpace) {
  source_.bookmarks.Tree("default-space") = {
      Folder("f", ""), Mark("a", "f", "https://a/"),
      Mark("b", "", "https://b/"), Mark("c", "", "https://c/")};
  source_.bookmarks.Tree("s2") = {Mark("z", "", "https://z/")};
  source_.bookmarks.expanded = {"f"};
  const ShellId first = Start();
  const ShellId second = SecondWindow(101);
  const ShellId other = SecondWindow(102);
  Visit(other, "s2", 200);
  source_.bookmarks.calls.clear();
  const size_t told = PostsWith(other, "\"bookmarks\"");
  Page(first, BmMove("c", "f", "a"));
  EXPECT_EQ(source_.bookmarks.calls,
            (std::vector<std::string>{"move c [f] before a"}));
  const std::vector<std::string> rows = {"f", "c", "a", "b"};
  EXPECT_EQ(RowsOf(LastPage(first, "\"bookmarks\"")), rows);
  EXPECT_EQ(RowsOf(LastPage(second, "\"bookmarks\"")), rows);
  EXPECT_EQ(PostsWith(other, "\"bookmarks\""), told);
}

TEST_F(BookmarkTest, AMovedFolderStaysOpenWithItsRowsAndItsTabs) {
  source_.bookmarks.Tree("default-space") = {Folder("f", ""),
                                             Mark("a", "f", "https://a/"),
                                             Mark("b", "", "https://b/")};
  source_.bookmarks.expanded = {"f"};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 2, "a");
  const ShellId shell = Start();
  Page(shell, BmMove("f", "", ""));
  std::string state = LastPage(shell, "\"bookmarks\"");
  EXPECT_EQ(RowsOf(state), (std::vector<std::string>{"b", "f", "a"}));
  EXPECT_NE(state.find("\"tab\":2"), std::string::npos) << state;
  // The open bookmark itself.
  Page(shell, BmMove("a", "", "b"));
  state = LastPage(shell, "\"bookmarks\"");
  EXPECT_EQ(RowsOf(state), (std::vector<std::string>{"a", "b", "f"}));
  EXPECT_NE(state.find("\"tab\":2"), std::string::npos) << state;
  EXPECT_EQ(tabs_.CountCalls("tag 100 2 "), 0);
}

// A closed folder's rows are not in the section: a drop into it names the
// folder and no row, and does not open it (Mac
// SidebarTabListViewController.swift:4285-4296).
TEST_F(BookmarkTest, ARowGoesIntoAClosedFolderWhichStaysClosed) {
  source_.bookmarks.Tree("default-space") = {Folder("f", ""),
                                             Mark("a", "f", "https://a/"),
                                             Mark("b", "", "https://b/")};
  const ShellId shell = Start();
  Page(shell, BmMove("b", "f", ""));
  EXPECT_EQ(source_.bookmarks.calls,
            (std::vector<std::string>{"move b [f] before "}));
  EXPECT_EQ(RowsOf(LastPage(shell, "\"bookmarks\"")),
            (std::vector<std::string>{"f"}));
}

TEST_F(BookmarkTest, AMoveThatNamesNoPlaceOfTheSectionDoesNothing) {
  source_.bookmarks.Tree("default-space") = {
      Folder("open", ""),
      Mark("a", "open", "https://a/"),
      Folder("inner", "open"),
      Folder("shut", ""),
      Mark("hidden", "shut", "https://h/"),
      Folder("deep", "shut"),
      Mark("b", "", "https://b/"),
      Mark("c", "", "https://c/")};
  source_.bookmarks.Tree("s2") = {Folder("z", "")};
  source_.bookmarks.expanded = {"open"};
  const ShellId shell = Start();
  const size_t told = PostsWith(shell, "\"bookmarks\"");
  const std::vector<std::string> moves[] = {
      {"nope", "", ""},         // No row.
      {"hidden", "", ""},       // Not listed: in a closed folder.
      {"b", "nope", ""},        // No folder.
      {"b", "z", ""},           // Another Space's.
      {"b", "c", ""},           // A bookmark.
      {"b", "deep", ""},        // Not listed.
      {"b", "", "nope"},        // No row to stand before.
      {"b", "", "a"},           // One of another folder.
      {"b", "shut", "hidden"},  // Not listed.
      {"open", "open", ""},     // Into itself.
      {"open", "inner", ""},    // Into its own subtree.
      {"b", "", "c"},           // Where it is.
      {"c", "", ""},            // Where it is.
  };
  for (const std::vector<std::string>& move : moves) {
    Page(shell, BmMove(move[0], move[1], move[2]));
    EXPECT_TRUE(source_.bookmarks.calls.empty())
        << move[0] << " into [" << move[1] << "] before [" << move[2] << "]";
    source_.bookmarks.calls.clear();
  }
  EXPECT_EQ(PostsWith(shell, "\"bookmarks\""), told);
}

// The store refused: the rows stay and nothing is sent.
TEST_F(BookmarkTest, AMoveTheStoreRefusesLeavesTheSection) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/"),
                                             Mark("b", "", "https://b/")};
  const ShellId shell = Start();
  source_.bookmarks.fail_move = true;
  const size_t told = PostsWith(shell, "\"bookmarks\"");
  Page(shell, BmMove("b", "", "a"));
  EXPECT_EQ(source_.bookmarks.calls,
            (std::vector<std::string>{"move b [] before a"}));
  EXPECT_EQ(PostsWith(shell, "\"bookmarks\""), told);
}

std::string TabBookmark(int tab,
                        const std::string& parent,
                        const std::string& before,
                        bool first = false) {
  return R"({"v":1,"type":"tab_bookmark","id":)" + std::to_string(tab) +
         R"(,"parent":")" + parent + R"(","before_guid":")" + before + "\"" +
         (first ? R"(,"first":true)" : "") + "}";
}

// A tab row dropped in the section (Mac BrowserState.swift:9137-9163): with the
// framework's report of the tab's mark, which comes in a task of its own, the
// new row has the tab as its own and the tab list of its Browser is without it.
// The Space's other windows get a row that is not open there.
TEST_F(BookmarkTest, ADroppedTabIsARowAndNoLongerATabRow) {
  source_.bookmarks.Tree("default-space") = {
      Mark("a", "", "https://a/"), Folder("f", ""),
      Mark("b", "f", "https://b/"), Mark("c", "", "https://c/")};
  source_.bookmarks.Tree("s2") = {Mark("z", "", "https://z/")};
  source_.bookmarks.expanded = {"f"};
  const ShellId first = Start();
  const ShellId second = SecondWindow(101);
  const ShellId other = SecondWindow(102);
  Visit(other, "s2", 200);
  source_.bookmarks.calls.clear();
  tabs_.calls.clear();
  const size_t told = PostsWith(other, "\"bookmarks\"");
  Page(first, TabBookmark(3, "", "a"));
  EXPECT_EQ(
      source_.bookmarks.calls,
      (std::vector<std::string>{"create default-space [] https://t3/ | T3",
                                "move B1 [] before a"}));
  EXPECT_EQ(tabs_.CountCalls("tag "), 1);
  EXPECT_EQ(tabs_.CountCalls("tag 100 3 B1"), 1);
  ReportTabs(100);
  const std::vector<std::string> rows = {"B1", "a", "f", "b", "c"};
  const std::string state = LastPage(first, "\"bookmarks\"");
  EXPECT_EQ(RowsOf(state), rows);
  EXPECT_NE(state.find("\"tab\":3,"), std::string::npos) << state;
  const std::string list = LastPage(first, "\"tabs\"");
  EXPECT_NE(list.find("\"id\":2,"), std::string::npos) << list;
  EXPECT_EQ(list.find("\"id\":3,"), std::string::npos) << list;
  const std::string there = LastPage(second, "\"bookmarks\"");
  EXPECT_EQ(RowsOf(there), rows);
  EXPECT_EQ(there.find("\"tab\":3,"), std::string::npos) << there;
  EXPECT_EQ(PostsWith(other, "\"bookmarks\""), told);
}

// The strip of three tabs with `grouped` in the group "g1".
TabsSnapshot ThreeTabsGrouped(const std::set<int32_t>& grouped) {
  TabsSnapshot strip = ThreeTabs();
  for (TabItem& tab : strip.items) {
    if (grouped.contains(tab.id)) {
      tab.group_id = "g1";
    }
  }
  TabGroup group;
  group.id = "g1";
  group.title = "Trip";
  strip.groups = {group};
  return strip;
}

// A row of a tab group dropped in the section leaves the group first (Mac
// BrowserState.swift:9185-9202). Nothing reaches the page in between.
TEST_F(BookmarkTest, ADroppedGroupMemberLeavesItsGroupAndIsToldOnce) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  tabs_.windows[100] = ThreeTabsGrouped({2, 3});
  const ShellId shell = Start();
  tabs_.calls.clear();
  const size_t told = PostsWith(shell, "\"bookmarks\"");
  const size_t posts = host_.posts.size();
  std::vector<std::string> steps;
  tabs_.on_call = [&](const std::string& call) {
    if (call.starts_with("group_remove") || call.starts_with("tag")) {
      steps.push_back(call);
      EXPECT_EQ(source_.bookmarks.calls.back(), "move B1 [] before a");
      EXPECT_EQ(host_.posts.size(), posts);
    }
  };
  Page(shell, TabBookmark(3, "", "a"));
  EXPECT_EQ(steps,
            (std::vector<std::string>{"group_remove 100 3", "tag 100 3 B1"}));
  EXPECT_EQ(PostsWith(shell, "\"bookmarks\""), told + 1);
}

// The framework reports the change in a task of its own. Until then the list
// this window knows has the tab in its group and without a mark, so the mark
// is not taken for a stale one; after it the row has the tab, and the group,
// which it was the last tab of, is gone.
TEST_F(BookmarkTest, ADroppedOnlyGroupMemberTakesTheGroupWithItOnceReported) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  tabs_.windows[100] = ThreeTabsGrouped({3});
  const ShellId shell = Start();
  Page(shell, TabBookmark(3, "", "a"));
  EXPECT_EQ(tabs_.CountCalls("group_remove 100 3"), 1);
  const std::string early = LastPage(shell, "\"bookmarks\"");
  EXPECT_EQ(RowsOf(early), (std::vector<std::string>{"B1", "a"}));
  EXPECT_EQ(early.find("\"tab\":3,"), std::string::npos) << early;
  const std::string stale = LastPage(shell, "\"tabs\"");
  EXPECT_NE(stale.find("\"id\":3,"), std::string::npos) << stale;
  EXPECT_NE(stale.find("\"id\":\"g1\""), std::string::npos) << stale;
  EXPECT_EQ(tabs_.CountCalls("tag "), 1);
  for (TabItem& item : tabs_.windows[100].items) {
    item.group_id.clear();
  }
  tabs_.windows[100].groups.clear();
  ReportTabs(100);
  const std::string rows = LastPage(shell, "\"bookmarks\"");
  EXPECT_NE(rows.find("\"tab\":3,"), std::string::npos) << rows;
  const std::string list = LastPage(shell, "\"tabs\"");
  EXPECT_EQ(list.find("\"id\":3,"), std::string::npos) << list;
  EXPECT_EQ(list.find("g1"), std::string::npos) << list;
  EXPECT_EQ(tabs_.CountCalls("tag "), 1);
}

std::string GroupBookmark(const std::string& group,
                          const std::string& parent,
                          const std::string& before,
                          bool first = false) {
  return R"({"v":1,"type":"group_bookmark","guid":")" + group +
         R"(","parent":")" + parent + R"(","before_guid":")" + before + "\"" +
         (first ? R"(,"first":true)" : "") + "}";
}

// A tab group dropped in the section by its header (Mac
// BrowserState.swift:9213-9335): one closed folder there, named as the header,
// told once; with the framework's report its rows have the tabs, and the list
// has neither them nor the group. The Space's other window gets the folder too.
TEST_F(BookmarkTest, ADroppedGroupIsAClosedFolderAndItsTabsAreItsRows) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/"),
                                             Mark("b", "", "https://b/")};
  tabs_.windows[100] = ThreeTabsGrouped({2, 3});
  const ShellId shell = Start();
  const ShellId second = SecondWindow(101);
  source_.bookmarks.calls.clear();
  tabs_.calls.clear();
  const size_t told = PostsWith(shell, "\"bookmarks\"");
  Page(shell, GroupBookmark("g1", "", "b"));
  EXPECT_EQ(
      source_.bookmarks.calls,
      (std::vector<std::string>{"folder default-space [] Trip",
                                "create default-space [F1] https://two/ | T2",
                                "create default-space [F1] https://t3/ | T3",
                                "move F1 [] before b"}));
  EXPECT_EQ(tabs_.CountCalls("group_ungroup 100 g1"), 1);
  EXPECT_EQ(tabs_.CountCalls("tag "), 2);
  EXPECT_EQ(tabs_.CountCalls("group_close"), 0);
  EXPECT_EQ(tabs_.CountCalls("close"), 0);
  EXPECT_EQ(tabs_.CountCalls("activate"), 0);
  EXPECT_EQ(PostsWith(shell, "\"bookmarks\""), told + 1);
  for (TabItem& item : tabs_.windows[100].items) {
    item.group_id.clear();
  }
  tabs_.windows[100].groups.clear();
  ReportTabs(100);
  const std::vector<std::string> closed = {"a", "F1", "b"};
  EXPECT_EQ(RowsOf(LastPage(shell, "\"bookmarks\"")), closed);
  EXPECT_EQ(RowsOf(LastPage(second, "\"bookmarks\"")), closed);
  const std::string list = LastPage(shell, "\"tabs\"");
  EXPECT_NE(list.find("\"id\":1,"), std::string::npos) << list;
  EXPECT_EQ(list.find("\"id\":2,"), std::string::npos) << list;
  EXPECT_EQ(list.find("\"id\":3,"), std::string::npos) << list;
  EXPECT_EQ(list.find("g1"), std::string::npos) << list;
  Page(shell, R"({"v":1,"type":"bm_click","guid":"F1"})");
  const std::string open = LastPage(shell, "\"bookmarks\"");
  EXPECT_EQ(RowsOf(open),
            (std::vector<std::string>{"a", "F1", "B2", "B3", "b"}));
  EXPECT_NE(open.find("\"tab\":2,"), std::string::npos) << open;
  EXPECT_NE(open.find("\"tab\":3,"), std::string::npos) << open;
}

// A group without a name gives the folder what its header shows, and dropped on
// a closed folder it is that folder's first row.
TEST_F(BookmarkTest, ADroppedGroupWithoutANameNamesTheFolderAsItsHeader) {
  source_.bookmarks.Tree("default-space") = {Folder("k", ""),
                                             Mark("k1", "k", "https://k1/")};
  tabs_.windows[100] = ThreeTabsGrouped({2, 3});
  tabs_.windows[100].groups[0].title = "";
  tabs_.windows[100].groups[0].color = phi_framework::TabGroupColor::kBlue;
  const ShellId shell = Start();
  source_.bookmarks.calls.clear();
  Page(shell, GroupBookmark("g1", "k", "", true));
  ASSERT_EQ(source_.bookmarks.calls.size(), 4u);
  EXPECT_EQ(source_.bookmarks.calls.front(),
            "folder default-space [k] Blue \u00B7 2 tabs");
  EXPECT_EQ(source_.bookmarks.calls.back(), "move F1 [k] before k1");
}

TEST_F(BookmarkTest, ADroppedGroupThatNamesNoGroupOrPlaceDoesNothing) {
  source_.bookmarks.Tree("default-space") = {
      Folder("shut", ""), Mark("hidden", "shut", "https://h/"),
      Mark("b", "", "https://b/")};
  tabs_.windows[100] = ThreeTabsGrouped({2, 3});
  const ShellId shell = Start();
  const auto nothing = [&](const std::string& drop) {
    SCOPED_TRACE(drop);
    source_.bookmarks.calls.clear();
    tabs_.calls.clear();
    const size_t told = PostsWith(shell, "\"bookmarks\"");
    Page(shell, drop);
    EXPECT_TRUE(source_.bookmarks.calls.empty());
    EXPECT_EQ(tabs_.CountCalls("group_ungroup"), 0);
    EXPECT_EQ(tabs_.CountCalls("tag "), 0);
    EXPECT_EQ(PostsWith(shell, "\"bookmarks\""), told);
  };
  nothing(GroupBookmark("nope", "", ""));
  nothing(GroupBookmark("g1", "nope", ""));
  nothing(GroupBookmark("g1", "b", ""));
  nothing(GroupBookmark("g1", "shut", "hidden"));  // Not listed.
  tabs_.windows[100].items[2].split_id = "s";
  ReportTabs(100);
  nothing(GroupBookmark("g1", "", ""));
  tabs_.windows[100] = ThreeTabsGrouped({2, 3});
  ReportTabs(100);
  // Folded, only the top level is left.
  Page(shell, R"({"v":1,"type":"bm_root_toggle"})");
  nothing(GroupBookmark("g1", "shut", ""));
  nothing(GroupBookmark("g1", "", "b"));
}

// A tab group moved in the list goes by the rows the list shows: an open
// bookmark's tab, which stands in the strip but not in the list, is no place.
TEST_F(BookmarkTest, AGroupMoveGoesByTheTabsTheListShows) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  const ShellId shell = Start();
  const auto moves = [&](size_t hidden, int before) {
    TabsSnapshot strip = ThreeTabsGrouped({1});
    strip.items[hidden].tag = "a";
    tabs_.windows[100] = strip;
    ReportTabs(100);
    tabs_.calls.clear();
    Page(shell, R"({"v":1,"type":"group_move","guid":"g1","before":)" +
                    std::to_string(before) + "}");
    std::vector<std::string> calls = tabs_.calls;
    std::erase_if(calls, [](const std::string& call) {
      return !call.starts_with("group_move");
    });
    return calls;
  };
  // The strip ends with the bookmark's tab, the list with tab 2.
  EXPECT_EQ(moves(2, 0),
            (std::vector<std::string>{"group_move_after 100 g1 2"}));
  // Only that tab is between the group and the row after it: it stands there.
  EXPECT_EQ(moves(1, 3), std::vector<std::string>());
}

TEST_F(BookmarkTest, ADroppedTabGoesWhereTheSectionShowedIt) {
  source_.bookmarks.Tree("default-space") = {Folder("f", ""),
                                             Mark("b", "f", "https://b/"),
                                             Mark("c", "", "https://c/")};
  source_.bookmarks.expanded = {"f"};
  const ShellId shell = Start();
  const auto rows = [&] { return RowsOf(LastPage(shell, "\"bookmarks\"")); };
  Page(shell, TabBookmark(2, "f", "b"));
  EXPECT_EQ(rows(), (std::vector<std::string>{"f", "B1", "b", "c"}));
  Page(shell, TabBookmark(3, "f", ""));
  EXPECT_EQ(rows(), (std::vector<std::string>{"f", "B1", "b", "B2", "c"}));
  Page(shell, TabBookmark(1, "", ""));
  EXPECT_EQ(rows(),
            (std::vector<std::string>{"f", "B1", "b", "B2", "c", "B3"}));
}

// Dropped on a closed folder a tab is its first row (Mac
// BookmarkSectionController.swift:183; a bookmark goes last), and the folder
// stays closed.
TEST_F(BookmarkTest, ADroppedTabIsTheFirstRowOfAClosedFolder) {
  source_.bookmarks.Tree("default-space") = {
      Folder("k", ""), Mark("k1", "k", "https://k1/"),
      Mark("k2", "k", "https://k2/"), Folder("empty", ""),
      Mark("d", "", "https://d/")};
  const ShellId shell = Start();
  Page(shell, TabBookmark(3, "k", "", true));
  EXPECT_EQ(
      source_.bookmarks.calls,
      (std::vector<std::string>{"create default-space [k] https://t3/ | T3",
                                "move B1 [k] before k1"}));
  ReportTabs(100);
  EXPECT_EQ(RowsOf(LastPage(shell, "\"bookmarks\"")),
            (std::vector<std::string>{"k", "empty", "d"}));
  EXPECT_EQ(LastPage(shell, "\"tabs\"").find("\"id\":3,"), std::string::npos);
  source_.bookmarks.calls.clear();
  Page(shell, TabBookmark(2, "empty", "", true));
  EXPECT_EQ(source_.bookmarks.calls,
            (std::vector<std::string>{
                "create default-space [empty] https://two/ | T2"}));
  // Without `first` the place is the folder's end, open or closed.
  source_.bookmarks.calls.clear();
  Page(shell, TabBookmark(1, "k", ""));
  EXPECT_EQ(
      source_.bookmarks.calls,
      (std::vector<std::string>{"create default-space [k] https://t1/ | T1"}));
}

TEST_F(BookmarkTest, TheActiveTabStaysActiveAsTheRow) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  const ShellId shell = Start();
  tabs_.calls.clear();
  Page(shell, TabBookmark(1, "", ""));
  ReportTabs(100);
  const std::string state = LastPage(shell, "\"bookmarks\"");
  EXPECT_EQ(RowsOf(state), (std::vector<std::string>{"a", "B1"}));
  EXPECT_NE(state.find("\"active\":true"), std::string::npos) << state;
  EXPECT_EQ(tabs_.CountCalls("activate"), 0);
}

// The page sees the result only: nothing is sent while the bookmark is made,
// placed and its tab marked, then one slice.
TEST_F(BookmarkTest, ADroppedTabIsToldOnceWhenItIsDone) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  const ShellId shell = Start();
  const size_t told = PostsWith(shell, "\"bookmarks\"");
  const size_t posts = host_.posts.size();
  int marked = 0;
  tabs_.on_call = [&](const std::string& call) {
    if (call == "tag 100 3 B1") {
      ++marked;
      EXPECT_EQ(source_.bookmarks.calls.size(), 2u);
      EXPECT_EQ(host_.posts.size(), posts);
    }
  };
  Page(shell, TabBookmark(3, "", "a"));
  EXPECT_EQ(marked, 1);
  EXPECT_EQ(PostsWith(shell, "\"bookmarks\""), told + 1);
}

TEST_F(BookmarkTest, ADroppedTabThatNamesNoTabOrPlaceDoesNothing) {
  source_.bookmarks.Tree("default-space") = {
      Folder("open", ""),     Mark("a", "open", "https://a/"),
      Folder("shut", ""),     Mark("hidden", "shut", "https://h/"),
      Folder("deep", "shut"), Mark("b", "", "https://b/")};
  source_.bookmarks.Tree("s2") = {Folder("z", "")};
  source_.bookmarks.expanded = {"open"};
  PinRecord pin;
  pin.guid = "P1";
  pin.url = "https://p/";
  source_.pins.records = {pin};
  TabsSnapshot& strip = tabs_.windows[100] = ThreeTabs();
  for (const auto& [id, url] :
       std::vector<std::pair<int32_t, std::string>>{{4, "https://a/"},
                                                    {5, "https://p/"},
                                                    {6, "https://g/"},
                                                    {7, "https://s/"},
                                                    {8, ""}}) {
    TabItem tab;
    tab.id = id;
    tab.url = url;
    strip.items.push_back(tab);
  }
  strip.items[3].tag = "a";
  strip.items[4].tag = "P1";
  strip.items[5].group_id = "g1";
  strip.items[5].split_id = "s2";
  strip.items[6].split_id = "s1";
  const ShellId shell = Start();
  source_.bookmarks.calls.clear();
  const size_t told = PostsWith(shell, "\"bookmarks\"");
  const std::string drops[] = {
      TabBookmark(99, "", ""),           // No tab.
      TabBookmark(4, "", ""),            // A bookmark's tab.
      TabBookmark(5, "", ""),            // A pinned tab.
      TabBookmark(6, "", ""),            // Of a split not listed, in a group.
      TabBookmark(7, "", ""),            // Of a split not listed.
      TabBookmark(8, "", ""),            // No address.
      TabBookmark(3, "nope", ""),        // No folder.
      TabBookmark(3, "b", ""),           // A bookmark.
      TabBookmark(3, "deep", ""),        // Not listed: in a closed folder.
      TabBookmark(3, "z", "", true),     // Another Space's.
      TabBookmark(3, "", "a"),           // A row of another folder.
      TabBookmark(3, "shut", "hidden"),  // Not listed.
      TabBookmark(3, "", "nope"),        // No row.
  };
  for (const std::string& drop : drops) {
    SCOPED_TRACE(drop);
    Page(shell, drop);
    EXPECT_TRUE(source_.bookmarks.calls.empty());
    EXPECT_EQ(tabs_.CountCalls("tag 100"), 0);
    source_.bookmarks.calls.clear();
  }
  EXPECT_EQ(PostsWith(shell, "\"bookmarks\""), told);
}

// The store refused: the tab stays in the list and nothing is sent.
TEST_F(BookmarkTest, ADroppedTabTheStoreRefusesStaysATab) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  const ShellId shell = Start();
  const size_t told = PostsWith(shell, "\"bookmarks\"");
  source_.bookmarks.fail_bookmarks = true;
  Page(shell, TabBookmark(3, "", "a"));
  EXPECT_EQ(
      source_.bookmarks.calls,
      (std::vector<std::string>{"create default-space [] https://t3/ | T3"}));
  source_.bookmarks.fail_bookmarks = false;
  source_.bookmarks.fail_move = true;
  Page(shell, TabBookmark(3, "", "a"));
  EXPECT_EQ(source_.bookmarks.Tree("default-space").size(), 1u);
  EXPECT_EQ(tabs_.CountCalls("tag "), 0);
  EXPECT_EQ(PostsWith(shell, "\"bookmarks\""), told);
}

std::string BmToTabs(const std::string& guid, int before) {
  return R"({"v":1,"type":"bm_to_tabs","guid":")" + guid + R"(","before":)" +
         std::to_string(before) + "}";
}

// A bookmark row dropped in the tab list (Mac BrowserState.swift:9575-9626):
// its tab is a normal one, the row is gone in every window of the Space.
TEST_F(BookmarkTest, ABookmarkDroppedInTheTabListIsATabRowAndNoLongerARow) {
  source_.bookmarks.Tree("default-space") = {
      Mark("a", "", "https://a/"), Mark("b", "", "https://b/"), Folder("f", ""),
      Mark("f1", "f", "https://f1/")};
  source_.bookmarks.Tree("s2") = {Mark("z", "", "https://z/")};
  source_.bookmarks.expanded = {"f"};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 3, "a");
  const ShellId first = Start();
  const ShellId second = SecondWindow(101);
  const ShellId other = SecondWindow(102);
  Visit(other, "s2", 200);
  EXPECT_EQ(LastPage(first, "\"tabs\"").find("\"id\":3,"), std::string::npos);
  source_.bookmarks.calls.clear();
  tabs_.calls.clear();
  const size_t told = PostsWith(other, "\"bookmarks\"");
  std::vector<std::string> before_delete;
  source_.bookmarks.on_delete = [&] { before_delete = tabs_.calls; };
  Page(first, BmToTabs("a", 2));
  EXPECT_EQ(before_delete,
            (std::vector<std::string>{"tag 100 3 ", "before 100 3 2"}));
  EXPECT_EQ(source_.bookmarks.calls, (std::vector<std::string>{"delete a"}));
  for (const char* verb : {"activate", "open", "close", "toend", "place",
                           "reload", "inplace", "keep"}) {
    EXPECT_EQ(tabs_.CountCalls(verb), 0) << verb;
  }
  ReportTabs(100);
  const std::vector<std::string> rows = {"b", "f", "f1"};
  EXPECT_EQ(RowsOf(LastPage(first, "\"bookmarks\"")), rows);
  const std::string list = LastPage(first, "\"tabs\"");
  EXPECT_NE(list.find("\"id\":3,"), std::string::npos) << list;
  EXPECT_EQ(RowsOf(LastPage(second, "\"bookmarks\"")), rows);
  EXPECT_EQ(PostsWith(other, "\"bookmarks\""), told);
}

// The page is told nothing while the tab and the store are changed, then the
// row's end and the tab's row together.
TEST_F(BookmarkTest, ABookmarkDroppedInTheTabListIsToldOnceWhenItIsDone) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/"),
                                             Mark("b", "", "https://b/")};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 3, "a");
  const ShellId shell = Start();
  const size_t posts = host_.posts.size();
  const size_t rows = PostsWith(shell, "\"bookmarks\"");
  const size_t lists = PostsWith(shell, "\"tabs\"");
  std::vector<size_t> during;
  tabs_.on_call = [&](const std::string& call) {
    if (during.size() < 2 &&
        (call == "tag 100 3 " || call == "before 100 3 2")) {
      during.push_back(host_.posts.size());
    }
  };
  source_.bookmarks.on_delete = [&] { during.push_back(host_.posts.size()); };
  Page(shell, BmToTabs("a", 2));
  EXPECT_EQ(during, (std::vector<size_t>{posts, posts, posts}));
  EXPECT_EQ(PostsWith(shell, "\"bookmarks\""), rows + 1);
  EXPECT_EQ(PostsWith(shell, "\"tabs\""), lists + 1);
  EXPECT_NE(LastPage(shell, "\"tabs\"").find("\"id\":3,"), std::string::npos);
  EXPECT_EQ(RowsOf(LastPage(shell, "\"bookmarks\"")),
            (std::vector<std::string>{"b"}));
  // The list told is older than the drop: it still has the old mark. That moves
  // the tab nowhere else.
  EXPECT_EQ(tabs_.CountCalls("toend"), 0);
}

TEST_F(BookmarkTest, AClosedBookmarkDroppedInTheTabListOpensAsATab) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/"),
                                             Mark("b", "", "https://b/")};
  const ShellId shell = Start();
  tabs_.calls.clear();
  tabs_.opens_succeed = false;
  const size_t told = PostsWith(shell, "\"bookmarks\"");
  Page(shell, BmToTabs("b", 0));
  EXPECT_TRUE(source_.bookmarks.calls.empty());
  EXPECT_EQ(PostsWith(shell, "\"bookmarks\""), told);
  tabs_.opens_succeed = true;
  tabs_.calls.clear();
  Page(shell, BmToTabs("b", 0));
  EXPECT_EQ(tabs_.CountCalls("open 100 https://b/"), 1);
  EXPECT_EQ(tabs_.CountCalls("place"), 0);
  EXPECT_EQ(tabs_.CountCalls("tag"), 0);
  EXPECT_EQ(source_.bookmarks.calls, (std::vector<std::string>{"delete b"}));
  EXPECT_EQ(RowsOf(LastPage(shell, "\"bookmarks\"")),
            (std::vector<std::string>{"a"}));
}

// A URL rule of the Space sends the page of the tab just opened to another
// Space, and the tab goes, after the framework gave its id. The page is not
// lost, so the bookmark is removed all the same, as on Mac (BrowserState.swift:
// 9615-9625: a tab without a binding, then the removal).
TEST_F(BookmarkTest, ABookmarkWhosePageAUrlRuleSendsElsewhereIsStillRemoved) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/"),
                                             Mark("b", "", "https://b/")};
  const ShellId shell = Start();
  tabs_.calls.clear();
  Page(shell, BmToTabs("b", 2));
  EXPECT_EQ(tabs_.CountCalls("open 100 https://b/"), 1);
  // The strip never lists the new tab again.
  ReportTabs(100);
  EXPECT_EQ(source_.bookmarks.calls, (std::vector<std::string>{"delete b"}));
  EXPECT_EQ(RowsOf(LastPage(shell, "\"bookmarks\"")),
            (std::vector<std::string>{"a"}));
  EXPECT_EQ(tabs_.CountCalls("open"), 1);
  EXPECT_EQ(tabs_.CountCalls("close"), 0);
}

TEST_F(BookmarkTest, ADropInTheTabListOfNoRowOrAtNoPlaceDoesNothing) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/"),
                                             Folder("f", ""),
                                             Mark("f1", "f", "https://f1/")};
  PinRecord pin;
  pin.guid = "P1";
  pin.url = "https://p/";
  source_.pins.records = {pin};
  TabsSnapshot& strip = tabs_.windows[100] = ThreeTabs();
  for (int32_t id : {4, 5, 6}) {
    TabItem tab;
    tab.id = id;
    tab.url = "https://more/";
    strip.items.push_back(tab);
  }
  strip.items[2].tag = "a";
  strip.items[3].tag = "P1";
  strip.items[4].group_id = "g1";
  strip.items[5].group_id = "g1";
  const ShellId shell = Start();
  tabs_.calls.clear();
  source_.bookmarks.calls.clear();
  const size_t told = PostsWith(shell, "\"bookmarks\"");
  const std::string drops[] = {
      BmToTabs("nope", 2),  // No row.
      BmToTabs("f1", 2),    // Not listed: in a closed folder.
      BmToTabs("f", 2),     // A folder.
      BmToTabs("a", 7),     // No tab.
      BmToTabs("a", 3),     // Its own tab, which is no row of the list.
      BmToTabs("a", 4),     // A pinned tab.
      BmToTabs("a", 6),     // Inside a group.
  };
  for (const std::string& drop : drops) {
    SCOPED_TRACE(drop);
    Page(shell, drop);
    EXPECT_TRUE(source_.bookmarks.calls.empty());
    for (const char* verb : {"tag", "open", "before", "toend", "place"}) {
      EXPECT_EQ(tabs_.CountCalls(verb), 0) << verb;
    }
    source_.bookmarks.calls.clear();
    tabs_.calls.clear();
  }
  EXPECT_EQ(PostsWith(shell, "\"bookmarks\""), told);
  // Before the group's first tab is a place.
  Page(shell, BmToTabs("a", 5));
  EXPECT_EQ(tabs_.CountCalls("before 100 3 5"), 1);
}

TEST_F(BookmarkTest, ASpaceWithoutBookmarksTakesNoDropInItsTabList) {
  const ShellId shell = Start();
  tabs_.calls.clear();
  Page(shell, BmToTabs("a", 2));
  EXPECT_TRUE(source_.bookmarks.calls.empty());
  EXPECT_EQ(tabs_.CountCalls("open"), 0);
}

// The store keeps the bookmark: its tab is the row's again.
TEST_F(BookmarkTest, ABookmarkTheStoreKeepsHasItsTabBack) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 3, "a");
  const ShellId shell = Start();
  tabs_.calls.clear();
  source_.bookmarks.calls.clear();
  source_.bookmarks.fail_delete = true;
  const size_t told = PostsWith(shell, "\"bookmarks\"");
  Page(shell, BmToTabs("a", 2));
  EXPECT_EQ(tabs_.calls, (std::vector<std::string>{
                             "tag 100 3 ", "before 100 3 2", "tag 100 3 a"}));
  EXPECT_EQ(source_.bookmarks.calls, (std::vector<std::string>{"delete a"}));
  EXPECT_EQ(PostsWith(shell, "\"bookmarks\""), told);
  ReportTabs(100);
  controller_.OnShellPageReady(shell);
  EXPECT_NE(LastPage(shell, "\"bookmarks\"").find("\"tab\":3,"),
            std::string::npos);
}

// The bookmark's tab in another window is not this window's to close: there it
// becomes a normal tab.
TEST_F(BookmarkTest, ADroppedBookmarksTabInAnotherWindowStaysOpen) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 3, "a");
  const ShellId shell = Start();
  const ShellId second = SecondWindow(101);
  Retag(tabs_, 101, 2, "a");
  ReportTabs(101);
  tabs_.calls.clear();
  Page(shell, BmToTabs("a", 2));
  EXPECT_EQ(tabs_.CountCalls("close"), 0);
  EXPECT_EQ(tabs_.CountCalls("tag 101 2 "), 1);
  ReportTabs(101);
  EXPECT_NE(LastPage(second, "\"tabs\"").find("\"id\":2,"), std::string::npos);
}

std::string PinBookmark(const std::string& guid,
                        const std::string& parent,
                        const std::string& before,
                        bool first = false) {
  return R"({"v":1,"type":"pin_bookmark","guid":")" + guid + R"(","parent":")" +
         parent + R"(","before_guid":")" + before + "\"" +
         (first ? R"(,"first":true)" : "") + "}";
}

PinRecord Pin(const char* guid) {
  PinRecord pin;
  pin.guid = guid;
  pin.url = std::string("https://") + guid + "/";
  pin.title = std::string("t-") + guid;
  return pin;
}

// A pinned cell dropped in the section (Mac BrowserState.swift:9343-9399): its
// record is a row there, its tab in this window the row's before the framework
// has reported the new mark and after. The Space's other windows get a row that
// is not open.
TEST_F(BookmarkTest, ADroppedCellIsARowAndNoLongerACell) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/"),
                                             Mark("b", "", "https://b/")};
  source_.pins.records = {Pin("P"), Pin("R")};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 3, "P");
  const ShellId first = Start();
  const ShellId second = SecondWindow(101);
  source_.bookmarks.calls.clear();
  source_.pins.calls.clear();
  tabs_.calls.clear();
  Page(first, PinBookmark("P", "", "a"));
  EXPECT_EQ(
      source_.bookmarks.calls,
      (std::vector<std::string>{"create default-space [] https://t3/ | t-P",
                                "move B1 [] before a"}));
  EXPECT_EQ(source_.pins.calls, (std::vector<std::string>{"remove P"}));
  const std::vector<std::string> rows = {"B1", "a", "b"};
  for (const char* when : {"before the report", "after it"}) {
    SCOPED_TRACE(when);
    const std::string state = LastPage(first, "\"bookmarks\"");
    EXPECT_EQ(RowsOf(state), rows);
    EXPECT_NE(state.find("\"tab\":3,"), std::string::npos) << state;
    EXPECT_EQ(LastPage(first, "\"tabs\"").find("\"id\":3,"), std::string::npos);
    const std::string cells = LastPage(first, "\"pinned\"");
    EXPECT_EQ(cells.find("\"guid\":\"P\""), std::string::npos) << cells;
    EXPECT_NE(cells.find("\"guid\":\"R\""), std::string::npos) << cells;
    EXPECT_EQ(tabs_.CountCalls("tag "), 1);
    EXPECT_EQ(tabs_.CountCalls("tag 100 3 B1"), 1);
    ReportTabs(100);
  }
  for (const char* verb : {"activate", "open", "close", "toend", "before",
                           "place", "reload", "inplace", "keep"}) {
    EXPECT_EQ(tabs_.CountCalls(verb), 0) << verb;
  }
  const std::string there = LastPage(second, "\"bookmarks\"");
  EXPECT_EQ(RowsOf(there), rows);
  EXPECT_EQ(there.find("\"tab\":3,"), std::string::npos) << there;
  EXPECT_EQ(LastPage(second, "\"pinned\"").find("\"guid\":\"P\""),
            std::string::npos);
}

// Into a closed folder it is the first row, as a tab is (Mac
// SidebarTabListViewController.swift:2884-2886), and the folder stays closed.
TEST_F(BookmarkTest, ADroppedCellGoesWhereTheSectionShowedIt) {
  source_.bookmarks.Tree("default-space") = {Folder("f", ""),
                                             Mark("b", "f", "https://b/"),
                                             Folder("k", ""),
                                             Mark("k1", "k", "https://k1/"),
                                             Mark("k2", "k", "https://k2/"),
                                             Folder("empty", "")};
  source_.bookmarks.expanded = {"f"};
  for (const char* guid : {"P1", "P2", "P3", "P4", "P5"}) {
    source_.pins.records.push_back(Pin(guid));
  }
  const ShellId shell = Start();
  const auto rows = [&] { return RowsOf(LastPage(shell, "\"bookmarks\"")); };
  Page(shell, PinBookmark("P1", "f", "b"));
  EXPECT_EQ(rows(), (std::vector<std::string>{"f", "B1", "b", "k", "empty"}));
  Page(shell, PinBookmark("P2", "f", ""));
  EXPECT_EQ(rows(),
            (std::vector<std::string>{"f", "B1", "b", "B2", "k", "empty"}));
  Page(shell, PinBookmark("P3", "", ""));
  EXPECT_EQ(rows(), (std::vector<std::string>{"f", "B1", "b", "B2", "k",
                                              "empty", "B3"}));
  source_.bookmarks.calls.clear();
  Page(shell, PinBookmark("P4", "k", "", true));
  Page(shell, PinBookmark("P5", "empty", "", true));
  EXPECT_EQ(
      source_.bookmarks.calls,
      (std::vector<std::string>{"create default-space [k] https://P4/ | t-P4",
                                "move B4 [k] before k1",
                                "create default-space [empty] https://P5/ | "
                                "t-P5"}));
  EXPECT_EQ(rows(), (std::vector<std::string>{"f", "B1", "b", "B2", "k",
                                              "empty", "B3"}));
}

TEST_F(BookmarkTest, TheActiveCellsTabStaysActiveAsTheRow) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  source_.pins.records = {Pin("P")};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 1, "P");
  const ShellId shell = Start();
  tabs_.calls.clear();
  Page(shell, PinBookmark("P", "", ""));
  ReportTabs(100);
  const std::string state = LastPage(shell, "\"bookmarks\"");
  EXPECT_EQ(RowsOf(state), (std::vector<std::string>{"a", "B1"}));
  EXPECT_NE(state.find("\"active\":true"), std::string::npos) << state;
  EXPECT_EQ(tabs_.CountCalls("activate"), 0);
}

// Nothing is sent while the bookmark is made, the tab marked and the record
// removed.
TEST_F(BookmarkTest, ADroppedCellIsToldWhenItIsDone) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  source_.pins.records = {Pin("P")};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 3, "P");
  const ShellId shell = Start();
  const size_t posts = host_.posts.size();
  const size_t told = PostsWith(shell, "\"bookmarks\"");
  std::vector<size_t> during;
  const auto note = [&] { during.push_back(host_.posts.size()); };
  source_.bookmarks.on_create = note;
  source_.pins.on_remove = note;
  tabs_.on_call = [&](const std::string& call) {
    if (call == "tag 100 3 B1") {
      note();
    }
  };
  Page(shell, PinBookmark("P", "", "a"));
  EXPECT_EQ(during, (std::vector<size_t>{posts, posts, posts}));
  EXPECT_EQ(PostsWith(shell, "\"bookmarks\""), told + 1);
}

// The page hides a dropped cell until its next pinned slice, so a drop that
// does nothing gets one too.
TEST_F(BookmarkTest, ADroppedCellThatNamesNoCellOrPlaceIsShownAgain) {
  source_.bookmarks.Tree("default-space") = {
      Folder("open", ""), Mark("a", "open", "https://a/"), Folder("shut", ""),
      Mark("hidden", "shut", "https://h/"), Mark("b", "", "https://b/")};
  source_.bookmarks.expanded = {"open"};
  source_.pins.records = {Pin("P"), Pin("S1"), Pin("S2")};
  for (const size_t pane : {1, 2}) {
    source_.pins.records[pane].unit = {"S1", "S2"};
    source_.pins.records[pane].layout = "vertical";
  }
  source_.pins.records[2].url = "";
  const ShellId shell = Start();
  source_.bookmarks.calls.clear();
  source_.pins.calls.clear();
  tabs_.calls.clear();
  const size_t told = PostsWith(shell, "\"bookmarks\"");
  const std::string drops[] = {
      PinBookmark("nope", "", ""),  // No cell.
      PinBookmark("S1", "", ""),  // Of a split with a pane without an address.
      PinBookmark("P", "nope", ""),        // No folder.
      PinBookmark("P", "b", ""),           // A bookmark.
      PinBookmark("P", "", "a"),           // A row of another folder.
      PinBookmark("P", "shut", "hidden"),  // Not listed.
  };
  const auto refused = [&](const std::string& drop) {
    SCOPED_TRACE(drop);
    const size_t cells = PostsWith(shell, "\"pinned\"");
    Page(shell, drop);
    EXPECT_TRUE(source_.bookmarks.calls.empty());
    EXPECT_TRUE(source_.pins.calls.empty());
    EXPECT_EQ(tabs_.CountCalls("tag "), 0);
    EXPECT_EQ(PostsWith(shell, "\"pinned\""), cells + 1);
    EXPECT_NE(LastPage(shell, "\"pinned\"").find("\"guid\":\"P\""),
              std::string::npos);
    source_.bookmarks.calls.clear();
  };
  for (const std::string& drop : drops) {
    refused(drop);
  }
  EXPECT_EQ(PostsWith(shell, "\"bookmarks\""), told);
  // A folded section lists no row: only the top level is left.
  Page(shell, R"({"v":1,"type":"bm_root_toggle"})");
  source_.bookmarks.calls.clear();
  refused(PinBookmark("P", "open", ""));
  refused(PinBookmark("P", "", "b"));
}

// A pinned split's cell (Mac BrowserState.swift:9410-9496) is one row, open as
// the split its panes stay in: in the first list after the drop, whose panes
// still have their old marks, as in the later ones. In the Space's other
// window, where it was open too, the row is closed and the panes are normal
// tabs.
TEST_F(BookmarkTest, ADroppedPinnedSplitIsARowOpenAsItsSplit) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  source_.pins.records = {Pin("S1"), Pin("S2"), Pin("R")};
  for (const size_t pane : {0, 1}) {
    source_.pins.records[pane].unit = {"S1", "S2"};
    source_.pins.records[pane].layout = "vertical";
  }
  const auto open_in = [&](int64_t window) {
    tabs_.windows[window] = ThreeTabs();
    TabSplit split;
    split.id = "s" + std::to_string(window);
    split.tabs = {1, 2};
    tabs_.windows[window].splits = {split};
    for (const int32_t pane : {1, 2}) {
      tabs_.windows[window].items[static_cast<size_t>(pane) - 1].split_id =
          split.id;
      Retag(tabs_, window, pane, pane == 1 ? "S1" : "S2");
    }
  };
  open_in(100);
  const ShellId first = Start();
  const ShellId second = SecondWindow(101);
  open_in(101);
  ReportTabs(101);
  tabs_.calls.clear();
  source_.bookmarks.calls.clear();
  source_.pins.calls.clear();
  const size_t posts = host_.posts.size();
  std::vector<size_t> during;
  tabs_.on_call = [&](const std::string& call) {
    if (during.size() < 2 && call.starts_with("tag 100 ")) {
      during.push_back(host_.posts.size());
    }
  };
  Page(first, PinBookmark("S1", "", "", true));
  tabs_.on_call = nullptr;
  // The page hears nothing before the marks are cleared.
  EXPECT_EQ(during, (std::vector<size_t>{posts, posts}));
  EXPECT_EQ(source_.pins.calls, (std::vector<std::string>{"remove unit S1"}));
  const std::vector<std::string> rows = {"B1", "a"};
  for (const char* when : {"before the report", "after it"}) {
    SCOPED_TRACE(when);
    const std::string state = LastPage(first, "\"bookmarks\"");
    EXPECT_EQ(RowsOf(state), rows);
    EXPECT_NE(state.find("\"tab\":1,"), std::string::npos) << state;
    EXPECT_NE(state.find("\"tab\":2,"), std::string::npos) << state;
    EXPECT_NE(state.find("\"active\":true"), std::string::npos) << state;
    const std::string normal = LastPage(first, "\"tabs\"");
    EXPECT_EQ(normal.find("\"id\":1,"), std::string::npos) << normal;
    EXPECT_EQ(normal.find("\"id\":2,"), std::string::npos) << normal;
    const std::string cells = LastPage(first, "\"pinned\"");
    EXPECT_EQ(cells.find("\"guid\":\"S"), std::string::npos) << cells;
    EXPECT_NE(cells.find("\"guid\":\"R\""), std::string::npos) << cells;
    ReportTabs(100);
  }
  for (const char* verb :
       {"activate", "open", "close", "toend 100", "before", "place", "reload",
        "inplace", "keep", "split 100", "unsplit", "unpane", "join"}) {
    EXPECT_EQ(tabs_.CountCalls(verb), 0) << verb;
  }
  ReportTabs(101);
  const std::string there = LastPage(second, "\"bookmarks\"");
  EXPECT_EQ(RowsOf(there), rows);
  EXPECT_EQ(there.find("\"tab\":1,"), std::string::npos) << there;
  EXPECT_EQ(LastPage(second, "\"pinned\"").find("\"guid\":\"S"),
            std::string::npos);
  const std::string normal = LastPage(second, "\"tabs\"");
  EXPECT_NE(normal.find("\"id\":1,"), std::string::npos) << normal;
  EXPECT_NE(normal.find("\"id\":2,"), std::string::npos) << normal;
}

TEST_F(BookmarkTest, ACellDroppedWhileNoBrowserIsPresentedIsShownAgain) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  source_.pins.records = {Pin("P")};
  const ShellId shell = Start();
  // The next Space's Browser is asked for and not there yet.
  Page(shell, R"({"v":1,"type":"space_select","space_id":"s2"})");
  const size_t cells = PostsWith(shell, "\"pinned\"");
  Page(shell, PinBookmark("P", "", ""));
  EXPECT_TRUE(source_.bookmarks.calls.empty());
  EXPECT_EQ(source_.pins.records.size(), 1u);
  EXPECT_EQ(PostsWith(shell, "\"pinned\""), cells + 1);
}

TEST_F(BookmarkTest, ADroppedCellTheStoreRefusesIsShownAgain) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  source_.pins.records = {Pin("P")};
  const ShellId shell = Start();
  const size_t told = PostsWith(shell, "\"bookmarks\"");
  const size_t cells = PostsWith(shell, "\"pinned\"");
  source_.bookmarks.fail_bookmarks = true;
  Page(shell, PinBookmark("P", "", "a"));
  EXPECT_EQ(
      source_.bookmarks.calls,
      (std::vector<std::string>{"create default-space [] https://P/ | t-P"}));
  EXPECT_EQ(PostsWith(shell, "\"bookmarks\""), told);
  EXPECT_EQ(PostsWith(shell, "\"pinned\""), cells + 1);
  EXPECT_NE(LastPage(shell, "\"pinned\"").find("\"guid\":\"P\""),
            std::string::npos);
}

// The bookmark has one tab: the record's others, in another window and here,
// become normal tabs, as when it is unpinned.
TEST_F(BookmarkTest, ADroppedCellsOtherTabsBecomeNormalTabs) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  source_.pins.records = {Pin("P")};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 1, "P");
  Retag(tabs_, 100, 3, "P");
  const ShellId shell = Start();
  const ShellId second = SecondWindow(101);
  Retag(tabs_, 101, 2, "P");
  ReportTabs(101);
  tabs_.calls.clear();
  std::vector<std::string> before_remove;
  source_.pins.on_remove = [&] { before_remove = tabs_.calls; };
  Page(shell, PinBookmark("P", "", ""));
  EXPECT_EQ(std::ranges::count_if(before_remove,
                                  [](const std::string& call) {
                                    return call.find(" 101 ") !=
                                           std::string::npos;
                                  }),
            0);
  EXPECT_EQ(tabs_.CountCalls("close"), 0);
  EXPECT_EQ(tabs_.CountCalls("tag 100 3 "), 1);
  EXPECT_EQ(tabs_.CountCalls("tag 101 2 "), 1);
  EXPECT_EQ(tabs_.CountCalls("toend 101 2"), 1);
  ReportTabs(100);
  ReportTabs(101);
  EXPECT_NE(LastPage(shell, "\"bookmarks\"").find("\"tab\":1,"),
            std::string::npos);
  EXPECT_NE(LastPage(shell, "\"tabs\"").find("\"id\":3,"), std::string::npos);
  EXPECT_NE(LastPage(second, "\"tabs\"").find("\"id\":2,"), std::string::npos);
}

TEST_F(BookmarkTest, TheHeaderFoldsTheSectionOfThatSpaceOnly) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  source_.bookmarks.Tree("s2") = {Mark("z", "", "https://z/")};
  const ShellId shell = Start();
  Page(shell, "{\"v\":1,\"type\":\"bm_root_toggle\"}");
  EXPECT_EQ(source_.bookmarks.collapsed,
            (std::set<std::string>{"default-space"}));
  std::string state = LastPage(shell, "\"bookmarks\"");
  EXPECT_NE(state.find("\"expanded\":false,\"items\":[]"), std::string::npos)
      << state;
  Visit(shell, "s2", 200);
  EXPECT_NE(LastPage(shell, "\"bookmarks\"").find("\"guid\":\"z\""),
            std::string::npos);
}

TEST_F(BookmarkTest, AnOpenStateBelongsToItsOwnBrowser) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 2, "a");
  const ShellId first = Start();
  const ShellId second = SecondWindow(101);
  EXPECT_NE(LastPage(first, "\"bookmarks\"").find("\"tab\":2"),
            std::string::npos);
  EXPECT_NE(LastPage(second, "\"bookmarks\"").find("\"tab\":0"),
            std::string::npos);
}

TEST_F(BookmarkTest, RenamingTheSpaceRenamesTheHeader) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  const ShellId shell = Start();
  RightClickArea(shell);
  Choose(shell, "rename_space");
  Press(shell, "rename", "Fresh");
  EXPECT_NE(LastPage(shell, "\"bookmarks\"").find("\"title\":\"Fresh\""),
            std::string::npos);
}

TEST_F(BookmarkTest, ASendInTheGapOfASpaceSwitchJudgesTheOldBrowsersOwnMarks) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  source_.bookmarks.Tree("s2") = {Mark("z", "", "https://z/")};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 2, "a");
  const ShellId shell = Start();
  tabs_.calls.clear();
  // While the window is switching to s2 (its spaces slice is out, Browser 100
  // is still the one presented) the old Browser reports a change.
  bool fired = false;
  host_.on_post = [&](ShellId) {
    if (fired || host_.posts.empty() ||
        host_.posts.back().json.find("\"current\":\"s2\"") ==
            std::string::npos) {
      return;
    }
    fired = true;
    ViewOf view(100, tabs_.windows[100]);
    controller_.OnWindowChanged(view.view,
                                phi_framework::WindowChangeReason::kBulk);
  };
  Page(shell, "{\"v\":1,\"type\":\"space_select\",\"space_id\":\"s2\"}");
  host_.on_post = nullptr;
  ASSERT_TRUE(fired);
  // The tag of Space default-space's bookmark is not stripped for good.
  EXPECT_EQ(tabs_.CountCalls("tag 100 2 "), 0);
}

TEST_F(BookmarkTest, AStoreThatIsNotUsableClearsNoMark) {
  source_.bookmarks.usable = false;  // Its trees read as empty.
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 2, "a");
  Start();
  EXPECT_EQ(tabs_.CountCalls("tag 100 2 "), 0);
}

TEST_F(BookmarkTest, TheControllerKeepsTheIconOfAnOpenBookmarkAndOfAHiddenOne) {
  source_.bookmarks.Tree("default-space") = {Folder("f", ""),
                                             Mark("a", "f", "https://a/")};
  tabs_.windows[100] = ThreeTabs("https://a/");
  Retag(tabs_, 100, 2, "a");
  tabs_.favicons[2] = SolidFavicon(16, 16, 7);
  Start();  // Folder f is folded: the row of a is not listed.
  TabsSnapshot now = tabs_.windows[100];
  ViewOf view(100, now);
  controller_.OnWindowChanged(view.view,
                              phi_framework::WindowChangeReason::kFaviconReady);
  ASSERT_TRUE(source_.pins.favicons.count("a"));
  EXPECT_EQ(source_.pins.favicons["a"].bgra, SolidFavicon(16, 16, 7).bgra);
}

TEST_F(BookmarkTest, AnAudibleBookmarkTabShowsOnItsRowAndUnmutedAgainClearsIt) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 2, "a");
  const ShellId shell = Start();
  TabsSnapshot now = tabs_.windows[100];
  now.items[1].audible = true;
  controller_.OnWindowChanged(ViewOf(100, now).view,
                              phi_framework::WindowChangeReason::kAudio);
  host_.RunTasks();
  EXPECT_NE(LastPage(shell, "\"bookmarks\"").find("\"audible\":true,"),
            std::string::npos)
      << LastPage(shell, "\"bookmarks\"");
}

// --- Menus
// ---------------------------------------------------------------------

TEST_F(BookmarkTest, AddToBookmarkMakesABookmarkAndLeavesTheTabAlone) {
  const ShellId shell = Start();
  tabs_.calls.clear();
  RightClickTab(shell, 2);
  Choose(shell, "add_bookmark");
  ASSERT_EQ(source_.bookmarks.Tree("default-space").size(), 1u);
  EXPECT_EQ(source_.bookmarks.Tree("default-space")[0].url, "https://two/");
  EXPECT_EQ(tabs_.CountCalls("tag"), 0);
  EXPECT_EQ(tabs_.CountCalls("close"), 0);
  // The page was told: the section shows, the tab is still a normal tab.
  EXPECT_NE(LastPage(shell, "\"bookmarks\"").find("\"shown\":true"),
            std::string::npos);
  EXPECT_NE(LastPage(shell, "\"tabs\"").find("\"id\":2,"), std::string::npos);
}

TEST_F(BookmarkTest, TheTabMenuListsTheFoldersAsASubmenu) {
  source_.bookmarks.Tree("default-space") = {Folder("f", ""), Folder("g", "f")};
  const ShellId shell = Start();
  RightClickTab(shell, 2);
  const std::string open = LastOpen(shell, "menu");
  EXPECT_NE(open.find("\"id\":\"folder:g\""), std::string::npos) << open;
  EXPECT_NE(open.find("\"id\":\"folder_new\""), std::string::npos);
}

TEST_F(BookmarkTest, AddToAFolderPutsTheBookmarkInsideThatFolder) {
  source_.bookmarks.Tree("default-space") = {Folder("f", ""), Folder("g", "f")};
  const ShellId shell = Start();
  RightClickTab(shell, 2);
  Choose(shell, "folder:g");
  const auto& tree = source_.bookmarks.Tree("default-space");
  ASSERT_EQ(tree.size(), 3u);
  EXPECT_EQ(tree[2].parent, "g");
  EXPECT_EQ(tree[2].url, "https://two/");
}

TEST_F(BookmarkTest, TheMenuOffersAFolderWithSubFoldersAsItsOwnFirstItem) {
  source_.bookmarks.Tree("default-space") = {Folder("f", ""), Folder("g", "f")};
  const ShellId shell = Start();
  RightClickTab(shell, 2);
  const std::string open = LastOpen(shell, "menu");
  // folder:f is in the menu twice: the parent item and its own first item.
  const size_t first = open.find("\"id\":\"folder:f\"");
  ASSERT_NE(first, std::string::npos) << open;
  const size_t second = open.find("\"id\":\"folder:f\"", first + 1);
  ASSERT_NE(second, std::string::npos) << open;
  // The own item comes before the sub-folder g.
  const size_t sub = open.find("\"id\":\"folder:g\"");
  ASSERT_NE(sub, std::string::npos) << open;
  EXPECT_LT(second, sub) << open;
}

TEST_F(BookmarkTest, AddToTheFolderItselfPutsTheBookmarkDirectlyInIt) {
  source_.bookmarks.Tree("default-space") = {Folder("f", ""), Folder("g", "f")};
  const ShellId shell = Start();
  RightClickTab(shell, 2);
  Choose(shell, "folder:f");
  const auto& tree = source_.bookmarks.Tree("default-space");
  ASSERT_EQ(tree.size(), 3u);
  EXPECT_EQ(tree[2].parent, "f");
  EXPECT_EQ(tree[2].url, "https://two/");
}

TEST_F(BookmarkTest, AddToTheFolderItselfWithAFailingStoreMakesNothing) {
  source_.bookmarks.Tree("default-space") = {Folder("f", ""), Folder("g", "f")};
  const ShellId shell = Start();
  source_.bookmarks.fail_bookmarks = true;
  RightClickTab(shell, 2);
  Choose(shell, "folder:f");
  EXPECT_EQ(source_.bookmarks.Tree("default-space").size(), 2u);
}

TEST_F(BookmarkTest, NewFolderAsksForANameThenMakesTheFolderAndTheBookmark) {
  const ShellId shell = Start();
  RightClickTab(shell, 2);
  Choose(shell, "folder_new");
  Press(shell, "save", "Reading");
  const auto& tree = source_.bookmarks.Tree("default-space");
  ASSERT_EQ(tree.size(), 2u);
  EXPECT_EQ(tree[0].title, "Reading");
  EXPECT_TRUE(tree[0].folder);
  EXPECT_EQ(tree[1].parent, tree[0].guid);
}

TEST_F(BookmarkTest, TheNewFolderBoxHasMacsWords) {
  const ShellId shell = Start();
  RightClickTab(shell, 2);
  Choose(shell, "folder_new");
  const std::string dialog = LastOpen(shell, "dialog");
  EXPECT_NE(dialog.find("\"title\":\"New Folder\""), std::string::npos);
  EXPECT_NE(dialog.find("Create a new folder to organize your bookmarks."),
            std::string::npos);
  EXPECT_NE(dialog.find("\"placeholder\":\"Folder Name\""), std::string::npos);
  EXPECT_TRUE(JsonEq(R"({"id":"cancel","label":"Cancel"})",
                     OverlayFind(dialog, R"({"id":"cancel"})")));
  EXPECT_TRUE(JsonEq(R"({"id":"save","label":"Save","default":true})",
                     OverlayFind(dialog, R"({"id":"save"})")));
}

TEST_F(BookmarkTest, NewFolderWithAnEmptyNameOrCancelledMakesNothing) {
  const ShellId shell = Start();
  RightClickTab(shell, 2);
  Choose(shell, "folder_new");
  Press(shell, "save", "   ");
  RightClickTab(shell, 2);
  Choose(shell, "folder_new");
  Press(shell, "cancel");
  EXPECT_TRUE(source_.bookmarks.Tree("default-space").empty());
}

TEST_F(BookmarkTest, AClosedPinnedCellCanBeBookmarkedFromItsSavedUrl) {
  PinRecord r;
  r.guid = "P1";
  r.url = "https://pinned/";
  r.title = "Pinned";
  source_.pins.records = {r};
  const ShellId shell = Start();
  Page(shell,
       "{\"v\":1,\"type\":\"pin_menu\",\"guid\":\"P1\",\"x\":3,\"y\":4}");
  Choose(shell, "add_bookmark");
  const auto& tree = source_.bookmarks.Tree("default-space");
  ASSERT_EQ(tree.size(), 1u);
  EXPECT_EQ(tree[0].url, "https://pinned/");
}

TEST_F(BookmarkTest, AreaMenuNewFolderMakesAnUntitledFolderAndStartsItsRename) {
  const ShellId shell = Start();
  RightClickArea(shell);
  Choose(shell, "new_folder");
  const auto& tree = source_.bookmarks.Tree("default-space");
  ASSERT_EQ(tree.size(), 1u);
  EXPECT_EQ(tree[0].title, "Untitled");
  EXPECT_EQ(Member(LastPage(shell, "\"type\":\"bookmark_edit\""), "guid"),
            "\"" + tree[0].guid + "\"");
  // The page document has the keyboard before it is told to edit (the field
  // is typed into with no click).
  ASSERT_GE(host_.focus_log.size(), 2u);
  EXPECT_EQ("shell-page", host_.focus_log[host_.focus_log.size() - 2]);
  EXPECT_EQ("post", host_.focus_log.back());
  // The row was already in the section when the event came.
  EXPECT_NE(LastPage(shell, "\"bookmarks\"").find("\"guid\":\"" + tree[0].guid),
            std::string::npos);
}

TEST_F(BookmarkTest, ABookmarkRowsMenuAndItsChoices) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 2, "a");
  tabs_.windows[100].items[1].url = "https://a/moved";
  const ShellId shell = Start();
  Page(shell, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"a\",\"x\":3,\"y\":4}");
  const std::string open = LastOpen(shell, "menu");
  EXPECT_NE(open.find("\"id\":\"close_tab\""), std::string::npos) << open;
  Choose(shell, "replace_saved_url");
  EXPECT_EQ(source_.bookmarks.Tree("default-space")[0].url, "https://a/moved");
}

// Edit Bookmark > Edit... opens the editor in Mac's
// .bookmark mode (EditPinnedTabView.swift:493, :537, the labels and
// placeholders, :673, :786, :795) with the record's name and saved address
// (BookmarkModel+Sidebar.swift:482-488) and this Space's folders, the root
// "Bookmarks Bar" first and the bookmark's folder selected (EV:1029-1063).
TEST_F(BookmarkTest, EditOpensTheEditorWithTheSpacesFoldersAndSaveStoresIt) {
  source_.bookmarks.Tree("default-space") = {Folder("f", ""), Folder("d", "f"),
                                             Mark("a", "f", "https://a/"),
                                             Folder("g", "")};
  source_.bookmarks.Tree("s2") = {Folder("x", "")};
  source_.bookmarks.expanded = {"f", "g"};  // The row is shown.
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 2, "a");
  tabs_.windows[100].items[1].url = "https://a/moved";
  const ShellId shell = Start();
  Page(shell, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"a\",\"x\":3,\"y\":4}");
  Choose(shell, "edit_bookmark_item");
  const std::string open = LastOpen(shell, "editor");
  ASSERT_FALSE(open.empty());
  EditorSpec expected;
  expected.icon_url = "https://a/";
  expected.title = "Edit Bookmark";
  expected.subtitle = "Edit the name and address for this bookmark.";
  EditorPane pane;
  pane.name = "t-a";
  pane.url = "https://a/";
  pane.name_label = "Name";
  pane.url_label = "URL";
  pane.name_placeholder = "Bookmark Name";
  pane.url_placeholder = "https://example.com";
  expected.panes = {pane};
  expected.cancel = "Cancel";
  expected.save = "Save";
  expected.folder_label = "Folder";
  expected.folders = {{"", "Bookmarks Bar", 0},
                      {"f", "f-f", 1},
                      {"d", "f-d", 2},
                      {"g", "f-g", 1}};
  expected.folder = "f";
  // The list ends with "New Folder..." and its page's texts (Mac
  // EV:875-946, :1049-1056).
  EditorNewFolder page;
  page.entry = "New Folder\u2026";
  page.title = "New Folder";
  page.subtitle = "Enter a name for the new folder.";
  page.label = "Name";
  page.placeholder = "Folder Name";
  expected.new_folder = page;
  EXPECT_EQ(open, MakeOverlayOpenEditor(IdOf(open), expected));
  tabs_.calls.clear();
  controller_.OnOverlayMessage(
      shell,
      ("{\"v\":1,\"type\":\"button\",\"id\":" + std::to_string(IdOf(open)) +
       ",\"button\":\"save\",\"panes\":[{\"name\":\"Mail\","
       "\"url\":\"127.0.0.1:8000/c.html\"}],\"folder\":\"g\"}")
          .c_str());
  host_.RunTasks();
  const std::vector<BookmarkNode>& tree =
      source_.bookmarks.Tree("default-space");
  ASSERT_EQ(tree.size(), 4u);
  EXPECT_EQ(tree.back().guid, "a");
  EXPECT_EQ(tree.back().parent, "g");
  EXPECT_EQ(tree.back().title, "Mail");
  EXPECT_EQ(tree.back().url, "https://127.0.0.1:8000/c.html");
  EXPECT_EQ(tabs_.CountCalls("inplace 100 2 https://127.0.0.1:8000/c.html"), 1);
  EXPECT_NE(LastPage(shell, "\"bookmarks\"").find("\"title\":\"Mail\""),
            std::string::npos);
}

// The new folder's page answers Save with the folder's
// name: the folder is made at the top level of this Space (not inside the
// selected folder), the edit is saved and the bookmark is its only child.
TEST_F(BookmarkTest, SaveFromTheNewFolderPageMakesTheFolderAndMovesTheEdit) {
  source_.bookmarks.Tree("default-space") = {Folder("f", ""),
                                             Mark("a", "f", "https://a/")};
  source_.bookmarks.expanded = {"f"};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 2, "a");
  const ShellId shell = Start();
  Page(shell, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"a\",\"x\":3,\"y\":4}");
  Choose(shell, "edit_bookmark_item");
  const std::string open = LastOpen(shell, "editor");
  ASSERT_FALSE(open.empty());
  controller_.OnOverlayMessage(
      shell,
      ("{\"v\":1,\"type\":\"button\",\"id\":" + std::to_string(IdOf(open)) +
       ",\"button\":\"save\",\"panes\":[{\"name\":\"Mail\","
       "\"url\":\"127.0.0.1:8000/c.html\"}],\"folder\":\"f\","
       "\"new_folder\":\"Later\"}")
          .c_str());
  host_.RunTasks();
  const std::vector<BookmarkNode>& tree =
      source_.bookmarks.Tree("default-space");
  ASSERT_EQ(tree.size(), 3u);
  const BookmarkNode* made = nullptr;
  const BookmarkNode* mine = nullptr;
  for (const BookmarkNode& n : tree) {
    if (n.guid == "a") {
      mine = &n;
    } else if (n.folder && n.guid != "f") {
      made = &n;
    }
  }
  ASSERT_NE(made, nullptr);
  ASSERT_NE(mine, nullptr);
  EXPECT_EQ(made->title, "Later");
  EXPECT_EQ(made->parent, "");
  EXPECT_EQ(mine->parent, made->guid);
  EXPECT_EQ(mine->title, "Mail");
  EXPECT_EQ(mine->url, "https://127.0.0.1:8000/c.html");
  EXPECT_EQ(tabs_.CountCalls("inplace 100 2 https://127.0.0.1:8000/c.html"), 1);
}

// A bookmark at the top level has the root selected; an internal page's
// address is shown as phi:// (EV:393-399).
TEST_F(BookmarkTest, TheEditorOfATopLevelChromePageSelectsTheRoot) {
  source_.bookmarks.Tree("default-space") = {
      Folder("f", ""), Mark("a", "", "chrome://version/")};
  const ShellId shell = Start();
  Page(shell, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"a\",\"x\":3,\"y\":4}");
  Choose(shell, "edit_bookmark_item");
  const std::string open = LastOpen(shell, "editor");
  EXPECT_NE(open.find("\"url\":\"phi://version/\""), std::string::npos) << open;
  EXPECT_EQ(OverlayMember(open, "folder"), "\"\"") << open;
  EXPECT_EQ(OverlayMember(open, "new_folder").rfind('{', 0), 0u) << open;
}

TEST_F(BookmarkTest, EscapeInTheBookmarkEditorChangesNothing) {
  source_.bookmarks.Tree("default-space") = {Folder("f", ""),
                                             Mark("a", "", "https://a/")};
  const ShellId shell = Start();
  Page(shell, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"a\",\"x\":3,\"y\":4}");
  Choose(shell, "edit_bookmark_item");
  ASSERT_FALSE(LastOpen(shell, "editor").empty());
  source_.bookmarks.calls.clear();
  tabs_.calls.clear();
  Dismiss(shell, "escape", "editor");
  host_.RunTasks();
  EXPECT_TRUE(source_.bookmarks.calls.empty());
  EXPECT_TRUE(tabs_.calls.empty());
}

TEST_F(BookmarkTest, OpenInNewTabOpensAnUnboundTab) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  const ShellId shell = Start();
  tabs_.calls.clear();
  Page(shell, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"a\",\"x\":3,\"y\":4}");
  Choose(shell, "open_in_new_tab");
  EXPECT_EQ(tabs_.calls, (std::vector<std::string>{"open 100 https://a/"}));
}

TEST_F(BookmarkTest, CloseTabClosesThePageAndTheBookmarkStays) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 2, "a");
  const ShellId shell = Start();
  tabs_.calls.clear();
  Page(shell, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"a\",\"x\":3,\"y\":4}");
  Choose(shell, "close_tab");
  EXPECT_EQ(tabs_.calls, (std::vector<std::string>{"close 100 2"}));
  EXPECT_EQ(source_.bookmarks.Tree("default-space").size(), 1u);
}

// --- Rename, delete
// -----------------------------------------------------------

TEST_F(BookmarkTest,
       RenameFromTheMenuStartsTheInlineEditAndTheResultIsWritten) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  const ShellId shell = Start();
  Page(shell, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"a\",\"x\":3,\"y\":4}");
  Choose(shell, "bm_rename");
  EXPECT_EQ(Member(LastPage(shell, "\"type\":\"bookmark_edit\""), "guid"),
            R"("a")");
  ASSERT_GE(host_.focus_log.size(), 2u);
  EXPECT_EQ("shell-page", host_.focus_log[host_.focus_log.size() - 2]);
  Page(shell,
       "{\"v\":1,\"type\":\"bm_rename\",\"guid\":\"a\",\"text\":\" New \"}");
  EXPECT_EQ(source_.bookmarks.Tree("default-space")[0].title, "New");
  EXPECT_NE(LastPage(shell, "\"bookmarks\"").find("\"title\":\"New\""),
            std::string::npos);
}

TEST_F(BookmarkTest, ARenameThatFindsTheWindowOnAnotherSpaceStartsNothing) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  const ShellId shell = Start();
  Page(shell, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"a\",\"x\":3,\"y\":4}");
  // The choice, but the delayed start has not run yet ...
  const std::string open = LastOpen(shell, "menu");
  controller_.OnOverlayMessage(
      shell, ("{\"v\":1,\"type\":\"choose\",\"id\":" +
              std::to_string(IdOf(open)) + ",\"item\":\"bm_rename\"}")
                 .c_str());
  // ... and the window goes to another Space (no Browser there yet).
  controller_.OnShellPageMessage(
      shell, "{\"v\":1,\"type\":\"space_select\",\"space_id\":\"s2\"}");
  host_.focus_log.clear();
  host_.posts.clear();
  host_.RunTasks();
  EXPECT_EQ(0u, PostsWith(shell, "bookmark_edit"));
  for (const std::string& entry : host_.focus_log) {
    EXPECT_NE(entry, "shell-page");
  }
}

TEST_F(BookmarkTest, ARenameOfARowThatWentAwayStartsNothing) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  const ShellId shell = Start();
  Page(shell, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"a\",\"x\":3,\"y\":4}");
  const std::string open = LastOpen(shell, "menu");
  controller_.OnOverlayMessage(
      shell, ("{\"v\":1,\"type\":\"choose\",\"id\":" +
              std::to_string(IdOf(open)) + ",\"item\":\"bm_rename\"}")
                 .c_str());
  // The row is deleted before the task runs (another window's delete).
  source_.bookmarks.Tree("default-space").clear();
  controller_.OnWindowChanged(ViewOf(100, tabs_.windows[100]).view,
                              phi_framework::WindowChangeReason::kBulk);
  host_.focus_log.clear();
  host_.RunTasks();
  EXPECT_EQ(0u, PostsWith(shell, "bookmark_edit"));
  for (const std::string& entry : host_.focus_log) {
    EXPECT_NE(entry, "shell-page");
  }
}

TEST_F(BookmarkTest, AnEmptyRenameChangesNothing) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  const ShellId shell = Start();
  source_.bookmarks.calls.clear();
  Page(shell,
       "{\"v\":1,\"type\":\"bm_rename\",\"guid\":\"a\",\"text\":\"  \"}");
  EXPECT_TRUE(source_.bookmarks.calls.empty());
}

TEST_F(BookmarkTest, DeletingAnOpenBookmarkAsksNothingAndClosesItsPage) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 2, "a");
  const ShellId shell = Start();
  tabs_.calls.clear();
  Page(shell, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"a\",\"x\":3,\"y\":4}");
  Choose(shell, "bm_delete");
  EXPECT_TRUE(LastOpen(shell, "dialog").empty());
  EXPECT_TRUE(source_.bookmarks.Tree("default-space").empty());
  EXPECT_EQ(tabs_.CountCalls("close 100 2"), 1);
  EXPECT_NE(LastPage(shell, "\"bookmarks\"").find("\"shown\":false"),
            std::string::npos);
}

TEST_F(BookmarkTest, DeletingANonEmptyFolderAsksAndEnterIsDelete) {
  source_.bookmarks.Tree("default-space") = {Folder("f", ""),
                                             Mark("a", "f", "https://a/")};
  source_.bookmarks.expanded = {"f"};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 2, "a");
  const ShellId shell = Start();
  Page(shell, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"f\",\"x\":3,\"y\":4}");
  Choose(shell, "bm_delete");
  const std::string dialog = LastOpen(shell, "dialog");
  ASSERT_FALSE(dialog.empty());
  EXPECT_NE(dialog.find("f-f"), std::string::npos);
  EXPECT_NE(dialog.find("The folder and its contents will be deleted."),
            std::string::npos);
  EXPECT_TRUE(
      OverlayHas(dialog, R"({"id":"delete","label":"Delete","default":true})"))
      << dialog;
  // Nothing happened yet.
  EXPECT_EQ(source_.bookmarks.Tree("default-space").size(), 2u);
  tabs_.calls.clear();
  Press(shell, "delete");
  EXPECT_TRUE(source_.bookmarks.Tree("default-space").empty());
  EXPECT_EQ(tabs_.CountCalls("close 100 2"), 1);
}

TEST_F(BookmarkTest, CancelOnTheFolderDialogKeepsEverything) {
  source_.bookmarks.Tree("default-space") = {Folder("f", ""),
                                             Mark("a", "f", "https://a/")};
  const ShellId shell = Start();
  Page(shell, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"f\",\"x\":3,\"y\":4}");
  Choose(shell, "bm_delete");
  Press(shell, "cancel");
  EXPECT_EQ(source_.bookmarks.Tree("default-space").size(), 2u);
}

TEST_F(BookmarkTest, AnEmptyFolderIsDeletedWithoutAsking) {
  source_.bookmarks.Tree("default-space") = {Folder("f", "")};
  const ShellId shell = Start();
  Page(shell, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"f\",\"x\":3,\"y\":4}");
  Choose(shell, "bm_delete");
  EXPECT_TRUE(LastOpen(shell, "dialog").empty());
  EXPECT_TRUE(source_.bookmarks.Tree("default-space").empty());
}

TEST_F(BookmarkTest,
       ADeleteThatArrivesAfterTheFolderWasEmptiedElsewhereIsHarmless) {
  source_.bookmarks.Tree("default-space") = {Folder("f", ""),
                                             Mark("a", "f", "https://a/")};
  const ShellId shell = Start();
  Page(shell, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"f\",\"x\":3,\"y\":4}");
  Choose(shell, "bm_delete");
  source_.bookmarks.Tree("default-space").clear();  // Gone meanwhile.
  Press(shell, "delete");
  EXPECT_TRUE(source_.bookmarks.Tree("default-space").empty());
  EXPECT_EQ(tabs_.CountCalls("close"), 0);
}

TEST_F(BookmarkTest, AnotherBrowsersTabOfADeletedBookmarkBecomesANormalTab) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  tabs_.windows[100] = ThreeTabs();
  const ShellId first = Start();
  SecondWindow(101);
  // The other Browser has a page open for the bookmark.
  Retag(tabs_, 101, 2, "a");
  ViewOf other(101, tabs_.windows[101]);
  controller_.OnWindowChanged(other.view,
                              phi_framework::WindowChangeReason::kBulk);
  host_.RunTasks();
  EXPECT_EQ(tabs_.CountCalls("tag 101 2 "), 0);
  Page(first, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"a\",\"x\":3,\"y\":4}");
  Choose(first, "bm_delete");
  // The other Browser's page is still open: its mark names nothing now and
  // is cleared.
  EXPECT_EQ(tabs_.CountCalls("close 101"), 0);
  EXPECT_EQ(tabs_.CountCalls("tag 101 2 "), 1);
}

TEST_F(BookmarkTest, ADeleteClosesThePageOnlyInTheBrowserItRanIn) {
  // Mac: BookmarkModel.swift:766-771 closes the open tabs of the state that
  // deletes; the other windows' tabs stay (only the Library's Space
  // management closes them in every state, LibrarySpaceManagementView
  // .swift:612-622, which is not part of the milestone).
  source_.bookmarks.Tree("default-space") = {Folder("f", ""),
                                             Mark("a", "f", "https://a/")};
  source_.bookmarks.expanded = {"f"};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 2, "a");
  const ShellId first = Start();
  SecondWindow(101);
  Retag(tabs_, 101, 3, "a");
  ViewOf other(101, tabs_.windows[101]);
  controller_.OnWindowChanged(other.view,
                              phi_framework::WindowChangeReason::kBulk);
  host_.RunTasks();
  tabs_.calls.clear();
  Page(first, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"f\",\"x\":3,\"y\":4}");
  Choose(first, "bm_delete");
  Press(first, "delete");
  EXPECT_EQ(tabs_.CountCalls("close 100 2"), 1);
  EXPECT_EQ(tabs_.CountCalls("close 101"), 0);
  // The other Browser's page stays, no longer a bookmark's.
  EXPECT_EQ(tabs_.CountCalls("tag 101 3 "), 1);
}

// --- Ctrl+D -----------------------------------------------------------------

void PressCtrlD(LinuxShellController& controller,
                FakeShellHost& host,
                ShellId shell,
                int64_t window) {
  bool handled = false;
  controller.OnShellKey(shell, window, 'D', kCtrl, &handled);
  EXPECT_TRUE(handled);
  host.RunTasks();
}

TEST_F(BookmarkTest, CtrlDBookmarksTheActivePageOnceAndNeverBinds) {
  const ShellId shell = Start();
  PressCtrlD(controller_, host_, shell, 100);
  ASSERT_EQ(source_.bookmarks.Tree("default-space").size(), 1u);
  EXPECT_EQ(source_.bookmarks.Tree("default-space")[0].url, "https://t1/");
  PressCtrlD(controller_, host_, shell, 100);
  EXPECT_EQ(source_.bookmarks.Tree("default-space").size(), 1u);
  EXPECT_EQ(tabs_.CountCalls("tag"), 0);
  EXPECT_NE(LastPage(shell, "\"bookmarks\"").find("\"shown\":true"),
            std::string::npos);
}

TEST_F(BookmarkTest, CtrlDOpensNoEditorAndNoDialog) {
  const ShellId shell = Start();
  PressCtrlD(controller_, host_, shell, 100);
  EXPECT_TRUE(LastOpen(shell, "dialog").empty());
}

TEST_F(BookmarkTest, CtrlDIsPerSpace) {
  const ShellId shell = Start();
  PressCtrlD(controller_, host_, shell, 100);
  Visit(shell, "s2", 200);
  PressCtrlD(controller_, host_, shell, 200);  // The same URL, another tree.
  EXPECT_EQ(source_.bookmarks.Tree("s2").size(), 1u);
}

TEST_F(BookmarkTest, AFailingStoreMakesNothingAndTheSectionStaysHidden) {
  source_.bookmarks.succeed = false;
  const ShellId shell = Start();
  PressCtrlD(controller_, host_, shell, 100);
  EXPECT_TRUE(source_.bookmarks.Tree("default-space").empty());
  EXPECT_NE(LastPage(shell, "\"bookmarks\"").find("\"shown\":false"),
            std::string::npos);
}

// --- A split as one bookmark -------------------------------------------------

// ThreeTabs with tabs 1 and 2 the panes of the split s1, side by side.
TabsSnapshot ThreeTabsWithASplit() {
  TabsSnapshot tabs = ThreeTabs();
  tabs.items[0].split_id = "s1";
  tabs.items[1].split_id = "s1";
  TabSplit split;
  split.id = "s1";
  split.tabs = {1, 2};
  tabs.splits = {split};
  return tabs;
}

// Mac addSplitToBookmarks (Tab+Sidebar.swift:1139-1145): one bookmark of the
// whole split at the top level; the split on screen stays as it is.
TEST_F(BookmarkTest, AddSplitToBookmarkStoresTheSplitAsOneBookmark) {
  tabs_.windows[100] = ThreeTabsWithASplit();
  const ShellId shell = Start();
  tabs_.calls.clear();
  RightClickTab(shell, 2);
  Choose(shell, "add_split_bookmark");
  const auto& tree = source_.bookmarks.Tree("default-space");
  ASSERT_EQ(tree.size(), 1u);
  EXPECT_EQ(tree[0].url, "https://t1/");
  EXPECT_EQ(tree[0].title, "T1");
  EXPECT_EQ(tree[0].panes, (std::vector<SplitPane>{{"https://two/", "T2"}}));
  EXPECT_EQ(tree[0].layout, "vertical");
  // Nothing is closed, moved, taken out of the split or bound (Mac
  // bindLiveSplit false, BrowserState+Bookmark.swift:120-125).
  for (const char* call : {"tag", "close", "move", "unsplit", "unpane", "toend",
                           "open", "layout", "reverse"}) {
    EXPECT_EQ(tabs_.CountCalls(call), 0) << call;
  }
}

TEST_F(BookmarkTest, AddSplitToAFolderPutsTheSplitInsideThatFolder) {
  source_.bookmarks.Tree("default-space") = {Folder("f", "")};
  tabs_.windows[100] = ThreeTabsWithASplit();
  const ShellId shell = Start();
  RightClickTab(shell, 1);
  Choose(shell, "split_folder:f");
  const auto& tree = source_.bookmarks.Tree("default-space");
  ASSERT_EQ(tree.size(), 2u);
  EXPECT_EQ(tree[1].parent, "f");
  EXPECT_EQ(tree[1].panes.size(), 1u);
}

// Mac createFolderAndBookmarkSplit (Tab+Sidebar.swift:643-662): the name is
// asked as for a tab's New Folder; an empty one makes nothing.
TEST_F(BookmarkTest, NewFolderOfAddSplitToFolderMakesTheFolderAndTheSplit) {
  tabs_.windows[100] = ThreeTabsWithASplit();
  const ShellId shell = Start();
  RightClickTab(shell, 2);
  Choose(shell, "split_folder_new");
  Press(shell, "save", "  ");
  EXPECT_TRUE(source_.bookmarks.Tree("default-space").empty());
  RightClickTab(shell, 2);
  Choose(shell, "split_folder_new");
  Press(shell, "save", "Reading");
  const auto& tree = source_.bookmarks.Tree("default-space");
  ASSERT_EQ(tree.size(), 2u);
  EXPECT_EQ(tree[0].title, "Reading");
  EXPECT_TRUE(tree[0].folder);
  EXPECT_EQ(tree[1].parent, tree[0].guid);
  EXPECT_EQ(tree[1].panes.size(), 1u);
}

// Mac toggleBookmark (SpaceSessionController+Actions.swift:290-306).
TEST_F(BookmarkTest, CtrlDOnAPaneStoresTheWholeSplitOnce) {
  tabs_.windows[100] = ThreeTabsWithASplit();
  const ShellId shell = Start();
  PressCtrlD(controller_, host_, shell, 100);
  PressCtrlD(controller_, host_, shell, 100);
  const auto& tree = source_.bookmarks.Tree("default-space");
  ASSERT_EQ(tree.size(), 1u);
  EXPECT_EQ(tree[0].url, "https://t1/");
  EXPECT_EQ(tree[0].panes.size(), 1u);
  EXPECT_EQ(tabs_.CountCalls("tag"), 0);
}

// --- A press on a split bookmark ---------------------------------------------

// The whole path: the row's press opens the split, the framework's next report
// shows it, the row stands for it (open, active, its panes off the normal
// list), and the menu's Close Tab closes every pane (Mac openBookmark,
// closeBookmark, BrowserState+Bookmark.swift:245-260, :409-424).
TEST_F(BookmarkTest, APressOpensTheSplitTheRowStandsForItAndCloseClosesIt) {
  BookmarkNode split = Mark("sb", "", "https://a/");
  split.panes = {{"https://b/", "B"}};
  source_.bookmarks.Tree("default-space") = {split};
  const ShellId shell = Start();
  tabs_.calls.clear();
  Page(shell, "{\"v\":1,\"type\":\"bm_click\",\"guid\":\"sb\"}");
  EXPECT_EQ(tabs_.CountCalls("split 100 9001 9000"), 1)
      << testing::PrintToString(tabs_.calls);
  TabsSnapshot now = ThreeTabs();
  now.items[0].active = false;
  for (int32_t id : {9000, 9001}) {
    TabItem pane;
    pane.id = id;
    pane.url = id == 9000 ? "https://a/" : "https://b/";
    pane.split_id = "s1";
    pane.active = id == 9001;
    now.items.push_back(pane);
  }
  TabSplit made;
  made.id = "s1";
  made.tabs = {9000, 9001};
  made.horizontal = true;
  now.splits = {made};
  now.split_fractions = {{0.25, 0.75}};
  now.items[0].title = "First";
  tabs_.windows[100] = now;
  controller_.OnWindowChanged(ViewOf(100, now).view,
                              phi_framework::WindowChangeReason::kBulk);
  host_.RunTasks();
  const std::string bookmarks = LastPage(shell, "\"bookmarks\"");
  EXPECT_NE(bookmarks.find("\"tab\":9000"), std::string::npos) << bookmarks;
  EXPECT_NE(bookmarks.find("\"active\":true"), std::string::npos) << bookmarks;
  const std::string tabs = LastPage(shell, "\"tabs\":{");
  EXPECT_EQ(tabs.find("\"id\":9000"), std::string::npos) << tabs;
  EXPECT_EQ(tabs.find("\"id\":9001"), std::string::npos) << tabs;
  EXPECT_NE(tabs.find("\"id\":3"), std::string::npos) << tabs;
  tabs_.calls.clear();
  Page(shell, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"sb\",\"x\":3,\"y\":4}");
  Choose(shell, "close_tab");
  EXPECT_EQ(tabs_.calls,
            (std::vector<std::string>{"close 100 9000", "close 100 9001"}));
}

// ThreeTabs and the split s1 of 9000 and 9001, which a press on the split
// bookmark sb opened at the end.
TabsSnapshot ThreeTabsAndTheOpenedSplit() {
  TabsSnapshot tabs = ThreeTabs();
  for (int32_t id : {9000, 9001}) {
    TabItem pane;
    pane.id = id;
    pane.url = id == 9000 ? "https://a/" : "https://b/";
    pane.split_id = "s1";
    tabs.items.push_back(pane);
  }
  TabSplit split;
  split.id = "s1";
  split.tabs = {9000, 9001};
  tabs.splits = {split};
  return tabs;
}

// The order of the tabs `ids` in the page's tab list.
std::vector<int> OrderOf(const std::string& list, std::vector<int> ids) {
  const auto at = [&list](int id) {
    return list.find("\"id\":" + std::to_string(id) + ",");
  };
  std::erase_if(ids, [&at](int id) { return at(id) == std::string::npos; });
  std::ranges::sort(ids, {}, at);
  return ids;
}

// An open split bookmark dropped in the tab list (Mac BrowserState.swift:
// 9980-10024): told once when it is done, and the split stands before the tab
// named once the framework reports it. In another window of the Space the same
// bookmark's split stays open and becomes a normal one.
TEST_F(BookmarkTest, ASplitBookmarkDroppedInTheTabListIsASplitThere) {
  BookmarkNode split = Mark("sb", "", "https://a/");
  split.panes = {{"https://b/", "B"}};
  source_.bookmarks.Tree("default-space") = {split,
                                             Mark("c", "", "https://c/")};
  const ShellId shell = Start();
  const ShellId second = SecondWindow(101);
  Page(shell, "{\"v\":1,\"type\":\"bm_click\",\"guid\":\"sb\"}");
  tabs_.windows[100] = ThreeTabsAndTheOpenedSplit();
  ReportTabs(100);
  Page(second, "{\"v\":1,\"type\":\"bm_click\",\"guid\":\"sb\"}");
  TabsSnapshot& other = tabs_.windows[101] = ThreeTabsAndTheOpenedSplit();
  for (size_t i : {3, 4}) {
    other.items[i].id += 2;
    other.items[i].split_id = "s2";
  }
  other.splits[0].id = "s2";
  other.splits[0].tabs = {9002, 9003};
  ReportTabs(101);
  ASSERT_TRUE(OrderOf(LastPage(shell, "\"tabs\""), {9000, 9001}).empty());
  ASSERT_TRUE(OrderOf(LastPage(second, "\"tabs\""), {9002, 9003}).empty());
  tabs_.calls.clear();
  source_.bookmarks.calls.clear();
  const size_t posts = host_.posts.size();
  const size_t rows = PostsWith(shell, "\"bookmarks\"");
  std::vector<size_t> during;
  tabs_.on_call = [&](const std::string& call) {
    if (call.starts_with("before")) {
      during.push_back(host_.posts.size());
    }
  };
  source_.bookmarks.on_delete = [&] { during.push_back(host_.posts.size()); };
  Page(shell, BmToTabs("sb", 2));
  EXPECT_EQ(during, (std::vector<size_t>{posts, posts}));
  EXPECT_EQ(tabs_.CountCalls("before 100 9000 2"), 1);
  for (const char* verb :
       {"open", "close", "tag", "activate", "split", "toend"}) {
    EXPECT_EQ(tabs_.CountCalls(verb), 0) << verb;
  }
  EXPECT_EQ(source_.bookmarks.calls, (std::vector<std::string>{"delete sb"}));
  EXPECT_EQ(PostsWith(shell, "\"bookmarks\""), rows + 1);
  // The framework reports the split in its place.
  std::vector<TabItem>& items = tabs_.windows[100].items;
  std::rotate(items.begin() + 1, items.begin() + 3, items.end());
  ReportTabs(100);
  EXPECT_EQ(OrderOf(LastPage(shell, "\"tabs\""), {1, 2, 3, 9000, 9001}),
            (std::vector<int>{1, 9000, 9001, 2, 3}));
  EXPECT_EQ(RowsOf(LastPage(shell, "\"bookmarks\"")),
            (std::vector<std::string>{"c"}));
  EXPECT_EQ(OrderOf(LastPage(second, "\"tabs\""), {9002, 9003}),
            (std::vector<int>{9002, 9003}));
  EXPECT_EQ(RowsOf(LastPage(second, "\"bookmarks\"")),
            (std::vector<std::string>{"c"}));
}

// A split row dropped in the section (Mac BrowserState+Bookmark.swift:138-207):
// told once, and that one slice is the end already, with no report needed: the
// row stands for the split and the list is without its panes. A plain tab that
// joined a split while the page dragged it is the same case. The Space's other
// window gets a row that is not open there.
TEST_F(BookmarkTest, ADroppedSplitIsOneRowOpenAsThatSplit) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  const ShellId shell = Start();
  const ShellId second = SecondWindow(101);
  tabs_.windows[100] = ThreeTabsWithASplit();
  ReportTabs(100);
  source_.bookmarks.calls.clear();
  tabs_.calls.clear();
  const size_t told = PostsWith(shell, "\"bookmarks\"");
  Page(shell, TabBookmark(2, "", "a"));
  EXPECT_EQ(source_.bookmarks.calls,
            (std::vector<std::string>{"split default-space [] https://t1/ | T1 "
                                      "+ https://two/ | T2 vertical",
                                      "move B1 [] before a"}));
  for (const char* verb : {"tag ", "activate", "close", "open", "before",
                           "toend", "split", "unsplit", "move"}) {
    EXPECT_EQ(tabs_.CountCalls(verb), 0) << verb;
  }
  EXPECT_EQ(PostsWith(shell, "\"bookmarks\""), told + 1);
  const std::string rows = LastPage(shell, "\"bookmarks\"");
  EXPECT_EQ(RowsOf(rows), (std::vector<std::string>{"B1", "a"}));
  EXPECT_NE(rows.find("\"tab\":1,"), std::string::npos) << rows;
  EXPECT_NE(rows.find("\"active\":true"), std::string::npos) << rows;
  EXPECT_EQ(OrderOf(LastPage(shell, "\"tabs\""), {1, 2, 3}),
            (std::vector<int>{3}));
  EXPECT_EQ(source_.bookmarks.split_bindings,
            (std::map<std::string, std::string>{{"s1", "B1"}}));
  const std::string there = LastPage(second, "\"bookmarks\"");
  EXPECT_EQ(RowsOf(there), (std::vector<std::string>{"B1", "a"}));
  EXPECT_EQ(there.find("\"tab\":1,"), std::string::npos) << there;
}

// On a closed folder the page asks for no first place: the split is its last
// row, as on Mac (BookmarkSectionController.swift:180, LocalStore+Bookmark.
// swift:2467-2470).
TEST_F(BookmarkTest, ADroppedSplitIsTheLastRowOfAClosedFolder) {
  source_.bookmarks.Tree("default-space") = {Folder("k", ""),
                                             Mark("k1", "k", "https://k1/")};
  tabs_.windows[100] = ThreeTabsWithASplit();
  const ShellId shell = Start();
  Page(shell, TabBookmark(1, "k", ""));
  Page(shell, R"({"v":1,"type":"bm_click","guid":"k"})");
  EXPECT_EQ(RowsOf(LastPage(shell, "\"bookmarks\"")),
            (std::vector<std::string>{"k", "k1", "B1"}));
}

// A folded section lists no row and is a place all the same: before all its
// rows or after them (Mac SidebarTabListViewController.swift:4781-4842). It
// stays folded.
TEST_F(BookmarkTest, AFoldedSectionTakesATabAsItsFirstOrItsLastRow) {
  source_.bookmarks.Tree("default-space") = {Folder("k", ""),
                                             Mark("k1", "k", "https://k1/"),
                                             Mark("a", "", "https://a/")};
  source_.bookmarks.collapsed = {"default-space"};
  const ShellId shell = Start();
  Page(shell, TabBookmark(3, "", "", true));
  Page(shell, TabBookmark(2, "", ""));
  EXPECT_EQ(
      source_.bookmarks.calls,
      (std::vector<std::string>{"create default-space [] https://t3/ | T3",
                                "move B1 [] before k",
                                "create default-space [] https://two/ | T2"}));
  EXPECT_EQ(tabs_.CountCalls("close"), 0);
  ReportTabs(100);
  const std::string folded = LastPage(shell, "\"bookmarks\"");
  EXPECT_NE(folded.find("\"expanded\":false,\"items\":[]"), std::string::npos)
      << folded;
  EXPECT_EQ(OrderOf(LastPage(shell, "\"tabs\""), {1, 2, 3}),
            (std::vector<int>{1}));
  Page(shell, R"({"v":1,"type":"bm_root_toggle"})");
  EXPECT_EQ(RowsOf(LastPage(shell, "\"bookmarks\"")),
            (std::vector<std::string>{"B1", "k", "a", "B2"}));
}

TEST_F(BookmarkTest, AFoldedSectionTakesASplitAsItsFirstRow) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  source_.bookmarks.collapsed = {"default-space"};
  tabs_.windows[100] = ThreeTabsWithASplit();
  const ShellId shell = Start();
  Page(shell, TabBookmark(1, "", "", true));
  EXPECT_EQ(OrderOf(LastPage(shell, "\"tabs\""), {1, 2, 3}),
            (std::vector<int>{3}));
  EXPECT_NE(LastPage(shell, "\"bookmarks\"").find("\"expanded\":false"),
            std::string::npos);
  Page(shell, R"({"v":1,"type":"bm_root_toggle"})");
  EXPECT_EQ(RowsOf(LastPage(shell, "\"bookmarks\"")),
            (std::vector<std::string>{"B1", "a"}));
}

TEST_F(BookmarkTest, AFoldedSectionTakesAGroupAndACellAsItsFirstRow) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  source_.bookmarks.collapsed = {"default-space"};
  source_.pins.records = {Pin("P")};
  tabs_.windows[100] = ThreeTabsGrouped({2, 3});
  const ShellId shell = Start();
  Page(shell, GroupBookmark("g1", "", "", true));
  Page(shell, PinBookmark("P", "", "", true));
  EXPECT_TRUE(source_.pins.records.empty());
  EXPECT_NE(LastPage(shell, "\"bookmarks\"").find("\"expanded\":false"),
            std::string::npos);
  Page(shell, R"({"v":1,"type":"bm_root_toggle"})");
  EXPECT_EQ(RowsOf(LastPage(shell, "\"bookmarks\"")),
            (std::vector<std::string>{"B4", "F1", "a"}));
}

TEST_F(BookmarkTest, AFoldedSectionTakesNoTabAtARowItDoesNotList) {
  source_.bookmarks.Tree("default-space") = {Folder("k", ""),
                                             Mark("a", "", "https://a/")};
  source_.bookmarks.collapsed = {"default-space"};
  const ShellId shell = Start();
  for (const std::string& drop :
       {TabBookmark(3, "k", ""), TabBookmark(3, "k", "", true),
        TabBookmark(3, "", "a"), TabBookmark(3, "nope", "")}) {
    SCOPED_TRACE(drop);
    Page(shell, drop);
    EXPECT_TRUE(source_.bookmarks.calls.empty());
    EXPECT_EQ(tabs_.CountCalls("tag "), 0);
  }
}

// In a Space without bookmarks a drop makes the first one, and the section is
// there (Mac SidebarTabListViewController.swift:3384-3394, :2984-2988).
class FirstBookmarkTest : public BookmarkTest {
 protected:
  // Drops `drop` and expects the row `guid` alone.
  void ExpectFirst(ShellId shell, const std::string& drop, const char* guid) {
    EXPECT_NE(LastPage(shell, "\"bookmarks\"").find("\"shown\":false"),
              std::string::npos);
    Page(shell, drop);
    const std::string state = LastPage(shell, "\"bookmarks\"");
    EXPECT_NE(state.find("\"shown\":true"), std::string::npos) << state;
    EXPECT_EQ(RowsOf(state), std::vector<std::string>{guid});
  }
};

TEST_F(FirstBookmarkTest, IsMadeOfADroppedTab) {
  const ShellId shell = Start();
  ExpectFirst(shell, TabBookmark(3, "", ""), "B1");
  EXPECT_EQ(tabs_.CountCalls("tag 100 3 B1"), 1);
}

TEST_F(FirstBookmarkTest, IsMadeOfADroppedSplit) {
  tabs_.windows[100] = ThreeTabsWithASplit();
  ExpectFirst(Start(), TabBookmark(1, "", ""), "B1");
  EXPECT_EQ(source_.bookmarks.split_bindings,
            (std::map<std::string, std::string>{{"s1", "B1"}}));
}

TEST_F(FirstBookmarkTest, IsTheFolderOfADroppedGroup) {
  tabs_.windows[100] = ThreeTabsGrouped({2, 3});
  ExpectFirst(Start(), GroupBookmark("g1", "", ""), "F1");
}

TEST_F(FirstBookmarkTest, IsMadeOfADroppedCell) {
  source_.pins.records = {Pin("P")};
  ExpectFirst(Start(), PinBookmark("P", "", ""), "B1");
  EXPECT_TRUE(source_.pins.records.empty());
}

TEST_F(FirstBookmarkTest, IsNotMadeWhenTheStoreRefuses) {
  source_.pins.records = {Pin("P")};
  tabs_.windows[100] = ThreeTabsGrouped({2, 3});
  const ShellId shell = Start();
  source_.bookmarks.fail_bookmarks = true;
  for (const std::string& drop :
       {TabBookmark(1, "", ""), GroupBookmark("g1", "", ""),
        PinBookmark("P", "", "")}) {
    SCOPED_TRACE(drop);
    source_.bookmarks.calls.clear();
    Page(shell, drop);
    EXPECT_FALSE(source_.bookmarks.calls.empty());
    EXPECT_TRUE(source_.bookmarks.Tree("default-space").empty());
    EXPECT_EQ(tabs_.CountCalls("tag "), 0);
    EXPECT_EQ(tabs_.CountCalls("group_ungroup"), 0);
    EXPECT_EQ(source_.pins.records.size(), 1u);
  }
  EXPECT_NE(LastPage(shell, "\"bookmarks\"").find("\"shown\":false"),
            std::string::npos);
}

// A group that holds a split (Mac BrowserState.swift:9213-9335): the name
// counts tabs, the split is one row of the folder, open as that split.
TEST_F(BookmarkTest, ADroppedGroupsSplitIsOneOpenRowOfItsFolder) {
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/")};
  TabsSnapshot strip = ThreeTabsGrouped({1, 2, 3});
  strip.items[1].split_id = strip.items[2].split_id = "s1";
  strip.groups[0].title = "";
  strip.groups[0].color = phi_framework::TabGroupColor::kBlue;
  strip.splits.emplace_back();
  strip.splits[0].id = "s1";
  strip.splits[0].tabs = {2, 3};
  tabs_.windows[100] = strip;
  const ShellId shell = Start();
  source_.bookmarks.calls.clear();
  tabs_.calls.clear();
  Page(shell, GroupBookmark("g1", "", "a"));
  EXPECT_EQ(source_.bookmarks.calls,
            (std::vector<std::string>{
                "folder default-space [] Blue \u00B7 3 tabs",
                "create default-space [F1] https://t1/ | T1",
                "split default-space [F1] https://two/ | T2 + https://t3/ | T3 "
                "vertical",
                "move F1 [] before a"}));
  EXPECT_EQ(tabs_.CountCalls("group_ungroup 100 g1"), 1);
  EXPECT_EQ(tabs_.CountCalls("group_close"), 0);
  EXPECT_EQ(tabs_.CountCalls("close"), 0);
  EXPECT_EQ(tabs_.CountCalls("tag "), 1);
  for (TabItem& item : tabs_.windows[100].items) {
    item.group_id.clear();
  }
  tabs_.windows[100].groups.clear();
  ReportTabs(100);
  EXPECT_TRUE(OrderOf(LastPage(shell, "\"tabs\""), {1, 2, 3}).empty());
  Page(shell, R"({"v":1,"type":"bm_click","guid":"F1"})");
  const std::string open = LastPage(shell, "\"bookmarks\"");
  EXPECT_EQ(RowsOf(open), (std::vector<std::string>{"F1", "B2", "B3", "a"}));
  EXPECT_NE(open.find("\"tab\":1,"), std::string::npos) << open;
  EXPECT_NE(open.find("\"tab\":2,"), std::string::npos) << open;
}

// Ctrl+W on a pane of a split bound to a bookmark closes
// every pane and asks Chromium for nothing (Mac CommandDispatcher.swift:
// 229-239, closeSplitSavedInSidebar BrowserState+Split.swift:885-895); on a
// tab outside it Chromium closes the active tab as before.
TEST_F(BookmarkTest, CtrlWOnABoundSplitClosesItWholeAndElsewhereAsBefore) {
  BookmarkNode split = Mark("sb", "", "https://a/");
  split.panes = {{"https://b/", "B"}};
  source_.bookmarks.Tree("default-space") = {split};
  const ShellId shell = Start();
  Page(shell, "{\"v\":1,\"type\":\"bm_click\",\"guid\":\"sb\"}");
  TabsSnapshot now = ThreeTabs();
  now.items[0].active = false;
  for (int32_t id : {9000, 9001}) {
    TabItem pane;
    pane.id = id;
    pane.url = id == 9000 ? "https://a/" : "https://b/";
    pane.split_id = "s1";
    pane.active = id == 9001;
    now.items.push_back(pane);
  }
  TabSplit made;
  made.id = "s1";
  made.tabs = {9000, 9001};
  made.horizontal = true;
  now.splits = {made};
  now.split_fractions = {{0.25, 0.75}};
  now.items[0].title = "First";
  tabs_.windows[100] = now;
  controller_.OnWindowChanged(ViewOf(100, now).view,
                              phi_framework::WindowChangeReason::kBulk);
  host_.RunTasks();
  tabs_.calls.clear();
  commands_.calls.clear();
  bool handled = false;
  controller_.OnShellKey(shell, 100, 'W', kCtrl, &handled);
  host_.RunTasks();
  EXPECT_TRUE(handled);
  EXPECT_EQ(tabs_.calls,
            (std::vector<std::string>{"close 100 9000", "close 100 9001"}));
  EXPECT_EQ(std::count(commands_.calls.begin(), commands_.calls.end(),
                       "exec 100 34015"),
            0)
      << testing::PrintToString(commands_.calls);
  // An ordinary tab active: Chromium's Close Tab.
  now = ThreeTabs();
  tabs_.windows[100] = now;
  controller_.OnWindowChanged(ViewOf(100, now).view,
                              phi_framework::WindowChangeReason::kBulk);
  host_.RunTasks();
  tabs_.calls.clear();
  commands_.calls.clear();
  controller_.OnShellKey(shell, 100, 'W', kCtrl, &handled);
  host_.RunTasks();
  EXPECT_EQ(std::count(commands_.calls.begin(), commands_.calls.end(),
                       "exec 100 34015"),
            1)
      << testing::PrintToString(commands_.calls);
  EXPECT_EQ(tabs_.CountCalls("close"), 0);
}

// A split bookmark's row opens its own menu (Mac
// BookmarkModel+Sidebar.swift:66-216); Open in New Tab opens an unbound split
// of every saved pane, Convert stores the other layout (Mac :339-357).
TEST_F(BookmarkTest, ASplitBookmarksMenuHasItsOwnItemsAndNoRename) {
  BookmarkNode split = Mark("sb", "", "https://a/");
  split.panes = {{"https://b/", "B"}};
  split.layout = "horizontal";
  source_.bookmarks.Tree("default-space") = {split};
  const ShellId shell = Start();
  Page(shell, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"sb\",\"x\":3,\"y\":4}");
  const std::string open = LastOpen(shell, "menu");
  EXPECT_NE(open.find("Copy Top URL"), std::string::npos) << open;
  EXPECT_NE(open.find("Copy Bottom URL"), std::string::npos) << open;
  EXPECT_NE(open.find("Convert to Horizontal Split"), std::string::npos)
      << open;
  EXPECT_EQ(open.find("\"id\":\"bm_rename\""), std::string::npos) << open;
  EXPECT_EQ(open.find("replace_saved_url"), std::string::npos) << open;
  EXPECT_EQ(open.find("copy_link"), std::string::npos) << open;
}

TEST_F(BookmarkTest, ASplitBookmarksOpenInNewTabOpensAnUnboundSplit) {
  BookmarkNode split = Mark("sb", "", "https://a/");
  split.panes = {{"https://b/", "B"}, {"https://c/", ""}};
  source_.bookmarks.Tree("default-space") = {split};
  const ShellId shell = Start();
  tabs_.calls.clear();
  Page(shell, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"sb\",\"x\":3,\"y\":4}");
  Choose(shell, "open_in_new_tab");
  EXPECT_EQ(tabs_.CountCalls("open 100 https://a/"), 1)
      << testing::PrintToString(tabs_.calls);
  EXPECT_EQ(tabs_.CountCalls("open 100 https://b/"), 1);
  EXPECT_EQ(tabs_.CountCalls("open 100 https://c/"), 1);
  EXPECT_EQ(tabs_.CountCalls("split 100 9001 9000"), 1);
  EXPECT_EQ(tabs_.CountCalls("join 100 s1 9002 2"), 1);
}

TEST_F(BookmarkTest, ASplitBookmarksConvertItemStoresTheOtherLayout) {
  BookmarkNode split = Mark("sb", "", "https://a/");
  split.panes = {{"https://b/", "B"}};
  source_.bookmarks.Tree("default-space") = {split};
  const ShellId shell = Start();
  Page(shell, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"sb\",\"x\":3,\"y\":4}");
  Choose(shell, "convert_split");
  EXPECT_EQ(source_.bookmarks.Tree("default-space")[0].layout, "horizontal");
  Page(shell, "{\"v\":1,\"type\":\"bm_menu\",\"guid\":\"sb\",\"x\":3,\"y\":4}");
  EXPECT_NE(LastOpen(shell, "menu").find("Convert to Horizontal Split"),
            std::string::npos);
  Choose(shell, "convert_split");
  EXPECT_EQ(source_.bookmarks.Tree("default-space")[0].layout, "vertical");
}

// --- What Auto Archive reads -------------------------------------------------

TEST_F(BookmarkTest, AutoArchiveAsksTheHostForATabsDialog) {
  tabs_.windows[100] = ThreeTabs();
  Start();
  host_.tab_dialogs[{100, 2}] = phi_framework::kTabDialogBeforeUnload;
  host_.tab_dialogs[{100, 3}] = phi_framework::kTabDialogJavaScript;
  EXPECT_EQ(controller_.AutoArchiveTabDialog(100, 2),
            phi_framework::kTabDialogBeforeUnload);
  EXPECT_EQ(controller_.AutoArchiveTabDialog(100, 3),
            phi_framework::kTabDialogJavaScript);
  // A tab or a Browser the framework does not know: none (rule 61).
  EXPECT_EQ(controller_.AutoArchiveTabDialog(100, 1),
            phi_framework::kTabDialogNone);
  EXPECT_EQ(controller_.AutoArchiveTabDialog(4242, 2),
            phi_framework::kTabDialogNone);
}

// The Linux rule for an ordinary tab: a tab with a tag (a
// bookmark's or a pinned record's) and the panes of a split bound to a split
// bookmark are bound; the rest are ordinary. Mac agentTabInventory,
// BrowserState.swift:1310-1336.
TEST_F(BookmarkTest, AutoArchiveSeesTaggedTabsAndABoundSplitsPanesAsBound) {
  BookmarkNode split = Mark("sb", "", "https://a/");
  split.panes = {{"https://b/", "B"}};
  source_.bookmarks.Tree("default-space") = {Mark("a", "", "https://a/"),
                                             split};
  tabs_.windows[100] = ThreeTabs();
  Retag(tabs_, 100, 2, "a");
  const ShellId shell = Start();
  Page(shell, "{\"v\":1,\"type\":\"bm_click\",\"guid\":\"sb\"}");
  TabsSnapshot now = tabs_.windows[100];
  for (int32_t id : {9000, 9001}) {
    TabItem pane;
    pane.id = id;
    pane.url = id == 9000 ? "https://a/" : "https://b/";
    pane.split_id = "s1";
    now.items.push_back(pane);
  }
  TabSplit made;
  made.id = "s1";
  made.tabs = {9000, 9001};
  made.horizontal = true;
  now.splits = {made};
  now.split_fractions = {{0.25, 0.75}};
  now.items[0].title = "First";
  tabs_.windows[100] = now;
  controller_.OnWindowChanged(ViewOf(100, now).view,
                              phi_framework::WindowChangeReason::kBulk);
  host_.RunTasks();

  ASSERT_TRUE(controller_.AutoArchiveWindowOf(100).has_value());
  EXPECT_FALSE(controller_.AutoArchiveWindowOf(100)
                   .value_or(AutoArchiveWindow())
                   .in_front);
  controller_.OnShellActivated(shell);
  const AutoArchiveWindow window =
      controller_.AutoArchiveWindowOf(100).value_or(AutoArchiveWindow());
  EXPECT_EQ(window.space_id, "default-space");
  EXPECT_EQ(window.profile_id, source_.spaces[0].profile_id);
  EXPECT_TRUE(window.stored_space);
  std::vector<std::pair<int32_t, bool>> bound;
  bound.reserve(window.tabs.size());
  for (const AutoArchiveTab& tab : window.tabs) {
    bound.emplace_back(tab.id, tab.bound);
  }
  EXPECT_EQ(
      bound,
      (std::vector<std::pair<int32_t, bool>>{
          {1, false}, {2, true}, {3, false}, {9000, true}, {9001, true}}));
  // What a record is made of: titles, the Space's
  // name, each split's id, layout and fractions, and where it is shown.
  EXPECT_EQ(window.tabs[0].title, "First");
  EXPECT_EQ(window.space_name, "Name default-space");
  AutoArchiveSplit expected;
  expected.id = "s1";
  expected.horizontal = true;
  expected.tabs = {9000, 9001};
  expected.fractions = {0.25, 0.75};
  EXPECT_EQ(window.splits, (std::vector<AutoArchiveSplit>{expected}));
  EXPECT_TRUE(window.presented);
  EXPECT_TRUE(window.in_front);
  ASSERT_EQ(controller_.AutoArchiveWindows().size(), 1u);
  // A Browser that is no Space instance is not listed.
  EXPECT_FALSE(controller_.AutoArchiveWindowOf(4242).has_value());
}

}  // namespace
}  // namespace phi_client
