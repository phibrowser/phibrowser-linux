// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// The client's half of the Bookmarks page: the tree a page is sent, a folder
// opened or closed from it, and what is dropped.

#include "client/bookmark_manager_page.h"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "client/bookmark_manager_page_json.h"
#include "client/bookmark_store.h"
#include "client/test/json_equal.h"
#include "gtest/gtest.h"

namespace phi_client {
namespace {

class FakeHost final : public BookmarkManagerHost {
 public:
  std::vector<BookmarkNode> Nodes(int32_t panel) override {
    ++asked;
    return trees[panel];
  }
  std::optional<BookmarkManagerSpace> Space(int32_t /*panel*/) override {
    ++asked;
    return space;
  }
  std::set<std::string> ExpandedFolders() override {
    ++asked;
    return expanded;
  }
  bool SetFolderExpanded(const std::string& guid, bool open) override {
    log.push_back((open ? "open:" : "close:") + guid);
    if (refuse) {
      return false;
    }
    if (open) {
      expanded.insert(guid);
    } else {
      expanded.erase(guid);
    }
    return true;
  }
  void OnFoldersChanged() override {
    log.push_back("changed");
    if (on_changed) {
      on_changed();
    }
  }

  void Open(int32_t panel, const std::string& guid) override {
    log.push_back("open:" + std::to_string(panel) + ":" + guid);
    if (on_open) {
      on_open();
    }
  }
  void OpenInNewTab(int32_t panel, const BookmarkNode& bookmark) override {
    log.push_back("new:" + std::to_string(panel) + ":" + bookmark.guid);
    if (on_open) {
      on_open();
    }
  }

  void Rename(int32_t panel,
              const std::string& guid,
              const std::string& typed) override {
    log.push_back("rename:" + std::to_string(panel) + ":" + guid + ":" + typed);
  }
  void SetUrl(int32_t panel,
              const std::string& guid,
              const std::string& typed) override {
    log.push_back("url:" + std::to_string(panel) + ":" + guid + ":" + typed);
  }
  std::string NewFolder(int32_t panel,
                        const std::string& parent,
                        const std::string& before) override {
    log.push_back("folder:" + std::to_string(panel) + ":" + parent + ":" +
                  before);
    if (on_folder) {
      on_folder();
    }
    return refuse ? "" : "new";
  }
  void OpenEditor(int32_t panel, const std::string& guid) override {
    log.push_back("editor:" + std::to_string(panel) + ":" + guid);
  }
  void Delete(int32_t panel, const std::vector<std::string>& guids) override {
    std::string line = "delete:" + std::to_string(panel);
    for (const std::string& guid : guids) {
      line += ":" + guid;
    }
    log.push_back(line);
  }
  void AskDelete(int32_t panel, std::function<void()> confirmed) override {
    log.push_back("ask:" + std::to_string(panel));
    yes = std::move(confirmed);
  }

  std::map<int32_t, std::vector<BookmarkNode>> trees;
  std::optional<BookmarkManagerSpace> space;
  std::set<std::string> expanded;
  // How often the page's data was read.
  int asked = 0;
  std::vector<std::string> log;
  std::function<void()> on_changed;
  std::function<void()> on_open;
  std::function<void()> on_folder;
  // The answer the last question waits for.
  std::function<void()> yes;
  bool refuse = false;
};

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

BookmarkNode Folder(const std::string& guid,
                    const std::string& parent,
                    const std::string& title) {
  return {guid, parent, title, "", true};
}
BookmarkNode Page(const std::string& guid,
                  const std::string& parent,
                  const std::string& title,
                  const std::string& url) {
  return {guid, parent, title, url, false};
}

// The page's messages, one per folder or row it may name.
constexpr char kOpenF1[] =
    R"({"v":1,"type":"bookmarks_expand","guid":"f1","expanded":true})";
constexpr char kCloseF1[] =
    R"({"v":1,"type":"bookmarks_expand","guid":"f1","expanded":false})";

constexpr char kOpenB1[] = R"({"v":1,"type":"bookmarks_open","guid":"b1"})";
constexpr char kNewTabB1[] =
    R"({"v":1,"type":"bookmarks_open_new_tab","guids":["b1"]})";
constexpr char kNewTabBoth[] =
    R"({"v":1,"type":"bookmarks_open_new_tab","guids":["b2","b1"]})";

constexpr char kRenameB1[] =
    R"({"v":1,"type":"bookmarks_rename","guid":"b1","title":" Later "})";
constexpr char kRenameF1[] =
    R"({"v":1,"type":"bookmarks_rename","guid":"f1","title":""})";
constexpr char kUrlB1[] =
    R"({"v":1,"type":"bookmarks_set_url","guid":"b1","url":"a.example"})";
constexpr char kFolderFirstInF1[] =
    R"({"v":1,"type":"bookmarks_new_folder","parent":"f1","first":true})";
constexpr char kFolderLastInF1[] =
    R"({"v":1,"type":"bookmarks_new_folder","parent":"f1","first":false})";
constexpr char kFolderAtTheEnd[] =
    R"({"v":1,"type":"bookmarks_new_folder","parent":"","first":false})";

constexpr char kEditorB1[] = R"({"v":1,"type":"bookmarks_editor","guid":"b1"})";
constexpr char kDeleteB1[] =
    R"({"v":1,"type":"bookmarks_delete","guids":["b1"]})";
constexpr char kDeleteF1[] =
    R"({"v":1,"type":"bookmarks_delete","guids":["f1"]})";
constexpr char kDeleteB2F1[] =
    R"({"v":1,"type":"bookmarks_delete","guids":["b2","f1"]})";

class BookmarkManagerPagesTest : public testing::Test {
 protected:
  BookmarkManagerPagesTest() {
    host_.trees[1] = {Folder("f1", "", "Reading"),
                      Page("b1", "f1", "News", "https://news.example/"),
                      Page("b2", "", "Docs", "https://docs.example/")};
    host_.trees[2] = {Folder("f9", "", "Other Space")};
  }
  void Add(int32_t panel) {
    pages_.AddPage(panel, [this, panel](const std::string& json) {
      posts_[panel].push_back(json);
    });
  }
  // A page that is on and has its first tree.
  void Open(int32_t panel) {
    Add(panel);
    pages_.OnPageReady(panel);
    posts_[panel].clear();
    host_.log.clear();
  }
  // Written by value; protocol_fixtures_unittest.cc holds the message's form.
  static std::string FirstTree(bool open) {
    return TreeMessage({{"f1", "", "Reading", "", true, open},
                        {"b1", "f1", "News", "https://news.example/"},
                        {"b2", "", "Docs", "https://docs.example/"}},
                       std::nullopt);
  }

  FakeHost host_;
  BookmarkManagerPages pages_{&host_};
  std::map<int32_t, std::vector<std::string>> posts_;
};

TEST_F(BookmarkManagerPagesTest, APageIsSentItsIconsAndTreeAtEveryReady) {
  Add(1);
  EXPECT_TRUE(pages_.HasPage(1));
  EXPECT_FALSE(pages_.HasPage(2));
  EXPECT_TRUE(posts_[1].empty());
  pages_.OnPageReady(1);
  ASSERT_EQ(posts_[1].size(), 2u);
  EXPECT_TRUE(JsonEq(BookmarksIconsMessage(1, 1), posts_[1][0]));
  EXPECT_TRUE(JsonEq(FirstTree(false), posts_[1][1]));
  // A page loaded again has nothing: it gets the same tree once more, and
  // icon paths it has not used before.
  pages_.OnPageReady(1);
  ASSERT_EQ(posts_[1].size(), 4u);
  EXPECT_TRUE(JsonEq(BookmarksIconsMessage(1, 2), posts_[1][2]));
  EXPECT_TRUE(JsonEq(FirstTree(false), posts_[1][3]));
}

TEST_F(BookmarkManagerPagesTest, EachPageHasItsOwnTabsTree) {
  Add(1);
  Add(2);
  pages_.OnPageReady(2);
  EXPECT_TRUE(posts_[1].empty());
  ASSERT_EQ(posts_[2].size(), 2u);
  EXPECT_TRUE(
      JsonEq(TreeMessage({{"f9", "", "Other Space", "", true}}, std::nullopt),
             posts_[2][1]));
}

TEST_F(BookmarkManagerPagesTest, NoBookmarksIsAnEmptyTree) {
  Add(3);
  pages_.OnPageReady(3);
  ASSERT_EQ(posts_[3].size(), 2u);
  EXPECT_TRUE(JsonEq(TreeMessage({}, std::nullopt), posts_[3][1]));
}

// Mac BookmarkManagerViewController.swift:472-477: every change of the tree
// draws the page again.
TEST_F(BookmarkManagerPagesTest, AChangeReachesTheOpenPage) {
  Open(1);
  host_.trees[1].push_back(
      Page("b3", "f1", " ", "https://new.example/first"));  // Added.
  pages_.OnBookmarksChanged();
  std::vector<BookmarkManagerRow> rows = {
      {"f1", "", "Reading", "", true},
      {"b1", "f1", "News", "https://news.example/"},
      {"b2", "", "Docs", "https://docs.example/"},
      {"b3", "f1", "new.example", "https://new.example/first"}};
  // What is edited is the saved title, not the host that stands in for it.
  rows[3].saved_title = " ";
  ASSERT_EQ(posts_[1].size(), 1u);
  EXPECT_TRUE(JsonEq(TreeMessage(rows, std::nullopt), posts_[1][0]));
  host_.trees[1][0].title = "Later";  // Renamed.
  rows[0].title = "Later";
  pages_.OnBookmarksChanged();
  ASSERT_EQ(posts_[1].size(), 2u);
  EXPECT_TRUE(JsonEq(TreeMessage(rows, std::nullopt), posts_[1][1]));
  host_.expanded = {"f1"};  // Opened in the sidebar.
  rows[0].expanded = true;
  pages_.OnBookmarksChanged();
  ASSERT_EQ(posts_[1].size(), 3u);
  EXPECT_TRUE(JsonEq(TreeMessage(rows, std::nullopt), posts_[1][2]));
  host_.trees[1].clear();  // All deleted.
  pages_.OnBookmarksChanged();
  ASSERT_EQ(posts_[1].size(), 4u);
  EXPECT_TRUE(JsonEq(TreeMessage({}, std::nullopt), posts_[1][3]));
}

TEST_F(BookmarkManagerPagesTest, WhatThePageShowsAlreadyIsNotSentAgain) {
  Open(1);
  pages_.OnBookmarksChanged();
  host_.expanded = {"of-another-space"};
  pages_.OnBookmarksChanged();
  EXPECT_TRUE(posts_[1].empty());
  // Only the page whose Space changed is sent anything.
  Open(2);
  host_.trees[2][0].title = "Renamed";
  pages_.OnBookmarksChanged();
  pages_.OnBookmarksChanged();
  EXPECT_TRUE(posts_[1].empty());
  EXPECT_EQ(posts_[2].size(), 1u);
}

// The sidebar's refresh runs often: without a page that shows a tree it must
// not read one.
TEST_F(BookmarkManagerPagesTest, WithoutAReadyPageNothingIsRead) {
  pages_.OnBookmarksChanged();
  Add(1);
  pages_.OnBookmarksChanged();
  pages_.OnIconsReady(1);
  EXPECT_EQ(host_.asked, 0);
  EXPECT_TRUE(posts_[1].empty());
}

// Mac BookmarkManagerCellView.swift:215-222: each page of a split bookmark
// with its own title, by the rule of the first.
TEST_F(BookmarkManagerPagesTest, ASplitBookmarkCarriesAllItsPages) {
  Open(1);
  BookmarkNode split = Page("b1", "", "News", "https://news.example/");
  split.panes = {{"https://maps.example/a", ""},
                 {"https://mail.example/", " Mail "},
                 {"about:blank", ""}};
  split.layout = "horizontal";
  host_.trees[1] = {split};
  pages_.OnBookmarksChanged();
  BookmarkManagerRow row{"b1", "", "News", "https://news.example/"};
  row.panes = {{"maps.example", "https://maps.example/a"},
               {"Mail", "https://mail.example/"},
               {"about:blank", "about:blank"}};
  row.layout = "horizontal";
  ASSERT_EQ(posts_[1].size(), 1u);
  EXPECT_TRUE(JsonEq(TreeMessage({row}, std::nullopt), posts_[1][0]));
  // The layout alone is a change too: the mark in front shows it.
  host_.trees[1][0].layout = "vertical";
  pages_.OnBookmarksChanged();
  EXPECT_EQ(posts_[1].size(), 2u);
}

TEST_F(BookmarkManagerPagesTest, TheSpacesNameGoesWithTheTree) {
  Open(3);
  host_.space = BookmarkManagerSpace{"Work", "phi:phi-icon-3"};
  pages_.OnBookmarksChanged();
  host_.space->name = "Play";
  pages_.OnBookmarksChanged();
  host_.space.reset();
  pages_.OnBookmarksChanged();
  ASSERT_EQ(posts_[3].size(), 3u);
  EXPECT_TRUE(
      JsonEq(TreeMessage({}, BookmarkManagerSpace{"Work", "phi:phi-icon-3"}),
             posts_[3][0]));
  EXPECT_TRUE(
      JsonEq(TreeMessage({}, BookmarkManagerSpace{"Play", "phi:phi-icon-3"}),
             posts_[3][1]));
  EXPECT_TRUE(JsonEq(TreeMessage({}, std::nullopt), posts_[3][2]));
}

TEST_F(BookmarkManagerPagesTest, AnArrivedIconRaisesThatPagesEpoch) {
  Open(1);
  Open(2);
  pages_.OnIconsReady(1);
  pages_.OnIconsReady(1);
  pages_.OnIconsReady(9);
  ASSERT_EQ(posts_[1].size(), 2u);
  EXPECT_TRUE(JsonEq(BookmarksIconsMessage(1, 2), posts_[1][0]));
  EXPECT_TRUE(JsonEq(BookmarksIconsMessage(1, 3), posts_[1][1]));
  EXPECT_TRUE(posts_[2].empty());
}

// Mac BookmarkManagerViewController.swift:1558-1564: one state for the page
// and the sidebar.
TEST_F(BookmarkManagerPagesTest, OpeningAndClosingAFolderIsStoredAndTold) {
  Open(1);
  // As the controller does it: the refresh reaches this page as well, which
  // is sent the tree once all the same.
  host_.on_changed = [this] { pages_.OnBookmarksChanged(); };
  pages_.OnPageMessage(1, kOpenF1);
  EXPECT_EQ(host_.log, (std::vector<std::string>{"open:f1", "changed"}));
  ASSERT_EQ(posts_[1].size(), 1u);
  EXPECT_TRUE(JsonEq(FirstTree(true), posts_[1][0]));
  host_.log.clear();
  pages_.OnPageMessage(1, kCloseF1);
  EXPECT_EQ(host_.log, (std::vector<std::string>{"close:f1", "changed"}));
  ASSERT_EQ(posts_[1].size(), 2u);
  EXPECT_TRUE(JsonEq(FirstTree(false), posts_[1][1]));
}

// A page, another Space's folder, no such row: nothing is written, and the
// page shows the tree as it is already.
TEST_F(BookmarkManagerPagesTest, OnlyAFolderOfThePagesOwnTreeOpens) {
  Open(1);
  for (const char* json :
       {R"({"v":1,"type":"bookmarks_expand","guid":"b1","expanded":true})",
        R"({"v":1,"type":"bookmarks_expand","guid":"f9","expanded":true})",
        R"({"v":1,"type":"bookmarks_expand","guid":"gone","expanded":true})"}) {
    pages_.OnPageMessage(1, json);
    EXPECT_TRUE(host_.log.empty()) << json;
    EXPECT_TRUE(posts_[1].empty()) << json;
  }
}

TEST_F(BookmarkManagerPagesTest, ARefusedWriteLeavesThePageAsItIs) {
  Open(1);
  host_.refuse = true;
  pages_.OnPageMessage(1, kOpenF1);
  EXPECT_EQ(host_.log, (std::vector<std::string>{"open:f1"}));
  EXPECT_TRUE(posts_[1].empty());
}

TEST_F(BookmarkManagerPagesTest, WhatIsNotAMessageOfThePageIsDropped) {
  Open(1);
  for (const char* json :
       {"",
        "nope",
        "[]",
        "{}",
        R"({"v":2,"type":"bookmarks_expand","guid":"f1","expanded":true})",
        R"({"type":"bookmarks_expand","guid":"f1","expanded":true})",
        R"({"v":1,"type":"bookmarks_other","guid":"f1","expanded":true})",
        R"({"v":2,"type":"bookmarks_open","guid":"b1"})",
        R"({"v":1,"type":"bookmarks_open"})",
        R"({"v":1,"type":"bookmarks_open","guid":""})",
        R"({"v":1,"type":"bookmarks_open","guid":["b1"]})",
        R"({"v":2,"type":"bookmarks_open_new_tab","guids":["b1"]})",
        R"({"v":1,"type":"bookmarks_open_new_tab","guid":"b1"})",
        R"({"v":1,"type":"bookmarks_open_new_tab","guids":"b1"})",
        R"({"v":1,"type":"bookmarks_open_new_tab","guids":[]})",
        R"({"v":1,"type":"bookmarks_open_new_tab","guids":["b1",""]})",
        R"({"v":1,"type":"bookmarks_open_new_tab","guids":["b1",7]})",
        R"({"v":2,"type":"bookmarks_rename","guid":"b1","title":"x"})",
        R"({"v":1,"type":"bookmarks_rename","title":"x"})",
        R"({"v":1,"type":"bookmarks_rename","guid":"","title":"x"})",
        R"({"v":1,"type":"bookmarks_rename","guid":"b1"})",
        R"({"v":1,"type":"bookmarks_rename","guid":"b1","title":7})",
        R"({"v":1,"type":"bookmarks_set_url","guid":"b1"})",
        R"({"v":1,"type":"bookmarks_set_url","guid":"b1","title":"x"})",
        R"({"v":1,"type":"bookmarks_set_url","guid":"b1","url":["x"]})",
        R"({"v":1,"type":"bookmarks_new_folder","first":true})",
        R"({"v":1,"type":"bookmarks_new_folder","parent":7,"first":true})",
        R"({"v":1,"type":"bookmarks_new_folder","parent":"f1"})",
        R"({"v":1,"type":"bookmarks_new_folder","parent":"f1","first":1})",
        R"({"v":1,"type":"bookmarks_editor"})",
        R"({"v":1,"type":"bookmarks_editor","guid":""})",
        R"({"v":1,"type":"bookmarks_editor","guids":["b1"]})",
        R"({"v":2,"type":"bookmarks_delete","guids":["b1"]})",
        R"({"v":1,"type":"bookmarks_delete","guid":"b1"})",
        R"({"v":1,"type":"bookmarks_delete","guids":"b1"})",
        R"({"v":1,"type":"bookmarks_delete","guids":[]})",
        R"({"v":1,"type":"bookmarks_delete","guids":["b1",""]})",
        R"({"v":1,"type":"bookmarks_delete","guids":["b1",7]})",
        R"({"v":1,"type":"bookmarks_expand","expanded":true})",
        R"({"v":1,"type":"bookmarks_expand","guid":"","expanded":true})",
        R"({"v":1,"type":"bookmarks_expand","guid":7,"expanded":true})",
        R"({"v":1,"type":"bookmarks_expand","guid":"f1"})",
        R"({"v":1,"type":"bookmarks_expand","guid":"f1","expanded":1})"}) {
    pages_.OnPageMessage(1, json);
    EXPECT_FALSE(ParseBookmarkManagerPageMessage(json)) << json;
  }
  EXPECT_TRUE(host_.log.empty());
  EXPECT_TRUE(posts_[1].empty());
}

// Mac BookmarkManagerViewController.swift:683-688.
TEST_F(BookmarkManagerPagesTest, ABookmarkOfThePagesTreeIsOpened) {
  Open(1);
  pages_.OnPageMessage(1, kOpenB1);
  EXPECT_EQ(host_.log, (std::vector<std::string>{"open:1:b1"}));
}

// Mac BookmarkManagerViewController.swift:1064-1075.
TEST_F(BookmarkManagerPagesTest, BookmarksOpenInNewTabsInTheirOrder) {
  Open(1);
  pages_.OnPageMessage(1, kNewTabB1);
  EXPECT_EQ(host_.log, (std::vector<std::string>{"new:1:b1"}));
  host_.log.clear();
  pages_.OnPageMessage(1, kNewTabBoth);
  EXPECT_EQ(host_.log, (std::vector<std::string>{"new:1:b2", "new:1:b1"}));
}

// A folder, another Space's row, one that is gone: one such guid drops the
// whole list.
TEST_F(BookmarkManagerPagesTest, OnlyBookmarksOfThePagesOwnTreeAreOpened) {
  host_.trees[2].push_back(Page("b9", "", "Far", "https://far.example/"));
  Open(1);
  for (const char* guid : {"f1", "b9", "gone"}) {
    const std::string name(guid);
    pages_.OnPageMessage(
        1, R"({"v":1,"type":"bookmarks_open","guid":")" + name + "\"}");
    pages_.OnPageMessage(
        1, R"({"v":1,"type":"bookmarks_open_new_tab","guids":["b1",")" + name +
               "\"]}");
    EXPECT_TRUE(host_.log.empty()) << name;
  }
}

// Mac BookmarkManagerViewController.swift:1526-1552. Whether what was typed is
// written is the host's to say.
TEST_F(BookmarkManagerPagesTest, WhatWasTypedReachesTheHostAsTyped) {
  Open(1);
  for (const char* json : {kRenameB1, kRenameF1, kUrlB1}) {
    pages_.OnPageMessage(1, json);
  }
  EXPECT_EQ(host_.log,
            (std::vector<std::string>{"rename:1:b1: Later ",
                                      "rename:1:f1:", "url:1:b1:a.example"}));
}

// Mac BookmarkManagerCellView.swift:89-98, and no row that is not the page's.
TEST_F(BookmarkManagerPagesTest, WhatCannotBeEditedIsNotWritten) {
  BookmarkNode split = Page("s", "", "One", "https://one.example/");
  split.panes = {{"https://two.example/", "Two"}};
  host_.trees[1].push_back(split);
  host_.trees[2].push_back(Page("b9", "", "Far", "https://far.example/"));
  Open(1);
  for (
      const char* json :
      {R"({"v":1,"type":"bookmarks_rename","guid":"s","title":"x"})",
       R"({"v":1,"type":"bookmarks_rename","guid":"b9","title":"x"})",
       R"({"v":1,"type":"bookmarks_rename","guid":"gone","title":"x"})",
       R"({"v":1,"type":"bookmarks_set_url","guid":"s","url":"x.example"})",
       R"({"v":1,"type":"bookmarks_set_url","guid":"f1","url":"x.example"})",
       R"({"v":1,"type":"bookmarks_set_url","guid":"b9","url":"x.example"})",
       R"({"v":1,"type":"bookmarks_new_folder","parent":"b1","first":true})",
       R"({"v":1,"type":"bookmarks_new_folder","parent":"s","first":false})",
       R"({"v":1,"type":"bookmarks_new_folder","parent":"f9","first":false})"}) {
    pages_.OnPageMessage(1, json);
    EXPECT_TRUE(host_.log.empty()) << json;
  }
  EXPECT_TRUE(posts_[1].empty());
}

// Mac BookmarkManagerViewController.swift:648-652, :1169-1174.
TEST_F(BookmarkManagerPagesTest, ANewFolderGoesFirstOrLastInItsParent) {
  Open(1);
  for (const char* json :
       {kFolderFirstInF1, kFolderLastInF1, kFolderAtTheEnd}) {
    pages_.OnPageMessage(1, json);
  }
  // Nothing is in it: first and last are one place.
  host_.trees[1] = {Folder("f1", "", "Reading")};
  pages_.OnPageMessage(1, kFolderFirstInF1);
  EXPECT_EQ(host_.log, (std::vector<std::string>{
                           "folder:1:f1:b1",
                           "folder:1:f1:", "folder:1::", "folder:1:f1:"}));
}

// Mac BookmarkManagerViewController.swift:632-646: its name is edited once its
// row is there.
TEST_F(BookmarkManagerPagesTest, TheNewFoldersRowComesBeforeItsEdit) {
  Open(1);
  Open(2);
  host_.on_folder = [this] {
    host_.trees[1].insert(host_.trees[1].begin() + 1,
                          Folder("new", "f1", "Untitled"));
    host_.expanded.insert("f1");
  };
  pages_.OnPageMessage(1, kFolderFirstInF1);
  ASSERT_EQ(posts_[1].size(), 2u);
  EXPECT_TRUE(JsonEq(TreeMessage({{"f1", "", "Reading", "", true, true},
                                  {"new", "f1", "Untitled", "", true},
                                  {"b1", "f1", "News", "https://news.example/"},
                                  {"b2", "", "Docs", "https://docs.example/"}},
                                 std::nullopt),
                     posts_[1][0]));
  EXPECT_TRUE(JsonEq(BookmarksEditMessage("new"), posts_[1][1]));
  EXPECT_TRUE(posts_[2].empty());
}

TEST_F(BookmarkManagerPagesTest, AFolderThatWasNotMadeIsNotEdited) {
  Open(1);
  host_.refuse = true;
  pages_.OnPageMessage(1, kFolderAtTheEnd);
  EXPECT_EQ(host_.log, (std::vector<std::string>{"folder:1::"}));
  EXPECT_TRUE(posts_[1].empty());
}

TEST_F(BookmarkManagerPagesTest, APageGoneWhileItsFolderIsMadeIsSafe) {
  Open(1);
  host_.on_folder = [this] { pages_.RemovePage(1); };
  pages_.OnPageMessage(1, kFolderAtTheEnd);
  EXPECT_EQ(host_.log, (std::vector<std::string>{"folder:1::"}));
  EXPECT_TRUE(posts_[1].empty());
}

// Mac BookmarkManagerViewController.swift:1164-1167.
TEST_F(BookmarkManagerPagesTest, TheEditorIsOfABookmarkThatIsNoSplit) {
  BookmarkNode split = Page("s", "", "One", "https://one.example/");
  split.panes = {{"https://two.example/", "Two"}};
  host_.trees[1].push_back(split);
  host_.trees[2].push_back(Page("b9", "", "Far", "https://far.example/"));
  Open(1);
  pages_.OnPageMessage(1, kEditorB1);
  EXPECT_EQ(host_.log, (std::vector<std::string>{"editor:1:b1"}));
  for (const char* json :
       {R"({"v":1,"type":"bookmarks_editor","guid":"f1"})",
        R"({"v":1,"type":"bookmarks_editor","guid":"s"})",
        R"({"v":1,"type":"bookmarks_editor","guid":"b9"})",
        R"({"v":1,"type":"bookmarks_editor","guid":"gone"})"}) {
    pages_.OnPageMessage(1, json);
  }
  EXPECT_EQ(host_.log.size(), 1u);
}

// Mac BookmarkManagerViewController.swift:1313-1322.
TEST_F(BookmarkManagerPagesTest, OneBookmarkIsDeletedWithoutAQuestion) {
  Open(1);
  pages_.OnPageMessage(1, kDeleteB1);
  EXPECT_EQ(host_.log, (std::vector<std::string>{"delete:1:b1"}));
}

// An empty folder asks as well.
TEST_F(BookmarkManagerPagesTest, AFolderIsDeletedOnlyAfterAYes) {
  Open(1);
  pages_.OnPageMessage(1, kDeleteF1);
  ASSERT_EQ(host_.log, (std::vector<std::string>{"ask:1"}));
  host_.yes();
  EXPECT_EQ(host_.log, (std::vector<std::string>{"ask:1", "delete:1:f1"}));
  host_.log.clear();
  host_.trees[1] = {Folder("f1", "", "Empty")};
  pages_.OnPageMessage(1, kDeleteF1);
  EXPECT_EQ(host_.log, (std::vector<std::string>{"ask:1"}));
}

// Mac BookmarkManagerViewController.swift:1314-1316: a row goes with a folder
// above it that is in the list, and is not counted; nor is what is no row.
TEST_F(BookmarkManagerPagesTest, OnlyTheTopRowsOfTheListCount) {
  host_.trees[1] = {Folder("f1", "", "Reading"), Folder("f2", "f1", "Deep"),
                    Page("b1", "f2", "News", "https://news.example/"),
                    Page("b2", "", "Docs", "https://docs.example/"),
                    Page("b3", "", "Mail", "https://mail.example/")};
  Open(1);
  pages_.OnPageMessage(
      1, R"({"v":1,"type":"bookmarks_delete","guids":["b1","b2","f1"]})");
  ASSERT_EQ(host_.log, (std::vector<std::string>{"ask:1"}));
  host_.yes();
  EXPECT_EQ(host_.log.back(), "delete:1:b2:f1");
  host_.log.clear();
  // Two bookmarks ask; one named twice, or beside what is no row, does not.
  pages_.OnPageMessage(
      1, R"({"v":1,"type":"bookmarks_delete","guids":["b3","b2"]})");
  ASSERT_EQ(host_.log, (std::vector<std::string>{"ask:1"}));
  host_.log.clear();
  pages_.OnPageMessage(
      1,
      R"({"v":1,"type":"bookmarks_delete","guids":["gone","b2","f9","b2"]})");
  EXPECT_EQ(host_.log, (std::vector<std::string>{"delete:1:b2"}));
  host_.log.clear();
  pages_.OnPageMessage(
      1, R"({"v":1,"type":"bookmarks_delete","guids":["f9","gone"]})");
  EXPECT_TRUE(host_.log.empty());
}

// Mac BookmarkManagerViewController.swift:1347-1354.
TEST_F(BookmarkManagerPagesTest, WhatWentBeforeTheYesIsSkipped) {
  Open(1);
  pages_.OnPageMessage(1, kDeleteB2F1);
  ASSERT_EQ(host_.log, (std::vector<std::string>{"ask:1"}));
  host_.trees[1] = {Page("b2", "", "Docs", "https://docs.example/")};
  host_.yes();
  EXPECT_EQ(host_.log.back(), "delete:1:b2");
  host_.log.clear();
  host_.trees[1].clear();
  host_.yes();
  EXPECT_TRUE(host_.log.empty());
}

TEST_F(BookmarkManagerPagesTest, AYesAfterThePageIsGoneDeletesNothing) {
  Open(1);
  pages_.OnPageMessage(1, kDeleteF1);
  ASSERT_TRUE(host_.yes);
  pages_.RemovePage(1);
  host_.yes();
  EXPECT_EQ(host_.log, (std::vector<std::string>{"ask:1"}));
}

TEST_F(BookmarkManagerPagesTest, APageThatIsNotReadyIsNotHeard) {
  Add(1);
  for (const char* json : {kOpenF1, kOpenB1, kNewTabB1, kRenameB1, kUrlB1,
                           kFolderFirstInF1, kEditorB1, kDeleteB1}) {
    pages_.OnPageMessage(1, json);
  }
  EXPECT_TRUE(host_.log.empty());
}

// The tab may close while the first of the list opens.
TEST_F(BookmarkManagerPagesTest, APageGoneWhileItsBookmarksOpenIsSafe) {
  Open(1);
  host_.on_open = [this] { pages_.RemovePage(1); };
  pages_.OnPageMessage(1, kNewTabBoth);
  EXPECT_EQ(host_.log, (std::vector<std::string>{"new:1:b2"}));
}

TEST_F(BookmarkManagerPagesTest, AGonePageGetsNothingAndIsNotHeard) {
  Add(1);
  pages_.RemovePage(1);
  EXPECT_FALSE(pages_.HasPage(1));
  pages_.OnPageReady(1);
  pages_.OnPageMessage(1, kOpenF1);
  pages_.OnBookmarksChanged();
  pages_.OnIconsReady(1);
  EXPECT_TRUE(posts_[1].empty());
  EXPECT_TRUE(host_.log.empty());
}

// The host's calls may re-enter: here the tab closes while the sidebar is
// drawn again, and in the next message while the page is posted to.
TEST_F(BookmarkManagerPagesTest, APageGoneInsideACallIsSafe) {
  Open(1);
  host_.on_changed = [this] { pages_.RemovePage(1); };
  pages_.OnPageMessage(1, kOpenF1);
  EXPECT_FALSE(pages_.HasPage(1));

  int posted = 0;
  pages_.AddPage(2, [this, &posted](const std::string&) {
    pages_.RemovePage(2);
    ++posted;
  });
  pages_.OnPageReady(2);
  EXPECT_EQ(posted, 1);
  EXPECT_FALSE(pages_.HasPage(2));

  // A change sent to one page closes another one that was to be next.
  bool armed = false;
  pages_.AddPage(3, [this, &armed](const std::string&) {
    if (armed) {
      pages_.RemovePage(4);
    }
  });
  Open(4);
  pages_.OnPageReady(3);
  armed = true;
  host_.space = BookmarkManagerSpace{"Work", ""};
  pages_.OnBookmarksChanged();
  EXPECT_FALSE(pages_.HasPage(4));
  EXPECT_TRUE(posts_[4].empty());
}

// A post may change the bookmarks again: the page ends on the newest tree.
TEST_F(BookmarkManagerPagesTest, AChangeInsideAPostIsNotLost) {
  std::vector<std::string> got;
  pages_.AddPage(1, [this, &got](const std::string& json) {
    got.push_back(json);
    if (host_.trees[1][0].title == "Once") {
      host_.trees[1][0].title = "Twice";
      pages_.OnBookmarksChanged();
    }
  });
  pages_.OnPageReady(1);
  got.clear();
  host_.trees[1] = {Folder("f1", "", "Once")};
  pages_.OnBookmarksChanged();
  pages_.OnBookmarksChanged();
  ASSERT_EQ(got.size(), 2u);
  EXPECT_TRUE(JsonEq(TreeMessage({{"f1", "", "Twice", "", true}}, std::nullopt),
                     got[1]));
}

// Mac BookmarkManagerCellView.swift:403-412.
TEST(BookmarkRowTitleTest, TheTitleThenTheHostThenTheAddress) {
  EXPECT_EQ(BookmarkRowTitle(" News \n", "https://news.example/"), "News");
  EXPECT_EQ(BookmarkRowTitle("  ", "https://news.example/a?b=//c"),
            "news.example");
  EXPECT_EQ(BookmarkRowTitle("", "https://me:pw@news.example:8080/a@b"),
            "news.example");
  EXPECT_EQ(BookmarkRowTitle("", "http://[::1]:80/"), "::1");
  EXPECT_EQ(BookmarkRowTitle("", "https://news.example"), "news.example");
  EXPECT_EQ(BookmarkRowTitle("", "about:blank"), "about:blank");
  EXPECT_EQ(BookmarkRowTitle("", "file:///tmp/a.html"), "file:///tmp/a.html");
  EXPECT_EQ(BookmarkRowTitle("", "javascript:x('a://b')"),
            "javascript:x('a://b')");
  EXPECT_EQ(BookmarkRowTitle("", ""), "");
}

}  // namespace
}  // namespace phi_client
