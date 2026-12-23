// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#include "client/bookmark_manager_page.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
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
  pages_[panel] = std::move(post);
}

void BookmarkManagerPages::RemovePage(int32_t panel) {
  pages_.erase(panel);
}

void BookmarkManagerPages::OnPageReady(int32_t panel) {
  PostTree(panel);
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
  const bool changed =
      own_folder && host_->SetFolderExpanded(message->guid, message->expanded);
  PostTree(panel);
  if (changed) {
    host_->OnFoldersChanged();
  }
}

void BookmarkManagerPages::PostTree(int32_t panel) {
  const auto page = pages_.find(panel);
  if (page == pages_.end()) {
    return;
  }
  // A copy: the calls may re-enter and remove the page.
  const Post post = page->second;
  const std::set<std::string> expanded = host_->ExpandedFolders();
  std::vector<BookmarkManagerRow> rows;
  for (const BookmarkNode& node : host_->Nodes(panel)) {
    rows.push_back({node.guid, node.parent,
                    BookmarkRowTitle(node.title, node.url), node.url,
                    node.folder, node.folder && expanded.contains(node.guid)});
  }
  post(BookmarksTreeMessage(rows));
}

std::string BookmarkRowTitle(const std::string& title, const std::string& url) {
  std::string shown = TrimSpaces(title);
  if (shown.empty()) {
    shown = HostOf(url);
  }
  return shown.empty() ? url : shown;
}

}  // namespace phi_client
