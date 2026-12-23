// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// The client's half of the Bookmarks page: the tree a page is sent, a folder
// opened or closed from it, and what is dropped.

#include "client/bookmark_manager_page.h"

#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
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
    return trees[panel];
  }
  std::set<std::string> ExpandedFolders() override { return expanded; }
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

  std::map<int32_t, std::vector<BookmarkNode>> trees;
  std::set<std::string> expanded;
  std::vector<std::string> log;
  std::function<void()> on_changed;
  bool refuse = false;
};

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
  // Written by value; protocol_fixtures_unittest.cc holds the message's form.
  static std::string FirstTree(bool open) {
    return BookmarksTreeMessage({{"f1", "", "Reading", "", true, open},
                                 {"b1", "f1", "News", "https://news.example/"},
                                 {"b2", "", "Docs", "https://docs.example/"}});
  }

  FakeHost host_;
  BookmarkManagerPages pages_{&host_};
  std::map<int32_t, std::vector<std::string>> posts_;
};

TEST_F(BookmarkManagerPagesTest, APageIsSentItsTreeAtEveryReady) {
  Add(1);
  EXPECT_TRUE(pages_.HasPage(1));
  EXPECT_FALSE(pages_.HasPage(2));
  EXPECT_TRUE(posts_[1].empty());
  pages_.OnPageReady(1);
  ASSERT_EQ(posts_[1].size(), 1u);
  EXPECT_TRUE(JsonEq(FirstTree(false), posts_[1][0]));
  // A page loaded again gets the folders as they are now.
  host_.expanded = {"f1", "elsewhere"};
  pages_.OnPageReady(1);
  ASSERT_EQ(posts_[1].size(), 2u);
  EXPECT_TRUE(JsonEq(FirstTree(true), posts_[1][1]));
}

TEST_F(BookmarkManagerPagesTest, EachPageHasItsOwnTabsTree) {
  Add(1);
  Add(2);
  pages_.OnPageReady(2);
  EXPECT_TRUE(posts_[1].empty());
  ASSERT_EQ(posts_[2].size(), 1u);
  EXPECT_TRUE(
      JsonEq(BookmarksTreeMessage({{"f9", "", "Other Space", "", true}}),
             posts_[2][0]));
}

TEST_F(BookmarkManagerPagesTest, NoBookmarksIsAnEmptyTree) {
  Add(3);
  pages_.OnPageReady(3);
  ASSERT_EQ(posts_[3].size(), 1u);
  EXPECT_TRUE(JsonEq(BookmarksTreeMessage({}), posts_[3][0]));
}

// Mac BookmarkManagerViewController.swift:1558-1564: one state for the page
// and the sidebar.
TEST_F(BookmarkManagerPagesTest, OpeningAndClosingAFolderIsStoredAndTold) {
  Add(1);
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
// page gets the tree as it is.
TEST_F(BookmarkManagerPagesTest, OnlyAFolderOfThePagesOwnTreeOpens) {
  Add(1);
  for (const char* json :
       {R"({"v":1,"type":"bookmarks_expand","guid":"b1","expanded":true})",
        R"({"v":1,"type":"bookmarks_expand","guid":"f9","expanded":true})",
        R"({"v":1,"type":"bookmarks_expand","guid":"gone","expanded":true})"}) {
    posts_[1].clear();
    pages_.OnPageMessage(1, json);
    EXPECT_TRUE(host_.log.empty()) << json;
    ASSERT_EQ(posts_[1].size(), 1u) << json;
    EXPECT_TRUE(JsonEq(FirstTree(false), posts_[1][0])) << json;
  }
}

TEST_F(BookmarkManagerPagesTest, ARefusedWriteShowsTheFolderAsItIs) {
  Add(1);
  host_.refuse = true;
  pages_.OnPageMessage(1, kOpenF1);
  EXPECT_EQ(host_.log, (std::vector<std::string>{"open:f1"}));
  ASSERT_EQ(posts_[1].size(), 1u);
  EXPECT_TRUE(JsonEq(FirstTree(false), posts_[1][0]));
}

TEST_F(BookmarkManagerPagesTest, WhatIsNotAMessageOfThePageIsDropped) {
  Add(1);
  for (const char* json :
       {"", "nope", "[]", "{}",
        R"({"v":2,"type":"bookmarks_expand","guid":"f1","expanded":true})",
        R"({"type":"bookmarks_expand","guid":"f1","expanded":true})",
        R"({"v":1,"type":"bookmarks_open","guid":"f1","expanded":true})",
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

TEST_F(BookmarkManagerPagesTest, AGonePageGetsNothingAndIsNotHeard) {
  Add(1);
  pages_.RemovePage(1);
  EXPECT_FALSE(pages_.HasPage(1));
  pages_.OnPageReady(1);
  pages_.OnPageMessage(1, kOpenF1);
  EXPECT_TRUE(posts_[1].empty());
  EXPECT_TRUE(host_.log.empty());
}

// The host's calls may re-enter: here the tab closes while the sidebar is
// drawn again, and in the next message while the page is posted to.
TEST_F(BookmarkManagerPagesTest, APageGoneInsideACallIsSafe) {
  Add(1);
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
