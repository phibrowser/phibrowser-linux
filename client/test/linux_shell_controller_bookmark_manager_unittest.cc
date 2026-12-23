// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// The Bookmarks tabs' page panels in the shell controller: a tab at
// chrome://bookmarks shows the client's Bookmarks page over its pane, as Mac
// puts its native one there (WebContentViewController.swift:1936-1939), by
// the History page's rules, and each panel's page shows the bookmarks of the
// Space its tab is in. Not off the record. Driven through the controller's
// public interface with the fake shell host.

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "chrome/browser/phinomenon/phi_framework/phi_framework_api.h"
#include "chrome/browser/phinomenon/phi_framework/phi_linux_shell_api.h"
#include "client/bookmark_manager_page_json.h"
#include "client/bookmark_store.h"
#include "client/linux_shell_controller.h"
#include "client/tab_state.h"
#include "client/test/fake_bookmark_store.h"
#include "client/test/fake_command_host.h"
#include "client/test/fake_overlay_port.h"
#include "client/test/fake_shell_host.h"
#include "client/test/fake_space_host.h"
#include "client/test/fake_tab_backend.h"
#include "client/test/framework_driver.h"
#include "client/test/incognito_space_fixture.h"
#include "client/test/message_list.h"
#include "gtest/gtest.h"

namespace phi_client {
namespace {

using phi_framework::ShellId;
using phi_framework::WindowChangeReason;

constexpr int64_t kBrowser = 100;
constexpr int64_t kOtherSpaceBrowser = 200;
constexpr int64_t kIncognito = 300;
constexpr char kBookmarks[] = "chrome://bookmarks/";
constexpr char kEmptyTree[] = R"({"v":1,"type":"bookmarks_tree","rows":[]})";

// Tabs 1-3 of ThreeTabs with tab 1, the active one, at `url`.
TabsSnapshot Tabs(const std::string& url) {
  TabsSnapshot snapshot = ThreeTabs();
  snapshot.items[0].url = url;
  snapshot.items[0].visible_url = url;
  snapshot.items[0].title = url;
  return snapshot;
}

// The page's bookmarks_expand messages (protocol/README.md).
constexpr char kOpenF1[] =
    R"({"v":1,"type":"bookmarks_expand","guid":"f1","expanded":true})";
constexpr char kOpenF2[] =
    R"({"v":1,"type":"bookmarks_expand","guid":"f2","expanded":true})";

// The bookmarks_tree message of one folder.
std::string TreeOf(const std::string& guid,
                   const std::string& title,
                   bool expanded) {
  return BookmarksTreeMessage({{guid, "", title, "", true, expanded}});
}

// Remembers whose tree was asked for last.
class AskedBookmarkStore : public FakeBookmarkStore {
 public:
  std::vector<BookmarkNode> Nodes(const std::string& profile,
                                  const std::string& space) override {
    asked = profile + "|" + space;
    return FakeBookmarkStore::Nodes(profile, space);
  }
  std::string asked;
};

class AskedSpaceSource : public FakeSpaceSource {
 public:
  BookmarkStore* Bookmarks() override { return without ? nullptr : &store; }
  AskedBookmarkStore store;
  bool without = false;
};

class BookmarkManagerControllerTest : public testing::Test {
 protected:
  BookmarkManagerControllerTest() : controller_(&host_, &NoResource, 10, 10) {
    host_.next_page_panel = 1;
    host_.show_page_panel_by_rule = true;
    host_.page_panel_ready = true;
    source_.spaces = {StyledSpace("default-space"),
                      StyledSpace("s2", "Profile 2")};
    source_.store.Tree("default-space") = {{"f1", "", "Home", "", true}};
    source_.store.Tree("s2") = {{"f2", "", "Work", "", true}};
  }
  void TearDown() override { host_.RunTasks(); }

  void Start(const TabsSnapshot& tabs = Tabs(kBookmarks),
             bool with_spaces = true) {
    if (with_spaces) {
      controller_.SetSpaces(&source_, &instances_);
    }
    controller_.SetTabBackend(&tabs_);
    controller_.SetCommandHost(&commands_);
    controller_.SetOverlayPort(&port_);
    tabs_.windows[kBrowser] = tabs;
    controller_.OnProfileLoaded();
    shell_ = host_.shows.empty() ? 0 : host_.shows[0];
    controller_.OnOverlayReady(shell_);
    controller_.OnShellPageReady(shell_);
    framework_.ChromiumBrowser(kBrowser, "Default");
    host_.RunTasks();
  }
  void Change(int64_t window, const TabsSnapshot& snapshot) {
    tabs_.windows[window] = snapshot;
    ViewOf view(window, snapshot);
    controller_.OnWindowChanged(view.view, WindowChangeReason::kTabs);
    host_.RunTasks();
  }
  // The window goes to the Space s2, whose Browser has `tabs`.
  void ShowS2(const TabsSnapshot& tabs) {
    const size_t before = instances_.requested_profiles.size();
    controller_.OnShellPageMessage(
        shell_, R"({"v":1,"type":"space_select","space_id":"s2"})");
    host_.RunTasks();
    ASSERT_EQ(instances_.requested_profiles.size(), before + 1);
    tabs_.windows[kOtherSpaceBrowser] = tabs;
    framework_.RequestedBrowser(kOtherSpaceBrowser, before + 1, "Profile 2");
    host_.RunTasks();
  }
  void Ready(int32_t panel) {
    controller_.OnPagePanelReady(shell_, panel);
    host_.RunTasks();
  }
  void Send(int32_t panel, const std::string& json) {
    controller_.OnPagePanelMessage(shell_, panel, json.c_str());
    host_.RunTasks();
  }
  std::vector<std::string> Posted(int32_t panel) const {
    const std::string prefix =
        "post-page:" + S() + ":" + std::to_string(panel) + ":";
    std::vector<std::string> posted;
    for (const std::string& line : host_.panel_log) {
      if (line.rfind(prefix, 0) == 0) {
        posted.push_back(line.substr(prefix.size()));
      }
    }
    return posted;
  }
  std::string S() const { return std::to_string(shell_); }
  // How often the window's shell page was sent its bookmark rows.
  size_t SidebarSent() const {
    size_t sent = 0;
    for (const FakeShellHost::Post& post : host_.posts) {
      sent += post.shell == shell_ &&
              post.json.find("\"bookmarks\":{") != std::string::npos;
    }
    return sent;
  }
  using Log = std::vector<std::string>;

  FakeShellHost host_;
  AskedSpaceSource source_;
  FakeInstanceHost instances_;
  FakeTabBackend tabs_;
  FakeCommandHost commands_;
  FakeOverlayPort port_;
  LinuxShellController controller_;
  FrameworkDriver framework_{&controller_, &host_};
  ShellId shell_ = 0;
};

TEST_F(BookmarkManagerControllerTest, ABookmarksTabShowsItsSpacesTree) {
  Start();
  ASSERT_EQ(host_.page_panel_log.size(), 2u);
  EXPECT_EQ(host_.page_panel_log[0], "create:" + S() + ":bookmarks.html:1");
  EXPECT_TRUE(Posted(1).empty());
  source_.store.asked.clear();
  Ready(1);
  EXPECT_TRUE(SameMessages(Log{TreeOf("f1", "Home", false)}, Posted(1)));
  EXPECT_EQ(source_.store.asked, "Default|default-space");
}

// A Browser keeps its Space while the window shows another one: each page
// has its own tab's Space, that Space's profile with it.
TEST_F(BookmarkManagerControllerTest, ThePageKeepsItsTabsSpace) {
  Start();
  TabsSnapshot other = Tabs(kBookmarks);
  for (TabItem& item : other.items) {
    item.id += 10;  // Tab ids are the browser's, not a window's.
  }
  ShowS2(other);
  Ready(1);
  EXPECT_TRUE(SameMessages(Log{TreeOf("f1", "Home", false)}, Posted(1)));
  source_.store.asked.clear();
  Ready(2);
  EXPECT_TRUE(SameMessages(Log{TreeOf("f2", "Work", false)}, Posted(2)));
  EXPECT_EQ(source_.store.asked, "Profile 2|s2");
}

// A tab moved to another Space's Browser gets a new page, with that Space's
// bookmarks.
TEST_F(BookmarkManagerControllerTest, AMovedTabShowsItsNewSpacesTree) {
  Start();
  ShowS2(ThreeTabs());
  TabsSnapshot moved = Tabs(kBookmarks);
  moved.items.resize(1);
  Change(kOtherSpaceBrowser, moved);
  EXPECT_EQ(host_.page_panel_log.back().rfind("show:", 0), 0u)
      << host_.page_panel_log.back();
  Ready(1);
  EXPECT_TRUE(Posted(1).empty());
  Ready(2);
  EXPECT_TRUE(SameMessages(Log{TreeOf("f2", "Work", false)}, Posted(2)));
}

TEST_F(BookmarkManagerControllerTest, AFolderOpenedInThePageOpensInTheSidebar) {
  Start();
  Ready(1);
  const size_t before = SidebarSent();
  Send(1, kOpenF1);
  EXPECT_EQ(source_.store.expanded, (std::set<std::string>{"f1"}));
  EXPECT_GT(SidebarSent(), before);
  EXPECT_TRUE(SameMessages(
      (Log{TreeOf("f1", "Home", false), TreeOf("f1", "Home", true)}),
      Posted(1)));
  Ready(1);
  ASSERT_EQ(Posted(1).size(), 3u);
  EXPECT_TRUE(
      SameMessages(Log{TreeOf("f1", "Home", true)}, Log{Posted(1).back()}));
}

TEST_F(BookmarkManagerControllerTest, AnotherSpacesFolderIsNotOpened) {
  Start();
  Ready(1);
  const size_t before = SidebarSent();
  Send(1, kOpenF2);
  EXPECT_TRUE(source_.store.expanded.empty());
  EXPECT_EQ(SidebarSent(), before);
}

TEST_F(BookmarkManagerControllerTest, WithoutAStoreTheTreeIsEmpty) {
  source_.without = true;
  Start();
  Ready(1);
  Send(1, kOpenF1);
  EXPECT_TRUE(SameMessages((Log{kEmptyTree, kEmptyTree}), Posted(1)));
}

TEST_F(BookmarkManagerControllerTest, AStoreThatIsNotOpenGivesAnEmptyTree) {
  Start();
  source_.store.usable = false;
  Ready(1);
  EXPECT_TRUE(SameMessages(Log{kEmptyTree}, Posted(1)));
}

// A client with no Spaces: the tab's Browser is in none.
TEST_F(BookmarkManagerControllerTest, ATabInNoSpaceGivesAnEmptyTree) {
  Start(Tabs(kBookmarks), /*with_spaces=*/false);
  Ready(1);
  EXPECT_TRUE(SameMessages(Log{kEmptyTree}, Posted(1)));
}

TEST_F(BookmarkManagerControllerTest, AfterThePanelIsGoneNothingIsSent) {
  Start();
  Ready(1);
  Change(kBrowser, Tabs("http://127.0.0.1:8000/a.html"));
  EXPECT_EQ(host_.page_panel_log.back(), "destroy:" + S() + ":1");
  Ready(1);
  Send(1, kOpenF1);
  EXPECT_TRUE(source_.store.expanded.empty());
  EXPECT_EQ(Posted(1).size(), 1u);
}

// The row's name (Mac BookmarkManagerRoute.swift:15-19).
TEST_F(BookmarkManagerControllerTest, TheTabListNamesItBookmarks) {
  Start();
  bool named = false;
  for (const FakeShellHost::Post& post : host_.posts) {
    named =
        named || post.json.find("\"title\":\"Bookmarks\"") != std::string::npos;
  }
  EXPECT_TRUE(named);
}

TEST_F(BookmarkManagerControllerTest, AnIncognitoWindowShowsNoPage) {
  Start(ThreeTabs());
  tabs_.windows[kIncognito] = Tabs(kBookmarks);
  const ShellId incognito = framework_.IncognitoBrowser(kIncognito);
  host_.RunTasks();
  controller_.OnOverlayReady(incognito);
  Change(kIncognito, Tabs(kBookmarks));
  EXPECT_TRUE(host_.page_panel_log.empty());
}

class BookmarkManagerIncognitoSpaceTest
    : public incognito_space_test::IncognitoSpaceTest {
 protected:
  BookmarkManagerIncognitoSpaceTest() {
    host_.next_page_panel = 1;
    host_.show_page_panel_by_rule = true;
  }
};

// Mac AppController+Menu.swift:1160, :1261. A choice the menu does not hold
// does nothing.
TEST_F(BookmarkManagerIncognitoSpaceTest, AnIncognitoSpaceHasNoBookmarksMenu) {
  Start();
  NewIncognitoSpace(first_, 100);
  Arrives(200);
  ASSERT_EQ(PresentedIn(first_), 200);
  OpenAppMenu(first_);
  const std::string menu = LastMenu(first_);
  EXPECT_TRUE(HasItem(menu, "app_downloads"));
  EXPECT_FALSE(HasItem(menu, "app_bookmarks"));
  EXPECT_FALSE(HasItem(menu, "app_manage_bookmarks"));
  const size_t calls = commands_.calls.size();
  ChooseIn(first_, "app_manage_bookmarks");
  EXPECT_EQ(commands_.calls.size(), calls);
}

TEST_F(BookmarkManagerIncognitoSpaceTest, AnIncognitoSpaceShowsNoPage) {
  Start();
  NewIncognitoSpace(first_, 100);
  Arrives(200);
  ASSERT_EQ(PresentedIn(first_), 200);
  host_.page_panel_log.clear();
  const TabsSnapshot bookmarks = Tabs(kBookmarks);
  tabs_.windows[200] = bookmarks;
  ViewOf view(200, bookmarks);
  controller_.OnWindowChanged(view.view, WindowChangeReason::kTabs);
  host_.RunTasks();
  EXPECT_TRUE(host_.page_panel_log.empty());
}

}  // namespace
}  // namespace phi_client
