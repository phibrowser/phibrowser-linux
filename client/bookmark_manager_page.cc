// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#include "client/bookmark_manager_page.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "client/bookmark_manager_page_json.h"
#include "client/bookmark_store.h"
#include "client/trim.h"

namespace phi_client {

namespace {

// The host of `url` as Foundation's URL.host gives it (no user, password,
// port or brackets), "" when it has none.
std::string HostOf(const std::string& url) {
  const size_t scheme = url.find_first_of(":/?#");
  if (scheme == std::string::npos || url.compare(scheme, 3, "://") != 0) {
    return "";
  }
  const size_t begin = scheme + 3;
  std::string host = url.substr(begin, url.find_first_of("/?#", begin) - begin);
  if (const size_t at = host.rfind('@'); at != std::string::npos) {
    host.erase(0, at + 1);
  }
  if (host.starts_with('[')) {
    return host.substr(1, host.find(']') - 1);
  }
  return host.substr(0, host.find(':'));
}

}  // namespace

BookmarkManagerPages::BookmarkManagerPages(BookmarkManagerHost* host)
    : host_(host) {}

void BookmarkManagerPages::AddPage(int32_t panel, Post post) {
  Page page;
  page.post = std::move(post);
  pages_[panel] = std::move(page);
}

void BookmarkManagerPages::RemovePage(int32_t panel) {
  pages_.erase(panel);
}

void BookmarkManagerPages::OnPageReady(int32_t panel) {
  const auto page = pages_.find(panel);
  if (page == pages_.end()) {
    return;
  }
  page->second.ready = true;
  // A page loaded again shows nothing yet.
  page->second.sent.reset();
  OnIconsReady(panel);
  PostTree(panel);
}

void BookmarkManagerPages::OnBookmarksChanged() {
  std::vector<int32_t> ready;
  for (const auto& [panel, page] : pages_) {
    if (page.ready) {
      ready.push_back(panel);
    }
  }
  for (const int32_t panel : ready) {
    PostTree(panel);
  }
}

void BookmarkManagerPages::OnIconsReady(int32_t panel) {
  const auto page = pages_.find(panel);
  if (page == pages_.end() || !page->second.ready) {
    return;
  }
  // A copy: the call may re-enter and remove the page.
  const Post post = page->second.post;
  post(BookmarksIconsMessage(panel, ++page->second.icon_epoch));
}

void BookmarkManagerPages::OnPageMessage(int32_t panel, std::string_view json) {
  const auto message = ParseBookmarkManagerPageMessage(json);
  if (!HasPage(panel) || !message) {
    return;
  }
  const bool own_folder = std::ranges::any_of(
      host_->Nodes(panel), [&message](const BookmarkNode& node) {
        return node.folder && node.guid == message->guid;
      });
  if (own_folder &&
      host_->SetFolderExpanded(message->guid, message->expanded)) {
    host_->OnFoldersChanged();
  }
}

BookmarkManagerPages::Tree BookmarkManagerPages::TreeOf(int32_t panel) {
  Tree tree;
  const std::set<std::string> expanded = host_->ExpandedFolders();
  for (const BookmarkNode& node : host_->Nodes(panel)) {
    BookmarkManagerRow row{
        node.guid, node.parent, BookmarkRowTitle(node.title, node.url),
        node.url,  node.folder, node.folder && expanded.contains(node.guid)};
    for (const SplitPane& pane : node.panes) {
      row.panes.push_back({BookmarkRowTitle(pane.title, pane.url), pane.url});
    }
    row.layout = node.layout;
    tree.rows.push_back(std::move(row));
  }
  tree.space = host_->Space(panel);
  return tree;
}

void BookmarkManagerPages::PostTree(int32_t panel) {
  Tree tree = TreeOf(panel);
  // Looked up after the host's calls, which may re-enter and remove the page.
  const auto page = pages_.find(panel);
  if (page == pages_.end() || !page->second.ready ||
      page->second.sent == tree) {
    return;
  }
  const std::string json = BookmarksTreeMessage(tree.rows, tree.space);
  page->second.sent = std::move(tree);
  const Post post = page->second.post;
  post(json);
}

std::string BookmarkRowTitle(const std::string& title, const std::string& url) {
  std::string shown = TrimSpaces(title);
  if (shown.empty()) {
    shown = HostOf(url);
  }
  return shown.empty() ? url : shown;
}

}  // namespace phi_client
