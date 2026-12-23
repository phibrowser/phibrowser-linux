// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#ifndef CLIENT_BOOKMARK_MANAGER_PAGE_H_
#define CLIENT_BOOKMARK_MANAGER_PAGE_H_

#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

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
  // The folders that are open in the sidebar, of every Space.
  virtual std::set<std::string> ExpandedFolders() = 0;
  virtual bool SetFolderExpanded(const std::string& guid, bool expanded) = 0;
  // A folder was opened or closed in a page: the sidebar shows it too (Mac
  // BookmarkManagerViewController.swift:1558-1564, one state for both).
  virtual void OnFoldersChanged() = 0;
};

// The client's half of the Bookmarks page (chrome://phi-shell/bookmarks.html):
// the channel between each open page and the bookmarks of its tab's Space. It
// keeps no copy of a tree: a page asks, the store answers. A page panel's id
// names its page.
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
  // the tree.
  void OnPageReady(int32_t panel);
  // A message the page sent (chrome.send('phi', [json])). What is not one of
  // the page's messages is dropped.
  void OnPageMessage(int32_t panel, std::string_view json);

 private:
  void PostTree(int32_t panel);

  BookmarkManagerHost* const host_;
  std::map<int32_t, Post> pages_;
};

// The title a row shows (Mac BookmarkManagerCellView.swift:403-412): the
// saved one without the white space around it; when that is empty the
// address's host, else the address.
std::string BookmarkRowTitle(const std::string& title, const std::string& url);

}  // namespace phi_client

#endif  // CLIENT_BOOKMARK_MANAGER_PAGE_H_
