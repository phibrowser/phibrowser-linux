// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#include "client/bookmark_actions.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include "client/pinned_tabs.h"

#include "client/bookmark_store.h"
#include "client/bookmark_tabs.h"
#include "client/pinned_actions.h"
#include "client/tab_state.h"
#include "client/test/fake_bookmark_store.h"
#include "client/test/fake_pin_store.h"
#include "client/test/fake_tab_backend.h"
#include "gtest/gtest.h"

namespace phi_client {
namespace {

BookmarkActions::Where At(int64_t instance = 7, const char* space = "S") {
  BookmarkActions::Where w;
  w.instance = instance;
  w.profile_id = "P";
  w.space_id = space;
  return w;
}

TabItem Tab(int id,
            const char* url,
            const char* tag = "",
            bool active = false,
            const char* title = nullptr) {
  TabItem t;
  t.id = id;
  t.url = url;
  t.title = title ? title : std::string("title ") + url;
  t.tag = tag;
  t.active = active;
  return t;
}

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

struct Fixture {
  FakeTabBackend backend;
  FakePinStore pins;
  FakeBookmarkStore store;
  PinnedActions pinned{&backend, &pins};
  BookmarkActions actions{&backend, &store, &pinned};
};

TEST(BookmarkActionsTest,
     ClickOnAClosedBookmarkOpensBindsAndDoesNotKeepLoaded) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  f.actions.Click(At(), {Tab(1, "https://x/", "", true)}, "a");
  EXPECT_EQ(f.backend.calls,
            (std::vector<std::string>{"open 7 https://a/", "tag 7 9000 a"}));
  EXPECT_EQ(f.store.calls, (std::vector<std::string>{"seen a"}));
}

TEST(BookmarkActionsTest, ClickOnAnOpenBookmarkSwitchesToItsTab) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  f.actions.Click(At(), {Tab(1, "https://x/"), Tab(2, "https://a/z", "a")},
                  "a");
  EXPECT_EQ(f.backend.calls, (std::vector<std::string>{"activate 7 2"}));
}

TEST(BookmarkActionsTest, TheOpenStateIsPerBrowser) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  // Browser 7 has the bookmark open; Browser 8 (the same Space in another
  // Phi window) has a page marked for some other record, and one unmarked.
  const std::vector<TabItem> seven = {Tab(1, "https://x/"),
                                      Tab(2, "https://a/z", "a")};
  const std::vector<TabItem> eight = {Tab(1, "https://x/"),
                                      Tab(5, "https://q/", "other")};
  EXPECT_EQ(f.actions.View(At(7), seven, "S").section.rows[0].tab, 2);
  EXPECT_EQ(f.actions.View(At(8), eight, "S").section.rows[0].tab, 0);
  // A press switches in 7 and opens in 8, each by its own list.
  f.backend.calls.clear();  // The views asked the history for icons.
  f.actions.Click(At(7), seven, "a");
  EXPECT_EQ(f.backend.calls, (std::vector<std::string>{"activate 7 2"}));
  f.backend.calls.clear();
  f.actions.Click(At(8), eight, "a");
  EXPECT_EQ(f.backend.calls.front(), "open 8 https://a/");
}

TEST(BookmarkActionsTest, ClickOnAFolderFoldsAndUnfoldsItAndOpensNothing) {
  Fixture f;
  f.store.Tree("S") = {Folder("f", ""), Mark("a", "f", "https://a/")};
  f.actions.Click(At(), {}, "f");
  EXPECT_EQ(f.store.expanded, (std::set<std::string>{"f"}));
  f.actions.Click(At(), {}, "f");
  EXPECT_TRUE(f.store.expanded.empty());
  EXPECT_TRUE(f.backend.calls.empty());
}

TEST(BookmarkActionsTest, AClickOnARowOfAnotherSpaceDoesNothing) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  f.store.Tree("T") = {Mark("b", "", "https://b/")};
  f.actions.Click(At(), {}, "b");
  EXPECT_TRUE(f.backend.calls.empty());
  EXPECT_TRUE(f.store.calls.empty());
}

TEST(BookmarkActionsTest, AnOpenThatFailsLeavesNothingHiddenAndNothingBound) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  f.backend.actions_succeed = false;
  const std::vector<TabItem> tabs = {Tab(1, "https://x/")};
  f.actions.Click(At(), tabs, "a");
  // Only the attempt to open: no mark, no keep.
  EXPECT_EQ(f.backend.calls, (std::vector<std::string>{"open 7 https://a/"}));
  // And no tab is hidden as half bound afterwards.
  EXPECT_TRUE(f.pinned.Binding(7, {Tab(1, "https://x/"), Tab(9, "https://n/")})
                  .empty());
}

TEST(BookmarkActionsTest, TheHeaderToggleIsKeptPerSpace) {
  Fixture f;
  f.actions.ToggleRoot(At(7, "S"));
  EXPECT_EQ(f.store.collapsed, (std::set<std::string>{"S"}));
  f.actions.ToggleRoot(At(9, "T"));
  EXPECT_EQ(f.store.collapsed, (std::set<std::string>{"S", "T"}));
  f.actions.ToggleRoot(At(7, "S"));
  EXPECT_EQ(f.store.collapsed, (std::set<std::string>{"T"}));
}

TEST(BookmarkActionsTest, AddTabMakesABookmarkAndBindsNothing) {
  Fixture f;
  const std::string guid =
      f.actions.AddTab(At(), {Tab(1, "https://x/", "", true, "X page")}, 1, "");
  EXPECT_EQ(guid, "B1");
  EXPECT_EQ(f.store.calls,
            (std::vector<std::string>{"create S [] https://x/ | X page"}));
  EXPECT_EQ(f.backend.CountCalls("tag"), 0);
  EXPECT_EQ(f.backend.CountCalls("close"), 0);
}

TEST(BookmarkActionsTest, AddTabKeepsTheTabsFavicon) {
  Fixture f;
  f.backend.favicons[1] = SolidFavicon(16, 16, 3);
  f.actions.AddTab(At(), {Tab(1, "https://x/")}, 1, "");
  EXPECT_EQ(f.store.calls.back().substr(f.store.calls.back().size() - 6),
            " +icon");
}

TEST(BookmarkActionsTest, AddTabToAFolderPutsItAtTheEndOfThatFolder) {
  Fixture f;
  f.store.Tree("S") = {Folder("f", ""), Mark("a", "f", "https://a/")};
  f.actions.AddTab(At(), {Tab(1, "https://x/")}, 1, "f");
  EXPECT_EQ(f.store.calls.back().rfind("create S [f] https://x/", 0), 0u);
}

TEST(BookmarkActionsTest,
     AddTabIgnoresAnUnknownTabOrAnEmptyUrlOrAFolderThatIsNone) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  EXPECT_EQ(f.actions.AddTab(At(), {Tab(1, "https://x/")}, 2, ""), "");
  EXPECT_EQ(f.actions.AddTab(At(), {Tab(1, "")}, 1, ""), "");
  // A parent that is a bookmark (or unknown) is not a folder of this Space.
  EXPECT_EQ(f.actions.AddTab(At(), {Tab(1, "https://x/")}, 1, "a"), "");
  EXPECT_EQ(f.actions.AddTab(At(), {Tab(1, "https://x/")}, 1, "nope"), "");
  EXPECT_TRUE(f.store.calls.empty());
}

TEST(BookmarkActionsTest, TheSameUrlTwiceFromTheMenuIsTwoBookmarks) {
  Fixture f;
  f.actions.AddTab(At(), {Tab(1, "https://x/")}, 1, "");
  f.actions.AddTab(At(), {Tab(1, "https://x/")}, 1, "");
  EXPECT_EQ(f.store.Tree("S").size(), 2u);
}

TabSplit Split(std::vector<int32_t> tabs, bool horizontal = false) {
  TabSplit split;
  split.id = "sp";
  split.horizontal = horizontal;
  split.tabs = std::move(tabs);
  return split;
}

// Mac SplitBookmarkFields (BrowserState+Bookmark.swift:14-43): one row, the
// first pane's URL and title, the second pane and its title, side by side.
TEST(BookmarkActionsTest, AddSplitOfTwoPanesStoresOneBookmarkAndBindsNothing) {
  Fixture f;
  const std::vector<TabItem> tabs = {Tab(1, "https://a/", "", true, "A"),
                                     Tab(2, "https://b/", "", false, "B")};
  const std::string guid = f.actions.AddSplit(At(), tabs, Split({1, 2}), "");
  EXPECT_EQ(guid, "B1");
  EXPECT_EQ(f.store.calls,
            (std::vector<std::string>{
                "split S [] https://a/ | A + https://b/ | B vertical"}));
  EXPECT_EQ(f.backend.CountCalls("tag"), 0);
  EXPECT_EQ(f.backend.CountCalls("close"), 0);
  EXPECT_EQ(f.backend.CountCalls("move"), 0);
}

// The third and fourth panes go with the second (Mac splitExtraPanes); a
// title that is empty or repeats the first pane's is not stored.
TEST(BookmarkActionsTest, AddSplitOfThreeAndFourPanesKeepsSlotOrderAndTitles) {
  Fixture f;
  const std::vector<TabItem> tabs = {Tab(1, "https://a/", "", false, "Same"),
                                     Tab(2, "https://b/", "", false, "Same"),
                                     Tab(3, "https://c/", "", true, ""),
                                     Tab(4, "https://d/", "", false, "D")};
  f.actions.AddSplit(At(), tabs, Split({3, 1, 2}), "");
  f.actions.AddSplit(At(), tabs, Split({1, 4, 2, 3}), "");
  EXPECT_EQ(f.store.calls,
            (std::vector<std::string>{
                "split S [] https://c/ | https://c/ + https://a/ | Same + "
                "https://b/ | Same vertical",
                "split S [] https://a/ | Same + https://d/ | D + https://b/ | "
                " + https://c/ |  vertical"}));
}

TEST(BookmarkActionsTest, AddSplitOfAStackedSplitStoresHorizontal) {
  Fixture f;
  f.actions.AddSplit(At(), {Tab(1, "https://a/"), Tab(2, "https://b/")},
                     Split({1, 2}, /*horizontal=*/true), "");
  ASSERT_EQ(f.store.Tree("S").size(), 1u);
  EXPECT_EQ(f.store.Tree("S")[0].layout, "horizontal");
}

// Mac SplitBookmarkFields is nil unless every pane has a URL (:26-29).
TEST(BookmarkActionsTest, AddSplitWithAPaneWithoutAUrlStoresNothing) {
  Fixture f;
  EXPECT_EQ(f.actions.AddSplit(At(), {Tab(1, "https://a/"), Tab(2, " ")},
                               Split({1, 2}), ""),
            "");
  // A pane the list does not have, and a split of one pane.
  EXPECT_EQ(f.actions.AddSplit(At(), {Tab(1, "https://a/")}, Split({1, 2}), ""),
            "");
  EXPECT_EQ(f.actions.AddSplit(At(), {Tab(1, "https://a/")}, Split({1}), ""),
            "");
  EXPECT_TRUE(f.store.calls.empty());
}

TEST(BookmarkActionsTest, AddSplitKeepsTheFirstPanesFaviconOnly) {
  Fixture f;
  f.backend.favicons[2] = SolidFavicon(16, 16, 3);
  f.actions.AddSplit(At(), {Tab(1, "https://a/"), Tab(2, "https://b/")},
                     Split({1, 2}), "");
  f.backend.favicons[1] = SolidFavicon(16, 16, 4);
  f.actions.AddSplit(At(), {Tab(1, "https://a/"), Tab(2, "https://b/")},
                     Split({1, 2}), "");
  ASSERT_EQ(f.store.calls.size(), 2u);
  EXPECT_EQ(f.store.calls[0].find("+icon"), std::string::npos);
  EXPECT_NE(f.store.calls[1].find("+icon"), std::string::npos);
}

TEST(BookmarkActionsTest, AddSplitToAFolderPutsItAtTheEndOfThatFolderOnly) {
  Fixture f;
  f.store.Tree("S") = {Folder("f", ""), Mark("a", "f", "https://x/")};
  const std::vector<TabItem> tabs = {Tab(1, "https://a/"),
                                     Tab(2, "https://b/")};
  EXPECT_NE(f.actions.AddSplit(At(), tabs, Split({1, 2}), "f"), "");
  ASSERT_EQ(f.store.Tree("S").size(), 3u);
  EXPECT_EQ(f.store.Tree("S")[2].parent, "f");
  // A parent that is no folder of this Space.
  EXPECT_EQ(f.actions.AddSplit(At(), tabs, Split({1, 2}), "a"), "");
  EXPECT_EQ(f.actions.AddSplit(At(), tabs, Split({1, 2}), "nope"), "");
  EXPECT_EQ(f.store.Tree("S").size(), 3u);
}

TEST(BookmarkActionsTest, CtrlDBookmarksTheActivePageOnce) {
  Fixture f;
  const std::vector<TabItem> tabs = {Tab(1, "https://x/"),
                                     Tab(2, "https://y/", "", true)};
  EXPECT_TRUE(f.actions.AddActiveTab(At(), tabs));
  ASSERT_EQ(f.store.Tree("S").size(), 1u);
  EXPECT_EQ(f.store.Tree("S")[0].url, "https://y/");
  EXPECT_FALSE(f.actions.AddActiveTab(At(), tabs));
  EXPECT_EQ(f.store.Tree("S").size(), 1u);
}

// Ctrl+D on a shown Peek (Mac toggleBookmark, SpaceSessionController+
// Actions.swift:283-320): the page by its address and title, at the top
// level, once; no tab is bound and nothing is stored for no address.
TEST(BookmarkActionsTest, CtrlDOnAPageStoresItOnce) {
  Fixture f;
  EXPECT_TRUE(f.actions.AddPageOnce(At(), " https://p/ ", "P"));
  ASSERT_EQ(f.store.Tree("S").size(), 1u);
  EXPECT_EQ(f.store.Tree("S")[0].url, "https://p/");
  EXPECT_EQ(f.store.Tree("S")[0].title, "P");
  EXPECT_FALSE(f.actions.AddPageOnce(At(), "https://p/", "P again"));
  EXPECT_FALSE(f.actions.AddPageOnce(At(), " ", "none"));
  EXPECT_EQ(f.store.Tree("S").size(), 1u);
  EXPECT_EQ(f.backend.CountCalls("tag"), 0);
}

TEST(BookmarkActionsTest, CtrlDLooksInTheWholeTreeOfTheSpaceAndNoOther) {
  Fixture f;
  f.store.Tree("S") = {Folder("f", ""), Mark("a", "f", "https://y/")};
  f.store.Tree("T") = {Mark("b", "", "https://z/")};
  EXPECT_FALSE(f.actions.AddActiveTab(At(), {Tab(1, "https://y/", "", true)}));
  // Another Space's bookmark does not count.
  EXPECT_TRUE(f.actions.AddActiveTab(At(), {Tab(1, "https://z/", "", true)}));
}

TEST(BookmarkActionsTest, CtrlDComparesTheTextAfterTrimmingOnly) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://y/")};
  EXPECT_FALSE(
      f.actions.AddActiveTab(At(), {Tab(1, " https://y/ ", "", true)}));
  // Another path is another page (Mac compares the stored string).
  EXPECT_TRUE(f.actions.AddActiveTab(At(), {Tab(1, "https://y/p", "", true)}));
}

TEST(BookmarkActionsTest, CtrlDThatTheStoreRefusesIsNotABookmark) {
  Fixture f;
  f.store.succeed = false;
  EXPECT_FALSE(f.actions.AddActiveTab(At(), {Tab(1, "https://x/", "", true)}));
}

// The data core keeps a tab's URL in its stored form (DC
// crates/phi-core/src/url_input.rs parse; a data: page's "<" ">" as %3C
// %3E). Mac compares the tab's address through the same normalization
// (BookmarkModel.swift:949-952 findBookmark(byURL:), :957-962
// findSplitBookmark, LocalStore+Bookmark.swift:274-284): a second Ctrl+D
// adds nothing.
constexpr char kDataPage[] = "data:text/html,<h1>phi</h1>";
constexpr char kDataPageStored[] = "data:text/html,%3Ch1%3Ephi%3C/h1%3E";

TEST(BookmarkActionsTest, CtrlDFindsAPageTheStoreKeepsInItsStoredForm) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", kDataPageStored)};
  EXPECT_FALSE(f.actions.AddActiveTab(At(), {Tab(1, kDataPage, "", true)}));
  EXPECT_FALSE(f.actions.AddPageOnce(At(), kDataPage, "P"));
  EXPECT_TRUE(f.store.calls.empty());
}

TEST(BookmarkActionsTest, CtrlDInASplitFindsAFirstPaneInItsStoredForm) {
  Fixture f;
  BookmarkNode split = Mark("s", "", kDataPageStored);
  split.panes = {{"https://b/", ""}};
  f.store.Tree("S") = {split};
  EXPECT_FALSE(f.actions.AddActiveTab(
      At(), {Tab(1, kDataPage, "", true), Tab(2, "https://b/")},
      {Split({1, 2})}));
  EXPECT_TRUE(f.store.calls.empty());
}

// Guard: the old store keeps the raw text; its row still matches.
TEST(BookmarkActionsTest, CtrlDFindsAPageTheStoreKeepsRaw) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", kDataPage)};
  EXPECT_FALSE(f.actions.AddActiveTab(At(), {Tab(1, kDataPage, "", true)}));
  EXPECT_FALSE(f.actions.AddPageOnce(At(), kDataPage, "P"));
  EXPECT_TRUE(f.store.calls.empty());
}

TEST(BookmarkActionsTest, CtrlDNeedsAnActiveTabWithAUrl) {
  Fixture f;
  EXPECT_FALSE(f.actions.AddActiveTab(At(), {Tab(1, "https://x/")}));
  EXPECT_FALSE(f.actions.AddActiveTab(At(), {Tab(1, "", "", true)}));
  EXPECT_FALSE(f.actions.AddActiveTab(At(), {}));
  EXPECT_TRUE(f.store.calls.empty());
}

TEST(BookmarkActionsTest, CtrlDOnABoundTabStillBookmarksItsPage) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  // The page has left the saved URL: it is not bookmarked as it stands now.
  EXPECT_TRUE(
      f.actions.AddActiveTab(At(), {Tab(1, "https://moved/", "a", true)}));
  EXPECT_EQ(f.backend.CountCalls("tag"), 0);
}

// Mac toggleBookmark (SpaceSessionController+Actions.swift:290-306): Cmd+D
// on a pane stores the whole split, keyed by its first pane's URL.
TEST(BookmarkActionsTest, CtrlDInASplitStoresTheWholeSplitOnce) {
  Fixture f;
  const std::vector<TabItem> tabs = {Tab(1, "https://a/", "", false, "A"),
                                     Tab(2, "https://b/", "", true, "B")};
  EXPECT_TRUE(f.actions.AddActiveTab(At(), tabs, {Split({1, 2})}));
  EXPECT_FALSE(f.actions.AddActiveTab(At(), tabs, {Split({1, 2})}));
  EXPECT_EQ(f.store.calls,
            (std::vector<std::string>{
                "split S [] https://a/ | A + https://b/ | B vertical"}));
}

// findSplitBookmark(byPrimaryURL:) (BookmarkModel.swift:782-787) looks only
// at bookmarks with a second pane, in the whole tree of the Space.
TEST(BookmarkActionsTest, CtrlDInASplitLooksForASplitBookmarkOnly) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  const std::vector<TabItem> tabs = {Tab(1, "https://a/", "", true),
                                     Tab(2, "https://b/")};
  EXPECT_TRUE(f.actions.AddActiveTab(At(), tabs, {Split({1, 2})}));
  // A split bookmark in a folder with that first URL, other panes: none.
  BookmarkNode split = Mark("s", "f", "https://c/");
  split.panes = {{"https://z/", ""}};
  f.store.Tree("T") = {Folder("f", ""), split};
  EXPECT_FALSE(f.actions.AddActiveTab(
      At(7, "T"), {Tab(1, "https://c/", "", true), Tab(2, "https://d/")},
      {Split({1, 2})}));
}

// No fallback to a single page when the split cannot be stored (:301).
TEST(BookmarkActionsTest, CtrlDInASplitWithAPaneWithoutAUrlStoresNothing) {
  Fixture f;
  EXPECT_FALSE(f.actions.AddActiveTab(
      At(), {Tab(1, "https://a/", "", true), Tab(2, "")}, {Split({1, 2})}));
  EXPECT_TRUE(f.store.calls.empty());
  // Mac's split branch needs the first pane's URL (:297-299); without it
  // the focused page is bookmarked alone.
  EXPECT_TRUE(f.actions.AddActiveTab(
      At(), {Tab(1, ""), Tab(2, "https://b/", "", true, "B")},
      {Split({1, 2})}));
  EXPECT_EQ(f.store.calls,
            (std::vector<std::string>{"create S [] https://b/ | B"}));
}

TEST(BookmarkActionsTest, CtrlDOutsideASplitStoresThePageAsBefore) {
  Fixture f;
  EXPECT_TRUE(
      f.actions.AddActiveTab(At(),
                             {Tab(1, "https://a/"), Tab(2, "https://b/"),
                              Tab(3, "https://c/", "", true, "C")},
                             {Split({1, 2})}));
  EXPECT_EQ(f.store.calls,
            (std::vector<std::string>{"create S [] https://c/ | C"}));
}

TEST(BookmarkActionsTest, ANewFolderOpensItsParentSoItsRowShows) {
  Fixture f;
  f.store.Tree("S") = {Folder("f", "")};
  f.store.collapsed = {"S"};
  const std::string guid = f.actions.NewFolder(At(), "f", "Untitled");
  EXPECT_EQ(guid, "F1");
  EXPECT_TRUE(f.store.expanded.count("f"));
  EXPECT_FALSE(f.store.collapsed.count("S"));
}

TEST(BookmarkActionsTest, ANewFolderInAnotherSpacesFolderIsRefused) {
  Fixture f;
  f.store.Tree("T") = {Folder("g", "")};
  EXPECT_EQ(f.actions.NewFolder(At(), "g", "Untitled"), "");
  EXPECT_TRUE(f.store.calls.empty());
}

TEST(BookmarkActionsTest, AddToANewFolderMakesBothInOrder) {
  Fixture f;
  const std::string folder =
      f.actions.AddTabToNewFolder(At(), {Tab(1, "https://x/")}, 1, "Reading");
  EXPECT_EQ(folder, "F1");
  ASSERT_EQ(f.store.Tree("S").size(), 2u);
  EXPECT_EQ(f.store.Tree("S")[0].title, "Reading");
  EXPECT_EQ(f.store.Tree("S")[1].parent, "F1");
}

TEST(BookmarkActionsTest,
     AddToANewFolderLeavesNoEmptyFolderWhenTheBookmarkFails) {
  Fixture f;
  f.store.fail_bookmarks = true;
  EXPECT_EQ(f.actions.AddTabToNewFolder(At(), {Tab(1, "https://x/")}, 1, "N"),
            "");
  EXPECT_TRUE(f.store.Tree("S").empty());
}

TEST(BookmarkActionsTest, AddToANewFolderOfAnUnknownTabMakesNothing) {
  Fixture f;
  EXPECT_EQ(f.actions.AddTabToNewFolder(At(), {Tab(1, "https://x/")}, 5, "N"),
            "");
  EXPECT_TRUE(f.store.calls.empty());
}

// Mac createFolderAndBookmarkSplit (Tab+Sidebar.swift:643-662): a folder at
// the top level, then the split's bookmark in it.
TEST(BookmarkActionsTest, AddSplitToANewFolderMakesBothInOrder) {
  Fixture f;
  f.store.Tree("S") = {Folder("f", "")};
  const std::vector<TabItem> tabs = {Tab(1, "https://a/", "", false, "A"),
                                     Tab(2, "https://b/", "", false, "B")};
  const std::string folder =
      f.actions.AddSplitToNewFolder(At(), tabs, Split({1, 2}), "Reading");
  EXPECT_EQ(folder, "F1");
  EXPECT_EQ(f.store.calls,
            (std::vector<std::string>{
                "folder S [] Reading",
                "split S [F1] https://a/ | A + https://b/ | B vertical"}));
}

TEST(BookmarkActionsTest, AddSplitToANewFolderLeavesNoEmptyFolder) {
  Fixture f;
  f.store.fail_bookmarks = true;
  const std::vector<TabItem> tabs = {Tab(1, "https://a/"),
                                     Tab(2, "https://b/")};
  EXPECT_EQ(f.actions.AddSplitToNewFolder(At(), tabs, Split({1, 2}), "N"), "");
  EXPECT_TRUE(f.store.Tree("S").empty());
  // A split that cannot be stored makes no folder at all.
  f.store.fail_bookmarks = false;
  f.store.calls.clear();
  EXPECT_EQ(f.actions.AddSplitToNewFolder(At(), {Tab(1, "https://a/")},
                                          Split({1, 2}), "N"),
            "");
  EXPECT_TRUE(f.store.calls.empty());
}

TEST(BookmarkActionsTest, RenameTrimsAndSkipsEmptyAndSame) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  EXPECT_TRUE(f.actions.Rename(At(), "a", "  New name \n"));
  EXPECT_EQ(f.store.Tree("S")[0].title, "New name");
  EXPECT_FALSE(f.actions.Rename(At(), "a", "   "));
  EXPECT_FALSE(f.actions.Rename(At(), "a", "New name"));
  EXPECT_EQ(f.store.calls, (std::vector<std::string>{"rename a New name"}));
}

TEST(BookmarkActionsTest, RenameOfARowOfAnotherSpaceOrAFailingStoreIsFalse) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  f.store.Tree("T") = {Mark("b", "", "https://b/")};
  EXPECT_FALSE(f.actions.Rename(At(), "b", "x"));
  f.store.succeed = false;
  EXPECT_FALSE(f.actions.Rename(At(), "a", "x"));
  EXPECT_EQ(f.store.Tree("S")[0].title, "t-a");
}

TEST(BookmarkActionsTest, DeleteOfAnOpenBookmarkClosesItsPageOnly) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/"),
                       Mark("b", "", "https://b/")};
  f.actions.Delete(
      At(), {Tab(1, "https://a/", "a", true), Tab(2, "https://b/", "b")}, "a");
  EXPECT_EQ(f.store.calls, (std::vector<std::string>{"delete a"}));
  EXPECT_EQ(f.backend.calls,
            (std::vector<std::string>{"tag 7 1 ", "close 7 1"}));
}

TEST(BookmarkActionsTest,
     DeleteOfAFolderClosesEveryPageInsideAndForgetsItsStates) {
  Fixture f;
  f.store.Tree("S") = {
      Folder("f", ""), Folder("g", "f"), Mark("a", "g", "https://a/"),
      Mark("b", "f", "https://b/"), Mark("c", "", "https://c/")};
  f.store.expanded = {"f", "g", "other"};
  f.actions.Delete(At(),
                   {Tab(1, "https://a/", "a"), Tab(2, "https://b/", "b"),
                    Tab(3, "https://c/", "c")},
                   "f");
  EXPECT_EQ(f.backend.CountCalls("close 7 1"), 1);
  EXPECT_EQ(f.backend.CountCalls("close 7 2"), 1);
  EXPECT_EQ(f.backend.CountCalls("close 7 3"), 0);
  EXPECT_EQ(f.store.Tree("S").size(), 1u);
  EXPECT_EQ(f.store.expanded, (std::set<std::string>{"other"}));
}

TEST(BookmarkActionsTest, DeleteThatTheStoreRefusesClosesNothing) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  f.store.succeed = false;
  f.actions.Delete(At(), {Tab(1, "https://a/", "a")}, "a");
  EXPECT_TRUE(f.backend.calls.empty());
}

TEST(BookmarkActionsTest, DeleteOfAnUnknownRowOrOneOfAnotherSpaceDoesNothing) {
  Fixture f;
  f.store.Tree("T") = {Mark("b", "", "https://b/")};
  f.actions.Delete(At(), {Tab(1, "https://b/", "b")}, "b");
  f.actions.Delete(At(), {}, "nope");
  EXPECT_TRUE(f.store.calls.empty());
  EXPECT_TRUE(f.backend.calls.empty());
}

TEST(BookmarkActionsTest, OnlyAFolderWithSomethingInItAsksBeforeDeleting) {
  Fixture f;
  f.store.Tree("S") = {Folder("empty", ""), Folder("full", ""),
                       Mark("a", "full", "https://a/"),
                       Mark("b", "", "https://b/")};
  EXPECT_FALSE(f.actions.NeedsConfirmation(At(), "empty"));
  EXPECT_TRUE(f.actions.NeedsConfirmation(At(), "full"));
  EXPECT_FALSE(f.actions.NeedsConfirmation(At(), "b"));
  EXPECT_FALSE(f.actions.NeedsConfirmation(At(), "nope"));
}

TEST(BookmarkActionsTest, ReplaceSavedUrlWritesThePagesUrlOnlyWhenItDiffers) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  f.actions.ReplaceSavedUrl(At(), {Tab(1, "https://a/", "a")}, "a");
  EXPECT_TRUE(f.store.calls.empty());
  f.actions.ReplaceSavedUrl(At(), {Tab(1, "https://a/next", "a")}, "a");
  EXPECT_EQ(f.store.calls, (std::vector<std::string>{"url a https://a/next"}));
  // Not open in this Browser: nothing to take the URL from.
  f.store.calls.clear();
  f.actions.ReplaceSavedUrl(At(), {Tab(1, "https://q/")}, "a");
  EXPECT_TRUE(f.store.calls.empty());
}

// The tree a drag starts from: one(a b) two() c d.
std::vector<BookmarkNode> DragTree() {
  return {Folder("one", ""),
          Mark("a", "one", "https://a/"),
          Mark("b", "one", "https://b/"),
          Folder("two", ""),
          Mark("c", "", "https://c/"),
          Mark("d", "", "https://d/")};
}

// A row dropped in the section (Mac BookmarkSectionController.swift:172-219,
// BrowserState.swift:2947-2963): one write of the store.
TEST(BookmarkActionsTest, MoveAsksTheStoreOnce) {
  struct Case {
    const char* guid;
    const char* parent;
    const char* before;
    std::vector<std::string> order;
  };
  const Case cases[] = {
      {"d", "", "c", {"one", "a", "b", "two", "d", "c"}},
      {"one", "", "", {"two", "c", "d", "one", "a", "b"}},
      {"c", "one", "b", {"one", "a", "c", "b", "two", "d"}},
      {"a", "", "two", {"one", "b", "a", "two", "c", "d"}},
      {"b", "one", "a", {"one", "b", "a", "two", "c", "d"}},
      {"a", "one", "", {"one", "b", "a", "two", "c", "d"}},
      {"c", "two", "", {"one", "a", "b", "two", "c", "d"}},
  };
  for (const Case& move : cases) {
    SCOPED_TRACE(std::string(move.guid) + " into [" + move.parent +
                 "] before [" + move.before + "]");
    Fixture f;
    f.store.Tree("S") = DragTree();
    EXPECT_TRUE(f.actions.Move(At(), move.guid, move.parent, move.before));
    EXPECT_EQ(
        f.store.calls,
        (std::vector<std::string>{std::string("move ") + move.guid + " [" +
                                  move.parent + "] before " + move.before}));
    std::vector<std::string> order;
    for (const BookmarkNode& node : f.actions.Nodes(At())) {
      order.push_back(node.guid);
      if (node.guid == move.guid) {
        EXPECT_EQ(node.parent, move.parent);
      }
    }
    EXPECT_EQ(order, move.order);
  }
}

// Where the row is already (Mac BookmarkSectionController.swift:199-212), and
// what no drop may ask for (:131-158).
TEST(BookmarkActionsTest, MoveToTheSameOrToNoPlaceDoesNotAskTheStore) {
  Fixture f;
  f.store.Tree("S") = DragTree();
  f.store.Tree("S").insert(f.store.Tree("S").begin() + 3,
                           Folder("inner", "one"));
  f.store.Tree("T") = {Folder("t", "")};
  const std::vector<std::string> moves[] = {
      // Unchanged.
      {"c", "", "d"},
      {"d", "", ""},
      {"c", "", "c"},
      {"a", "one", "b"},
      // Refused.
      {"nope", "", ""},
      {"c", "nope", ""},
      {"c", "d", ""},
      {"c", "t", ""},
      {"one", "one", ""},
      {"one", "inner", ""},
      {"c", "", "a"},
      {"c", "one", "d"},
  };
  for (const std::vector<std::string>& move : moves) {
    EXPECT_FALSE(f.actions.Move(At(), move[0], move[1], move[2]))
        << move[0] << " into [" << move[1] << "] before [" << move[2] << "]";
  }
  EXPECT_TRUE(f.store.calls.empty());
}

TEST(BookmarkActionsTest, AMoveTheStoreRefusesIsToldInOneLine) {
  Fixture f;
  std::vector<std::string> problems;
  f.actions.SetProblemSink(
      [&](const std::string& text) { problems.push_back(text); });
  f.store.Tree("S") = DragTree();
  f.store.fail_move = true;
  EXPECT_FALSE(f.actions.Move(At(), "d", "", "c"));
  EXPECT_EQ(f.store.calls, (std::vector<std::string>{"move d [] before c"}));
  ASSERT_EQ(problems.size(), 1u);
  EXPECT_EQ(problems[0].find("t-d"), std::string::npos);
  EXPECT_EQ(problems[0].find("https://d/"), std::string::npos);
}

// The tree of the drags into the pinned grid: a, the folder f with b, e
// without an address, the split bookmark s, c and d.
std::vector<BookmarkNode> PinTree() {
  BookmarkNode split = Mark("s", "", "https://s1/");
  split.panes = {{"https://s2/", "two"}};
  return {Mark("a", "", "https://a/"),
          Folder("f", ""),
          Mark("b", "f", "https://b/"),
          Mark("e", "", ""),
          split,
          Mark("c", "", "https://c/"),
          Mark("d", "", "https://d/")};
}

// P1, the pinned split P2 with P3, P4.
std::vector<PinRecord> PinGrid() {
  std::vector<PinRecord> records;
  for (const char* guid : {"P1", "P2", "P3", "P4"}) {
    PinRecord r;
    r.guid = guid;
    r.url = std::string("https://") + guid + "/";
    records.push_back(r);
  }
  for (const size_t pane : {1, 2}) {
    records[pane].unit = {"P2", "P3"};
    records[pane].layout = "vertical";
  }
  return records;
}

// 11 shows a's page, moved on from the saved address; 14 is a pane of a split
// and 15 is in a tab group.
std::vector<TabItem> PinTabs() {
  std::vector<TabItem> tabs = {
      Tab(11, "https://a/x", "a", true, "Page A"), Tab(12, "https://n/"),
      Tab(14, "https://c/", "c"), Tab(15, "https://d/", "d")};
  tabs[2].split_id = "split";
  tabs[3].group_id = "group";
  return tabs;
}

std::string GuidsOf(const std::vector<PinRecord>& records) {
  std::string guids;
  for (const PinRecord& r : records) {
    guids += (guids.empty() ? "" : " ") + r.guid;
  }
  return guids;
}

using Lines = std::vector<std::string>;

struct PinFixture : Fixture {
  PinFixture() {
    store.Tree("S") = PinTree();
    pins.records = PinGrid();
    pinned.SetProblemSink(
        [this](const std::string& text) { problems.push_back(text); });
    actions.SetProblemSink(
        [this](const std::string& text) { problems.push_back(text); });
  }
  bool Move(const char* guid, const char* before) {
    return actions.MoveToPinned(At(), PinTabs(), guid, before);
  }
  bool Has(const std::string& guid) {
    for (const BookmarkNode& node : store.Tree("S")) {
      if (node.guid == guid) {
        return true;
      }
    }
    return false;
  }
  std::vector<std::string> problems;
};

// A bookmark dropped in the pinned grid (Mac moveBookmarkOut(_:
// toPinnedTabs:), BrowserState.swift:9503-9568): a record of the saved address
// and title, its tab the record's, then the bookmark goes.
TEST(BookmarkActionsTest, ABookmarkMovedToTheGridKeepsItsTabAndIsDeleted) {
  PinFixture f;
  Lines at_delete;
  f.store.on_delete = [&] { at_delete = f.backend.calls; };
  EXPECT_TRUE(f.Move("a", "P4"));
  EXPECT_EQ(f.pins.calls, (Lines{"create P S https://a/ at 3"}));
  EXPECT_EQ(f.backend.calls, (Lines{"tag 7 11 G1", "keep 7 11"}));
  EXPECT_EQ(at_delete, (Lines{"tag 7 11 G1"}));
  EXPECT_EQ(f.store.calls, (Lines{"delete a"}));
  ASSERT_EQ(GuidsOf(f.pins.records), "P1 P2 P3 G1 P4");
  EXPECT_EQ(f.pins.records[3].url, "https://a/");
  EXPECT_EQ(f.pins.records[3].title, "t-a");
  EXPECT_FALSE(f.Has("a"));
  EXPECT_TRUE(f.problems.empty());
}

// Before a pinned split is before its first record, as a tab's drop.
TEST(BookmarkActionsTest, ABookmarkMovedToTheGridGoesBeforeTheUnitNamed) {
  const struct {
    const char* before;
    const char* line;
    const char* order;
  } places[] = {
      {"", "create P S https://a/", "P1 P2 P3 P4 G1"},
      {"P1", "create P S https://a/ at 0", "G1 P1 P2 P3 P4"},
      {"P2", "create P S https://a/ at 1", "P1 G1 P2 P3 P4"},
      {"P3", "create P S https://a/ at 1", "P1 G1 P2 P3 P4"},
  };
  for (const auto& place : places) {
    PinFixture f;
    EXPECT_TRUE(f.Move("a", place.before));
    EXPECT_EQ(f.pins.calls, (Lines{place.line}));
    EXPECT_EQ(GuidsOf(f.pins.records), place.order);
    EXPECT_EQ(f.backend.calls, (Lines{"tag 7 11 G1", "keep 7 11"}));
  }
  PinFixture f;
  f.pins.records.clear();
  EXPECT_TRUE(f.Move("a", ""));
  EXPECT_EQ(GuidsOf(f.pins.records), "G1");
}

TEST(BookmarkActionsTest, AClosedBookmarkMovedToTheGridOpensNothing) {
  PinFixture f;
  EXPECT_TRUE(f.Move("b", ""));
  EXPECT_EQ(f.pins.calls, (Lines{"create P S https://b/"}));
  EXPECT_TRUE(f.backend.calls.empty());
  EXPECT_EQ(f.store.calls, (Lines{"delete b"}));
}

TEST(BookmarkActionsTest, WhatCannotBePinnedIsNotMovedToTheGrid) {
  const auto refused = [](PinFixture& f, const char* guid, const char* before) {
    EXPECT_FALSE(f.Move(guid, before)) << guid << " before " << before;
    EXPECT_TRUE(f.pins.calls.empty()) << guid;
    EXPECT_TRUE(f.backend.calls.empty()) << guid;
    EXPECT_TRUE(f.store.calls.empty()) << guid;
  };
  PinFixture f;
  // Unknown, a folder, no address, a pane's, a group's.
  for (const char* guid : {"zz", "f", "e", "c", "d"}) {
    refused(f, guid, "");
  }
  refused(f, "a", "nope");
  f.pins.usable = false;
  refused(f, "a", "");
  f.pins.usable = true;
  f.store.usable = false;
  refused(f, "a", "");
  BookmarkActions none(&f.backend, nullptr, &f.pinned);
  EXPECT_FALSE(none.MoveToPinned(At(), PinTabs(), "a", ""));
  EXPECT_TRUE(f.pins.calls.empty());
}

// Each refused step takes the ones before it back and is told in one line.
TEST(BookmarkActionsTest, ARefusedStepOfAMoveToTheGridChangesNothing) {
  const auto unchanged = [](PinFixture& f, const char* guid) {
    EXPECT_FALSE(f.Move(guid, "P4"));
    EXPECT_EQ(GuidsOf(f.pins.records), "P1 P2 P3 P4");
    EXPECT_TRUE(f.Has(guid));
    ASSERT_EQ(f.problems.size(), 1u);
    EXPECT_EQ(f.problems[0].find("t-"), std::string::npos) << f.problems[0];
    EXPECT_EQ(f.problems[0].find("http"), std::string::npos) << f.problems[0];
  };
  const std::string create = "create P S https://a/ at 3";
  {
    PinFixture f;
    f.pins.succeed = false;
    unchanged(f, "a");
    EXPECT_EQ(f.pins.calls, (Lines{create}));
    EXPECT_TRUE(f.backend.calls.empty());
    EXPECT_TRUE(f.store.calls.empty());
  }
  {
    PinFixture f;
    f.backend.actions_succeed = false;
    unchanged(f, "a");
    EXPECT_EQ(f.pins.calls, (Lines{create, "remove G1"}));
    EXPECT_EQ(f.backend.calls, (Lines{"tag 7 11 G1"}));
    EXPECT_TRUE(f.store.calls.empty());
  }
  {
    PinFixture f;
    f.store.fail_delete = true;
    unchanged(f, "a");
    EXPECT_EQ(f.pins.calls, (Lines{create, "remove G1"}));
    EXPECT_EQ(f.backend.calls, (Lines{"tag 7 11 G1", "tag 7 11 a"}));
    EXPECT_EQ(f.store.calls, (Lines{"delete a"}));
  }
  {
    PinFixture f;
    f.store.fail_delete = true;
    unchanged(f, "b");
    EXPECT_EQ(f.pins.calls, (Lines{"create P S https://b/ at 3", "remove G1"}));
    EXPECT_TRUE(f.backend.calls.empty());
  }
}

// The first tab of the mark is the bookmark's; another one closes with the
// bookmark, as when it is deleted.
TEST(BookmarkActionsTest, ASecondTabOfAMovedBookmarkClosesAndTheFirstStays) {
  PinFixture f;
  std::vector<TabItem> tabs = PinTabs();
  tabs.push_back(Tab(13, "https://a/", "a"));
  EXPECT_TRUE(f.actions.MoveToPinned(At(), tabs, "a", ""));
  EXPECT_EQ(f.backend.calls,
            (Lines{"tag 7 11 G1", "tag 7 13 ", "close 7 13", "keep 7 11"}));
}

TEST(BookmarkActionsTest, AMovedBookmarksTabIsNotKeptLoadedWithTheSettingOff) {
  PinFixture f;
  f.pinned.SetKeepPinnedTabsLoaded(false);
  EXPECT_TRUE(f.Move("a", ""));
  EXPECT_EQ(f.backend.calls, (Lines{"tag 7 11 G1"}));
}

// Until the framework reports the new mark the Browser's tabs still carry the
// deleted bookmark's: the tab is the cell's all the same, and no orphan.
TEST(BookmarkActionsTest, AMovedBookmarksTabIsTheCellsBeforeItsMarkIsReported) {
  PinFixture f;
  EXPECT_TRUE(f.Move("a", "P1"));
  std::vector<TabItem> tabs = PinTabs();
  PinnedView view = f.pinned.View(At(), tabs);
  EXPECT_EQ(view.cells[0].record.guid, "G1");
  EXPECT_EQ(view.cells[0].tab, 11);
  EXPECT_EQ(std::ranges::count(view.orphans, 11), 0);
  // A list read afresh has the new mark; the window's own may still be old.
  tabs[0].tag = "G1";
  EXPECT_EQ(f.pinned.View(At(), tabs).cells[0].tab, 11);
  tabs[0].tag = "a";
  EXPECT_EQ(f.pinned.View(At(), tabs).cells[0].tab, 11);
  // Unpinned: a normal tab.
  tabs[0].tag = "";
  EXPECT_EQ(f.pinned.View(At(), tabs).cells[0].tab, 0);
}

// The new record has no icon yet: the one the page shows, seen before while
// the page was the bookmark's, counts as arriving again and is kept with it.
TEST(BookmarkActionsTest, AMovedBookmarksRecordTakesTheIconItsPageShows) {
  PinFixture f;
  f.backend.favicons[11] = SolidFavicon(16, 16, 5);
  TabItem tab = Tab(11, "https://a/", "a", true);
  tab.favicon = 3;
  const auto save = [&] {
    const PinnedView view = f.pinned.View(At(), {tab});
    f.pinned.SaveFavicons(
        At(), view,
        BookmarkActions::LiveIcons(f.actions.View(At(), view.normal, "S")));
  };
  save();
  EXPECT_EQ(f.pins.favicons.count("a"), 1u);
  EXPECT_TRUE(f.actions.MoveToPinned(At(), {tab}, "a", ""));
  tab.tag = "G1";
  save();
  EXPECT_EQ(f.pins.favicons.count("G1"), 1u);
}

// The editor's folder choice is the Space's folders,
// depth first, each level in its stored order, depth 1 at the top level
// (Mac EditPinnedTabView.swift:985-999, :1042-1047).
TEST(BookmarkActionsTest, TheFolderListIsTheSpacesFoldersDepthFirst) {
  Fixture f;
  f.store.Tree("S") = {
      Folder("r", ""),  Mark("a", "r", "https://a/"), Folder("d", "r"),
      Folder("e", "d"), Mark("b", "", "https://b/"),  Folder("w", "")};
  f.store.Tree("T") = {Folder("x", "")};
  const std::vector<BookmarkActions::FolderEntry> list =
      f.actions.FolderList(At());
  ASSERT_EQ(list.size(), 4u);
  EXPECT_EQ(list[0], (BookmarkActions::FolderEntry{"r", "f-r", 1}));
  EXPECT_EQ(list[1], (BookmarkActions::FolderEntry{"d", "f-d", 2}));
  EXPECT_EQ(list[2], (BookmarkActions::FolderEntry{"e", "f-e", 3}));
  EXPECT_EQ(list[3], (BookmarkActions::FolderEntry{"w", "f-w", 1}));
  EXPECT_TRUE(f.actions.FolderList(At(7, "U")).empty());
}

// Mac BookmarkManagerViewController.swift:1540-1552, BookmarkModel.swift:
// 597-613.
TEST(BookmarkActionsTest, SetUrlWritesTheAddressAloneAndLoadsTheBoundTab) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  const std::vector<TabItem> tabs = {Tab(5, "https://a/away", "a"),
                                     Tab(6, "https://n/")};
  EXPECT_TRUE(f.actions.SetUrl(At(), tabs, "a", " n.example/x "));
  EXPECT_EQ(f.store.calls,
            (std::vector<std::string>{"url a https://n.example/x"}));
  EXPECT_EQ(f.backend.calls,
            (std::vector<std::string>{"inplace 7 5 https://n.example/x"}));
  // Not open: only the store.
  EXPECT_TRUE(f.actions.SetUrl(At(), {}, "a", "phi://version/"));
  ASSERT_EQ(f.store.calls.size(), 2u);
  EXPECT_EQ(f.store.calls[1], "url a chrome://version/");
  EXPECT_EQ(f.backend.calls.size(), 1u);
  // As the row shows it.
  EXPECT_FALSE(f.actions.SetUrl(At(), tabs, "a", "phi://version/"));
  EXPECT_EQ(f.store.calls.size(), 2u);
}
TEST(BookmarkActionsTest, SetUrlRefusesWhatIsNoAddressOrNoPage) {
  Fixture f;
  BookmarkNode split = Mark("s", "", "https://s/");
  split.panes = {{"https://t/", "T"}};
  f.store.Tree("S") = {Folder("f", ""), Mark("a", "", "https://a/"), split};
  f.store.Tree("T") = {Mark("b", "", "https://b/")};
  const std::vector<TabItem> tabs = {Tab(5, "https://a/", "a")};
  for (const char* typed : {"", "  ", "not a url", "https://a/", "a/"}) {
    EXPECT_FALSE(f.actions.SetUrl(At(), tabs, "a", typed)) << typed;
  }
  for (const char* guid : {"f", "s", "b", "gone"}) {
    EXPECT_FALSE(f.actions.SetUrl(At(), tabs, guid, "https://n/")) << guid;
  }
  EXPECT_TRUE(f.store.calls.empty());
  f.store.succeed = false;
  EXPECT_FALSE(f.actions.SetUrl(At(), tabs, "a", "https://n/"));
  EXPECT_TRUE(f.backend.calls.empty());
}
// The editor's Save (Mac BookmarkModel+Sidebar.swift:500-528,
// BookmarkModel.swift:543-613): name and address in one write, then a move
// to the end of the chosen folder only when it changed.
TEST(BookmarkActionsTest, EditWritesNameAndAddressAndMovesOnlyToAnotherFolder) {
  Fixture f;
  f.store.Tree("S") = {Folder("f", ""), Folder("g", ""),
                       Mark("a", "f", "https://a/")};
  EXPECT_TRUE(
      f.actions.Edit(At(), {}, "a", "Mail", "127.0.0.1:8000/m", "f", "f"));
  EXPECT_EQ(
      f.store.calls,
      (std::vector<std::string>{"update a Mail | https://127.0.0.1:8000/m"}));
  f.store.calls.clear();
  EXPECT_TRUE(f.actions.Edit(At(), {}, "a", "Mail", "https://m/", "g", "f"));
  EXPECT_EQ(f.store.calls,
            (std::vector<std::string>{"update a Mail | https://m/",
                                      "move a [g] before "}));
  f.store.calls.clear();
  // The root entry takes it out of every folder.
  EXPECT_TRUE(f.actions.Edit(At(), {}, "a", "Mail", "https://m/", "", "g"));
  EXPECT_EQ(f.store.calls,
            (std::vector<std::string>{"update a Mail | https://m/",
                                      "move a [] before "}));
  EXPECT_TRUE(f.backend.calls.empty());
}

TEST(BookmarkActionsTest, EditStoresAPhiPageInTheFrameworksForm) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  EXPECT_TRUE(f.actions.Edit(At(), {}, "a", "V", "phi://version/", "", ""));
  EXPECT_EQ(f.store.calls,
            (std::vector<std::string>{"update a V | chrome://version/"}));
}

// Unlike a pinned tab, the bound tab loads only a changed address
// (BookmarkModel.swift:597-613).
TEST(BookmarkActionsTest, EditLoadsTheBoundTabOnlyWhenTheAddressChanged) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  const std::vector<TabItem> tabs = {Tab(5, "https://a/away", "a"),
                                     Tab(6, "https://n/")};
  EXPECT_TRUE(
      f.actions.Edit(At(), tabs, "a", "Only the name", "https://a/", "", ""));
  EXPECT_TRUE(f.backend.calls.empty());
  EXPECT_TRUE(f.actions.Edit(At(), tabs, "a", "N", "https://n/", "", ""));
  EXPECT_EQ(f.backend.calls,
            (std::vector<std::string>{"inplace 7 5 https://n/"}));
}

// Mac: the update's failure is only logged and the move is its own write
// (LocalStore+Bookmark.swift:1310-1324, :814-830).
TEST(BookmarkActionsTest, EditWithAnAddressThatIsNoUrlStillMovesTheBookmark) {
  Fixture f;
  std::vector<std::string> problems;
  f.actions.SetProblemSink(
      [&](const std::string& text) { problems.push_back(text); });
  f.store.Tree("S") = {Folder("f", ""), Folder("g", ""),
                       Mark("a", "f", "https://a/")};
  EXPECT_FALSE(f.actions.Edit(At(), {Tab(5, "https://a/", "a")}, "a", "Mail",
                              "not a url", "g", "f"));
  EXPECT_EQ(f.store.calls, (std::vector<std::string>{"move a [g] before "}));
  const BookmarkNode& node = f.store.Tree("S").back();
  EXPECT_EQ(node.guid, "a");
  EXPECT_EQ(node.title, "t-a");
  EXPECT_EQ(node.url, "https://a/");
  EXPECT_EQ(node.parent, "g");
  EXPECT_TRUE(f.backend.calls.empty());
  ASSERT_EQ(problems.size(), 1u);
  EXPECT_EQ(problems[0].find("not a url"), std::string::npos);
}

TEST(BookmarkActionsTest, EditThatTheStoreRefusesStillMovesAndLoadsNothing) {
  Fixture f;
  std::vector<std::string> problems;
  f.actions.SetProblemSink(
      [&](const std::string& text) { problems.push_back(text); });
  f.store.Tree("S") = {Folder("f", ""), Mark("a", "", "https://a/")};
  f.store.fail_update = true;
  EXPECT_FALSE(f.actions.Edit(At(), {Tab(5, "https://a/", "a")}, "a", "Mail",
                              "https://m/", "f", ""));
  EXPECT_EQ(f.store.calls,
            (std::vector<std::string>{"update a Mail | https://m/",
                                      "move a [f] before "}));
  EXPECT_TRUE(f.backend.calls.empty());
  EXPECT_EQ(problems.size(), 1u);
}

// The first write stays when the move is refused: the bookmark keeps its new
// name and address in its old folder, and the bound tab still loads.
TEST(BookmarkActionsTest, AMoveTheStoreRefusesKeepsTheNewNameAndAddress) {
  Fixture f;
  std::vector<std::string> problems;
  f.actions.SetProblemSink(
      [&](const std::string& text) { problems.push_back(text); });
  f.store.Tree("S") = {Folder("f", ""), Mark("a", "", "https://a/")};
  f.store.fail_move = true;
  EXPECT_FALSE(f.actions.Edit(At(), {Tab(5, "https://a/", "a")}, "a", "Mail",
                              "https://m/", "f", ""));
  const BookmarkNode& node = f.store.Tree("S").back();
  EXPECT_EQ(node.title, "Mail");
  EXPECT_EQ(node.url, "https://m/");
  EXPECT_EQ(node.parent, "");
  EXPECT_EQ(f.backend.calls,
            (std::vector<std::string>{"inplace 7 5 https://m/"}));
  ASSERT_EQ(problems.size(), 1u);
  EXPECT_EQ(problems[0].find("https://m/"), std::string::npos);
}

// Mac compares the choice with the folder the bookmark was in when the
// editor opened (BookmarkModel+Sidebar.swift:476, :516-517): moved
// elsewhere meanwhile, an unchanged choice moves nothing, a changed one
// moves it even when it is already there.
TEST(BookmarkActionsTest, EditComparesTheChoiceWithTheFolderAtOpen) {
  Fixture f;
  f.store.Tree("S") = {Folder("f", ""), Folder("g", ""),
                       Mark("a", "g", "https://a/")};
  EXPECT_TRUE(f.actions.Edit(At(), {}, "a", "A", "https://a/", "f", "f"));
  EXPECT_EQ(f.store.calls,
            (std::vector<std::string>{"update a A | https://a/"}));
  f.store.calls.clear();
  EXPECT_TRUE(f.actions.Edit(At(), {}, "a", "A", "https://a/", "g", "f"));
  EXPECT_EQ(f.store.calls, (std::vector<std::string>{"update a A | https://a/",
                                                     "move a [g] before "}));
}

// Gone while the editor was open (another Phi window deleted it), or a
// folder: nothing is written.
TEST(BookmarkActionsTest, EditOfABookmarkThatIsGoneOrAFolderWritesNothing) {
  Fixture f;
  f.store.Tree("S") = {Folder("f", "")};
  f.store.Tree("T") = {Mark("a", "", "https://a/")};
  EXPECT_FALSE(f.actions.Edit(At(), {}, "a", "Mail", "https://m/", "f", ""));
  EXPECT_FALSE(f.actions.Edit(At(), {}, "f", "Mail", "https://m/", "", ""));
  EXPECT_TRUE(f.store.calls.empty());
}

// The editor's "New Folder..." page: Save makes the folder
// at the top level of THIS Space, not inside the folder that was selected
// (Mac BookmarkModel+Sidebar.swift:490-496), then saves the whole edit with
// that folder as the choice (EditPinnedTabView.swift:932-941).
TEST(BookmarkActionsTest, EditIntoANewFolderMakesItAtTheTopAndMovesIntoIt) {
  Fixture f;
  f.store.Tree("S") = {Folder("g", ""), Mark("a", "g", "https://a/")};
  const std::vector<TabItem> tabs = {Tab(5, "https://a/", "a")};
  EXPECT_TRUE(f.actions.EditIntoNewFolder(At(), tabs, "a", "Mail", "https://m/",
                                          "Later", "g"));
  const std::vector<std::string> writes = f.store.calls;
  ASSERT_GE(writes.size(), 3u);
  EXPECT_EQ(writes[0], "folder S [] Later");
  EXPECT_EQ(writes[1], "update a Mail | https://m/");
  EXPECT_EQ(writes[2], "move a [F1] before ");
  const BookmarkNode* node = nullptr;
  for (const BookmarkNode& n : f.store.Tree("S")) {
    if (n.guid == "a") {
      node = &n;
    }
  }
  ASSERT_NE(node, nullptr);
  EXPECT_EQ(node->parent, "F1");
  EXPECT_EQ(node->title, "Mail");
  // The bound tab loads the new address as an edit of it would.
  EXPECT_EQ(f.backend.calls,
            (std::vector<std::string>{"inplace 7 5 https://m/"}));
  // The name is trimmed.
  Fixture g;
  g.store.Tree("S") = {Mark("a", "", "https://a/")};
  EXPECT_TRUE(g.actions.EditIntoNewFolder(At(), {}, "a", "A", "https://a/",
                                          "  Later \n", ""));
  ASSERT_FALSE(g.store.calls.empty());
  EXPECT_EQ(g.store.calls.front(), "folder S [] Later");
}

// As the editor and Mac's two independent writes: an address that is no
// URL writes no name and no address, the folder is made and the bookmark
// moves into it.
TEST(BookmarkActionsTest, EditIntoANewFolderWithAnAddressThatIsNoUrl) {
  Fixture f;
  std::vector<std::string> problems;
  f.actions.SetProblemSink(
      [&](const std::string& text) { problems.push_back(text); });
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  EXPECT_FALSE(f.actions.EditIntoNewFolder(At(), {Tab(5, "https://a/", "a")},
                                           "a", "Mail", "not a url", "Later",
                                           ""));
  ASSERT_FALSE(f.store.calls.empty());
  EXPECT_EQ(f.store.calls.front(), "folder S [] Later");
  EXPECT_EQ(f.store.calls.back(), "move a [F1] before ");
  for (const std::string& call : f.store.calls) {
    EXPECT_EQ(call.find("update"), std::string::npos) << call;
  }
  const BookmarkNode& node = f.store.Tree("S").back();
  EXPECT_EQ(node.title, "t-a");
  EXPECT_EQ(node.url, "https://a/");
  EXPECT_EQ(node.parent, "F1");
  EXPECT_TRUE(f.backend.calls.empty());
  ASSERT_EQ(problems.size(), 1u);
  EXPECT_EQ(problems[0].find("Later"), std::string::npos);
  EXPECT_EQ(problems[0].find("not a url"), std::string::npos);
}

// A folder the store refuses: nothing of the edit is written, one line that
// names neither the folder nor the address.
TEST(BookmarkActionsTest, EditIntoANewFolderThatTheStoreRefusesWritesNothing) {
  Fixture f;
  std::vector<std::string> problems;
  f.actions.SetProblemSink(
      [&](const std::string& text) { problems.push_back(text); });
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  f.store.succeed = false;
  EXPECT_FALSE(f.actions.EditIntoNewFolder(At(), {Tab(5, "https://a/", "a")},
                                           "a", "Mail", "https://m/", "Later",
                                           ""));
  EXPECT_EQ(f.store.calls, (std::vector<std::string>{"folder S [] Later"}));
  EXPECT_TRUE(f.backend.calls.empty());
  ASSERT_EQ(problems.size(), 1u);
  EXPECT_EQ(problems[0].find("Later"), std::string::npos);
  EXPECT_EQ(problems[0].find("https://m/"), std::string::npos);
}

// Gone while the editor was open, a folder row, or a name that is blank:
// nothing is written, and no empty folder is left behind.
TEST(BookmarkActionsTest, EditIntoANewFolderOfNothingWritesNothing) {
  Fixture f;
  f.store.Tree("S") = {Folder("f", "")};
  f.store.Tree("T") = {Mark("a", "", "https://a/")};
  EXPECT_FALSE(
      f.actions.EditIntoNewFolder(At(), {}, "a", "M", "https://m/", "L", ""));
  EXPECT_FALSE(
      f.actions.EditIntoNewFolder(At(), {}, "f", "M", "https://m/", "L", ""));
  f.store.Tree("S").push_back(Mark("b", "", "https://b/"));
  EXPECT_FALSE(
      f.actions.EditIntoNewFolder(At(), {}, "b", "M", "https://m/", " \t", ""));
  EXPECT_TRUE(f.store.calls.empty());
}

TEST(BookmarkActionsTest, OpenInNewTabOpensTheSavedUrlUnbound) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  f.actions.OpenInNewTab(At(), "a");
  EXPECT_EQ(f.backend.calls, (std::vector<std::string>{"open 7 https://a/"}));
}

TEST(BookmarkActionsTest, TheBookmarksOfASpaceAreTheMarksItClaims) {
  Fixture f;
  f.store.Tree("S") = {Folder("f", ""), Mark("a", "f", "https://a/")};
  f.store.Tree("T") = {Mark("b", "", "https://b/")};
  EXPECT_EQ(f.actions.Bookmarks(At()), (std::set<std::string>{"a"}));
}

TEST(BookmarkActionsTest, AClosedRowShowsTheIconTheStoreKeeps) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  f.pins.favicons["a"] = SolidFavicon(16, 16, 9);
  const BookmarkView view = f.actions.View(At(), {}, "Space S");
  ASSERT_EQ(view.section.rows.size(), 1u);
  EXPECT_NE(view.section.rows[0].stored, 0u);
  EXPECT_NE(f.pinned.IconOf("a"), nullptr);
}

// Mac BookmarkCellView.swift:830-865: a split bookmark's row keeps the first
// pane's icon; each other pane's is the profile's favicon of its URL. Here
// the history's by URL, kept under "<guid>~<slot>" (no record has that guid).
TEST(BookmarkActionsTest, ASplitRowGetsEachPanesIconByItsUrl) {
  Fixture f;
  BookmarkNode split = Mark("s", "", "https://a/");
  split.panes = {{"https://b/", ""}, {"https://c/", "C"}, {"https://d/", ""}};
  f.store.Tree("S") = {split, Mark("m", "", "https://m/")};
  f.backend.url_favicons["https://b/"] = SolidFavicon(16, 16, 5);
  f.backend.url_favicons["https://d/"] = SolidFavicon(16, 16, 6);
  const BookmarkView view = f.actions.View(At(), {}, "Space S");
  ASSERT_EQ(view.section.rows.size(), 2u);
  const BookmarkRow& row = view.section.rows[0];
  ASSERT_EQ(row.pane_stored.size(), 3u);
  EXPECT_NE(row.pane_stored[0], 0u);
  EXPECT_EQ(row.pane_stored[1], 0u);
  EXPECT_NE(row.pane_stored[2], 0u);
  EXPECT_NE(f.pinned.IconOf("s~1"), nullptr);
  EXPECT_EQ(f.pinned.IconOf("s~2"), nullptr);
  EXPECT_NE(f.pinned.IconOf("s~3"), nullptr);
  EXPECT_TRUE(view.section.rows[1].pane_stored.empty());
}

// Mac BookmarkCellView.swift:781: a closed bookmark's stored icon is
// compared with the favicon database's and replaced. A split's other panes
// have no record to write to and are not asked for.
TEST(BookmarkActionsTest, AClosedRowsStoredIconIsRefreshed) {
  Fixture f;
  BookmarkNode split = Mark("s", "", "https://a/");
  split.panes = {{"https://b/", ""}};
  f.store.Tree("S") = {split};
  f.pins.favicons["s"] = SolidFavicon(16, 16, 9);
  f.actions.View(At(), {}, "Space S");
  EXPECT_EQ(f.backend.CountCalls("dbfav"), 1);
  EXPECT_EQ(f.backend.CountCalls("dbfav 7 https://a/"), 1);
  EXPECT_TRUE(f.pinned.OnStoredFavicon(1, SolidFavicon(32, 32, 50)));
  EXPECT_EQ(f.pins.favicons["s"].bgra, SolidFavicon(32, 32, 50).bgra);
}

TEST(BookmarkActionsTest, AnOpenRowsStoredIconIsNotAskedFor) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  f.pins.favicons["a"] = SolidFavicon(16, 16, 9);
  f.actions.View(At(), {Tab(1, "https://a/", "a")}, "S");
  EXPECT_EQ(f.backend.CountCalls("dbfav"), 0);
}

TEST(BookmarkActionsTest, AnOpenRowWithItsOwnFaviconNeedsNoStoredIcon) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  TabItem tab = Tab(1, "https://a/", "a");
  tab.favicon = 5;
  f.pins.favicons["a"] = SolidFavicon(16, 16, 9);
  const BookmarkView view = f.actions.View(At(), {tab}, "S");
  EXPECT_EQ(view.section.rows[0].favicon, 5u);
  EXPECT_EQ(view.section.rows[0].stored, 0u);
}

// What the controller does after each send: the open bookmarks' live icons.
void KeepLiveIcons(Fixture& f, const std::vector<TabItem>& tabs) {
  const BookmarkView view = f.actions.View(At(), tabs, "S");
  f.pinned.SaveFavicons(At(), PinnedView(), BookmarkActions::LiveIcons(view));
}

TEST(BookmarkActionsTest,
     AnOpenBookmarkKeepsTheIconOfItsPageWhileOnTheSavedUrl) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  TabItem tab = Tab(1, "https://a/", "a");
  tab.favicon = 5;
  f.backend.favicons[1] = SolidFavicon(16, 16, 3);
  KeepLiveIcons(f, {tab});
  ASSERT_TRUE(f.pins.favicons.count("a"));
  EXPECT_EQ(f.pins.favicons["a"].bgra, SolidFavicon(16, 16, 3).bgra);
}

TEST(BookmarkActionsTest, AnIconSeenWhileTheBookmarkPageIsElsewhereIsNotKept) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  TabItem tab = Tab(1, "https://elsewhere/", "a");
  tab.favicon = 5;
  f.backend.favicons[1] = SolidFavicon(16, 16, 3);
  KeepLiveIcons(f, {tab});
  EXPECT_FALSE(f.pins.favicons.count("a"));
}

TEST(BookmarkActionsTest, ReplacingTheSavedUrlKeepsTheIconThePageAlreadyHas) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  f.pins.favicons["a"] = SolidFavicon(16, 16, 9);  // The old site's icon.
  TabItem tab = Tab(1, "https://b/", "a");
  tab.favicon = 5;  // Its own icon arrived while the page was elsewhere.
  f.backend.favicons[1] = SolidFavicon(16, 16, 3);
  KeepLiveIcons(f, {tab});
  EXPECT_EQ(f.pins.favicons["a"].bgra, SolidFavicon(16, 16, 9).bgra);
  f.actions.ReplaceSavedUrl(At(), {tab}, "a");
  KeepLiveIcons(f, {tab});  // The same revision, now on the saved URL.
  EXPECT_EQ(f.pins.favicons["a"].bgra, SolidFavicon(16, 16, 3).bgra);
}

TEST(BookmarkActionsTest, ABookmarkHiddenByAFoldedFolderKeepsItsIconToo) {
  Fixture f;
  f.store.Tree("S") = {Folder("f", ""), Mark("a", "f", "https://a/")};
  TabItem tab = Tab(1, "https://a/", "a");
  tab.favicon = 5;
  f.backend.favicons[1] = SolidFavicon(16, 16, 3);
  KeepLiveIcons(f, {tab});  // Folder f is folded: the row is not listed.
  EXPECT_TRUE(f.pins.favicons.count("a"));
}

TEST(BookmarkActionsTest, TheIconOfADeletedRowIsNotKept) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/"),
                       Mark("b", "", "https://b/")};
  f.pins.favicons["a"] = SolidFavicon(16, 16, 9);
  f.actions.View(At(), {}, "S");
  EXPECT_EQ(f.pinned.KeptIcons(), 2u);
  f.store.Tree("S").erase(f.store.Tree("S").begin());
  f.actions.View(At(), {}, "S");
  EXPECT_EQ(f.pinned.IconOf("a"), nullptr);
  EXPECT_EQ(f.pinned.KeptIcons(), 1u);
}

TEST(BookmarkActionsTest, TheIconsOfOneSpaceSurviveTheViewOfAnother) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  f.store.Tree("T") = {Mark("b", "", "https://b/")};
  f.pins.favicons["a"] = SolidFavicon(16, 16, 9);
  f.pins.favicons["b"] = SolidFavicon(16, 16, 4);
  f.actions.View(At(7, "S"), {}, "S");
  f.actions.View(At(8, "T"), {}, "T");
  EXPECT_NE(f.pinned.IconOf("a"), nullptr);
  EXPECT_NE(f.pinned.IconOf("b"), nullptr);
  EXPECT_EQ(f.pinned.KeptIcons(), 2u);
}

TEST(BookmarkActionsTest, BookmarkAndPinnedIconsDoNotPruneEachOther) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  f.pins.favicons["a"] = SolidFavicon(16, 16, 9);
  f.pins.records = {PinRecord{"p", "https://p/", "", "", {}, ""}};
  f.pins.favicons["p"] = SolidFavicon(16, 16, 4);
  f.actions.View(At(), {}, "S");
  f.pinned.View(At(), {});
  f.actions.View(At(), {}, "S");
  EXPECT_NE(f.pinned.IconOf("a"), nullptr);
  EXPECT_NE(f.pinned.IconOf("p"), nullptr);
}

TEST(BookmarkActionsTest, ReplaceIsEnabledOnlyForAnOpenRowAwayFromItsSavedUrl) {
  BookmarkRow row;
  row.node.url = "https://a/";
  EXPECT_FALSE(BookmarkActions::CanReplaceSavedUrl(row));  // Not open.
  row.tab = 3;
  row.tab_url = "https://a/";
  EXPECT_FALSE(BookmarkActions::CanReplaceSavedUrl(row));
  row.tab_url = "https://a/b";
  EXPECT_TRUE(BookmarkActions::CanReplaceSavedUrl(row));
  row.tab_url = "";
  EXPECT_FALSE(BookmarkActions::CanReplaceSavedUrl(row));
}

// Mac replacementPageForBookmark (BrowserState+Bookmark.swift:
// 519-531) normalizes the tab's address before comparing: the saved page
// in its stored form is not "another page".
TEST(BookmarkActionsTest, ReplaceIsNotOfferedForThePageInItsStoredForm) {
  BookmarkRow row;
  row.node.url = kDataPageStored;
  row.tab = 3;
  row.tab_url = kDataPage;
  EXPECT_FALSE(BookmarkActions::CanReplaceSavedUrl(row));
  row.tab_url = "data:text/html,<h1>other</h1>";
  EXPECT_TRUE(BookmarkActions::CanReplaceSavedUrl(row));
}

TEST(BookmarkActionsTest, WithoutAStoreEverythingIsQuiet) {
  FakeTabBackend backend;
  FakePinStore pins;
  PinnedActions pinned(&backend, &pins);
  BookmarkActions actions(&backend, nullptr, &pinned);
  actions.Click(At(), {}, "a");
  EXPECT_EQ(actions.AddTab(At(), {Tab(1, "https://x/")}, 1, ""), "");
  EXPECT_FALSE(actions.AddActiveTab(At(), {Tab(1, "https://x/", "", true)}));
  EXPECT_FALSE(actions.View(At(), {}, "S").section.shown);
  EXPECT_TRUE(backend.calls.empty());
}

// --- Split bookmarks open as their split -----------------------------------

// A split bookmark of `urls` (two to four) with the saved `layout`.
BookmarkNode SplitMark(const char* guid,
                       std::vector<std::string> urls,
                       const char* layout = "") {
  BookmarkNode n = Mark(guid, "", "");
  n.url = urls[0];
  for (size_t i = 1; i < urls.size(); ++i) {
    n.panes.push_back({urls[i], ""});
  }
  n.layout = layout;
  return n;
}

// Mac openBookmark (BrowserState+Bookmark.swift:254-258) and openURLsAsSplit
// (BrowserState+Split.swift:2380-2397): the saved addresses open as a new
// split in the saved order, as Duplicate Split opens one.
TEST(BookmarkActionsTest, ClickOnAClosedSplitBookmarkOpensItsSplitOfTwo) {
  Fixture f;
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  f.actions.Click(At(), {Tab(1, "https://x/", "", true)}, "a");
  EXPECT_EQ(f.backend.calls,
            (std::vector<std::string>{"open 7 https://a/", "open 7 https://b/",
                                      "split 7 9001 9000"}));
  EXPECT_EQ(f.store.calls, (std::vector<std::string>{"seen a"}));
}

// Three and four panes keep the saved slot order; a stacked layout is laid
// out stacked (Mac bookmark.layout, BrowserState+Bookmark.swift:256-258).
TEST(BookmarkActionsTest,
     ClickOnASplitBookmarkOfThreeAndFourKeepsOrderAndLayout) {
  Fixture f;
  f.store.Tree("S") = {
      SplitMark("a", {"https://a/", "https://b/", "https://c/"}, "horizontal"),
      SplitMark("d", {"https://d/", "https://e/", "https://f/", "https://g/"},
                "vertical")};
  f.actions.Click(At(), {}, "a");
  EXPECT_EQ(f.backend.calls, (std::vector<std::string>{
                                 "open 7 https://a/", "open 7 https://b/",
                                 "split 7 9001 9000", "layout 7 s1 horizontal",
                                 "open 7 https://c/", "join 7 s1 9002 2"}));
  f.backend.calls.clear();
  f.actions.Click(At(), {}, "d");
  EXPECT_EQ(f.backend.calls,
            (std::vector<std::string>{"open 7 https://d/", "open 7 https://e/",
                                      "split 7 9004 9003", "open 7 https://f/",
                                      "join 7 s2 9005 2", "open 7 https://g/",
                                      "join 7 s2 9006 3"}));
}

// The tabs of a split `id` the framework reports for the panes `ids`.
std::vector<TabItem> Panes(const char* id,
                           const std::vector<int32_t>& ids,
                           int32_t active = 0) {
  std::vector<TabItem> tabs;
  tabs.reserve(ids.size());
  for (int32_t pane : ids) {
    TabItem t = Tab(pane, ("https://p" + std::to_string(pane) + "/").c_str(),
                    "", pane == active);
    t.split_id = id;
    tabs.push_back(t);
  }
  return tabs;
}

std::vector<TabItem> Plus(std::vector<TabItem> a,
                          const std::vector<TabItem>& b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}

std::vector<int32_t> Ids(const std::vector<TabItem>& tabs) {
  std::vector<int32_t> ids;
  ids.reserve(tabs.size());
  for (const TabItem& tab : tabs) {
    ids.push_back(tab.id);
  }
  return ids;
}

// Mac registers the binding when the split is made (BrowserState+Split.swift:
// 2253-2263): the row reads open and stands for the split, whose panes leave
// the normal list (BrowserState.swift:1352-1365); the row's icon follows the
// first pane (BrowserState+Bookmark.swift:393-397).
TEST(BookmarkActionsTest, TheOpenedSplitIsBoundAndItsRowStandsForIt) {
  Fixture f;
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  f.actions.Click(At(), {Tab(1, "https://x/", "", true)}, "a");
  // The framework's next report: the split s1 of the two new tabs, the second
  // one active.
  const std::vector<TabItem> tabs =
      Plus({Tab(1, "https://x/")}, Panes("s1", {9000, 9001}, 9001));
  const BookmarkView view = f.actions.View(At(), tabs, "S");
  ASSERT_EQ(view.section.rows.size(), 1u);
  EXPECT_EQ(view.section.rows[0].tab, 9000);
  EXPECT_TRUE(view.section.rows[0].active);
  EXPECT_EQ(Ids(view.normal), (std::vector<int32_t>{1}));
}

// Mac: a second press brings the bound split back, its first pane active and
// focused, and opens nothing (BrowserState+Bookmark.swift:246-253).
TEST(BookmarkActionsTest, ASecondPressActivatesTheFirstPaneAndOpensNothing) {
  Fixture f;
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  f.actions.Click(At(), {}, "a");
  const std::vector<TabItem> tabs =
      Plus(Panes("s1", {9000, 9001}), {Tab(1, "https://x/", "", true)});
  f.actions.View(At(), tabs, "S");
  f.backend.calls.clear();
  f.actions.Click(At(), tabs, "a");
  EXPECT_EQ(f.backend.calls, (std::vector<std::string>{"activate 7 9000"}));
}

// Active only while the active tab is one of the split's panes
// (BrowserState+Bookmark.swift:400-406).
TEST(BookmarkActionsTest, TheBoundRowIsActiveOnlyWhileOneOfItsPanesIs) {
  Fixture f;
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  f.actions.Click(At(), {}, "a");
  const BookmarkView other = f.actions.View(
      At(), Plus(Panes("s1", {9000, 9001}), {Tab(1, "https://x/", "", true)}),
      "S");
  EXPECT_EQ(other.section.rows[0].tab, 9000);
  EXPECT_FALSE(other.section.rows[0].active);
  const BookmarkView first =
      f.actions.View(At(), Panes("s1", {9000, 9001}, 9000), "S");
  EXPECT_TRUE(first.section.rows[0].active);
}

// Mac handleSplitRemoved (BrowserState+Split.swift:794-829): the split gone
// (two panes and one closed, or all closed), the binding ends, what is left
// is listed again, and a press opens the split anew.
TEST(BookmarkActionsTest, TheBindingEndsWhenItsSplitIsGone) {
  Fixture f;
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  f.actions.Click(At(), {}, "a");
  f.actions.View(At(), Panes("s1", {9000, 9001}, 9001), "S");
  // One pane closed: the framework dissolved the split; the other is a tab.
  const std::vector<TabItem> left = {Tab(9000, "https://a/", "", true)};
  const BookmarkView view = f.actions.View(At(), left, "S");
  EXPECT_EQ(view.section.rows[0].tab, 0);
  EXPECT_EQ(Ids(view.normal), (std::vector<int32_t>{9000}));
  // The old split's id coming back later (a reopened split) is not bound.
  const BookmarkView back =
      f.actions.View(At(), Panes("s1", {9000, 9005}), "S");
  EXPECT_EQ(back.section.rows[0].tab, 0);
  EXPECT_EQ(Ids(back.normal), (std::vector<int32_t>{9000, 9005}));
  f.backend.calls.clear();
  f.actions.Click(At(), left, "a");
  EXPECT_EQ(f.backend.calls.front(), "open 7 https://a/");
}

// The framework tells of the new split after the press (it batches its tab
// changes): a report that has not caught up keeps the binding.
TEST(BookmarkActionsTest, AReportFromBeforeTheSplitShowsKeepsTheBinding) {
  Fixture f;
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  f.actions.Click(At(), {Tab(1, "https://x/", "", true)}, "a");
  const BookmarkView stale =
      f.actions.View(At(), {Tab(1, "https://x/", "", true)}, "S");
  EXPECT_EQ(stale.section.rows[0].tab, 0);
  const BookmarkView now = f.actions.View(
      At(), Plus({Tab(1, "https://x/")}, Panes("s1", {9000, 9001}, 9001)), "S");
  EXPECT_EQ(now.section.rows[0].tab, 9000);
  EXPECT_EQ(Ids(now.normal), (std::vector<int32_t>{1}));
}

// A split of three that loses a pane stays up under its id (the framework,
// tab_strip_model.cc RemoveTabFromSplit) and stays bound (Mac
// handleSplitContentsChanged, BrowserState+Split.swift:690-725).
TEST(BookmarkActionsTest, ASplitOfThreeThatLosesAPaneStaysBound) {
  Fixture f;
  f.store.Tree("S") = {
      SplitMark("a", {"https://a/", "https://b/", "https://c/"})};
  f.actions.Click(At(), {}, "a");
  f.actions.View(At(), Panes("s1", {9000, 9001, 9002}, 9002), "S");
  const BookmarkView view =
      f.actions.View(At(), Panes("s1", {9000, 9001}, 9001), "S");
  EXPECT_EQ(view.section.rows[0].tab, 9000);
  EXPECT_TRUE(view.normal.empty());
}

// No timer and no pending record (Linux; Mac's 5 s cleanup, BrowserState+
// Split.swift:2417-2425): a step that fails binds nothing, and the tabs it
// opened stay as ordinary tabs in the normal list.
TEST(BookmarkActionsTest, AFailedStepBindsNothingAndLeavesTheTabsListed) {
  Fixture f;
  f.store.Tree("S") = {
      SplitMark("a", {"https://a/", "https://b/", "https://c/"})};
  // The third pane does not join: the framework has a split of two and a tab.
  f.backend.joins_succeed = false;
  f.actions.Click(At(), {}, "a");
  EXPECT_EQ(f.backend.calls.back(), "join 7 s1 9002 2");
  std::vector<TabItem> tabs =
      Plus(Panes("s1", {9000, 9001}), {Tab(9002, "https://c/", "", true)});
  BookmarkView view = f.actions.View(At(), tabs, "S");
  EXPECT_EQ(view.section.rows[0].tab, 0);
  EXPECT_EQ(Ids(view.normal), (std::vector<int32_t>{9000, 9001, 9002}));
  // The second tab does not open: the first stays a tab, nothing is split.
  Fixture g;
  g.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  g.backend.on_call = [&g](const std::string& call) {
    if (call == "open 7 https://b/") {
      g.backend.actions_succeed = false;
    }
  };
  g.actions.Click(At(), {}, "a");
  EXPECT_EQ(g.backend.calls, (std::vector<std::string>{"open 7 https://a/",
                                                       "open 7 https://b/"}));
  g.backend.actions_succeed = true;
  view = g.actions.View(At(), {Tab(9000, "https://a/", "", true)}, "S");
  EXPECT_EQ(view.section.rows[0].tab, 0);
  EXPECT_EQ(Ids(view.normal), (std::vector<int32_t>{9000}));
}

// Mac keeps one map per window (TabDraggingSession.swift:491-497): the same
// bookmark pressed in two Browsers binds one split in each.
TEST(BookmarkActionsTest, EachBrowserBindsItsOwnSplit) {
  Fixture f;
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  f.actions.Click(At(7), {}, "a");
  f.actions.View(At(7), Panes("s1", {9000, 9001}), "S");
  // Browser 8 has no split bound: the press opens one there.
  f.backend.calls.clear();
  f.actions.Click(At(8), {Tab(1, "https://x/", "", true)}, "a");
  EXPECT_EQ(f.backend.calls.front(), "open 8 https://a/");
  const BookmarkView eight = f.actions.View(
      At(8), Plus({Tab(1, "https://x/")}, Panes("s2", {9002, 9003}, 9003)),
      "S");
  EXPECT_EQ(eight.section.rows[0].tab, 9002);
  // Browser 7 still has its own.
  EXPECT_EQ(
      f.actions.View(At(7), Panes("s1", {9000, 9001}), "S").section.rows[0].tab,
      9000);
  // A split with Browser 7's id in Browser 8 is not bound there.
  EXPECT_EQ(Ids(f.actions.View(At(8), Panes("s1", {5, 6}), "S").normal),
            (std::vector<int32_t>{5, 6}));
}

// A split the account has no binding for (here: another store) is an
// ordinary split after a restart: the row reads closed and no tab is hidden
// (BrowserState+Bookmark.swift:584-588).
TEST(BookmarkActionsTest, AfterARestartTheSplitIsOrdinaryAndNoTabIsHidden) {
  FakeBookmarkStore store;
  store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  {
    Fixture f;
    f.store.Tree("S") = store.Tree("S");
    f.actions.Click(At(), {}, "a");
    EXPECT_EQ(f.actions.View(At(), Panes("s1", {9000, 9001}), "S")
                  .section.rows[0]
                  .tab,
              9000);
  }
  // The next run: session restore brought the split back.
  Fixture next;
  next.store.Tree("S") = store.Tree("S");
  const BookmarkView view =
      next.actions.View(At(), Panes("s9", {41, 42}, 42), "S");
  EXPECT_EQ(view.section.rows[0].tab, 0);
  EXPECT_EQ(Ids(view.normal), (std::vector<int32_t>{41, 42}));
}

// Mac closeBookmark (BrowserState+Bookmark.swift:409-424), the row's minus and
// its menu's Close Tab (BookmarkModel+Sidebar.swift:199-208): every pane of
// the bound split closes. A single bookmark closes its tab as before.
TEST(BookmarkActionsTest, CloseClosesEveryPaneOfTheBoundSplit) {
  Fixture f;
  f.store.Tree("S") = {
      SplitMark("a", {"https://a/", "https://b/", "https://c/"}),
      Mark("m", "", "https://m/")};
  f.actions.Click(At(), {}, "a");
  const std::vector<TabItem> tabs =
      Plus(Panes("s1", {9000, 9001, 9002}), {Tab(5, "https://m/", "m", true)});
  f.actions.View(At(), tabs, "S");
  f.backend.calls.clear();
  f.actions.Close(At(), tabs, "a");
  EXPECT_EQ(f.backend.calls,
            (std::vector<std::string>{"close 7 9000", "close 7 9001",
                                      "close 7 9002"}));
  f.backend.calls.clear();
  f.actions.Close(At(), tabs, "m");
  EXPECT_EQ(f.backend.calls, (std::vector<std::string>{"close 7 5"}));
  // A closed bookmark: nothing.
  f.backend.calls.clear();
  f.actions.Close(At(), {Tab(1, "https://x/")}, "a");
  EXPECT_TRUE(f.backend.calls.empty());
}

// Mac closeOpenTabsForRemovedBookmark (BrowserState.swift:9620-9662): deleting
// a split bookmark ends its binding and closes the bound split's panes.
TEST(BookmarkActionsTest, DeleteClosesTheBoundSplitsPanes) {
  Fixture f;
  f.store.Tree("S") = {Folder("f", ""),
                       SplitMark("a", {"https://a/", "https://b/"})};
  f.store.Tree("S")[1].parent = "f";
  f.actions.Click(At(), {}, "a");
  const std::vector<TabItem> tabs =
      Plus(Panes("s1", {9000, 9001}), {Tab(1, "https://x/", "", true)});
  f.actions.View(At(), tabs, "S");
  f.backend.calls.clear();
  f.actions.Delete(At(), tabs, "f");
  EXPECT_EQ(f.backend.calls,
            (std::vector<std::string>{"close 7 9000", "close 7 9001"}));
}

// A split bookmark's Open in New Tab (Mac openSplitInNewTab, BookmarkModel+
// Sidebar.swift:339-346): every saved pane, in the saved layout, no binding.
TEST(BookmarkActionsTest, OpenSplitInNewTabOpensAnUnboundSplitOfEveryPane) {
  Fixture f;
  f.store.Tree("S") = {
      SplitMark("a", {"https://a/", "https://b/", "https://c/", "https://d/"},
                "horizontal")};
  f.actions.OpenSplitInNewTab(At(), "a");
  EXPECT_EQ(f.backend.calls,
            (std::vector<std::string>{
                "open 7 https://a/", "open 7 https://b/", "split 7 9001 9000",
                "layout 7 s1 horizontal", "open 7 https://c/",
                "join 7 s1 9002 2", "open 7 https://d/", "join 7 s1 9003 3"}));
  // Bound to nothing: the panes are ordinary tabs of the normal list and the
  // row reads closed.
  const BookmarkView view =
      f.actions.View(At(), Panes("s1", {9000, 9001, 9002, 9003}), "S");
  EXPECT_EQ(view.section.rows[0].tab, 0);
  EXPECT_EQ(Ids(view.normal), (std::vector<int32_t>{9000, 9001, 9002, 9003}));
  // The press does not stamp the bookmark as seen (only openBookmark does).
  EXPECT_TRUE(f.store.calls.empty());
}

TEST(BookmarkActionsTest, OpenSplitInNewTabLeavesABoundSplitBound) {
  Fixture f;
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  f.actions.Click(At(), {}, "a");
  const std::vector<TabItem> bound = Panes("s1", {9000, 9001}, 9000);
  f.actions.View(At(), bound, "S");
  f.backend.calls.clear();
  f.actions.OpenSplitInNewTab(At(), "a");
  EXPECT_EQ(f.backend.calls,
            (std::vector<std::string>{"open 7 https://a/", "open 7 https://b/",
                                      "split 7 9003 9002"}));
  const BookmarkView view =
      f.actions.View(At(), Plus(bound, Panes("s2", {9002, 9003})), "S");
  EXPECT_EQ(view.section.rows[0].tab, 9000);
  EXPECT_EQ(Ids(view.normal), (std::vector<int32_t>{9002, 9003}));
}

TEST(BookmarkActionsTest, OpenSplitInNewTabOfAPlainBookmarkOpensNothing) {
  Fixture f;
  f.store.Tree("S") = {Mark("a", "", "https://a/")};
  f.actions.OpenSplitInNewTab(At(), "a");
  EXPECT_TRUE(f.backend.calls.empty());
}

// Mac convertSplitLayout (BookmarkModel+Sidebar.swift:350-357): the other
// layout is stored; with a split bound to the bookmark, that split takes it
// (BrowserState+Bookmark.swift:296-302).
TEST(BookmarkActionsTest, ConvertStoresTheOtherLayoutAndKeepsPanesAndNames) {
  Fixture f;
  BookmarkNode split = SplitMark("a", {"https://a/", "https://b/"}, "vertical");
  split.panes[0].title = "B";
  f.store.Tree("S") = {split};
  f.actions.ConvertSplitLayout(At(), {}, "a");
  EXPECT_EQ(f.store.calls, (std::vector<std::string>{"layout a horizontal"}));
  EXPECT_EQ(f.store.Tree("S")[0].layout, "horizontal");
  EXPECT_EQ(f.store.Tree("S")[0].panes, split.panes);
  EXPECT_EQ(f.store.Tree("S")[0].title, split.title);
  EXPECT_TRUE(f.backend.calls.empty());
  // Twice is back to the first layout.
  f.actions.ConvertSplitLayout(At(), {}, "a");
  EXPECT_EQ(f.store.Tree("S")[0].layout, "vertical");
}

// A bookmark never given a layout reads side by side (Mac layout ??
// .vertical), so converting makes it stacked.
TEST(BookmarkActionsTest, ConvertOfAnUnsetLayoutStoresHorizontal) {
  Fixture f;
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  f.actions.ConvertSplitLayout(At(), {}, "a");
  EXPECT_EQ(f.store.Tree("S")[0].layout, "horizontal");
}

TEST(BookmarkActionsTest, ConvertChangesTheLiveSplitBoundToTheBookmark) {
  Fixture f;
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  f.actions.Click(At(), {}, "a");
  const std::vector<TabItem> tabs = Panes("s1", {9000, 9001}, 9000);
  f.actions.View(At(), tabs, "S");
  f.backend.calls.clear();
  f.actions.ConvertSplitLayout(At(), tabs, "a");
  EXPECT_EQ(f.backend.calls,
            (std::vector<std::string>{"layout 7 s1 horizontal"}));
  EXPECT_EQ(f.store.Tree("S")[0].layout, "horizontal");
  f.backend.calls.clear();
  f.actions.ConvertSplitLayout(At(), tabs, "a");
  EXPECT_EQ(f.backend.calls,
            (std::vector<std::string>{"layout 7 s1 vertical"}));
}

// A split the bookmark's press opened but that no report shows is not live:
// only the record changes.
TEST(BookmarkActionsTest, ConvertWithoutALiveBoundSplitOnlyChangesTheRecord) {
  Fixture f;
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  f.actions.Click(At(), {}, "a");
  f.backend.calls.clear();
  f.actions.ConvertSplitLayout(At(), {Tab(1, "https://x/", "", true)}, "a");
  EXPECT_TRUE(f.backend.calls.empty());
  EXPECT_EQ(f.store.Tree("S")[0].layout, "horizontal");
}

// A split that is not the bookmark's (an unbound duplicate) is left alone.
TEST(BookmarkActionsTest, ConvertLeavesAnUnboundDuplicateSplitAlone) {
  Fixture f;
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  f.actions.OpenSplitInNewTab(At(), "a");
  const std::vector<TabItem> tabs = Panes("s1", {9000, 9001});
  f.backend.calls.clear();
  f.actions.ConvertSplitLayout(At(), tabs, "a");
  EXPECT_TRUE(f.backend.calls.empty());
}

TEST(BookmarkActionsTest, ConvertDoesNothingWhenTheStoreRefuses) {
  Fixture f;
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  f.actions.Click(At(), {}, "a");
  const std::vector<TabItem> tabs = Panes("s1", {9000, 9001}, 9000);
  f.actions.View(At(), tabs, "S");
  f.backend.calls.clear();
  f.store.succeed = false;
  f.actions.ConvertSplitLayout(At(), tabs, "a");
  EXPECT_TRUE(f.backend.calls.empty());
}

TEST(BookmarkActionsTest, ConvertOfAPlainBookmarkOrAFolderDoesNothing) {
  Fixture f;
  f.store.Tree("S") = {Mark("m", "", "https://m/"), Folder("f", "")};
  f.actions.ConvertSplitLayout(At(), {}, "m");
  f.actions.ConvertSplitLayout(At(), {}, "f");
  EXPECT_TRUE(f.store.calls.empty());
}

// --- A bound split across Ctrl+W and a restart ----------------------------

// Mac CommandDispatcher.swift:233-239 and closeSplitSavedInSidebar
// (BrowserState+Split.swift:885-895): Ctrl+W on any pane of a split a
// bookmark is bound to closes every pane, in a split of two and of three.
TEST(BookmarkActionsTest, CtrlWOnAPaneOfABoundSplitClosesEveryPane) {
  Fixture f;
  f.store.Tree("S") = {
      SplitMark("a", {"https://a/", "https://b/"}),
      SplitMark("c", {"https://c/", "https://d/", "https://e/"})};
  f.actions.Click(At(), {}, "a");
  std::vector<TabItem> tabs = Panes("s1", {9000, 9001}, 9001);
  f.actions.View(At(), tabs, "S");
  f.backend.calls.clear();
  EXPECT_TRUE(f.actions.CloseSplitSavedInSidebar(At(), tabs, 9001));
  EXPECT_EQ(f.backend.calls,
            (std::vector<std::string>{"close 7 9000", "close 7 9001"}));
  f.actions.View(At(), {}, "S");
  f.actions.Click(At(), {}, "c");
  tabs = Panes("s2", {9002, 9003, 9004}, 9003);
  EXPECT_EQ(f.actions.View(At(), tabs, "S").section.rows[1].tab, 9002);
  f.backend.calls.clear();
  EXPECT_TRUE(f.actions.CloseSplitSavedInSidebar(At(), tabs, 9003));
  EXPECT_EQ(f.backend.calls,
            (std::vector<std::string>{"close 7 9002", "close 7 9003",
                                      "close 7 9004"}));
}

// closeSplitSavedInSidebar hands back what it does not own (BrowserState+
// Split.swift:891): a pane of an ordinary split, a tab outside a split, a
// pane bound in another Browser.
TEST(BookmarkActionsTest, CtrlWOnAnOrdinarySplitOrALoneTabIsLeftToChromium) {
  Fixture f;
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  f.actions.Click(At(8), {}, "a");
  f.actions.View(At(8), Panes("s1", {9000, 9001}), "S");
  const std::vector<TabItem> tabs = Plus(
      Panes("s2", {5, 6}, 6), {Tab(1, "https://x/"), Tab(9000, "https://a/")});
  f.backend.calls.clear();
  EXPECT_FALSE(f.actions.CloseSplitSavedInSidebar(At(), tabs, 6));
  EXPECT_FALSE(f.actions.CloseSplitSavedInSidebar(At(), tabs, 1));
  EXPECT_FALSE(f.actions.CloseSplitSavedInSidebar(At(), tabs, 9000));
  EXPECT_FALSE(f.actions.CloseSplitSavedInSidebar(At(), tabs, 404));
  EXPECT_TRUE(f.backend.calls.empty());
}

// A closed Browser's bindings leave the map (Mac's map is the
// window's own, TabDraggingSession.swift:491): a report naming that Browser
// afterwards binds nothing.
TEST(BookmarkActionsTest, ForgetBrowserDropsItsBindings) {
  Fixture f;
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  f.actions.Click(At(), {}, "a");
  ASSERT_EQ(
      f.actions.View(At(), Panes("s1", {9000, 9001}), "S").section.rows[0].tab,
      9000);
  f.actions.ForgetBrowser(7);
  const BookmarkView view =
      f.actions.View(At(), Panes("s1", {9000, 9001}), "S");
  EXPECT_EQ(view.section.rows[0].tab, 0);
  EXPECT_EQ(Ids(view.normal), (std::vector<int32_t>{9000, 9001}));
}

using Saved = std::map<std::string, std::string>;

// Mac saves every binding with the account as [split id: bookmark guid]
// (BrowserState+Bookmark.swift:519-539, :554-577); one that ends because its
// split is gone stays saved (quit and a closing window take the splits apart
// first, :559-566).
TEST(BookmarkActionsTest, ABindingIsSavedAndOneWhoseSplitWentIsKept) {
  Fixture f;
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  f.actions.Click(At(), {}, "a");
  f.actions.View(At(), Panes("s1", {9000, 9001}), "S");
  EXPECT_EQ(f.store.split_bindings, (Saved{{"s1", "a"}}));
  // The split closed: the binding ends, the saved one stays.
  f.actions.View(At(), {Tab(1, "https://x/", "", true)}, "S");
  EXPECT_EQ(f.store.split_bindings, (Saved{{"s1", "a"}}));
  // So does a closed Browser's.
  f.actions.Click(At(8), {}, "a");
  f.actions.ForgetBrowser(8);
  EXPECT_EQ(f.store.split_bindings, (Saved{{"s1", "a"}, {"s2", "a"}}));
}

// A binding that ends while its split is still up was ended on purpose and
// is no longer saved (BrowserState+Bookmark.swift:559-574): deleting the
// bookmark.
TEST(BookmarkActionsTest, ABindingEndedWithItsSplitUpIsForgotten) {
  Fixture f;
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  f.actions.Click(At(), {}, "a");
  const std::vector<TabItem> tabs = Panes("s1", {9000, 9001});
  f.actions.View(At(), tabs, "S");
  ASSERT_EQ(f.store.split_bindings, (Saved{{"s1", "a"}}));
  f.actions.Delete(At(), tabs, "a");
  EXPECT_TRUE(f.store.split_bindings.empty());
}

// What the previous run saved is taken out at first use, so that only this
// run's bindings are saved from then on (BrowserState+Bookmark.swift:
// 526-551).
TEST(BookmarkActionsTest, ThePreviousRunIsTakenOutAtFirstUse) {
  Fixture f;
  f.store.split_bindings = {{"old", "x"}};
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  f.actions.Click(At(), {}, "a");
  EXPECT_EQ(f.store.split_bindings, (Saved{{"s1", "a"}}));
}

// Mac saves nothing for an incognito window (BrowserState+Bookmark.swift:
// 543, :555).
TEST(BookmarkActionsTest, AnIncognitoSpaceSavesNothing) {
  Fixture f;
  f.store.split_bindings = {{"old", "x"}};
  f.store.Tree("space.incognito.1") = {
      SplitMark("a", {"https://a/", "https://b/"})};
  f.actions.Click(At(7, "space.incognito.1"), {}, "a");
  f.actions.View(At(7, "space.incognito.1"), Panes("s1", {9000, 9001}), "S");
  EXPECT_EQ(f.store.split_bindings, (Saved{{"old", "x"}}));
  EXPECT_EQ(f.store.split_binding_writes, 0);
}

// Mac bindRestoredSplitToItsBookmark (BrowserState+Bookmark.swift:579-603,
// called for each split of a restored window, BrowserState.swift:5818): the
// split that session restore brings back under its id is the bookmark's
// again; the row reads open, its panes are not listed, and a press opens
// nothing. Only this run's bindings are saved from then on (:540-551).
TEST(BookmarkActionsTest, ARestoredSplitTakesItsBookmarkBack) {
  Fixture f;
  f.store.split_bindings = {{"s1", "a"}, {"gone", "a"}};
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  const std::vector<TabItem> tabs =
      Plus({Tab(1, "https://x/")}, Panes("s1", {41, 42}, 42));
  const BookmarkView view = f.actions.View(At(), tabs, "S", true);
  ASSERT_EQ(view.section.rows.size(), 1u);
  EXPECT_EQ(view.section.rows[0].tab, 41);
  EXPECT_TRUE(view.section.rows[0].active);
  EXPECT_EQ(Ids(view.normal), (std::vector<int32_t>{1}));
  EXPECT_EQ(f.store.split_bindings, (Saved{{"s1", "a"}}));
  f.backend.calls.clear();
  f.actions.Click(At(), tabs, "a");
  EXPECT_EQ(f.backend.calls, (std::vector<std::string>{"activate 7 41"}));
}

// A split that arrives outside a restore (Mac
// dropSavedSplitBookmarkBindingIfUnbound, BrowserState+Split.swift:520-525) is
// an ordinary split and its saved binding goes, so no later restore binds it.
TEST(BookmarkActionsTest, ASplitArrivingOutsideARestoreDropsItsSavedBinding) {
  Fixture f;
  f.store.split_bindings = {{"s1", "a"}};
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  const BookmarkView view =
      f.actions.View(At(), Panes("s1", {41, 42}, 42), "S");
  EXPECT_EQ(view.section.rows[0].tab, 0);
  EXPECT_EQ(Ids(view.normal), (std::vector<int32_t>{41, 42}));
  EXPECT_TRUE(f.store.split_bindings.empty());
  EXPECT_EQ(f.actions.View(At(8), Panes("s1", {41, 42}, 42), "S", true)
                .section.rows[0]
                .tab,
            0);
}

// A restored split whose bookmark is gone, or whose bookmark already holds
// another split in this Browser, stays ordinary and its saved binding goes
// (BrowserState+Bookmark.swift:592-597, then :605-615).
TEST(BookmarkActionsTest, ARestoredSplitWhoseBookmarkIsGoneOrTakenStaysNormal) {
  Fixture f;
  f.store.split_bindings = {{"s1", "a"}, {"s2", "a"}, {"s3", "z"}};
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  const BookmarkView view =
      f.actions.View(At(),
                     Plus(Plus(Panes("s1", {41, 42}), Panes("s2", {43, 44})),
                          Panes("s3", {45, 46})),
                     "S", true);
  EXPECT_EQ(view.section.rows[0].tab, 41);
  EXPECT_EQ(Ids(view.normal), (std::vector<int32_t>{43, 44, 45, 46}));
  EXPECT_EQ(f.store.split_bindings, (Saved{{"s1", "a"}}));
}

// A parked Space's window is rebuilt when its Space is opened: its split
// takes its bookmark back then, from what this run took out of the previous
// one (BrowserState+Bookmark.swift:526-529, :587-588).
TEST(BookmarkActionsTest, AParkedSpacesBindingWaitsForItsBrowser) {
  Fixture f;
  f.store.split_bindings = {{"s1", "a"}, {"s2", "b"}};
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"}),
                       SplitMark("b", {"https://c/", "https://d/"})};
  f.actions.View(At(7), Panes("s1", {41, 42}), "S", true);
  EXPECT_EQ(f.store.split_bindings, (Saved{{"s1", "a"}}));
  // Later the parked window comes back as Browser 9.
  const BookmarkView view =
      f.actions.View(At(9), Panes("s2", {51, 52}), "S", true);
  EXPECT_EQ(view.section.rows[1].tab, 51);
  EXPECT_EQ(f.store.split_bindings, (Saved{{"s1", "a"}, {"s2", "b"}}));
}

// A window closed and reopened by the undo stack is a restore too (Mac
// BrowserState+Bookmark.swift:579-583): the binding its close kept binds the
// split again.
TEST(BookmarkActionsTest, AWindowReopenedAfterItsCloseGetsItsBindingBack) {
  Fixture f;
  f.store.Tree("S") = {SplitMark("a", {"https://a/", "https://b/"})};
  f.actions.Click(At(7), {}, "a");
  f.actions.View(At(7), Panes("s1", {9000, 9001}), "S");
  f.actions.ForgetBrowser(7);
  EXPECT_EQ(f.actions.View(At(8), Panes("s1", {61, 62}), "S", true)
                .section.rows[0]
                .tab,
            61);
}

// Mac restores nothing in an incognito window (BrowserState+Bookmark.swift:
// 585).
TEST(BookmarkActionsTest, AnIncognitoSpaceRestoresNothing) {
  Fixture f;
  f.store.split_bindings = {{"s1", "a"}};
  f.store.Tree("space.incognito.1") = {
      SplitMark("a", {"https://a/", "https://b/"})};
  const BookmarkView view = f.actions.View(At(7, "space.incognito.1"),
                                           Panes("s1", {41, 42}), "S", true);
  EXPECT_EQ(view.section.rows[0].tab, 0);
  EXPECT_EQ(f.store.split_bindings, (Saved{{"s1", "a"}}));
}

// A tab row dropped in the section (Mac moveNormalTab(tabId:toBookmark:index:),
// BrowserState.swift:9137-9163).
struct TabDrop : Fixture {
  TabDrop() {
    store.Tree("S") = {Folder("One", ""), Mark("A", "One", "https://a/"),
                       Mark("B", "One", "https://b/"), Folder("Two", ""),
                       Mark("C", "", "https://c/")};
    store.Tree("T") = {Folder("Other", "")};
    actions.SetProblemSink(
        [this](const std::string& line) { problems.push_back(line); });
  }
  static std::vector<TabItem> Tabs() {
    std::vector<TabItem> tabs = {
        Tab(11, "https://t/", "", true, "T"),
        Tab(12, "https://grouped/"),
        Tab(13, "https://pane/"),
        Tab(14, "https://c/", "C"),
        Tab(15, ""),
        Tab(16, "  "),
        Tab(17, " https://u/ ", "", false, ""),
        Tab(18, "https://pane/in/g"),
    };
    tabs[1].group_id = "g";
    tabs[2].split_id = "s";
    tabs[7].split_id = "s2";
    tabs[7].group_id = "g";
    return tabs;
  }
  bool Drop(int32_t tab, const char* parent, const char* before) {
    return actions.MoveTabToBookmarks(At(), Tabs(), tab, parent, before);
  }
  // The guids of `parent`'s rows, in order.
  std::vector<std::string> In(const std::string& parent) {
    std::vector<std::string> guids;
    for (const BookmarkNode& node : store.Tree("S")) {
      if (node.parent == parent) {
        guids.push_back(node.guid);
      }
    }
    return guids;
  }
  std::vector<std::string> problems;
};

using Lines = std::vector<std::string>;

TEST(BookmarkActionsTest, ADroppedTabBecomesABookmarkAtItsPlaceAndItsTab) {
  struct Case {
    const char* parent;
    const char* before;
    const char* move;  // The store's second write, "" for none.
    Lines rows;
  };
  const Case cases[] = {
      {"", "", "", {"One", "Two", "C", "B1"}},
      {"", "One", "move B1 [] before One", {"B1", "One", "Two", "C"}},
      {"One", "B", "move B1 [One] before B", {"A", "B1", "B"}},
      {"One", "", "", {"A", "B", "B1"}},
      {"Two", "", "", {"B1"}},
  };
  for (const Case& drop : cases) {
    SCOPED_TRACE(std::string("into [") + drop.parent + "] before [" +
                 drop.before + "]");
    TabDrop f;
    EXPECT_TRUE(f.Drop(11, drop.parent, drop.before));
    Lines writes = {std::string("create S [") + drop.parent +
                    "] https://t/ | T"};
    if (*drop.move) {
      writes.emplace_back(drop.move);
    }
    EXPECT_EQ(f.store.calls, writes);
    EXPECT_EQ(f.In(drop.parent), drop.rows);
    // Only the mark: the tab is not selected, moved, reloaded or kept loaded.
    EXPECT_EQ(f.backend.calls, (Lines{"favicon 7 11", "tag 7 11 B1"}));
    EXPECT_TRUE(f.problems.empty());
  }
}

// The framework wants a marked tab in no group: the tab leaves its group
// before it is marked (Mac prepareNormalTabForBookmark,
// BrowserState.swift:9185-9211).
TEST(BookmarkActionsTest, ADroppedGroupedTabLeavesItsGroupBeforeItIsMarked) {
  const Lines calls = {"favicon 7 12", "group_remove 7 12", "tag 7 12 B1"};
  TabDrop last;
  EXPECT_TRUE(last.Drop(12, "", ""));
  EXPECT_EQ(last.store.calls,
            (Lines{"create S [] https://grouped/ | title https://grouped/"}));
  EXPECT_EQ(last.backend.calls, calls);
  EXPECT_TRUE(last.problems.empty());
  TabDrop placed;
  EXPECT_TRUE(placed.Drop(12, "", "One"));
  EXPECT_EQ(placed.store.calls,
            (Lines{"create S [] https://grouped/ | title https://grouped/",
                   "move B1 [] before One"}));
  EXPECT_EQ(placed.backend.calls, calls);
}

TEST(BookmarkActionsTest, ADroppedGroupedTabThatIsRefusedLeavesNoBookmark) {
  const auto check = [](TabDrop& f, const Lines& calls) {
    const std::vector<BookmarkNode> before = f.store.Tree("S");
    EXPECT_FALSE(f.Drop(12, "", ""));
    EXPECT_EQ(f.store.calls,
              (Lines{"create S [] https://grouped/ | title https://grouped/",
                     "delete B1"}));
    EXPECT_EQ(f.store.Tree("S"), before);
    EXPECT_EQ(f.backend.calls, calls);
    ASSERT_EQ(f.problems.size(), 1u);
    EXPECT_EQ(f.problems[0].find("https"), std::string::npos);
    EXPECT_EQ(f.problems[0].find("grouped"), std::string::npos);
  };
  {
    SCOPED_TRACE("the tab cannot leave its group");
    TabDrop f;
    f.backend.removals_from_group_succeed = false;
    check(f, {"favicon 7 12", "group_remove 7 12"});
  }
  {
    // It stays out of its group: that may be gone with its last tab.
    SCOPED_TRACE("the mark is refused");
    TabDrop f;
    f.backend.on_call = [&f](const std::string& call) {
      f.backend.actions_succeed = !call.starts_with("tag ");
    };
    check(f, {"favicon 7 12", "group_remove 7 12", "tag 7 12 B1"});
  }
}

TEST(BookmarkActionsTest, ADroppedTabsBookmarkHasItsIconAndATrimmedAddress) {
  TabDrop f;
  f.backend.favicons[11] = SolidFavicon(2, 2, 1);
  EXPECT_TRUE(f.Drop(11, "", ""));
  EXPECT_TRUE(f.Drop(17, "", ""));
  EXPECT_EQ(f.store.calls, (Lines{"create S [] https://t/ | T +icon",
                                  "create S [] https://u/ | "}));
}

// Mac makes one too: only Ctrl+D looks for the address first.
TEST(BookmarkActionsTest, ADroppedTabOfABookmarkedPageMakesASecondBookmark) {
  TabDrop f;
  f.store.Tree("S").back().url = "https://t/";
  EXPECT_TRUE(f.Drop(11, "", ""));
  EXPECT_EQ(f.In(""), (Lines{"One", "Two", "C", "B1"}));
}

TEST(BookmarkActionsTest, ATabThatCannotBeABookmarkIsLeftAsItIs) {
  struct Case {
    const char* what;
    int32_t tab;
    const char* parent;
    const char* before;
  };
  const Case cases[] = {
      {"an unknown tab", 99, "", ""},
      {"no address", 15, "", ""},
      {"a blank address", 16, "", ""},
      {"a record's own tab", 14, "", ""},
      {"a split's pane", 13, "", ""},
      {"a split's pane in a group", 18, "", ""},
      {"an unknown folder", 11, "nope", ""},
      {"a bookmark as the folder", 11, "C", ""},
      {"another Space's folder", 11, "Other", ""},
      {"before a row of another folder", 11, "", "A"},
      {"before an unknown row", 11, "", "nope"},
  };
  for (const Case& drop : cases) {
    SCOPED_TRACE(drop.what);
    TabDrop f;
    EXPECT_FALSE(f.Drop(drop.tab, drop.parent, drop.before));
    EXPECT_TRUE(f.store.calls.empty());
    EXPECT_TRUE(f.backend.calls.empty());
  }
  TabDrop closed;
  closed.store.usable = false;
  EXPECT_FALSE(closed.Drop(11, "", ""));
  EXPECT_TRUE(closed.store.calls.empty());
  FakeTabBackend backend;
  BookmarkActions none(&backend, nullptr, nullptr);
  EXPECT_FALSE(none.MoveTabToBookmarks(At(), TabDrop::Tabs(), 11, "", ""));
  EXPECT_TRUE(backend.calls.empty());
}

TEST(BookmarkActionsTest, ADroppedTabWhoseBookmarkFailsLeavesNoBookmark) {
  const auto check = [](TabDrop& f, const Lines& writes, int marks) {
    const std::vector<BookmarkNode> before = f.store.Tree("S");
    EXPECT_FALSE(f.Drop(11, "One", "B"));
    EXPECT_EQ(f.store.calls, writes);
    EXPECT_EQ(f.store.Tree("S"), before);
    EXPECT_EQ(f.backend.CountCalls("tag "), marks);
    ASSERT_EQ(f.problems.size(), 1u);
    // Neither the page's name nor its address.
    EXPECT_EQ(f.problems[0].find("https"), std::string::npos);
    EXPECT_EQ(f.problems[0].find('T'), std::string::npos);
  };
  const std::string create = "create S [One] https://t/ | T";
  const std::string move = "move B1 [One] before B";
  {
    SCOPED_TRACE("the bookmark is refused");
    TabDrop f;
    f.store.fail_bookmarks = true;
    check(f, {create}, 0);
  }
  {
    SCOPED_TRACE("its place is refused");
    TabDrop f;
    f.store.fail_move = true;
    check(f, {create, move, "delete B1"}, 0);
  }
  {
    SCOPED_TRACE("the mark is refused");
    TabDrop f;
    f.backend.actions_succeed = false;
    check(f, {create, move, "delete B1"}, 1);
  }
}

// A split row dropped in the section (Mac addSplitBookmarkFromTab,
// BrowserState+Bookmark.swift:138-207): the split sp of 61, 62 and 63, listed
// after the tabs.
struct SplitDrop : TabDrop {
  SplitDrop() {
    tabs = Tabs();
    for (const TabItem& pane : {Tab(61, " https://x/ ", "", false, "X"),
                                Tab(62, "https://y/", "", true, "X"),
                                Tab(63, "https://z/", "", false, "Z")}) {
      tabs.push_back(pane);
      tabs.back().split_id = "sp";
    }
  }
  TabItem& Pane(int32_t id) {
    return *std::ranges::find(tabs, id, &TabItem::id);
  }
  bool Drop(int32_t tab, const char* parent, const char* before) {
    return actions.MoveTabToBookmarks(At(), tabs, tab, parent, before, splits);
  }
  std::vector<TabItem> tabs;
  std::vector<TabSplit> splits = {Split({61, 62, 63}, /*horizontal=*/true)};
};

// The row the section shows for `guid`.
BookmarkRow RowOf(const BookmarkView& view, const std::string& guid) {
  const auto row = std::ranges::find(
      view.section.rows, guid,
      [](const BookmarkRow& listed) { return listed.node.guid; });
  return row == view.section.rows.end() ? BookmarkRow() : *row;
}

TEST(BookmarkActionsTest, ADroppedSplitBecomesOneBookmarkOpenAsThatSplit) {
  struct Case {
    int32_t pane;
    const char* parent;
    const char* before;
    const char* move;  // The store's second write, "" for none.
    Lines rows;
  };
  const Case cases[] = {
      {61, "", "", "", {"One", "Two", "C", "B1"}},
      {63, "", "One", "move B1 [] before One", {"B1", "One", "Two", "C"}},
      {62, "One", "B", "move B1 [One] before B", {"A", "B1", "B"}},
      {61, "One", "", "", {"A", "B", "B1"}},
  };
  for (const Case& drop : cases) {
    SCOPED_TRACE(std::string("into [") + drop.parent + "] before [" +
                 drop.before + "]");
    SplitDrop f;
    f.store.expanded = {"One"};
    f.backend.favicons[61] = SolidFavicon(2, 2, 1);
    EXPECT_TRUE(f.Drop(drop.pane, drop.parent, drop.before));
    // A title that repeats the first pane's is not kept.
    Lines writes = {std::string("split S [") + drop.parent +
                    "] https://x/ | X + https://y/ |  + https://z/ | Z "
                    "horizontal +icon"};
    if (*drop.move) {
      writes.emplace_back(drop.move);
    }
    EXPECT_EQ(f.store.calls, writes);
    EXPECT_EQ(f.In(drop.parent), drop.rows);
    // No mark, and no page is selected, moved, opened or closed.
    EXPECT_EQ(f.backend.calls, (Lines{"favicon 7 61"}));
    EXPECT_TRUE(f.problems.empty());
    // Bound at once, and saved for the next start.
    EXPECT_EQ(f.store.split_bindings, (Saved{{"sp", "B1"}}));
    // The first list after the drop is the same as every later one.
    for (int report = 0; report < 2; ++report) {
      const BookmarkView view = f.actions.View(At(), f.tabs, "S");
      const BookmarkRow row = RowOf(view, "B1");
      EXPECT_EQ(row.tab, 61);
      EXPECT_TRUE(row.active);
      EXPECT_EQ(row.pane_tabs.size(), 2u);
      EXPECT_TRUE(std::ranges::none_of(view.normal, [](const TabItem& tab) {
        return tab.split_id == "sp";
      }));
    }
  }
}

TEST(BookmarkActionsTest, ADroppedSplitWithoutTitlesIsNamedByItsAddress) {
  SplitDrop f;
  f.Pane(61).title = f.Pane(62).title = "";
  EXPECT_TRUE(f.Drop(61, "Two", ""));
  EXPECT_EQ(f.store.calls,
            (Lines{"split S [Two] https://x/ | https://x/ + https://y/ |  + "
                   "https://z/ | Z horizontal"}));
}

// One call takes the whole split out of its group.
TEST(BookmarkActionsTest, ADroppedGroupedSplitLeavesItsGroupWhole) {
  SplitDrop f;
  f.Pane(61).group_id = f.Pane(62).group_id = f.Pane(63).group_id = "g";
  EXPECT_TRUE(f.Drop(62, "", ""));
  EXPECT_EQ(f.backend.calls, (Lines{"favicon 7 61", "group_remove 7 62"}));
  EXPECT_EQ(f.store.split_bindings, (Saved{{"sp", "B1"}}));
  SplitDrop refused;
  refused.Pane(61).group_id = refused.Pane(62).group_id =
      refused.Pane(63).group_id = "g";
  refused.backend.removals_from_group_succeed = false;
  const std::vector<BookmarkNode> before = refused.store.Tree("S");
  EXPECT_FALSE(refused.Drop(62, "", ""));
  EXPECT_EQ(refused.store.Tree("S"), before);
  EXPECT_TRUE(refused.store.split_bindings.empty());
  EXPECT_EQ(refused.problems.size(), 1u);
}

TEST(BookmarkActionsTest, ASplitThatCannotBeABookmarkIsLeftAsItIs) {
  const auto refused = [](const char* what, SplitDrop& f,
                          const char* parent = "", const char* before = "") {
    SCOPED_TRACE(what);
    EXPECT_FALSE(f.Drop(61, parent, before));
    EXPECT_TRUE(f.store.calls.empty());
    EXPECT_TRUE(f.backend.calls.empty());
    EXPECT_TRUE(f.store.split_bindings.empty());
  };
  SplitDrop blank;
  blank.Pane(63).url = " ";
  refused("a pane without an address", blank);
  SplitDrop marked;
  marked.Pane(62).tag = "C";
  refused("a pane that is a record's own", marked);
  SplitDrop missing;
  std::erase_if(missing.tabs, [](const TabItem& tab) { return tab.id == 63; });
  refused("a pane that is not listed", missing);
  SplitDrop unlisted;
  unlisted.splits.clear();
  refused("a split that is not listed", unlisted);
  SplitDrop closed;
  closed.store.usable = false;
  refused("a store that is not open", closed);
  SplitDrop place;
  refused("an unknown folder", place, "nope");
  refused("a bookmark as the folder", place, "C");
  refused("before a row of another folder", place, "", "A");
}

// As a marked tab: one split is never two bookmarks' at once.
TEST(BookmarkActionsTest, ASplitThatIsABookmarksOwnIsNotMadeAnother) {
  SplitDrop f;
  ASSERT_TRUE(f.Drop(61, "", ""));
  f.store.calls.clear();
  EXPECT_FALSE(f.Drop(62, "", ""));
  EXPECT_TRUE(f.store.calls.empty());
  for (TabItem& tab : f.tabs) {
    if (tab.split_id == "sp") {
      tab.group_id = "h";
    }
  }
  EXPECT_FALSE(f.actions.MoveGroupToBookmarks(At(), f.tabs, "h", "Work", "", "",
                                              f.splits));
  EXPECT_TRUE(f.store.calls.empty());
  EXPECT_EQ(f.store.split_bindings, (Saved{{"sp", "B1"}}));
}

TEST(BookmarkActionsTest, ADroppedSplitTheStoreRefusesStaysASplit) {
  for (const bool place : {false, true}) {
    SCOPED_TRACE(place ? "its place" : "the bookmark");
    SplitDrop f;
    (place ? f.store.fail_move : f.store.fail_bookmarks) = true;
    const std::vector<BookmarkNode> before = f.store.Tree("S");
    EXPECT_FALSE(f.Drop(61, "One", "B"));
    EXPECT_EQ(f.store.Tree("S"), before);
    EXPECT_TRUE(f.store.split_bindings.empty());
    EXPECT_EQ(f.backend.calls, (Lines{"favicon 7 61"}));
    ASSERT_EQ(f.problems.size(), 1u);
    EXPECT_EQ(f.problems[0].find("https"), std::string::npos);
  }
}

// A tab group dropped in the section by its header (Mac
// convertGroupToBookmarks, BrowserState.swift:9213-9335).
struct GroupDrop : TabDrop {
  static std::vector<TabItem> Tabs() {
    std::vector<TabItem> tabs = {
        Tab(11, "https://t/", "", true, "T"),
        Tab(21, "https://m/", "", false, "M"),
        Tab(22, " https://n/ ", "", false, "N"),
        Tab(31, "https://o/"),
        Tab(32, " "),
        Tab(41, "https://p/"),
        Tab(42, "https://q/"),
        Tab(51, "https://c/", "C"),
    };
    tabs[1].group_id = tabs[2].group_id = "g";
    tabs[3].group_id = tabs[4].group_id = "blank";
    tabs[5].group_id = tabs[6].group_id = "split";
    tabs[6].split_id = "s";
    tabs[7].group_id = "marked";
    return tabs;
  }
  bool Drop(const char* group, const char* parent, const char* before) {
    return actions.MoveGroupToBookmarks(At(), Tabs(), group, "Work", parent,
                                        before);
  }
};

TEST(BookmarkActionsTest, ADroppedGroupBecomesAFolderOfItsTabsAtItsPlace) {
  struct Case {
    const char* parent;
    const char* before;
    const char* move;  // The store's last write, "" for none.
    Lines rows;
  };
  const Case cases[] = {
      {"", "", "", {"One", "Two", "C", "F1"}},
      {"", "Two", "move F1 [] before Two", {"One", "F1", "Two", "C"}},
      {"One", "A", "move F1 [One] before A", {"F1", "A", "B"}},
      {"Two", "", "", {"F1"}},
  };
  for (const Case& drop : cases) {
    SCOPED_TRACE(std::string("into [") + drop.parent + "] before [" +
                 drop.before + "]");
    GroupDrop f;
    f.backend.favicons[22] = SolidFavicon(2, 2, 1);
    EXPECT_TRUE(f.Drop("g", drop.parent, drop.before));
    Lines writes = {std::string("folder S [") + drop.parent + "] Work",
                    "create S [F1] https://m/ | M",
                    "create S [F1] https://n/ | N +icon"};
    if (*drop.move) {
      writes.emplace_back(drop.move);
    }
    EXPECT_EQ(f.store.calls, writes);
    EXPECT_EQ(f.In(drop.parent), drop.rows);
    EXPECT_EQ(f.In("F1"), (Lines{"B2", "B3"}));
    // The group goes before the first mark. No tab is closed, selected, moved
    // or loaded, and no folder is opened.
    EXPECT_EQ(f.backend.calls,
              (Lines{"favicon 7 21", "favicon 7 22", "group_ungroup 7 g",
                     "tag 7 21 B2", "tag 7 22 B3"}));
    EXPECT_TRUE(f.store.expanded.empty());
    EXPECT_TRUE(f.problems.empty());
  }
}

TEST(BookmarkActionsTest, AGroupThatCannotBeAFolderIsLeftAsItIs) {
  struct Case {
    const char* what;
    const char* group;
    const char* parent;
    const char* before;
  };
  const Case cases[] = {
      {"no such group", "nope", "", ""},
      {"the ungrouped tabs", "", "", ""},
      {"a member without an address", "blank", "", ""},
      {"a pane of a split that is not listed", "split", "", ""},
      {"a record's own tab in it", "marked", "", ""},
      {"an unknown folder", "g", "nope", ""},
      {"a bookmark as the folder", "g", "C", ""},
      {"before a row of another folder", "g", "", "A"},
  };
  for (const Case& drop : cases) {
    SCOPED_TRACE(drop.what);
    GroupDrop f;
    EXPECT_FALSE(f.Drop(drop.group, drop.parent, drop.before));
    EXPECT_TRUE(f.store.calls.empty());
    EXPECT_TRUE(f.backend.calls.empty());
  }
  GroupDrop closed;
  closed.store.usable = false;
  EXPECT_FALSE(closed.Drop("g", "", ""));
  EXPECT_TRUE(closed.store.calls.empty());
}

TEST(BookmarkActionsTest, ADroppedGroupThatIsRefusedLeavesNoFolderAndNoMark) {
  const auto check = [](GroupDrop& f, const Lines& calls) {
    const std::vector<BookmarkNode> before = f.store.Tree("S");
    EXPECT_FALSE(f.Drop("g", "One", "B"));
    EXPECT_EQ(f.store.Tree("S"), before);
    Lines strip = f.backend.calls;
    std::erase_if(strip, [](const std::string& call) {
      return call.starts_with("favicon ");
    });
    EXPECT_EQ(strip, calls);
    ASSERT_EQ(f.problems.size(), 1u);
    EXPECT_EQ(f.problems[0].find("https"), std::string::npos);
    EXPECT_EQ(f.problems[0].find("Work"), std::string::npos);
  };
  {
    SCOPED_TRACE("the folder is refused");
    GroupDrop f;
    f.store.succeed = false;
    check(f, {});
  }
  {
    SCOPED_TRACE("the second bookmark is refused");
    GroupDrop f;
    f.backend.on_call = [&f](const std::string& call) {
      f.store.fail_bookmarks = call == "favicon 7 22";
    };
    check(f, {});
  }
  {
    SCOPED_TRACE("its place is refused");
    GroupDrop f;
    f.store.fail_move = true;
    check(f, {});
  }
  {
    SCOPED_TRACE("the group cannot be dissolved");
    GroupDrop f;
    f.backend.actions_succeed = false;
    check(f, {"group_ungroup 7 g"});
  }
  {
    // The group stays dissolved.
    SCOPED_TRACE("the second mark is refused");
    GroupDrop f;
    f.backend.on_call = [&f](const std::string& call) {
      f.backend.actions_succeed = !call.starts_with("tag 7 22 ");
    };
    check(f, {"group_ungroup 7 g", "tag 7 21 B2", "tag 7 22 B3", "tag 7 21 "});
  }
}

// A group [71, the split sp of 72 and 73, 74] dropped by its header (Mac
// BrowserState.swift:9252-9322).
struct SplitGroupDrop : TabDrop {
  SplitGroupDrop() {
    tabs = {Tab(71, "https://a1/", "", false, "A1"),
            Tab(72, "https://b1/", "", true, "B1"),
            Tab(73, "https://b2/", "", false, "B2"),
            Tab(74, "https://c1/", "", false, "C1"), Tab(75, "https://o/")};
    for (size_t i = 0; i < 4; ++i) {
      tabs[i].group_id = "g";
    }
    tabs[1].split_id = tabs[2].split_id = "sp";
  }
  bool Drop() {
    return actions.MoveGroupToBookmarks(At(), tabs, "g", "Work", "", "Two",
                                        splits);
  }
  // The calls on the strip, without the questions for icons.
  Lines Strip() const {
    Lines strip = backend.calls;
    std::erase_if(strip, [](const std::string& call) {
      return call.starts_with("favicon ");
    });
    return strip;
  }
  std::vector<TabItem> tabs;
  std::vector<TabSplit> splits = {Split({72, 73})};
};

TEST(BookmarkActionsTest, ADroppedGroupsSplitIsOneBookmarkOfItsFolder) {
  SplitGroupDrop f;
  EXPECT_TRUE(f.Drop());
  EXPECT_EQ(f.store.calls,
            (Lines{"folder S [] Work", "create S [F1] https://a1/ | A1",
                   "split S [F1] https://b1/ | B1 + https://b2/ | B2 vertical",
                   "create S [F1] https://c1/ | C1", "move F1 [] before Two"}));
  EXPECT_EQ(f.In("F1"), (Lines{"B2", "B3", "B4"}));
  EXPECT_EQ(f.In(""), (Lines{"One", "F1", "Two", "C"}));
  // No mark on a pane, and nothing is closed.
  EXPECT_EQ(f.Strip(),
            (Lines{"group_ungroup 7 g", "tag 7 71 B2", "tag 7 74 B4"}));
  EXPECT_EQ(f.store.split_bindings, (Saved{{"sp", "B3"}}));
  EXPECT_TRUE(f.problems.empty());
}

TEST(BookmarkActionsTest, AGroupWhoseSplitCannotBeABookmarkIsLeftAsItIs) {
  const auto refused = [](const char* what, SplitGroupDrop& f) {
    SCOPED_TRACE(what);
    EXPECT_FALSE(f.Drop());
    EXPECT_TRUE(f.store.calls.empty());
    EXPECT_TRUE(f.backend.calls.empty());
    EXPECT_TRUE(f.store.split_bindings.empty());
  };
  SplitGroupDrop blank;
  blank.tabs[2].url = "";
  refused("a pane without an address", blank);
  SplitGroupDrop marked;
  marked.tabs[2].tag = "C";
  refused("a pane that is a record's own", marked);
  SplitGroupDrop outside;
  outside.tabs[2].group_id = "";
  refused("a pane outside the group", outside);
  SplitGroupDrop missing;
  missing.splits[0].tabs = {72, 73, 99};
  refused("a pane that is not listed", missing);
}

TEST(BookmarkActionsTest, ADroppedGroupWithASplitThatIsRefusedBindsNothing) {
  const auto check = [](SplitGroupDrop& f, const Lines& strip) {
    const std::vector<BookmarkNode> before = f.store.Tree("S");
    EXPECT_FALSE(f.Drop());
    EXPECT_EQ(f.store.Tree("S"), before);
    EXPECT_EQ(f.Strip(), strip);
    EXPECT_TRUE(f.store.split_bindings.empty());
    EXPECT_EQ(f.problems.size(), 1u);
  };
  {
    SCOPED_TRACE("the split's bookmark is refused");
    SplitGroupDrop f;
    f.backend.on_call = [&f](const std::string& call) {
      f.store.fail_bookmarks = call == "favicon 7 72";
    };
    check(f, {});
  }
  {
    // The group stays dissolved.
    SCOPED_TRACE("the second mark is refused");
    SplitGroupDrop f;
    f.backend.on_call = [&f](const std::string& call) {
      f.backend.actions_succeed = !call.starts_with("tag 7 74 ");
    };
    check(f, {"group_ungroup 7 g", "tag 7 71 B2", "tag 7 74 B4", "tag 7 71 "});
  }
}

// A row dropped in the tab list (Mac moveBookmarkOut(_:toNormalTabs:),
// BrowserState.swift:9575-9626).
struct ToTabs : Fixture {
  ToTabs() {
    store.Tree("S") = {Mark("A", "", "https://a/"),
                       Folder("F", ""),
                       Mark("F1", "F", "https://f1/"),
                       SplitMark("S1", {"https://s/", "https://pane/"}),
                       Mark("C", "", "https://c/"),
                       Mark("E", "", "  ")};
    store.Tree("T") = {Mark("O", "", "https://o/")};
    actions.SetProblemSink(
        [this](const std::string& line) { problems.push_back(line); });
    // Every call of either side in one list, in order.
    backend.on_call = [this](const std::string& call) { all.push_back(call); };
    store.on_delete = [this] { all.push_back(store.calls.back()); };
  }
  static std::vector<TabItem> Tabs() {
    return {Tab(11, "https://x/", "", true), Tab(12, "https://y/"),
            Tab(13, "https://a/now", "A"), Tab(14, "https://f1/", "F1")};
  }
  bool Drop(const char* guid, int32_t before) {
    return actions.MoveToTabs(At(), Tabs(), guid, before);
  }
  bool Has(const std::string& guid) {
    return std::ranges::find(store.Tree("S"), guid, &BookmarkNode::guid) !=
           store.Tree("S").end();
  }
  Lines all;
  Lines problems;
};

// The tab is the row's no longer, then goes to its place, and only then is the
// bookmark deleted. It is not selected, reloaded or opened anew.
TEST(BookmarkActionsTest, AnOpenBookmarkDroppedAmongTheTabsLeavesItsTabThere) {
  struct Case {
    const char* guid;
    int32_t before;
    Lines calls;
  };
  const Case cases[] = {
      {"A", 12, {"tag 7 13 ", "before 7 13 12", "delete A"}},
      {"A", 0, {"tag 7 13 ", "toend 7 13", "delete A"}},
      {"F1", 11, {"tag 7 14 ", "before 7 14 11", "delete F1"}},
  };
  for (const Case& drop : cases) {
    SCOPED_TRACE(std::string(drop.guid) + " before " +
                 std::to_string(drop.before));
    ToTabs f;
    EXPECT_TRUE(f.Drop(drop.guid, drop.before));
    EXPECT_EQ(f.all, drop.calls);
    EXPECT_FALSE(f.Has(drop.guid));
    EXPECT_TRUE(f.Has("F"));
    EXPECT_TRUE(f.problems.empty());
  }
}

// Its page opens in front as a normal tab: without a mark.
TEST(BookmarkActionsTest, AClosedBookmarkDroppedAmongTheTabsOpensThere) {
  ToTabs placed;
  EXPECT_TRUE(placed.Drop("C", 12));
  EXPECT_EQ(placed.all,
            (Lines{"open 7 https://c/", "place 7 9000 12", "delete C"}));
  EXPECT_FALSE(placed.Has("C"));
  ToTabs last;
  EXPECT_TRUE(last.Drop("C", 0));
  EXPECT_EQ(last.all, (Lines{"open 7 https://c/", "delete C"}));
  EXPECT_FALSE(last.Has("C"));
}

TEST(BookmarkActionsTest, ARowThatIsNoPageIsNotMovedToTheTabs) {
  // Unknown, a folder, no address, another Space's.
  for (const char* guid : {"nope", "", "F", "E", "O"}) {
    SCOPED_TRACE(guid);
    ToTabs f;
    EXPECT_FALSE(f.Drop(guid, 12));
    EXPECT_TRUE(f.all.empty());
    EXPECT_TRUE(f.store.calls.empty());
  }
  ToTabs closed;
  closed.store.usable = false;
  EXPECT_FALSE(closed.Drop("A", 12));
  EXPECT_TRUE(closed.all.empty());
  FakeTabBackend backend;
  BookmarkActions none(&backend, nullptr, nullptr);
  EXPECT_FALSE(none.MoveToTabs(At(), ToTabs::Tabs(), "A", 12));
  EXPECT_TRUE(backend.calls.empty());
}

TEST(BookmarkActionsTest, AMoveToTheTabsThatFailsIsTakenBack) {
  struct Case {
    const char* what;
    const char* guid;
    int32_t before;
    void (*fail)(ToTabs&);
    Lines calls;
  };
  const Case cases[] = {
      {"the mark stays",
       "A",
       12,
       [](ToTabs& f) { f.backend.actions_succeed = false; },
       {"tag 7 13 "}},
      {"no move",
       "A",
       12,
       [](ToTabs& f) { f.backend.moves_before_succeed = false; },
       {"tag 7 13 ", "before 7 13 12", "tag 7 13 A"}},
      {"no move to the end",
       "A",
       0,
       [](ToTabs& f) { f.backend.moves_to_end_succeed = false; },
       {"tag 7 13 ", "toend 7 13", "tag 7 13 A"}},
      {"no delete",
       "A",
       12,
       [](ToTabs& f) { f.store.fail_delete = true; },
       {"tag 7 13 ", "before 7 13 12", "delete A", "tag 7 13 A"}},
      {"no new tab",
       "C",
       12,
       [](ToTabs& f) { f.backend.opens_succeed = false; },
       {"open 7 https://c/"}},
      {"no place",
       "C",
       12,
       [](ToTabs& f) { f.backend.places_succeed = false; },
       {"open 7 https://c/", "place 7 9000 12", "close 7 9000"}},
      {"no delete of a closed one",
       "C",
       12,
       [](ToTabs& f) { f.store.fail_delete = true; },
       {"open 7 https://c/", "place 7 9000 12", "delete C", "close 7 9000"}},
  };
  for (const Case& drop : cases) {
    SCOPED_TRACE(drop.what);
    ToTabs f;
    drop.fail(f);
    EXPECT_FALSE(f.Drop(drop.guid, drop.before));
    EXPECT_EQ(f.all, drop.calls);
    EXPECT_TRUE(f.Has(drop.guid));
    ASSERT_EQ(f.problems.size(), 1u);
    // Neither the bookmark's name nor its address.
    EXPECT_EQ(f.problems[0].find("https"), std::string::npos);
    EXPECT_EQ(f.problems[0].find("t-"), std::string::npos);
  }
}

// Another tab with the same mark is what it is for Delete: it closes, once the
// bookmark is gone (Mac BrowserState.swift:9901-9916). The moved one stays.
TEST(BookmarkActionsTest, AnotherTabOfABookmarkMovedToTheTabsCloses) {
  std::vector<TabItem> tabs = ToTabs::Tabs();
  tabs.push_back(Tab(15, "https://a/", "A"));
  ToTabs f;
  EXPECT_TRUE(f.actions.MoveToTabs(At(), tabs, "A", 12));
  EXPECT_EQ(f.all, (Lines{"tag 7 13 ", "before 7 13 12", "delete A",
                          "tag 7 15 ", "close 7 15"}));
  ToTabs refused;
  refused.store.fail_delete = true;
  EXPECT_FALSE(refused.actions.MoveToTabs(At(), tabs, "A", 12));
  EXPECT_EQ(refused.all,
            (Lines{"tag 7 13 ", "before 7 13 12", "delete A", "tag 7 13 A"}));
}

// A split bookmark dropped in the tab list (Mac openSplitBookmarkAsTabs,
// BrowserState.swift:9980-10024). `Open` presses S1: its split s1 of 9000 and
// 9001 is up, reported and bound to it.
struct SplitToTabs : ToTabs {
  void Open() {
    actions.Click(At(), Tabs(), "S1");
    tabs = Plus(Tabs(), Panes("s1", {9000, 9001}, 9001));
    actions.View(At(), tabs, "S");
    Forget();
  }
  void Forget() {
    all.clear();
    store.calls.clear();
  }
  bool DropSplit(int32_t before) {
    return actions.MoveToTabs(At(), tabs, "S1", before);
  }
  // The strip has the split that a closed one's drop makes.
  void WillOpen(const std::vector<int32_t>& ids) {
    backend.windows[7].items = Plus(Tabs(), Panes("s1", ids));
  }
  std::vector<TabItem> tabs = Tabs();
};

// The split leaves the row and goes to its place whole, by one move of one of
// its panes; the bookmark goes last. Nothing is opened, selected or closed.
TEST(BookmarkActionsTest, AnOpenSplitBookmarkDroppedAmongTheTabsMovesItsSplit) {
  const struct {
    int32_t before;
    Lines calls;
  } cases[] = {{12, {"before 7 9000 12", "delete S1"}},
               {0, {"toend 7 9000", "delete S1"}}};
  for (const auto& drop : cases) {
    SCOPED_TRACE(drop.before);
    SplitToTabs f;
    f.Open();
    ASSERT_EQ(f.store.split_bindings, (Saved{{"s1", "S1"}}));
    EXPECT_TRUE(f.DropSplit(drop.before));
    EXPECT_EQ(f.all, drop.calls);
    EXPECT_FALSE(f.Has("S1"));
    EXPECT_TRUE(f.actions.SplitsOf(7).empty());
    EXPECT_TRUE(f.store.split_bindings.empty());
    EXPECT_TRUE(f.problems.empty());
    // Its panes are the normal list's from the next list on, also from one
    // older than the drop.
    EXPECT_EQ(Ids(f.actions.View(At(), f.tabs, "S").normal),
              (std::vector<int32_t>{11, 12, 9000, 9001}));
  }
}

// Its pages open as a new split in the saved order and layout, which goes to
// the place; it is bound to nothing.
TEST(BookmarkActionsTest, AClosedSplitBookmarkDroppedAmongTheTabsOpensThere) {
  const Lines opens = {"open 7 https://s/", "open 7 https://pane/",
                       "split 7 9001 9000", "snapshot 7"};
  for (const int32_t before : {12, 0}) {
    SCOPED_TRACE(before);
    SplitToTabs f;
    f.WillOpen({9000, 9001});
    EXPECT_TRUE(f.DropSplit(before));
    Lines want = opens;
    if (before != 0) {
      want.push_back("before 7 9000 12");
    }
    want.push_back("delete S1");
    EXPECT_EQ(f.all, want);
    EXPECT_FALSE(f.Has("S1"));
    EXPECT_TRUE(f.actions.SplitsOf(7).empty());
    EXPECT_TRUE(f.store.split_bindings.empty());
  }
  SplitToTabs three;
  three.store.Tree("S") = {SplitMark(
      "S1", {"https://s/", "https://t/", "https://u/"}, "horizontal")};
  three.WillOpen({9000, 9001, 9002});
  EXPECT_TRUE(three.DropSplit(12));
  EXPECT_EQ(three.all, (Lines{"open 7 https://s/", "open 7 https://t/",
                              "split 7 9001 9000", "layout 7 s1 horizontal",
                              "open 7 https://u/", "join 7 s1 9002 2",
                              "snapshot 7", "before 7 9000 12", "delete S1"}));
}

TEST(BookmarkActionsTest, ASplitBookmarksMoveToTheTabsThatFailsIsTakenBack) {
  const Lines opens = {"open 7 https://s/", "open 7 https://pane/",
                       "split 7 9001 9000"};
  struct Case {
    const char* what;
    bool open;
    int32_t before;
    void (*fail)(SplitToTabs&);
    Lines calls;  // After `opens` for a closed one.
  };
  const Case cases[] = {
      {"no move",
       true,
       12,
       [](SplitToTabs& f) { f.backend.moves_before_succeed = false; },
       {"before 7 9000 12"}},
      {"no move to the end",
       true,
       0,
       [](SplitToTabs& f) { f.backend.moves_to_end_succeed = false; },
       {"toend 7 9000"}},
      {"no delete",
       true,
       12,
       [](SplitToTabs& f) { f.store.fail_delete = true; },
       {"before 7 9000 12", "delete S1"}},
      // The pages that opened stay, as after a press whose split fails.
      {"no split",
       false,
       12,
       [](SplitToTabs& f) { f.backend.splits_succeed = false; },
       {}},
      {"no place",
       false,
       12,
       [](SplitToTabs& f) { f.backend.moves_before_succeed = false; },
       {"snapshot 7", "before 7 9000 12", "close 7 9000", "close 7 9001"}},
      {"no delete of a closed one",
       false,
       12,
       [](SplitToTabs& f) { f.store.fail_delete = true; },
       {"snapshot 7", "before 7 9000 12", "delete S1", "close 7 9000",
        "close 7 9001"}},
  };
  for (const Case& drop : cases) {
    SCOPED_TRACE(drop.what);
    SplitToTabs f;
    Lines want = drop.calls;
    if (drop.open) {
      f.Open();
    } else {
      f.WillOpen({9000, 9001});
      want.insert(want.begin(), opens.begin(), opens.end());
    }
    drop.fail(f);
    EXPECT_FALSE(f.DropSplit(drop.before));
    EXPECT_EQ(f.all, want);
    EXPECT_TRUE(f.Has("S1"));
    const BookmarkActions::Bindings bound =
        drop.open ? BookmarkActions::Bindings{{"S1", "s1"}}
                  : BookmarkActions::Bindings{};
    EXPECT_EQ(f.actions.SplitsOf(7), bound);
    EXPECT_EQ(f.store.split_bindings,
              drop.open ? (Saved{{"s1", "S1"}}) : Saved{});
    ASSERT_EQ(f.problems.size(), 1u);
    EXPECT_EQ(f.problems[0].find("https"), std::string::npos);
    EXPECT_EQ(f.problems[0].find("t-"), std::string::npos);
    if (drop.open) {
      // As before the drop: once its split is gone, the binding ends.
      f.actions.View(At(), SplitToTabs::Tabs(), "S");
      EXPECT_TRUE(f.actions.SplitsOf(7).empty());
    }
  }
}

// The press opened the split and the window's list does not have it yet: its
// pages are not opened a second time.
TEST(BookmarkActionsTest, ASplitBookmarkDroppedBeforeItsSplitIsListedStays) {
  SplitToTabs f;
  f.actions.Click(At(), f.tabs, "S1");
  f.Forget();
  EXPECT_FALSE(f.DropSplit(12));
  EXPECT_TRUE(f.all.empty());
  EXPECT_TRUE(f.Has("S1"));
  EXPECT_EQ(f.actions.SplitsOf(7).count("S1"), 1u);
}

// A split bookmark dropped in the pinned grid (Mac savePinnedSplitFromBookmark,
// BrowserState.swift:9920-9971). `Open` presses s: its split s1 of 9000 and
// 9001 is up, reported and bound to it.
struct SplitToGrid : PinFixture {
  void Open(bool horizontal = false) {
    actions.Click(At(), PinTabs(), "s");
    tabs = Plus(PinTabs(), Panes("s1", {9000, 9001}, 9001));
    splits = {Split({9000, 9001}, horizontal)};
    splits[0].id = "s1";
    actions.View(At(), tabs, "S");
    backend.calls.clear();
    store.calls.clear();
    pins.calls.clear();
  }
  bool DropSplit(const char* before) {
    return actions.MoveToPinned(At(), tabs, "s", before, splits);
  }
  std::vector<TabItem> tabs = PinTabs();
  std::vector<TabSplit> splits;
};

// One unit of the saved pages, not of what the panes show now; the open panes
// are its records' where they are.
TEST(BookmarkActionsTest, AnOpenSplitBookmarkMovedToTheGridIsAPinnedSplit) {
  SplitToGrid f;
  f.Open();
  Lines at_delete;
  f.store.on_delete = [&] { at_delete = f.backend.calls; };
  EXPECT_TRUE(f.DropSplit("P4"));
  EXPECT_EQ(f.pins.calls,
            (Lines{"unit P S vertical https://s1/ https://s2/ at 3"}));
  EXPECT_EQ(at_delete, (Lines{"tag 7 9000 G1", "tag 7 9001 G2"}));
  EXPECT_EQ(f.backend.calls, (Lines{"tag 7 9000 G1", "tag 7 9001 G2",
                                    "keep 7 9000", "keep 7 9001"}));
  EXPECT_EQ(f.store.calls, (Lines{"delete s"}));
  ASSERT_EQ(GuidsOf(f.pins.records), "P1 P2 P3 G1 G2 P4");
  EXPECT_EQ(f.pins.records[3].unit, (Lines{"G1", "G2"}));
  EXPECT_EQ(f.pins.records[3].title, "t-s");
  EXPECT_EQ(f.pins.records[4].title, "two");
  EXPECT_FALSE(f.Has("s"));
  EXPECT_TRUE(f.actions.SplitsOf(7).empty());
  EXPECT_TRUE(f.store.split_bindings.empty());
  EXPECT_TRUE(f.problems.empty());
  // Unpinned later, the panes are normal tabs: nothing gives them back.
  EXPECT_EQ(f.pinned.View(At(), f.tabs).cells[3].tab, 0);
}

TEST(BookmarkActionsTest, ASplitBookmarkMovedToTheGridGoesBeforeTheUnitNamed) {
  const struct {
    const char* before;
    const char* place;
  } places[] = {{"", ""}, {"P1", " at 0"}, {"P3", " at 1"}};
  for (const auto& place : places) {
    SplitToGrid f;
    f.Open();
    EXPECT_TRUE(f.DropSplit(place.before));
    EXPECT_EQ(f.pins.calls,
              (Lines{std::string("unit P S vertical https://s1/ https://s2/") +
                     place.place}));
  }
}

// The open split's layout wins over the saved one (:9928-9931); without one it
// is side by side. A pane without a title has its address for one (Mac
// BookmarkModel.swift:1056-1064).
TEST(BookmarkActionsTest, APinnedSplitOfABookmarkTakesTheLayoutShown) {
  const struct {
    bool open;
    bool stacked;
    const char* saved;
    const char* layout;
  } cases[] = {{true, true, "vertical", "horizontal"},
               {true, false, "horizontal", "vertical"},
               {false, false, "horizontal", "horizontal"},
               {false, false, "", "vertical"}};
  for (const auto& one : cases) {
    SCOPED_TRACE(std::string(one.saved) + (one.open ? " open" : " closed"));
    SplitToGrid f;
    for (BookmarkNode& node : f.store.Tree("S")) {
      if (node.guid == "s") {
        node.layout = one.saved;
        node.panes[0].title = "";
      }
    }
    if (one.open) {
      f.Open(one.stacked);
    }
    EXPECT_TRUE(f.DropSplit(""));
    ASSERT_EQ(f.pins.records.size(), 6u);
    EXPECT_EQ(f.pins.records[4].layout, one.layout);
    EXPECT_EQ(f.pins.records[5].title, "https://s2/");
  }
}

TEST(BookmarkActionsTest, AClosedSplitBookmarkMovedToTheGridOpensNothing) {
  SplitToGrid f;
  EXPECT_TRUE(f.DropSplit("P4"));
  EXPECT_EQ(f.pins.calls,
            (Lines{"unit P S vertical https://s1/ https://s2/ at 3"}));
  EXPECT_TRUE(f.backend.calls.empty());
  EXPECT_EQ(f.store.calls, (Lines{"delete s"}));
}

// A split that was put in a tab group while it was the bookmark's leaves it
// first (:9958-9959).
TEST(BookmarkActionsTest, AGroupedSplitOfABookmarkLeavesItsGroupToBePinned) {
  SplitToGrid f;
  f.Open();
  for (TabItem& tab : f.tabs) {
    if (tab.split_id == "s1") {
      tab.group_id = "g1";
    }
  }
  EXPECT_TRUE(f.DropSplit(""));
  EXPECT_EQ(
      f.backend.calls,
      (Lines{"group_remove 7 9000", "group_remove 7 9001", "tag 7 9000 G1",
             "tag 7 9001 G2", "keep 7 9000", "keep 7 9001"}));
  SplitToGrid stays;
  stays.Open();
  stays.tabs.back().group_id = "g1";
  stays.backend.removals_from_group_succeed = false;
  EXPECT_FALSE(stays.DropSplit(""));
  EXPECT_EQ(stays.backend.calls, (Lines{"group_remove 7 9001"}));
  EXPECT_TRUE(stays.pins.calls.empty());
  EXPECT_TRUE(stays.Has("s"));
  EXPECT_EQ(stays.problems.size(), 1u);
}

TEST(BookmarkActionsTest, ASplitBookmarkThatCannotBePinnedIsLeftAlone) {
  struct Case {
    const char* what;
    void (*spoil)(SplitToGrid&);
  };
  const Case cases[] = {
      {"more panes than a unit takes",
       [](SplitToGrid& f) {
         f.pins.max_unit_panes = 2;
         f.store.Tree("S") = {
             SplitMark("s", {"https://s1/", "https://s2/", "https://s3/"})};
       }},
      {"a pane was closed",
       [](SplitToGrid& f) {
         f.store.Tree("S") = {
             SplitMark("s", {"https://s1/", "https://s2/", "https://s3/"})};
         f.Open();
       }},
      {"a pane has a mark",
       [](SplitToGrid& f) {
         f.Open();
         f.tabs.back().tag = "other";
       }},
      {"the press's split is not listed yet",
       [](SplitToGrid& f) {
         f.actions.Click(At(), f.tabs, "s");
         f.backend.calls.clear();
         f.store.calls.clear();
       }},
      {"the split is in no list of splits",
       [](SplitToGrid& f) {
         f.Open();
         f.splits.clear();
       }},
  };
  for (const Case& one : cases) {
    SCOPED_TRACE(one.what);
    SplitToGrid f;
    one.spoil(f);
    EXPECT_FALSE(f.DropSplit(""));
    EXPECT_TRUE(f.pins.calls.empty());
    EXPECT_TRUE(f.backend.calls.empty());
    EXPECT_TRUE(f.store.calls.empty());
    EXPECT_TRUE(f.Has("s"));
  }
  SplitToGrid nowhere;
  nowhere.Open();
  EXPECT_FALSE(nowhere.DropSplit("nope"));
  EXPECT_TRUE(nowhere.pins.calls.empty());
  EXPECT_TRUE(nowhere.backend.calls.empty());
}

TEST(BookmarkActionsTest, ARefusedStepOfASplitsMoveToTheGridChangesNothing) {
  const std::string unit = "unit P S vertical https://s1/ https://s2/ at 3";
  struct Case {
    const char* what;
    void (*fail)(SplitToGrid&);
    bool made;
    Lines tags;
    Lines store;
  };
  const Case cases[] = {
      {"no unit",
       [](SplitToGrid& f) { f.pins.unit_succeeds = false; },
       false,
       {},
       {}},
      {"no second mark",
       [](SplitToGrid& f) {
         f.backend.on_call = [&f](const std::string& call) {
           f.backend.actions_succeed = call != "tag 7 9001 G2";
         };
       },
       true,
       {"tag 7 9000 G1", "tag 7 9001 G2", "tag 7 9000 "},
       {}},
      {"no delete",
       [](SplitToGrid& f) { f.store.fail_delete = true; },
       true,
       {"tag 7 9000 G1", "tag 7 9001 G2", "tag 7 9000 ", "tag 7 9001 "},
       {"delete s"}},
  };
  for (const Case& one : cases) {
    SCOPED_TRACE(one.what);
    SplitToGrid f;
    f.Open();
    one.fail(f);
    EXPECT_FALSE(f.DropSplit("P4"));
    EXPECT_EQ(f.pins.calls,
              one.made ? (Lines{unit, "remove unit G1"}) : (Lines{unit}));
    EXPECT_EQ(f.backend.calls, one.tags);  // No pane is kept loaded.
    EXPECT_EQ(f.store.calls, one.store);
    EXPECT_EQ(GuidsOf(f.pins.records), "P1 P2 P3 P4");
    EXPECT_TRUE(f.Has("s"));
    EXPECT_EQ(f.actions.SplitsOf(7), (BookmarkActions::Bindings{{"s", "s1"}}));
    EXPECT_EQ(f.store.split_bindings, (Saved{{"s1", "s"}}));
    EXPECT_TRUE(f.pinned.Binding(7, f.tabs).empty());
    ASSERT_EQ(f.problems.size(), 1u);
    EXPECT_EQ(f.problems[0].find("http"), std::string::npos);
    EXPECT_EQ(f.problems[0].find("t-"), std::string::npos);
  }
}

// The new records have no icons yet: the ones the panes show, seen before
// while the split was the bookmark's, are kept with them.
TEST(BookmarkActionsTest, APinnedSplitOfABookmarkTakesTheIconsItsPanesShow) {
  SplitToGrid f;
  f.Open();
  for (TabItem& tab : f.tabs) {
    if (tab.split_id == "s1") {
      tab.url = tab.id == 9000 ? "https://s1/" : "https://s2/";
      tab.favicon = 3;
      f.backend.favicons[tab.id] = SolidFavicon(16, 16, 5);
    }
  }
  const auto save = [&] {
    const PinnedView view = f.pinned.View(At(), f.tabs);
    f.pinned.SaveFavicons(
        At(), view,
        BookmarkActions::LiveIcons(f.actions.View(At(), view.normal, "S")));
  };
  save();
  EXPECT_TRUE(f.DropSplit(""));
  for (TabItem& tab : f.tabs) {
    if (tab.split_id == "s1") {
      tab.tag = tab.id == 9000 ? "G1" : "G2";
    }
  }
  save();
  EXPECT_EQ(f.pins.favicons.count("G1"), 1u);
  EXPECT_EQ(f.pins.favicons.count("G2"), 1u);
}

// A cell dropped in the section (Mac movePinnedTabOut(pinnedGuid:toBookmark:
// index:), BrowserState.swift:9343-9399). P1 is open at another address than
// its saved one, P2 with P3 is a pinned split, P4 is closed, P5 has no address,
// P6's tab is a pane of a split, P7's in a tab group.
struct PinToMarks : Fixture {
  PinToMarks() {
    store.Tree("S") = {Mark("c", "", "https://c/"), Folder("f", ""),
                       Mark("b", "f", "https://b/")};
    for (const char* guid : {"P1", "P2", "P3", "P4", "P5", "P6", "P7"}) {
      PinRecord r;
      r.guid = guid;
      r.url =
          guid == std::string("P5") ? "" : std::string("https://") + guid + "/";
      r.title = std::string("t-") + guid;
      pins.records.push_back(r);
    }
    for (const size_t pane : {1, 2}) {
      pins.records[pane].unit = {"P2", "P3"};
      pins.records[pane].layout = "vertical";
    }
    backend.favicons[21] = SolidFavicon(16, 16, 5);
    pins.favicons["P4"] = SolidFavicon(16, 16, 9);
    actions.SetProblemSink(
        [this](const std::string& line) { problems.push_back(line); });
    pinned.SetProblemSink(
        [this](const std::string& line) { problems.push_back(line); });
    // As the window does before anything can be dragged: the cells' own icons
    // are looked up, the open ones kept loaded.
    pinned.KeepLoaded(At(), pinned.View(At(), Tabs()));
    backend.calls.clear();
    pins.calls.clear();
  }
  static std::vector<TabItem> Tabs() {
    std::vector<TabItem> tabs = {
        Tab(20, "https://n/"),
        Tab(21, " https://P1/x ", "P1", true, "Page"),
        Tab(26, "https://P6/", "P6"),
        Tab(27, "https://P7/", "P7"),
    };
    tabs[2].split_id = "split";
    tabs[3].group_id = "group";
    return tabs;
  }
  bool Drop(const char* guid, const char* parent, const char* before) {
    return actions.MovePinToBookmarks(At(), Tabs(), guid, parent, before);
  }
  bool Pinned(const std::string& guid) {
    return std::ranges::count(pins.records, guid, &PinRecord::guid) == 1;
  }
  std::vector<std::string> problems;
};

// The address is the open page's, the title the saved one. The record goes
// last, and only then is its tab no longer kept loaded.
TEST(BookmarkActionsTest, ADroppedCellBecomesABookmarkAndItsTabTheRows) {
  PinToMarks f;
  Lines at_remove;
  f.pins.on_remove = [&] { at_remove = f.backend.calls; };
  EXPECT_TRUE(f.Drop("P1", "", "c"));
  EXPECT_EQ(f.store.calls, (Lines{"create S [] https://P1/x | t-P1 +icon",
                                  "move B1 [] before c"}));
  EXPECT_EQ(at_remove, (Lines{"favicon 7 21", "tag 7 21 B1"}));
  EXPECT_EQ(f.backend.calls,
            (Lines{"favicon 7 21", "tag 7 21 B1", "unkeep 7 21"}));
  EXPECT_EQ(f.pins.calls, (Lines{"remove P1"}));
  EXPECT_FALSE(f.Pinned("P1"));
  EXPECT_TRUE(f.problems.empty());
}

TEST(BookmarkActionsTest, ADroppedCellAtTheEndOfAFolderIsNotPlacedAgain) {
  for (const char* parent : {"f", ""}) {
    SCOPED_TRACE(parent);
    PinToMarks f;
    EXPECT_TRUE(f.Drop("P1", parent, ""));
    EXPECT_EQ(f.store.calls, (Lines{std::string("create S [") + parent +
                                    "] https://P1/x | t-P1 +icon"}));
    EXPECT_FALSE(f.Pinned("P1"));
  }
}

TEST(BookmarkActionsTest, AClosedCellsBookmarkHasTheSavedPageAndIcon) {
  PinToMarks f;
  EXPECT_TRUE(f.Drop("P4", "", ""));
  EXPECT_EQ(f.store.calls, (Lines{"create S [] https://P4/ | t-P4 +icon"}));
  EXPECT_EQ(f.pins.calls, (Lines{"remove P4"}));
  EXPECT_TRUE(f.backend.calls.empty());
}

TEST(BookmarkActionsTest, ACellThatCannotBeABookmarkIsLeftAsItIs) {
  struct Case {
    const char* what;
    const char* guid;
    const char* parent;
    const char* before;
  };
  const Case cases[] = {
      {"no record", "zz", "", ""},
      {"no address", "P5", "", ""},
      {"its tab is a split's pane", "P6", "", ""},
      {"its tab is in a group", "P7", "", ""},
      {"an unknown folder", "P1", "nope", ""},
      {"a bookmark as the folder", "P1", "c", ""},
      {"before a row of another folder", "P1", "", "b"},
  };
  const auto refused = [](PinToMarks& f, const Case& drop) {
    EXPECT_FALSE(f.Drop(drop.guid, drop.parent, drop.before));
    EXPECT_TRUE(f.store.calls.empty());
    EXPECT_TRUE(f.pins.calls.empty());
    EXPECT_TRUE(f.backend.calls.empty());
  };
  for (const Case& drop : cases) {
    SCOPED_TRACE(drop.what);
    PinToMarks f;
    refused(f, drop);
  }
  const Case fine = {"", "P1", "", ""};
  PinToMarks no_marks;
  no_marks.store.usable = false;
  refused(no_marks, fine);
  PinToMarks no_pins;
  no_pins.pins.usable = false;
  refused(no_pins, fine);
  // The open page has no address yet.
  PinToMarks blank;
  EXPECT_FALSE(blank.actions.MovePinToBookmarks(
      At(), {Tab(21, " ", "P1", true)}, "P1", "", ""));
  EXPECT_TRUE(blank.store.calls.empty());
  BookmarkActions none(&blank.backend, nullptr, &blank.pinned);
  EXPECT_FALSE(none.MovePinToBookmarks(At(), PinToMarks::Tabs(), "P1", "", ""));
  EXPECT_TRUE(blank.pins.calls.empty());
}

// Each refused step takes the ones before it back and is told in one line.
TEST(BookmarkActionsTest, ADroppedCellWhoseBookmarkFailsStaysACell) {
  const auto check = [](PinToMarks& f, const char* guid, const Lines& writes,
                        const Lines& marks, const Lines& pins) {
    const std::vector<BookmarkNode> before = f.store.Tree("S");
    const std::vector<PinRecord> records = f.pins.records;
    EXPECT_FALSE(f.Drop(guid, "", "c"));
    EXPECT_EQ(f.store.calls, writes);
    EXPECT_EQ(f.backend.calls, marks);
    EXPECT_EQ(f.pins.calls, pins);
    EXPECT_EQ(f.store.Tree("S"), before);
    EXPECT_EQ(f.pins.records, records);
    ASSERT_EQ(f.problems.size(), 1u);
    EXPECT_EQ(f.problems[0].find("http"), std::string::npos);
    EXPECT_EQ(f.problems[0].find("t-"), std::string::npos);
  };
  const std::string create = "create S [] https://P1/x | t-P1 +icon";
  const std::string closed = "create S [] https://P4/ | t-P4 +icon";
  const std::string move = "move B1 [] before c";
  const std::string icon = "favicon 7 21";
  {
    SCOPED_TRACE("the bookmark is refused");
    PinToMarks f;
    f.store.fail_bookmarks = true;
    check(f, "P1", {create}, {icon}, {});
  }
  {
    SCOPED_TRACE("its place is refused");
    PinToMarks f;
    f.store.fail_move = true;
    check(f, "P1", {create, move, "delete B1"}, {icon}, {});
  }
  {
    SCOPED_TRACE("the mark is refused");
    PinToMarks f;
    f.backend.on_call = [&f](const std::string& call) {
      f.backend.actions_succeed = !call.starts_with("tag ");
    };
    check(f, "P1", {create, move, "delete B1"}, {icon, "tag 7 21 B1"}, {});
  }
  {
    SCOPED_TRACE("the record stays");
    PinToMarks f;
    f.pins.remove_succeeds = false;
    check(f, "P1", {create, move, "delete B1"},
          {icon, "tag 7 21 B1", "tag 7 21 P1"}, {"remove P1"});
    // Its tab is the cell's as before.
    EXPECT_EQ(f.pinned.View(At(), PinToMarks::Tabs()).cells[0].tab, 21);
  }
  {
    SCOPED_TRACE("a closed cell's record stays");
    PinToMarks f;
    f.pins.remove_succeeds = false;
    check(f, "P4", {closed, move, "delete B1"}, {}, {"remove P4"});
  }
}

// Until the framework reports the new mark the Browser's tabs still carry the
// removed record's: the tab is the row's all the same, and no orphan, whose
// mark would be cleared.
TEST(BookmarkActionsTest, ADroppedCellsTabIsTheRowsBeforeItsMarkIsReported) {
  PinToMarks f;
  f.pinned.SetMarkClaim([&f](const std::string& mark) {
    return std::ranges::count(f.store.Tree("S"), mark, &BookmarkNode::guid) > 0;
  });
  EXPECT_TRUE(f.Drop("P1", "", "c"));
  std::vector<TabItem> tabs = PinToMarks::Tabs();
  for (const char* mark : {"P1", "B1", "P1"}) {
    SCOPED_TRACE(mark);
    tabs[1].tag = mark;
    const PinnedView view = f.pinned.View(At(), tabs);
    EXPECT_EQ(std::ranges::count(view.orphans, 21), 0);
    const BookmarkView marks = f.actions.View(At(), view.normal, "S");
    ASSERT_FALSE(marks.section.rows.empty());
    EXPECT_EQ(marks.section.rows[0].node.guid, "B1");
    EXPECT_EQ(marks.section.rows[0].tab, 21);
    EXPECT_EQ(std::ranges::count(marks.normal, 21, &TabItem::id), 0);
  }
  // Freed of the bookmark: a normal tab.
  tabs[1].tag = "";
  const PinnedView view = f.pinned.View(At(), tabs);
  EXPECT_EQ(std::ranges::count(f.actions.View(At(), view.normal, "S").normal,
                               21, &TabItem::id),
            1);
}

TEST(BookmarkActionsTest, ADroppedCellsTabIsNotUnkeptWithTheSettingOff) {
  PinToMarks f;
  f.pinned.SetKeepPinnedTabsLoaded(false);
  f.backend.calls.clear();
  EXPECT_TRUE(f.Drop("P1", "", ""));
  EXPECT_EQ(f.backend.calls, (Lines{"favicon 7 21", "tag 7 21 B1"}));
}

// A pinned split's cell dropped in the section (Mac savePinnedSplitAsBookmark,
// BrowserState.swift:9410-9496): `count` panes U1, U2..., stored side by side,
// then the pinned tab P. Tab 20 is a normal one.
struct PinnedSplitToMarks : Fixture {
  explicit PinnedSplitToMarks(size_t count = 2) {
    store.Tree("S") = {Mark("c", "", "https://c/"), Folder("f", ""),
                       Mark("b", "f", "https://b/")};
    for (size_t i = 1; i <= count; ++i) {
      unit.push_back("U" + std::to_string(i));
    }
    for (const std::string& guid : unit) {
      PinRecord r;
      r.guid = guid;
      r.url = "https://" + guid + "/";
      r.title = "t-" + guid;
      r.unit = unit;
      r.layout = "vertical";
      pins.records.push_back(r);
    }
    PinRecord single;
    single.guid = "P";
    single.url = "https://P/";
    pins.records.push_back(single);
    actions.SetProblemSink(
        [this](const std::string& line) { problems.push_back(line); });
    pinned.SetProblemSink(
        [this](const std::string& line) { problems.push_back(line); });
    pinned.SetMarkClaim([this](const std::string& mark) {
      return std::ranges::count(store.Tree("S"), mark, &BookmarkNode::guid) > 0;
    });
  }
  // Tab 30 + n is the pane Un, on another page than the saved one.
  void Open(const std::vector<int32_t>& panes) {
    for (const int32_t id : panes) {
      const std::string guid = "U" + std::to_string(id - 30);
      const std::string url = " https://" + guid + "/x ";
      tabs.push_back(
          Tab(id, url.c_str(), guid.c_str(), id == panes.back(), "Page"));
      backend.favicons[id] = SolidFavicon(16, 16, 5);
    }
  }
  // The open panes are the split "sp", in the slot order `slots`.
  void Join(const std::vector<int32_t>& slots, bool stacked = false) {
    splits = {Split(slots, stacked)};
    for (TabItem& tab : tabs) {
      if (std::ranges::count(slots, tab.id) > 0) {
        tab.split_id = "sp";
      }
    }
  }
  // As the window does before anything can be dragged.
  void Settle() {
    pinned.KeepLoaded(At(), pinned.View(At(), tabs));
    actions.View(At(), tabs, "S");
    backend.calls.clear();
    store.calls.clear();
  }
  bool Drop(const char* parent = "", const char* before = "") {
    return actions.MovePinToBookmarks(At(), tabs, "U1", parent, before, splits);
  }
  TabItem& Pane(int32_t id) {
    return *std::ranges::find(tabs, id, &TabItem::id);
  }
  std::vector<std::string> unit;
  std::vector<TabItem> tabs = {Tab(20, "https://n/")};
  std::vector<TabSplit> splits;
  std::vector<std::string> problems;
};

// The live split's order and layout win over the stored ones (:9417-9432). The
// titles are the saved ones, the addresses the open pages'.
TEST(BookmarkActionsTest, AnOpenPinnedSplitBecomesOneBookmarkOpenAsThatSplit) {
  struct Case {
    std::vector<int32_t> slots;
    std::string pages;
  };
  const std::string u1 = "https://U1/x | t-U1";
  const std::string u2 = "https://U2/x | t-U2";
  const std::string u3 = "https://U3/x | t-U3";
  const std::string u4 = "https://U4/x | t-U4";
  const Case cases[] = {
      {{32, 31}, u2 + " + " + u1},
      {{31, 32, 33}, u1 + " + " + u2 + " + " + u3},
      {{34, 31, 32, 33}, u4 + " + " + u1 + " + " + u2 + " + " + u3},
  };
  for (const Case& drop : cases) {
    const size_t count = drop.slots.size();
    SCOPED_TRACE(count);
    PinnedSplitToMarks f(count);
    std::vector<int32_t> panes = drop.slots;
    std::ranges::sort(panes);
    f.Open(panes);
    f.Join(drop.slots, /*stacked=*/true);
    f.Settle();
    EXPECT_TRUE(f.Drop("", "c"));
    EXPECT_EQ(f.store.calls,
              (Lines{"split S [] " + drop.pages + " horizontal +icon",
                     "move B1 [] before c"}));
    EXPECT_EQ(f.pins.calls, (Lines{"remove unit U1"}));
    EXPECT_EQ(GuidsOf(f.pins.records), "P");
    // Each mark is cleared, then no pane is kept loaded; no page is opened,
    // closed, moved or selected.
    Lines calls = {"favicon 7 " + std::to_string(drop.slots[0])};
    for (const int32_t pane : panes) {
      calls.push_back("tag 7 " + std::to_string(pane) + " ");
    }
    for (const int32_t pane : panes) {
      calls.push_back("unkeep 7 " + std::to_string(pane));
    }
    EXPECT_EQ(f.backend.calls, calls);
    EXPECT_EQ(f.store.split_bindings, (Saved{{"sp", "B1"}}));
    EXPECT_TRUE(f.problems.empty());
  }
}

// Until the framework reports the cleared marks the Browser's tabs still carry
// the removed records': no pane is moved and the row keeps its split.
TEST(BookmarkActionsTest,
     APinnedSplitsPanesStayPutBeforeTheirMarksAreReported) {
  PinnedSplitToMarks f;
  f.Open({31, 32});
  f.Join({31, 32});
  f.Settle();
  EXPECT_TRUE(f.Drop());
  f.backend.calls.clear();
  for (const bool reported : {false, true, false}) {
    SCOPED_TRACE(reported);
    f.Pane(31).tag = reported ? "" : "U1";
    f.Pane(32).tag = reported ? "" : "U2";
    const PinnedView view = f.pinned.View(At(), f.tabs);
    const BookmarkView marks = f.actions.View(At(), view.normal, "S");
    f.pinned.ClearOrphans(At(), view);
    f.pinned.KeepLoaded(At(), view);
    for (const std::string& call : f.backend.calls) {
      EXPECT_FALSE(call.starts_with("toend") || call.starts_with("keep"))
          << call;
    }
    const BookmarkRow row = RowOf(marks, "B1");
    EXPECT_EQ(row.tab, 31);
    EXPECT_TRUE(row.active);
    ASSERT_EQ(marks.normal.size(), 1u);
    EXPECT_EQ(marks.normal[0].id, 20);
  }
  EXPECT_EQ(f.store.split_bindings, (Saved{{"sp", "B1"}}));
}

TEST(BookmarkActionsTest, AClosedPinnedSplitsBookmarkHasItsSavedPages) {
  for (const char* layout : {"vertical", "horizontal"}) {
    SCOPED_TRACE(layout);
    PinnedSplitToMarks f(3);
    for (size_t i = 0; i < 3; ++i) {
      f.pins.records[i].layout = layout;
    }
    f.pins.records[2].title = "t-U1";  // Repeats the first: not kept.
    f.pins.favicons["U1"] = SolidFavicon(16, 16, 9);
    f.Settle();
    EXPECT_TRUE(f.Drop("f"));
    EXPECT_EQ(f.store.calls,
              (Lines{std::string("split S [f] https://U1/ | t-U1 + https://U2/ "
                                 "| t-U2 + https://U3/ |  ") +
                     layout + " +icon"}));
    EXPECT_EQ(f.pins.calls, (Lines{"remove unit U1"}));
    EXPECT_TRUE(f.backend.calls.empty());
    EXPECT_TRUE(f.store.split_bindings.empty());
  }
}

// Open but in no split of all of them, they are made one first, as a press on
// the cell makes it, and the page the user is on stays in front (:9478-9485).
TEST(BookmarkActionsTest, AnOpenPinnedSplitInPiecesIsJoinedFirst) {
  PinnedSplitToMarks apart;
  apart.pins.records[0].layout = apart.pins.records[1].layout = "horizontal";
  apart.Open({31, 32});
  apart.Settle();
  EXPECT_TRUE(apart.Drop());
  EXPECT_EQ(apart.store.calls, (Lines{"split S [] https://U1/x | t-U1 + "
                                      "https://U2/x | t-U2 horizontal +icon"}));
  EXPECT_EQ(apart.backend.calls,
            (Lines{"favicon 7 31", "split 7 32 31", "layout 7 s1 horizontal",
                   "tag 7 31 ", "tag 7 32 ", "unkeep 7 31", "unkeep 7 32"}));
  EXPECT_EQ(apart.store.split_bindings, (Saved{{"s1", "B1"}}));

  PinnedSplitToMarks out(3);
  out.Open({31, 32, 33});
  out.Join({31, 33}, /*stacked=*/true);
  out.Settle();
  EXPECT_TRUE(out.Drop());
  EXPECT_EQ(out.store.calls,
            (Lines{"split S [] https://U1/x | t-U1 + https://U2/x | t-U2 + "
                   "https://U3/x | t-U3 horizontal +icon"}));
  EXPECT_EQ(std::ranges::count(out.backend.calls, "join 7 sp 32 1"), 1);
  EXPECT_EQ(out.store.split_bindings, (Saved{{"sp", "B1"}}));
}

// A split still there keeps its own order, the others join it at the grid's
// slots: the bookmark is saved in the order the split then has.
TEST(BookmarkActionsTest, APinnedSplitJoinedOutOfOrderIsSavedAsItStands) {
  PinnedSplitToMarks f(3);
  f.Open({31, 32, 33});
  f.Join({33, 31});
  f.Settle();
  EXPECT_TRUE(f.Drop());
  EXPECT_EQ(std::ranges::count(f.backend.calls, "join 7 sp 32 1"), 1);
  EXPECT_EQ(f.store.calls,
            (Lines{"split S [] https://U3/x | t-U3 + https://U2/x | t-U2 + "
                   "https://U1/x | t-U1 vertical +icon"}));
}

// Joining shows a pane; the drop does not change the page in front.
TEST(BookmarkActionsTest, AJoinedPinnedSplitLeavesAnotherTabInFront) {
  for (const bool pieces : {false, true}) {
    SCOPED_TRACE(pieces);
    PinnedSplitToMarks f(3);
    f.Open({31, 32, 33});
    if (pieces) {
      f.Join({31, 32});
    }
    f.Pane(33).active = false;
    f.Pane(20).active = true;
    f.Settle();
    EXPECT_TRUE(f.Drop());
    const Lines& calls = f.backend.calls;
    EXPECT_EQ(std::ranges::count(calls, "activate 7 20"), 1);
    EXPECT_GT(std::ranges::find(calls, "activate 7 20"),
              std::ranges::find_if(calls, [](const std::string& call) {
                return call.starts_with("join");
              }));
  }
}

// The Browser's list says nothing of the split until the framework reports it:
// the row's binding is there when it does.
TEST(BookmarkActionsTest, AJustJoinedPinnedSplitIsTheRowsOnceReported) {
  PinnedSplitToMarks f;
  f.Open({31, 32});
  f.Settle();
  EXPECT_TRUE(f.Drop());
  f.backend.calls.clear();
  for (const bool reported : {false, true}) {
    SCOPED_TRACE(reported);
    if (reported) {
      for (const int32_t pane : {31, 32}) {
        f.Pane(pane).tag = "";
        f.Pane(pane).split_id = "s1";
      }
    }
    const PinnedView view = f.pinned.View(At(), f.tabs);
    const BookmarkView marks = f.actions.View(At(), view.normal, "S");
    f.pinned.ClearOrphans(At(), view);
    f.pinned.KeepLoaded(At(), view);
    EXPECT_TRUE(std::ranges::none_of(
        f.backend.calls,
        [](const std::string& call) { return call.starts_with("toend"); }));
    if (reported) {
      EXPECT_EQ(RowOf(marks, "B1").tab, 31);
      EXPECT_EQ(marks.normal.size(), 1u);
    }
  }
}

// Joined, then refused: the split made stays, the rest is as before.
TEST(BookmarkActionsTest, ARefusalAfterTheJoinKeepsThePinnedSplit) {
  PinnedSplitToMarks f;
  f.Open({31, 32});
  f.Settle();
  f.pins.remove_refused = {"U1"};
  const std::vector<BookmarkNode> before = f.store.Tree("S");
  EXPECT_FALSE(f.Drop());
  EXPECT_EQ(f.backend.calls,
            (Lines{"favicon 7 31", "split 7 32 31", "tag 7 31 ", "tag 7 32 ",
                   "tag 7 31 U1", "tag 7 32 U2"}));
  EXPECT_EQ(f.store.Tree("S"), before);
  EXPECT_TRUE(f.store.split_bindings.empty());
}

TEST(BookmarkActionsTest, APinnedSplitThatCannotBeJoinedStaysPinned) {
  for (const size_t count : {2, 3}) {
    SCOPED_TRACE(count);
    PinnedSplitToMarks f(count);
    f.Open(count == 2 ? std::vector<int32_t>{31, 32}
                      : std::vector<int32_t>{31, 32, 33});
    f.Settle();
    (count == 2 ? f.backend.splits_succeed : f.backend.joins_succeed) = false;
    const std::vector<BookmarkNode> before = f.store.Tree("S");
    EXPECT_FALSE(f.Drop());
    EXPECT_EQ(f.store.Tree("S"), before);
    EXPECT_TRUE(f.store.split_bindings.empty());
    EXPECT_TRUE(f.pins.calls.empty());
    EXPECT_TRUE(
        std::ranges::none_of(f.backend.calls, [](const std::string& call) {
          return call.starts_with("tag") || call.starts_with("unkeep");
        }));
    EXPECT_EQ(f.problems.size(), 1u);
  }
}

// Nothing that is open is lost: the open panes are normal tabs where they are.
TEST(BookmarkActionsTest, APartlyOpenPinnedSplitsBookmarkIsClosed) {
  PinnedSplitToMarks f(3);
  f.Open({31, 33});
  f.Join({31, 33});
  f.Settle();
  EXPECT_TRUE(f.Drop());
  EXPECT_EQ(f.store.calls,
            (Lines{"split S [] https://U1/x | t-U1 + https://U2/ | t-U2 + "
                   "https://U3/x | t-U3 vertical +icon"}));
  EXPECT_EQ(f.backend.calls, (Lines{"favicon 7 31", "tag 7 31 ", "tag 7 33 ",
                                    "unkeep 7 31", "unkeep 7 33"}));
  EXPECT_EQ(f.pins.calls, (Lines{"remove unit U1"}));
  EXPECT_TRUE(f.store.split_bindings.empty());
  f.Pane(31).tag = f.Pane(33).tag = "";
  const BookmarkView view =
      f.actions.View(At(), f.pinned.View(At(), f.tabs).normal, "S");
  EXPECT_EQ(view.normal.size(), 3u);
  EXPECT_EQ(RowOf(view, "B1").tab, 0);
}

TEST(BookmarkActionsTest, APinnedSplitThatCannotBeABookmarkIsLeftAsItIs) {
  struct Case {
    const char* what;
    void (*spoil)(PinnedSplitToMarks&);
    const char* parent = "";
    const char* before = "";
  };
  const auto nothing = [](PinnedSplitToMarks&) {};
  const Case cases[] = {
      {"an open pane without an address",
       [](PinnedSplitToMarks& f) { f.Pane(32).url = " "; }},
      {"a closed pane without an address",
       [](PinnedSplitToMarks& f) {
         std::erase_if(f.tabs, [](const TabItem& tab) { return tab.id == 32; });
         f.pins.records[1].url = "";
       }},
      {"a pane in a tab group",
       [](PinnedSplitToMarks& f) { f.Pane(32).group_id = "g"; }},
      {"a split with another tab",
       [](PinnedSplitToMarks& f) { f.Join({31, 32, 20}); }},
      {"a split that is not listed",
       [](PinnedSplitToMarks& f) { f.splits.clear(); }},
      {"a unit that is not whole",
       [](PinnedSplitToMarks& f) {
         f.pins.records.erase(f.pins.records.begin() + 1);
       }},
      {"stores that are not open",
       [](PinnedSplitToMarks& f) { f.pins.usable = false; }},
      {"an unknown folder", nothing, "nope"},
      {"before a row of another folder", nothing, "", "b"},
  };
  for (const Case& drop : cases) {
    SCOPED_TRACE(drop.what);
    PinnedSplitToMarks f;
    f.Open({31, 32});
    f.Join({31, 32});
    f.Settle();
    drop.spoil(f);
    EXPECT_FALSE(f.Drop(drop.parent, drop.before));
    EXPECT_TRUE(f.store.calls.empty());
    EXPECT_TRUE(f.pins.calls.empty());
    EXPECT_TRUE(f.backend.calls.empty());
  }
  // Two pairs of one unit of four: no call makes one split of them.
  PinnedSplitToMarks pairs(4);
  pairs.Open({31, 32, 33, 34});
  pairs.Join({31, 32});
  pairs.Settle();
  TabSplit other = Split({33, 34});
  other.id = "s2";
  pairs.splits.push_back(other);
  pairs.Pane(33).split_id = pairs.Pane(34).split_id = "s2";
  EXPECT_FALSE(pairs.Drop());
  EXPECT_TRUE(pairs.store.calls.empty());
  EXPECT_TRUE(pairs.backend.calls.empty());
}

TEST(BookmarkActionsTest, ARefusedStepOfAPinnedSplitsDropChangesNothing) {
  struct Case {
    const char* what;
    void (*fail)(PinnedSplitToMarks&);
    Lines tags;
    Lines pins;
  };
  const Case cases[] = {
      {"no bookmark",
       [](PinnedSplitToMarks& f) { f.store.fail_bookmarks = true; },
       {},
       {}},
      {"no place",
       [](PinnedSplitToMarks& f) { f.store.fail_move = true; },
       {},
       {}},
      {"a mark that stays",
       [](PinnedSplitToMarks& f) {
         f.backend.on_call = [&f](const std::string& call) {
           f.backend.actions_succeed = call != "tag 7 32 ";
         };
       },
       {"tag 7 31 ", "tag 7 32 ", "tag 7 31 U1"},
       {}},
      {"records that stay",
       [](PinnedSplitToMarks& f) { f.pins.remove_refused = {"U1"}; },
       {"tag 7 31 ", "tag 7 32 ", "tag 7 31 U1", "tag 7 32 U2"},
       {"remove unit U1"}},
  };
  for (const Case& one : cases) {
    SCOPED_TRACE(one.what);
    PinnedSplitToMarks f;
    f.Open({31, 32});
    f.Join({31, 32});
    f.Settle();
    const std::vector<BookmarkNode> before = f.store.Tree("S");
    const std::vector<PinRecord> records = f.pins.records;
    one.fail(f);
    EXPECT_FALSE(f.Drop("", "c"));
    Lines calls = {"favicon 7 31"};
    calls.insert(calls.end(), one.tags.begin(), one.tags.end());
    EXPECT_EQ(f.backend.calls, calls);
    EXPECT_EQ(f.pins.calls, one.pins);
    EXPECT_EQ(f.store.Tree("S"), before);
    EXPECT_EQ(f.pins.records, records);
    EXPECT_TRUE(f.store.split_bindings.empty());
    ASSERT_EQ(f.problems.size(), 1u);
    EXPECT_NE(f.problems[0].find("the dropped pinned split stays pinned"),
              std::string::npos);
    EXPECT_EQ(f.problems[0].find("http"), std::string::npos);
  }
}

}  // namespace

}  // namespace phi_client
