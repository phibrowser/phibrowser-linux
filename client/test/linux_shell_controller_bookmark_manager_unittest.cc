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
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/json/json_reader.h"
#include "base/values.h"
#include "chrome/browser/phinomenon/phi_framework/phi_framework_api.h"
#include "chrome/browser/phinomenon/phi_framework/phi_linux_shell_api.h"
#include "client/bookmark_manager_page_json.h"
#include "client/bookmark_store.h"
#include "client/linux_shell_controller.h"
#include "client/space_host.h"
#include "client/space_model.h"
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
#include "client/test/overlay_message.h"
#include "gtest/gtest.h"

namespace phi_client {
namespace {

using phi_framework::ShellId;
using phi_framework::WindowChangeReason;

constexpr int64_t kBrowser = 100;
constexpr int64_t kOtherSpaceBrowser = 200;
constexpr int64_t kIncognito = 300;
constexpr char kBookmarks[] = "chrome://bookmarks/";
constexpr char kEmptyTree[] =
    R"({"v":1,"type":"bookmarks_tree","rows":[],"space":null})";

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

// The Space of `id` as StyledSpace makes it.
BookmarkManagerSpace SpaceOf(const char* id) {
  const SpaceInfo space = StyledSpace(id);
  return {space.name, space.icon};
}

// The bookmarks_tree message of `rows`, each saved under the title it shows
// unless it says otherwise.
std::string TreeMessage(std::vector<BookmarkManagerRow> rows,
                        const std::optional<BookmarkManagerSpace>& space) {
  for (BookmarkManagerRow& row : rows) {
    if (row.saved_title.empty()) {
      row.saved_title = row.title;
    }
  }
  return BookmarksTreeMessage(rows, space);
}

// The bookmarks_tree message of one folder in the Space `space`, one of two.
std::string TreeOf(const std::string& guid,
                   const std::string& title,
                   bool expanded,
                   const char* space = "default-space") {
  return TreeMessage({{guid, "", title, "", true, expanded}}, SpaceOf(space));
}

// The sidebar's messages (protocol/README.md).
constexpr char kSidebarClickF1[] = R"({"v":1,"type":"bm_click","guid":"f1"})";
constexpr char kSidebarRenameF1[] =
    R"({"v":1,"type":"bm_rename","guid":"f1","text":"Reading"})";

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

class IconSink : public phi_framework::PhiStringSink {
 public:
  void Append(const char* data, size_t size) override {
    text.append(data, size);
  }
  std::string text;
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
  // Posted() of one message type.
  std::vector<std::string> PostedOf(int32_t panel, const char* type) const {
    std::vector<std::string> posted = Posted(panel);
    std::erase_if(posted, [type](const std::string& json) {
      const std::optional<base::Value> value =
          base::JSONReader::Read(json, base::JSON_PARSE_RFC);
      const std::string* found = value && value->is_dict()
                                     ? value->GetDict().FindString("type")
                                     : nullptr;
      return !found || *found != type;
    });
    return posted;
  }
  std::vector<std::string> Trees(int32_t panel) const {
    return PostedOf(panel, "bookmarks_tree");
  }
  std::vector<std::string> Icons(int32_t panel) const {
    return PostedOf(panel, "bookmarks_icons");
  }
  void Sidebar(const std::string& json) {
    controller_.OnShellPageMessage(shell_, json.c_str());
    host_.RunTasks();
  }
  void Changed(int64_t window, WindowChangeReason reason) {
    ViewOf view(window, tabs_.windows[window]);
    controller_.OnWindowChanged(view.view, reason);
    host_.RunTasks();
  }
  // The overlay's last message that opened a "dialog" or an "editor", "" when
  // there was none.
  std::string LastOpen(std::string_view kind) const {
    std::string last;
    for (const FakeOverlayPort::PostCall& post : port_.posts) {
      const base::DictValue message = OverlayMessage(post.json);
      const std::string* type = message.FindString("type");
      const std::string* opened = message.FindString("kind");
      if (type && *type == "open" && opened && *opened == kind) {
        last = post.json;
      }
    }
    return last;
  }
  // The overlay's answer to it; `members` is the message without its version
  // and id.
  void Answer(std::string_view members, std::string_view kind = "dialog") {
    const std::string open = LastOpen(kind);
    ASSERT_FALSE(open.empty());
    base::DictValue message = OverlayMessage(members);
    message.Set("v", 1);
    message.Set("id", static_cast<int>(OverlayId(open)));
    controller_.OnOverlayMessage(
        shell_, WrittenJson(base::Value(std::move(message))).c_str());
    host_.RunTasks();
  }
  // The guids of the sidebar's bookmark rows as it was last sent them.
  std::vector<std::string> SidebarRows() const {
    std::vector<std::string> guids;
    for (const FakeShellHost::Post& post : host_.posts) {
      const base::DictValue message = OverlayMessage(post.json);
      const base::ListValue* rows =
          message.FindListByDottedPath("state.bookmarks.items");
      if (post.shell != shell_ || !rows) {
        continue;
      }
      guids.clear();
      for (const base::Value& row : *rows) {
        const std::string* guid = row.GetDict().FindString("guid");
        guids.push_back(guid ? *guid : std::string());
      }
    }
    return guids;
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
  EXPECT_TRUE(Trees(1).empty());
  source_.store.asked.clear();
  Ready(1);
  EXPECT_TRUE(SameMessages(Log{TreeOf("f1", "Home", false)}, Trees(1)));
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
  EXPECT_TRUE(SameMessages(Log{TreeOf("f1", "Home", false)}, Trees(1)));
  source_.store.asked.clear();
  Ready(2);
  EXPECT_TRUE(SameMessages(Log{TreeOf("f2", "Work", false, "s2")}, Trees(2)));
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
  EXPECT_TRUE(Trees(1).empty());
  Ready(2);
  EXPECT_TRUE(SameMessages(Log{TreeOf("f2", "Work", false, "s2")}, Trees(2)));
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
      Trees(1)));
  Ready(1);
  ASSERT_EQ(Trees(1).size(), 3u);
  EXPECT_TRUE(
      SameMessages(Log{TreeOf("f1", "Home", true)}, Log{Trees(1).back()}));
}

TEST_F(BookmarkManagerControllerTest, AnotherSpacesFolderIsNotOpened) {
  Start();
  Ready(1);
  const size_t before = SidebarSent();
  Send(1, kOpenF2);
  EXPECT_TRUE(source_.store.expanded.empty());
  EXPECT_EQ(SidebarSent(), before);
}

constexpr char kOpenB1[] = R"({"v":1,"type":"bookmarks_open","guid":"b1"})";
constexpr char kNewTabB1[] =
    R"({"v":1,"type":"bookmarks_open_new_tab","guids":["b1"]})";

// Mac openBookmark, BrowserState+Bookmark.swift:275-291.
TEST_F(BookmarkManagerControllerTest, ABookmarkOpensBoundAndIsThenGoneTo) {
  source_.store.Tree("default-space") = {
      {"b1", "", "News", "https://news.example/", false}};
  Start();
  Ready(1);
  tabs_.calls.clear();
  const int32_t opened = tabs_.next_opened;
  const std::string tab = std::to_string(opened);
  Send(1, kOpenB1);
  EXPECT_EQ(tabs_.CountCalls("open 100 https://news.example/"), 1);
  EXPECT_EQ(tabs_.CountCalls("tag 100 " + tab + " b1"), 1);
  TabsSnapshot tabs = Tabs(kBookmarks);
  TabItem item;
  item.id = opened;
  item.url = "https://news.example/";
  item.tag = "b1";
  tabs.items.push_back(item);
  Change(kBrowser, tabs);
  tabs_.calls.clear();
  Send(1, kOpenB1);
  EXPECT_EQ(tabs_.CountCalls("activate 100 " + tab), 1);
  EXPECT_EQ(tabs_.CountCalls("open "), 0);
}

// Mac BookmarkManagerViewController.swift:1064-1075.
TEST_F(BookmarkManagerControllerTest, OpenInNewTabBindsNothing) {
  source_.store.Tree("default-space") = {
      {"b1", "", "News", "https://news.example/", false}};
  Start();
  Ready(1);
  tabs_.calls.clear();
  Send(1, kNewTabB1);
  EXPECT_EQ(tabs_.CountCalls("open 100 https://news.example/"), 1);
  EXPECT_EQ(tabs_.CountCalls("tag "), 0);
}

// Mac openBookmark, BrowserState+Bookmark.swift:246-271: the second time the
// split that is up is gone to; the menu's always is a new one.
TEST_F(BookmarkManagerControllerTest, ASplitBookmarkOpensAsASplit) {
  BookmarkNode split{"b1", "", "One", "https://one.example/", false};
  split.panes = {{"https://two.example/", "Two"}};
  split.layout = "horizontal";
  source_.store.Tree("default-space") = {split};
  Start();
  Ready(1);
  tabs_.calls.clear();
  const int32_t left = tabs_.next_opened;
  Send(1, kNewTabB1);
  EXPECT_EQ(tabs_.CountCalls("open 100 https://one.example/"), 1);
  EXPECT_EQ(tabs_.CountCalls("open 100 https://two.example/"), 1);
  EXPECT_EQ(tabs_.CountCalls("layout 100 s1 horizontal"), 1);
  // Bound to nothing: the double click makes one of its own.
  TabsSnapshot tabs = Tabs(kBookmarks);
  const auto add = [&tabs](int32_t id, const char* split_id) {
    TabItem item;
    item.id = id;
    item.url = "https://pane.example/";
    item.split_id = split_id;
    tabs.items.push_back(item);
  };
  add(left, "s1");
  add(left + 1, "s1");
  Change(kBrowser, tabs);
  Send(1, kOpenB1);
  EXPECT_EQ(tabs_.CountCalls("split 100 "), 2);
  add(left + 2, "s2");
  add(left + 3, "s2");
  Change(kBrowser, tabs);
  tabs_.calls.clear();
  Send(1, kOpenB1);
  EXPECT_EQ(tabs_.CountCalls("activate 100 " + std::to_string(left + 2)), 1);
  EXPECT_EQ(tabs_.CountCalls("split "), 0);
}

// While the window shows another Space a page's late message opens nothing,
// in neither Space.
TEST_F(BookmarkManagerControllerTest, ThePageOfASpaceNotShownOpensNothing) {
  source_.store.Tree("default-space") = {
      {"b1", "", "News", "https://news.example/", false}};
  Start();
  Ready(1);
  ShowS2(ThreeTabs());
  tabs_.calls.clear();
  Send(1, kOpenB1);
  Send(1, kNewTabB1);
  EXPECT_EQ(tabs_.CountCalls("open "), 0);
  EXPECT_EQ(tabs_.CountCalls("activate "), 0);
}

constexpr char kRenameB1[] =
    R"({"v":1,"type":"bookmarks_rename","guid":"b1","title":" Later "})";
constexpr char kUrlB1[] =
    R"({"v":1,"type":"bookmarks_set_url","guid":"b1","url":"new.example/a"})";
constexpr char kFolderFirstInF1[] =
    R"({"v":1,"type":"bookmarks_new_folder","parent":"f1","first":true})";
constexpr char kFolderAtTheEnd[] =
    R"({"v":1,"type":"bookmarks_new_folder","parent":"","first":false})";

// Mac BookmarkManagerViewController.swift:1526-1533.
TEST_F(BookmarkManagerControllerTest, ANameTypedInThePageShowsInTheSidebar) {
  source_.store.Tree("default-space") = {
      {"b1", "", "News", "https://news.example/", false}};
  Start();
  Ready(1);
  host_.panel_log.clear();
  source_.store.calls.clear();
  const size_t before = SidebarSent();
  Send(1, kRenameB1);
  EXPECT_EQ(source_.store.calls, (Log{"rename b1 Later"}));
  EXPECT_GT(SidebarSent(), before);
  EXPECT_TRUE(SameMessages(
      Log{TreeMessage({{"b1", "", "Later", "https://news.example/"}},
                      SpaceOf("default-space"))},
      Trees(1)));
  // The same name again, and none at all.
  Send(1, kRenameB1);
  Send(1, R"({"v":1,"type":"bookmarks_rename","guid":"b1","title":" "})");
  EXPECT_EQ(source_.store.calls.size(), 1u);
  EXPECT_EQ(Trees(1).size(), 1u);
}

// Mac BookmarkManagerViewController.swift:1540-1552, BookmarkModel.swift:
// 597-613.
TEST_F(BookmarkManagerControllerTest, ATypedAddressIsLoadedByTheBoundTab) {
  source_.store.Tree("default-space") = {
      {"b1", "", "News", "https://news.example/", false}};
  TabsSnapshot tabs = Tabs(kBookmarks);
  tabs.items[1].tag = "b1";
  Start(tabs);
  Ready(1);
  host_.panel_log.clear();
  source_.store.calls.clear();
  tabs_.calls.clear();
  Send(1, kUrlB1);
  EXPECT_EQ(source_.store.calls, (Log{"url b1 https://new.example/a"}));
  EXPECT_EQ(tabs_.CountCalls("inplace 100 " + std::to_string(tabs.items[1].id) +
                             " https://new.example/a"),
            1);
  EXPECT_EQ(tabs_.CountCalls("tag "), 0);
  EXPECT_TRUE(SameMessages(
      Log{TreeMessage({{"b1", "", "News", "https://new.example/a"}},
                      SpaceOf("default-space"))},
      Trees(1)));
  tabs_.calls.clear();
  Send(1, kUrlB1);
  Send(1, R"({"v":1,"type":"bookmarks_set_url","guid":"b1","url":"a b"})");
  EXPECT_EQ(source_.store.calls.size(), 1u);
  EXPECT_EQ(tabs_.CountCalls("inplace "), 0);
}

// Mac BookmarkManagerViewController.swift:648-674. The page never sees the
// folder at the end, where the store makes it.
TEST_F(BookmarkManagerControllerTest, ANewFolderIsFirstInItsParentAndEdited) {
  source_.store.Tree("default-space") = {
      {"f1", "", "Home", "", true},
      {"b1", "f1", "News", "https://news.example/", false},
      {"b2", "", "Docs", "https://docs.example/", false}};
  Start();
  Ready(1);
  host_.panel_log.clear();
  Send(1, kFolderFirstInF1);
  EXPECT_TRUE(SameMessages(
      (Log{TreeMessage({{"f1", "", "Home", "", true, true},
                        {"F1", "f1", "Untitled", "", true},
                        {"b1", "f1", "News", "https://news.example/"},
                        {"b2", "", "Docs", "https://docs.example/"}},
                       SpaceOf("default-space")),
           BookmarksEditMessage("F1")}),
      Posted(1)));
  EXPECT_EQ(source_.store.expanded, (std::set<std::string>{"f1"}));
  Send(1, kFolderAtTheEnd);
  EXPECT_EQ(source_.store.Tree("default-space").back().guid, "F2");
  EXPECT_EQ(source_.store.Tree("default-space").back().parent, "");
}

// Mac BookmarkManagerViewController.swift:1169-1174.
TEST_F(BookmarkManagerControllerTest, ANestedFolderIsLastInItsParent) {
  source_.store.Tree("default-space") = {
      {"f1", "", "Home", "", true},
      {"b1", "f1", "News", "https://news.example/", false},
      {"b2", "", "Docs", "https://docs.example/", false}};
  Start();
  Ready(1);
  Send(1,
       R"({"v":1,"type":"bookmarks_new_folder","parent":"f1","first":false})");
  std::vector<std::string> guids;
  for (const BookmarkNode& node : source_.store.Tree("default-space")) {
    guids.push_back(node.guid);
  }
  EXPECT_EQ(guids, (Log{"f1", "b1", "F1", "b2"}));
}

TEST_F(BookmarkManagerControllerTest, AFolderTheStoreRefusesIsNotEdited) {
  Start();
  Ready(1);
  host_.panel_log.clear();
  source_.store.succeed = false;
  Send(1, kFolderAtTheEnd);
  EXPECT_TRUE(Posted(1).empty());
}

TEST_F(BookmarkManagerControllerTest, ThePageOfASpaceNotShownWritesNothing) {
  source_.store.Tree("default-space")
      .push_back({"b1", "", "News", "https://news.example/", false});
  Start();
  Ready(1);
  ShowS2(ThreeTabs());
  source_.store.calls.clear();
  for (const char* json :
       {kRenameB1, kUrlB1, kFolderFirstInF1, kFolderAtTheEnd}) {
    Send(1, json);
  }
  EXPECT_TRUE(source_.store.calls.empty());
}

constexpr char kEditorB1[] = R"({"v":1,"type":"bookmarks_editor","guid":"b1"})";
constexpr char kDeleteB1[] =
    R"({"v":1,"type":"bookmarks_delete","guids":["b1"]})";
constexpr char kDeleteF1[] =
    R"({"v":1,"type":"bookmarks_delete","guids":["f1"]})";

// Mac BookmarkManagerViewController.swift:1317-1322, BookmarkModel.swift:
// 827-833. The bookmark is in a closed folder, whose rows the sidebar does not
// list.
TEST_F(BookmarkManagerControllerTest, ADeletedBookmarksTabIsClosed) {
  source_.store.Tree("default-space") = {
      {"f1", "", "Home", "", true},
      {"b1", "f1", "News", "https://news.example/", false}};
  TabsSnapshot tabs = Tabs(kBookmarks);
  tabs.items[1].tag = "b1";
  Start(tabs);
  Ready(1);
  host_.panel_log.clear();
  tabs_.calls.clear();
  Send(1, kDeleteB1);
  EXPECT_TRUE(LastOpen("dialog").empty());
  EXPECT_EQ(source_.store.Tree("default-space").size(), 1u);
  EXPECT_EQ(tabs_.CountCalls("close 100 " + std::to_string(tabs.items[1].id)),
            1);
  EXPECT_EQ(tabs_.CountCalls("close "), 1);
  EXPECT_TRUE(SameMessages(Log{TreeOf("f1", "Home", false)}, Trees(1)));
}

// The split bound to a split bookmark is known to the sidebar's own actions
// alone: its panes carry no mark.
TEST_F(BookmarkManagerControllerTest, ADeletedSplitBookmarksPanesAreClosed) {
  BookmarkNode split{"b1", "", "One", "https://one.example/", false};
  split.panes = {{"https://two.example/", "Two"}};
  source_.store.Tree("default-space") = {split};
  Start();
  Ready(1);
  const int32_t left = tabs_.next_opened;
  Send(1, kOpenB1);
  TabsSnapshot tabs = Tabs(kBookmarks);
  for (const int32_t id : {left, left + 1}) {
    TabItem item;
    item.id = id;
    item.url = "https://pane.example/";
    item.split_id = "s1";
    tabs.items.push_back(item);
  }
  Change(kBrowser, tabs);
  tabs_.calls.clear();
  const size_t before = SidebarSent();
  Send(1, kDeleteB1);
  EXPECT_GT(SidebarSent(), before);
  EXPECT_TRUE(source_.store.Tree("default-space").empty());
  EXPECT_EQ(tabs_.CountCalls("close 100 " + std::to_string(left)), 1);
  EXPECT_EQ(tabs_.CountCalls("close 100 " + std::to_string(left + 1)), 1);
}

// Mac BookmarkManagerViewController.swift:1324-1366. Linux puts the default
// button last.
TEST_F(BookmarkManagerControllerTest, AFolderAsksAndGoesWithWhatIsInIt) {
  source_.store.Tree("default-space") = {
      {"f1", "", "Home", "", true},
      {"b1", "f1", "News", "https://news.example/", false}};
  TabsSnapshot tabs = Tabs(kBookmarks);
  tabs.items[1].tag = "b1";
  Start(tabs);
  Ready(1);
  tabs_.calls.clear();
  source_.store.calls.clear();
  Send(1, kDeleteF1);
  const std::string dialog = LastOpen("dialog");
  ASSERT_FALSE(dialog.empty());
  EXPECT_EQ(OverlayMember(dialog, "title"), "\"Delete selected bookmarks?\"");
  EXPECT_EQ(OverlayMember(dialog, "body"),
            "\"Folders and everything inside them will be removed.\"");
  EXPECT_EQ(
      OverlayMember(dialog, "buttons"),
      CanonicalJson(std::string_view(
          R"([{"id":"cancel","label":"Cancel"},{"id":"delete","label":"Delete","default":true,"destructive":true}])")))
      << dialog;
  Answer(R"({"type":"button","button":"cancel"})");
  Send(1, kDeleteF1);
  Answer(R"({"type":"dismiss","reason":"escape"})");
  EXPECT_TRUE(source_.store.calls.empty());
  Send(1, kDeleteF1);
  Answer(R"({"type":"button","button":"delete"})");
  EXPECT_TRUE(source_.store.Tree("default-space").empty());
  EXPECT_EQ(tabs_.CountCalls("close 100 " + std::to_string(tabs.items[1].id)),
            1);
}

TEST_F(BookmarkManagerControllerTest, AYesInAnotherSpaceDeletesNothing) {
  Start();
  Ready(1);
  Send(1, kDeleteF1);
  ASSERT_FALSE(LastOpen("dialog").empty());
  ShowS2(ThreeTabs());
  source_.store.calls.clear();
  Answer(R"({"type":"button","button":"delete"})");
  EXPECT_TRUE(source_.store.calls.empty());
  EXPECT_EQ(source_.store.Tree("default-space").size(), 1u);
}

// Mac BookmarkManagerViewController.swift:1201-1311.
TEST_F(BookmarkManagerControllerTest, TheEditorsSaveShowsInBoth) {
  source_.store.Tree("default-space") = {
      {"f1", "", "Home", "", true},
      {"b1", "f1", "News", "https://news.example/", false},
      {"f2", "", "Work", "", true}};
  source_.store.expanded = {"f1", "f2"};
  Start();
  Ready(1);
  Send(1, kEditorB1);
  const std::string editor = LastOpen("editor");
  ASSERT_FALSE(editor.empty());
  EXPECT_TRUE(
      OverlayHas(editor, R"({"name":"News","url":"https://news.example/"})"))
      << editor;
  EXPECT_EQ(OverlayMember(editor, "folder"), "\"f1\"");
  host_.panel_log.clear();
  EXPECT_EQ(SidebarRows(), (Log{"f1", "b1", "f2"}));
  Answer(
      R"({"type":"button","button":"save","panes":[{"name":"Daily","url":"https://news.example/"}],"folder":"f2"})",
      "editor");
  EXPECT_EQ(SidebarRows(), (Log{"f1", "f2", "b1"}));
  EXPECT_TRUE(SameMessages(
      Log{TreeMessage({{"f1", "", "Home", "", true, true},
                       {"f2", "", "Work", "", true, true},
                       {"b1", "f2", "Daily", "https://news.example/"}},
                      SpaceOf("default-space"))},
      Trees(1)));
}

TEST_F(BookmarkManagerControllerTest, ThePageOfASpaceNotShownAsksNothing) {
  source_.store.Tree("default-space")
      .push_back({"b1", "", "News", "https://news.example/", false});
  Start();
  Ready(1);
  ShowS2(ThreeTabs());
  source_.store.calls.clear();
  for (const char* json : {kEditorB1, kDeleteB1, kDeleteF1}) {
    Send(1, json);
  }
  EXPECT_TRUE(LastOpen("dialog").empty());
  EXPECT_TRUE(LastOpen("editor").empty());
  EXPECT_TRUE(source_.store.calls.empty());
}

TEST_F(BookmarkManagerControllerTest, WithoutAStoreTheTreeIsEmpty) {
  source_.without = true;
  Start();
  Ready(1);
  Send(1, kOpenF1);
  Send(1, kFolderAtTheEnd);
  EXPECT_TRUE(
      SameMessages(Log{TreeMessage({}, SpaceOf("default-space"))}, Trees(1)));
}

TEST_F(BookmarkManagerControllerTest, AStoreThatIsNotOpenGivesAnEmptyTree) {
  Start();
  source_.store.usable = false;
  Ready(1);
  EXPECT_TRUE(
      SameMessages(Log{TreeMessage({}, SpaceOf("default-space"))}, Trees(1)));
}

// A client with no Spaces: the tab's Browser is in none.
TEST_F(BookmarkManagerControllerTest, ATabInNoSpaceGivesAnEmptyTree) {
  Start(Tabs(kBookmarks), /*with_spaces=*/false);
  Ready(1);
  EXPECT_TRUE(SameMessages(Log{kEmptyTree}, Trees(1)));
}

TEST_F(BookmarkManagerControllerTest, AfterThePanelIsGoneNothingIsSent) {
  Start();
  Ready(1);
  Change(kBrowser, Tabs("http://127.0.0.1:8000/a.html"));
  EXPECT_EQ(host_.page_panel_log.back(), "destroy:" + S() + ":1");
  Ready(1);
  Send(1, kOpenF1);
  EXPECT_TRUE(source_.store.expanded.empty());
  EXPECT_EQ(Trees(1).size(), 1u);
}

// Mac BookmarkManagerViewController.swift:472-477. What is done in the
// sidebar and what the store reports by itself both show at once.
TEST_F(BookmarkManagerControllerTest, AChangeInTheSidebarShowsInTheOpenPage) {
  Start();
  Ready(1);
  host_.panel_log.clear();
  Sidebar(kSidebarClickF1);
  EXPECT_TRUE(SameMessages(Log{TreeOf("f1", "Home", true)}, Trees(1)));
  Sidebar(kSidebarRenameF1);
  EXPECT_TRUE(SameMessages(
      (Log{TreeOf("f1", "Home", true), TreeOf("f1", "Reading", true)}),
      Trees(1)));
  host_.panel_log.clear();
  source_.store.Tree("default-space").clear();
  StoreChange change;
  change.bookmarks = true;
  source_.FireStoreChanged(change);
  host_.RunTasks();
  EXPECT_TRUE(
      SameMessages(Log{TreeMessage({}, SpaceOf("default-space"))}, Trees(1)));
}

TEST_F(BookmarkManagerControllerTest, ARefreshThatChangesNoBookmarkIsSilent) {
  Start();
  Ready(1);
  host_.panel_log.clear();
  TabsSnapshot tabs = Tabs(kBookmarks);
  tabs.items[1].title = "Another title";
  Change(kBrowser, tabs);
  StoreChange change;
  change.pins = true;
  source_.FireStoreChanged(change);
  change.spaces = true;
  source_.FireStoreChanged(change);
  // Another Space's bookmarks are not this page's.
  source_.store.Tree("s2").clear();
  change.bookmarks = true;
  source_.FireStoreChanged(change);
  host_.RunTasks();
  EXPECT_TRUE(Trees(1).empty());
}

// Mac BookmarkManagerViewController.swift:489-502.
TEST_F(BookmarkManagerControllerTest, TheSpaceIsNamedWhenThereAreTwo) {
  source_.spaces.pop_back();
  Start();
  Ready(1);
  EXPECT_TRUE(SameMessages(
      Log{TreeMessage({{"f1", "", "Home", "", true}}, std::nullopt)},
      Trees(1)));
  StoreChange change;
  change.spaces = true;
  host_.panel_log.clear();
  source_.spaces.push_back(StyledSpace("s2", "Profile 2"));
  source_.FireStoreChanged(change);
  host_.RunTasks();
  EXPECT_TRUE(SameMessages(Log{TreeOf("f1", "Home", false)}, Trees(1)));
  host_.panel_log.clear();
  source_.spaces[0].name = "Private";
  source_.FireStoreChanged(change);
  host_.RunTasks();
  BookmarkManagerSpace renamed = SpaceOf("default-space");
  renamed.name = "Private";
  EXPECT_TRUE(SameMessages(
      Log{TreeMessage({{"f1", "", "Home", "", true}}, renamed)}, Trees(1)));
}

// As the History page's icons: the page asks again when one may have come.
TEST_F(BookmarkManagerControllerTest, AnArrivedFaviconReachesItsBrowsersPages) {
  Start();
  TabsSnapshot other = Tabs(kBookmarks);
  for (TabItem& item : other.items) {
    item.id += 10;
  }
  ShowS2(other);
  Ready(1);
  Ready(2);
  host_.panel_log.clear();
  Changed(kBrowser, WindowChangeReason::kFaviconReady);
  EXPECT_EQ(Icons(1).size(), 1u);
  EXPECT_TRUE(Icons(2).empty());
  Changed(kOtherSpaceBrowser, WindowChangeReason::kBulk);
  EXPECT_EQ(Icons(1).size(), 1u);
  EXPECT_EQ(Icons(2).size(), 1u);
  Changed(kBrowser, WindowChangeReason::kTabs);
  EXPECT_EQ(Icons(1).size(), 1u);
}

// The icon is of the Bookmarks tab's own Browser.
TEST_F(BookmarkManagerControllerTest, ItsPanelNamesTheRowsIcons) {
  Start();
  tabs_.url_favicons["https://a.example/p?q=1"] = SolidFavicon(16, 8, 10);
  tabs_.calls.clear();
  IconSink sink;
  bool found = false;
  controller_.GetShellResource(
      "/historyicon/1/3/https%3A%2F%2Fa.example%2Fp%3Fq%3D1.png", &sink,
      &found);
  EXPECT_TRUE(found);
  EXPECT_FALSE(sink.text.empty());
  EXPECT_EQ(tabs_.CountCalls("favurl 100 https://a.example/p?q=1"), 1);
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

// Mac AppController+Menu.swift:3792-3796: the avatar button's Manage Bookmarks
// is there and grey while the window is incognito; a choice does nothing.
TEST_F(BookmarkManagerIncognitoSpaceTest,
       AnIncognitoSpaceGreysManageBookmarksInTheProfileMenu) {
  Start();
  Page(first_,
       "{\"v\":1,\"type\":\"profile_menu\",\"x\":8,\"y\":660,"
       "\"width\":24,\"height\":24}");
  EXPECT_EQ(std::optional<bool>(true),
            RowEnabled(LastMenu(first_), "app_manage_bookmarks"));
  ChooseIn(first_, "app_new_tab");
  NewIncognitoSpace(first_, 100);
  Arrives(200);
  ASSERT_EQ(PresentedIn(first_), 200);
  Page(first_,
       "{\"v\":1,\"type\":\"profile_menu\",\"x\":8,\"y\":660,"
       "\"width\":24,\"height\":24}");
  const std::string menu = LastMenu(first_);
  EXPECT_EQ(std::optional<bool>(false),
            RowEnabled(menu, "app_manage_bookmarks"))
      << menu;
  EXPECT_EQ(std::optional<bool>(true), RowEnabled(menu, "app_new_tab"));
  const size_t calls = commands_.calls.size();
  ChooseIn(first_, "app_manage_bookmarks");
  EXPECT_EQ(commands_.calls.size(), calls);
}

// Mac BookmarkManagerViewController.swift:490-492: they do not count.
TEST_F(BookmarkManagerIncognitoSpaceTest, AnIncognitoSpaceIsNoSecondSpace) {
  source_.spaces.resize(1);
  host_.page_panel_ready = true;
  Start();
  TabsSnapshot bookmarks = Tabs(kBookmarks);
  tabs_.windows[100] = bookmarks;
  ViewOf view(100, bookmarks);
  controller_.OnWindowChanged(view.view, WindowChangeReason::kTabs);
  host_.RunTasks();
  controller_.OnPagePanelReady(first_, 1);
  NewIncognitoSpace(first_, 100);
  Arrives(200);
  ASSERT_EQ(PresentedIn(first_), 200);
  // The page loads again while the Incognito Space is there.
  controller_.OnPagePanelReady(first_, 1);
  host_.RunTasks();
  std::vector<std::string> trees;
  for (const std::string& line : host_.panel_log) {
    if (const size_t at = line.find("{\"");
        at != std::string::npos &&
        line.find("bookmarks_tree") != std::string::npos) {
      trees.push_back(line.substr(at));
    }
  }
  EXPECT_TRUE(SameMessages({kEmptyTree, kEmptyTree}, trees));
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
