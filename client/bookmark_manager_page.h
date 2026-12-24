// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#ifndef CLIENT_BOOKMARK_MANAGER_PAGE_H_
#define CLIENT_BOOKMARK_MANAGER_PAGE_H_

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "client/bookmark_manager_page_json.h"
#include "client/bookmark_store.h"

namespace phi_client {

// What the Bookmarks page needs of the shell, so that BookmarkManagerPages
// can be tested without it. UI thread; every call may re-enter.
class BookmarkManagerHost {
 public:
  virtual ~BookmarkManagerHost() = default;
  // The bookmarks of the Space the tab of `panel` is in now (Mac
  // BookmarkManagementScope.swift:24-30), parents before their children and
  // siblings in order; none without a usable store or a known Space.
  virtual std::vector<BookmarkNode> Nodes(int32_t panel) = 0;
  // That Space's name and icon while the page shows them beside its heading:
  // with more than one Space that is neither incognito nor an agent's (Mac
  // BookmarkManagerViewController.swift:489-502). nullopt otherwise.
  virtual std::optional<BookmarkManagerSpace> Space(int32_t panel) = 0;
  // The folders that are open in the sidebar, of every Space.
  virtual std::set<std::string> ExpandedFolders() = 0;
  virtual bool SetFolderExpanded(const std::string& guid, bool expanded) = 0;
  // A folder was opened or closed in a page: the sidebar shows it too (Mac
  // BookmarkManagerViewController.swift:1558-1564, one state for both). The
  // host calls OnBookmarksChanged, which answers the page.
  virtual void OnFoldersChanged() = 0;
  // A press on the bookmark's row in the sidebar of `panel`'s tab, a split
  // bookmark's too: its tab or split is gone to, or its page opens bound to
  // it (Mac BookmarkManagerViewController.swift:688, openBookmark). `guid` is
  // a bookmark of that Space.
  virtual void Open(int32_t panel, const std::string& guid) = 0;
  // Its page, or a split bookmark's as a split, in a new tab bound to nothing
  // (Mac BookmarkManagerViewController.swift:1064-1075).
  virtual void OpenInNewTab(int32_t panel, const BookmarkNode& bookmark) = 0;
  // The name typed for a folder, or for a bookmark that is no split, of that
  // Space (Mac BookmarkManagerViewController.swift:1526-1533): written
  // trimmed, not when it is empty or the saved one. After a write the host
  // calls OnBookmarksChanged; so it does for the two below.
  virtual void Rename(int32_t panel,
                      const std::string& guid,
                      const std::string& typed) = 0;
  // The address typed for a bookmark that is no split (Mac
  // BookmarkManagerViewController.swift:1540-1552): written when it is one
  // and another than the saved; the bookmark's tab loads it.
  virtual void SetUrl(int32_t panel,
                      const std::string& guid,
                      const std::string& typed) = 0;
  // A folder with the default name in the folder `parent` ("" = the top
  // level), which opens, in front of its child `before` or, when that is "",
  // last (Mac BookmarkManagerViewController.swift:654-674). The new guid, ""
  // when none was made.
  virtual std::string NewFolder(int32_t panel,
                                const std::string& parent,
                                const std::string& before) = 0;
  // The bookmark editor the sidebar opens, in the window that shows the page,
  // for a bookmark that is no split (Mac BookmarkManagerViewController.swift:
  // 1201-1220).
  virtual void OpenEditor(int32_t panel, const std::string& guid) = 0;
  // Deletes the rows, a folder with what is in it, and closes the tabs open
  // for them (Mac BookmarkModel.swift:827-833). One that is gone is skipped.
  virtual void Delete(int32_t panel, const std::vector<std::string>& guids) = 0;
  // Asks in the window that shows the page whether to delete (Mac
  // BookmarkManagerViewController.swift:1324-1366). `confirmed` runs only on
  // a yes, later: the page may be gone by then.
  virtual void AskDelete(int32_t panel, std::function<void()> confirmed) = 0;
};

// The client's half of the Bookmarks page (chrome://phi-shell/bookmarks.html):
// the channel between each open page and the bookmarks of its tab's Space. Of
// each page it keeps the tree sent last, to send only what differs from it. A
// page panel's id names its page.
class BookmarkManagerPages {
 public:
  using Post = std::function<void(const std::string& json)>;

  // `host` outlives this.
  explicit BookmarkManagerPages(BookmarkManagerHost* host);
  BookmarkManagerPages(const BookmarkManagerPages&) = delete;
  BookmarkManagerPages& operator=(const BookmarkManagerPages&) = delete;

  // `post` reaches the page until it is removed.
  void AddPage(int32_t panel, Post post);
  // The page is gone: every later message of it is dropped.
  void RemovePage(int32_t panel);
  bool HasPage(int32_t panel) const { return pages_.contains(panel); }

  // The page said chrome.send('ready') (again after a reload): it is sent
  // where its icons are and the tree.
  void OnPageReady(int32_t panel);
  // The bookmarks, the open folders or the Spaces may have changed (Mac
  // BookmarkManagerViewController.swift:464-477): each ready page whose tree
  // is another one now is sent it. Asks the host nothing without a ready page.
  void OnBookmarksChanged();
  // A favicon may have arrived in the Browser of `panel`'s tab: its page asks
  // again for the icons it has not got.
  void OnIconsReady(int32_t panel);
  // A message the page sent (chrome.send('phi', [json])). What is not one of
  // the page's messages is dropped, and so is one before the page is ready.
  void OnPageMessage(int32_t panel, std::string_view json);

 private:
  struct Tree {
    std::vector<BookmarkManagerRow> rows;
    std::optional<BookmarkManagerSpace> space;

    friend bool operator==(const Tree&, const Tree&) = default;
  };
  struct Page {
    Post post;
    bool ready = false;
    // Raised with every bookmarks_icons.
    int icon_epoch = 0;
    // The tree the page shows; nullopt before the first.
    std::optional<Tree> sent;
  };

  // A new folder, whose name the page then edits: its row is there first
  // (Mac BookmarkManagerViewController.swift:632-646).
  void MakeFolder(int32_t panel,
                  const std::string& parent,
                  const std::string& before);
  // Deletes `rows`, none of them inside another: one bookmark at once; a
  // folder, or more than one row, after a question (Mac
  // BookmarkManagerViewController.swift:1313-1367).
  void DeleteRows(int32_t panel, const std::vector<BookmarkNode>& rows);
  Tree TreeOf(int32_t panel);
  // Sends a ready page its tree when it is not the one it shows.
  void PostTree(int32_t panel);

  BookmarkManagerHost* const host_;
  std::map<int32_t, Page> pages_;
};

// The title a row shows (Mac BookmarkManagerCellView.swift:403-412): the
// saved one without the white space around it; when that is empty the
// address's host, else the address.
std::string BookmarkRowTitle(const std::string& title, const std::string& url);

}  // namespace phi_client

#endif  // CLIENT_BOOKMARK_MANAGER_PAGE_H_
