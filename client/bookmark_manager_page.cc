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

// The folder, or the bookmark, `guid` of `nodes`; null when there is none.
const BookmarkNode* FindRow(const std::vector<BookmarkNode>& nodes,
                            const std::string& guid,
                            bool folder) {
  const auto found = std::ranges::find(nodes, guid, &BookmarkNode::guid);
  return found != nodes.end() && found->folder == folder ? &*found : nullptr;
}

// The rows of `nodes` that `guids` names, each once and in that order, without
// those in a folder it names too: they go with the folder.
std::vector<BookmarkNode> TopRows(const std::vector<BookmarkNode>& nodes,
                                  const std::vector<std::string>& guids) {
  // Parents come before their children.
  std::set<std::string> covered;
  std::set<std::string> top;
  for (const BookmarkNode& node : nodes) {
    const bool inside = covered.contains(node.parent);
    const bool named = std::ranges::find(guids, node.guid) != guids.end();
    if (inside || named) {
      covered.insert(node.guid);
    }
    if (named && !inside) {
      top.insert(node.guid);
    }
  }
  std::vector<BookmarkNode> rows;
  for (const std::string& guid : guids) {
    if (top.erase(guid) != 0) {
      rows.push_back(*std::ranges::find(nodes, guid, &BookmarkNode::guid));
    }
  }
  return rows;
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
  const auto page = pages_.find(panel);
  if (page == pages_.end() || !page->second.ready || !message) {
    return;
  }
  const std::vector<BookmarkNode> nodes = host_->Nodes(panel);
  switch (message->kind) {
    case BookmarkManagerPageMessage::Kind::kExpand:
      if (FindRow(nodes, message->guid, /*folder=*/true) &&
          host_->SetFolderExpanded(message->guid, message->expanded)) {
        host_->OnFoldersChanged();
      }
      break;
    case BookmarkManagerPageMessage::Kind::kOpen:
      if (FindRow(nodes, message->guid, /*folder=*/false)) {
        host_->Open(panel, message->guid);
      }
      break;
    case BookmarkManagerPageMessage::Kind::kOpenNewTab: {
      std::vector<const BookmarkNode*> bookmarks;
      for (const std::string& guid : message->guids) {
        bookmarks.push_back(FindRow(nodes, guid, /*folder=*/false));
      }
      if (std::ranges::count(bookmarks, nullptr) != 0) {
        return;
      }
      for (const BookmarkNode* bookmark : bookmarks) {
        // The call before may have closed the page's tab.
        if (HasPage(panel)) {
          host_->OpenInNewTab(panel, *bookmark);
        }
      }
      break;
    }
    case BookmarkManagerPageMessage::Kind::kRename: {
      const auto row =
          std::ranges::find(nodes, message->guid, &BookmarkNode::guid);
      if (row != nodes.end() && row->panes.empty()) {
        host_->Rename(panel, message->guid, message->text);
      }
      break;
    }
    case BookmarkManagerPageMessage::Kind::kSetUrl: {
      const BookmarkNode* const row =
          FindRow(nodes, message->guid, /*folder=*/false);
      if (row && row->panes.empty()) {
        host_->SetUrl(panel, message->guid, message->text);
      }
      break;
    }
    case BookmarkManagerPageMessage::Kind::kNewFolder:
      if (message->guid.empty() ||
          FindRow(nodes, message->guid, /*folder=*/true)) {
        const auto first =
            message->first
                ? std::ranges::find(nodes, message->guid, &BookmarkNode::parent)
                : nodes.end();
        MakeFolder(panel, message->guid,
                   first == nodes.end() ? std::string() : first->guid);
      }
      break;
    case BookmarkManagerPageMessage::Kind::kEditor: {
      const BookmarkNode* const row =
          FindRow(nodes, message->guid, /*folder=*/false);
      if (row && row->panes.empty()) {
        host_->OpenEditor(panel, message->guid);
      }
      break;
    }
    case BookmarkManagerPageMessage::Kind::kDelete:
      DeleteRows(panel, TopRows(nodes, message->guids));
      break;
  }
}

void BookmarkManagerPages::DeleteRows(int32_t panel,
                                      const std::vector<BookmarkNode>& rows) {
  if (rows.empty()) {
    return;
  }
  std::vector<std::string> top;
  top.reserve(rows.size());
  for (const BookmarkNode& row : rows) {
    top.push_back(row.guid);
  }
  if (rows.size() == 1 && !rows.front().folder) {
    host_->Delete(panel, top);
    return;
  }
  host_->AskDelete(panel, [this, panel, top] {
    // The rows are looked up again: some may be gone since.
    std::vector<std::string> left;
    if (HasPage(panel)) {
      for (const BookmarkNode& row : TopRows(host_->Nodes(panel), top)) {
        left.push_back(row.guid);
      }
    }
    if (!left.empty()) {
      host_->Delete(panel, left);
    }
  });
}

void BookmarkManagerPages::MakeFolder(int32_t panel,
                                      const std::string& parent,
                                      const std::string& before) {
  const std::string made = host_->NewFolder(panel, parent, before);
  if (made.empty()) {
    return;
  }
  PostTree(panel);
  // Looked up after the calls, which may re-enter and remove the page.
  const auto page = pages_.find(panel);
  if (page == pages_.end() || !page->second.ready) {
    return;
  }
  const Post post = page->second.post;
  post(BookmarksEditMessage(made));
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
    row.saved_title = node.title;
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
