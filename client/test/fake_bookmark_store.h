// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#ifndef CLIENT_TEST_FAKE_BOOKMARK_STORE_H_
#define CLIENT_TEST_FAKE_BOOKMARK_STORE_H_

#include <algorithm>
#include <cstddef>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "client/bookmark_store.h"

namespace phi_client {

// A BookmarkStore in memory: one tree per (profile, Space), failing on
// demand, and every call recorded as text.
class FakeBookmarkStore : public BookmarkStore {
 public:
  bool Usable() const override { return usable; }
  std::vector<BookmarkNode> Nodes(const std::string& profile,
                                  const std::string& space) override {
    (void)profile;
    return trees[space];
  }
  std::string CreateBookmark(const std::string& profile,
                             const std::string& space,
                             const std::string& parent,
                             const std::string& url,
                             const std::string& title,
                             const FaviconBitmap* favicon) override {
    calls.push_back("create " + space + " [" + parent + "] " + url + " | " +
                    title + (favicon ? " +icon" : ""));
    if (on_create) {
      on_create();
    }
    if (!succeed || fail_bookmarks) {
      return "";
    }
    BookmarkNode node;
    node.guid = "B" + std::to_string(++counter);
    node.parent = parent;
    node.title = title.empty() ? url : title;
    node.url = url;
    Add(space, node);
    return node.guid;
  }
  std::string CreateSplitBookmark(const std::string& profile,
                                  const std::string& space,
                                  const BookmarkNode& node,
                                  const FaviconBitmap* favicon) override {
    std::string call = "split " + space + " [" + node.parent + "] " + node.url +
                       " | " + node.title;
    for (const SplitPane& pane : node.panes) {
      call += " + " + pane.url + " | " + pane.title;
    }
    calls.push_back(call + " " + node.layout + (favicon ? " +icon" : ""));
    if (!succeed || fail_bookmarks) {
      return "";
    }
    BookmarkNode added = node;
    added.guid = "B" + std::to_string(++counter);
    added.title = node.title.empty() ? node.url : node.title;
    Add(space, added);
    return added.guid;
  }
  std::string CreateFolder(const std::string& profile,
                           const std::string& space,
                           const std::string& parent,
                           const std::string& title) override {
    calls.push_back("folder " + space + " [" + parent + "] " + title);
    if (!succeed) {
      return "";
    }
    BookmarkNode node;
    node.guid = "F" + std::to_string(++counter);
    node.parent = parent;
    node.title = title;
    node.folder = true;
    Add(space, node);
    return node.guid;
  }
  bool Rename(const std::string& guid, const std::string& title) override {
    calls.push_back("rename " + guid + " " + title);
    BookmarkNode* node = Find(guid);
    if (!succeed || !node) {
      return false;
    }
    node->title = title;
    return true;
  }
  bool UpdateUrl(const std::string& guid, const std::string& url) override {
    calls.push_back("url " + guid + " " + url);
    BookmarkNode* node = Find(guid);
    if (!succeed || !node) {
      return false;
    }
    node->url = url;
    return true;
  }
  bool Update(const std::string& guid,
              const std::string& title,
              const std::string& url) override {
    calls.push_back("update " + guid + " " + title + " | " + url);
    BookmarkNode* node = Find(guid);
    if (!succeed || fail_update || !node || url.empty()) {
      return false;
    }
    if (!title.empty()) {
      node->title = title;
    }
    node->url = url;
    return true;
  }
  bool SetSplitLayout(const std::string& guid,
                      const std::string& layout) override {
    calls.push_back("layout " + guid + " " + layout);
    BookmarkNode* node = Find(guid);
    if (!succeed || !node || node->panes.empty()) {
      return false;
    }
    node->layout = layout;
    return true;
  }
  bool Move(const std::string& /*profile*/,
            const std::string& guid,
            const std::string& parent,
            const std::string& before) override {
    calls.push_back("move " + guid + " [" + parent + "] before " + before);
    if (!succeed || fail_move) {
      return false;
    }
    for (auto& [key, tree] : trees) {
      const auto row = std::ranges::find(tree, guid, &BookmarkNode::guid);
      if (row == tree.end()) {
        continue;
      }
      // The row and its subtree stand together, the row first.
      const auto end =
          tree.begin() + static_cast<std::ptrdiff_t>(EndOfSubtree(
                             tree, static_cast<size_t>(row - tree.begin())));
      std::vector<BookmarkNode> moving(row, end);
      tree.erase(row, end);
      moving.front().parent = parent;
      const auto at =
          before.empty()
              ? tree.begin() + static_cast<std::ptrdiff_t>(EndOf(tree, parent))
              : std::ranges::find(tree, before, &BookmarkNode::guid);
      tree.insert(at, moving.begin(), moving.end());
      return true;
    }
    return false;
  }
  bool Delete(const std::string& guid) override {
    calls.push_back("delete " + guid);
    if (on_delete) {
      on_delete();
    }
    if (!succeed || fail_delete || !Find(guid)) {
      return false;
    }
    std::set<std::string> gone = {guid};
    for (auto& [key, tree] : trees) {
      bool grew = true;
      while (grew) {
        grew = false;
        for (const BookmarkNode& node : tree) {
          if (gone.count(node.parent) && gone.insert(node.guid).second) {
            grew = true;
          }
        }
      }
      for (auto it = tree.begin(); it != tree.end();) {
        it = gone.count(it->guid) ? tree.erase(it) : it + 1;
      }
    }
    return true;
  }
  bool SetLastSeen(const std::string& guid) override {
    calls.push_back("seen " + guid);
    return succeed;
  }
  bool RootCollapsed(const std::string& space) override {
    return collapsed.count(space) > 0;
  }
  bool SetRootCollapsed(const std::string& space, bool value) override {
    calls.push_back(std::string(value ? "collapse " : "uncollapse ") + space);
    if (!succeed) {
      return false;
    }
    if (value) {
      collapsed.insert(space);
    } else {
      collapsed.erase(space);
    }
    return true;
  }
  std::set<std::string> ExpandedFolders() override { return expanded; }
  bool SetFolderExpanded(const std::string& guid, bool value) override {
    calls.push_back(std::string(value ? "expand " : "fold ") + guid);
    if (!succeed) {
      return false;
    }
    if (value) {
      expanded.insert(guid);
    } else {
      expanded.erase(guid);
    }
    return true;
  }

  std::map<std::string, std::string> SplitBookmarkBindings() override {
    return split_bindings;
  }
  bool SetSplitBookmarkBindings(
      const std::map<std::string, std::string>& bindings) override {
    ++split_binding_writes;
    if (!succeed) {
      return false;
    }
    split_bindings = bindings;
    return true;
  }

  // The nodes of a Space, for a test to set up: parents before children.
  std::vector<BookmarkNode>& Tree(const std::string& space,
                                  const std::string& profile = "P") {
    (void)profile;
    return trees[space];
  }

  std::map<std::string, std::vector<BookmarkNode>> trees;
  // The saved split bindings (split id -> guid) and how often they were
  // written.
  std::map<std::string, std::string> split_bindings;
  int split_binding_writes = 0;
  std::set<std::string> collapsed;
  std::set<std::string> expanded;
  bool succeed = true;
  bool usable = true;
  // Only CreateBookmark fails (a folder can still be made).
  bool fail_bookmarks = false;
  // Only Update, only Move or only Delete fails.
  bool fail_update = false;
  bool fail_move = false;
  bool fail_delete = false;
  // Called inside CreateBookmark.
  std::function<void()> on_create;
  // Called inside Delete.
  std::function<void()> on_delete;
  int counter = 0;
  std::vector<std::string> calls;

 private:
  // Past the last row inside the one at `at`.
  static size_t EndOfSubtree(const std::vector<BookmarkNode>& tree, size_t at) {
    std::set<std::string> inside = {tree[at].guid};
    size_t end = at + 1;
    while (end < tree.size() && inside.count(tree[end].parent)) {
      inside.insert(tree[end].guid);
      ++end;
    }
    return end;
  }
  // Where a last child of `parent` goes, which keeps parents first.
  static size_t EndOf(const std::vector<BookmarkNode>& tree,
                      const std::string& parent) {
    const auto row = std::ranges::find(tree, parent, &BookmarkNode::guid);
    return parent.empty() || row == tree.end()
               ? tree.size()
               : EndOfSubtree(tree, static_cast<size_t>(row - tree.begin()));
  }
  void Add(const std::string& key, const BookmarkNode& node) {
    std::vector<BookmarkNode>& tree = trees[key];
    tree.insert(
        tree.begin() + static_cast<std::ptrdiff_t>(EndOf(tree, node.parent)),
        node);
  }
  BookmarkNode* Find(const std::string& guid) {
    for (auto& [key, tree] : trees) {
      for (BookmarkNode& node : tree) {
        if (node.guid == guid) {
          return &node;
        }
      }
    }
    return nullptr;
  }
};

}  // namespace phi_client

#endif  // CLIENT_TEST_FAKE_BOOKMARK_STORE_H_
