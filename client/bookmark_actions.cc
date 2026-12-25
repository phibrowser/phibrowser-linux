// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#include "client/bookmark_actions.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include "base/strings/string_number_conversions.h"
#include "client/bookmark_store.h"
#include "client/bookmark_tabs.h"
#include "client/edited_url.h"
#include "client/menu_specs.h"
#include "client/pin_store.h"
#include "client/pinned_actions.h"
#include "client/space_model.h"
#include "client/stored_url.h"
#include "client/tab_backend.h"
#include "client/tab_state.h"

#include "client/trim.h"

namespace phi_client {

namespace {

const BookmarkNode* FindNode(const std::vector<BookmarkNode>& nodes,
                             const std::string& guid) {
  for (const BookmarkNode& node : nodes) {
    if (node.guid == guid) {
      return &node;
    }
  }
  return nullptr;
}

const TabItem* FindTab(const std::vector<TabItem>& tabs, int32_t id) {
  for (const TabItem& tab : tabs) {
    if (tab.id == id) {
      return &tab;
    }
  }
  return nullptr;
}

const TabItem* TabMarked(const std::vector<TabItem>& tabs,
                         const std::string& guid) {
  for (const TabItem& tab : tabs) {
    if (!tab.tag.empty() && tab.tag == guid) {
      return &tab;
    }
  }
  return nullptr;
}

// `guid` and everything inside it, in tree order (parents first).
std::set<std::string> Subtree(const std::vector<BookmarkNode>& nodes,
                              const std::string& guid) {
  std::set<std::string> inside = {guid};
  for (const BookmarkNode& node : nodes) {
    if (inside.count(node.parent)) {
      inside.insert(node.guid);
    }
  }
  return inside;
}

// A split bookmark's saved addresses in slot order (Mac splitPaneURLs,
// BookmarkModel.swift:926-939).
std::vector<std::string> SplitUrls(const BookmarkNode& node) {
  std::vector<std::string> urls;
  urls.reserve(node.panes.size() + 1);
  urls.push_back(node.url);
  for (const SplitPane& pane : node.panes) {
    urls.push_back(pane.url);
  }
  return urls;
}

}  // namespace

std::vector<BookmarkNode> BookmarkActions::Nodes(const Where& where) const {
  return store_ ? store_->Nodes(where.profile_id, where.space_id)
                : std::vector<BookmarkNode>();
}

std::set<std::string> BookmarkActions::Bookmarks(const Where& where) const {
  std::set<std::string> guids;
  for (const BookmarkNode& node : Nodes(where)) {
    if (!node.folder) {
      guids.insert(node.guid);
    }
  }
  return guids;
}

const BookmarkActions::BoundSplit* BookmarkActions::LiveSplit(
    const Where& where,
    const std::vector<TabItem>& tabs,
    const std::string& guid) const {
  const auto browser = bound_.find(where.instance);
  if (browser == bound_.end()) {
    return nullptr;
  }
  const auto bound = browser->second.find(guid);
  if (bound == browser->second.end()) {
    return nullptr;
  }
  for (const TabItem& tab : tabs) {
    if (tab.split_id == bound->second.split) {
      return &bound->second;
    }
  }
  return nullptr;
}

BookmarkActions::Bindings BookmarkActions::SplitsOf(int64_t instance) const {
  Bindings splits;
  const auto browser = bound_.find(instance);
  if (browser != bound_.end()) {
    for (const auto& [guid, bound] : browser->second) {
      splits[guid] = bound.split;
    }
  }
  return splits;
}

bool BookmarkActions::Saves(const Where& where) const {
  return Usable() && !IsIncognitoSpaceId(where.space_id);
}

void BookmarkActions::TakePreviousRun() {
  if (previous_taken_) {
    return;
  }
  previous_taken_ = true;
  previous_ = store_->SplitBookmarkBindings();
  if (!previous_.empty()) {
    store_->SetSplitBookmarkBindings({});
  }
}

void BookmarkActions::Save(const Where& where,
                           const Bindings& old,
                           const std::vector<TabItem>& tabs) {
  const Bindings now = SplitsOf(where.instance);
  if (!Saves(where) || old == now) {
    return;
  }
  TakePreviousRun();
  std::map<std::string, std::string> saved = store_->SplitBookmarkBindings();
  const std::map<std::string, std::string> before = saved;
  std::set<std::string> up;
  for (const TabItem& tab : tabs) {
    if (!tab.split_id.empty()) {
      up.insert(tab.split_id);
    }
  }
  // A binding that ends while its split is still up was ended on purpose;
  // one that ends because its split is gone stays saved until the split
  // shows up again (Mac BrowserState+Bookmark.swift:559-574).
  for (const auto& [guid, split] : old) {
    const auto still = now.find(guid);
    const auto entry = saved.find(split);
    if ((still == now.end() || still->second != split) &&
        entry != saved.end() && entry->second == guid && up.count(split)) {
      saved.erase(entry);
    }
  }
  for (const auto& [guid, split] : now) {
    const auto was = old.find(guid);
    if (was == old.end() || was->second != split) {
      saved[split] = guid;
    }
  }
  if (saved != before) {
    store_->SetSplitBookmarkBindings(saved);
  }
}

void BookmarkActions::BindSplit(const Where& where,
                                const std::vector<TabItem>& tabs,
                                const std::string& guid,
                                const std::string& split) {
  const Bindings before = SplitsOf(where.instance);
  bound_[where.instance][guid] = BoundSplit{split, false};
  Save(where, before, tabs);
}

void BookmarkActions::SettleArrivals(const Where& where,
                                     const std::vector<TabItem>& tabs,
                                     bool restored) {
  std::vector<std::string> splits;  // In tab order, each once.
  for (const TabItem& tab : tabs) {
    if (!tab.split_id.empty() &&
        std::find(splits.begin(), splits.end(), tab.split_id) == splits.end()) {
      splits.push_back(tab.split_id);
    }
  }
  if (restored) {
    TakePreviousRun();
    const std::vector<BookmarkNode> nodes = Nodes(where);
    for (const std::string& split : splits) {
      // This run's binding is the newer one when both runs saved one.
      std::string guid;
      const auto from_previous = previous_.find(split);
      if (from_previous != previous_.end()) {
        guid = from_previous->second;
        previous_.erase(from_previous);
      }
      const std::map<std::string, std::string> saved =
          store_->SplitBookmarkBindings();
      const auto from_now = saved.find(split);
      if (from_now != saved.end()) {
        guid = from_now->second;
      }
      const BookmarkNode* node = FindNode(nodes, guid);
      const Bindings before = SplitsOf(where.instance);
      // Mac asks only whether the bookmark is still there (:592-596).
      if (guid.empty() || !node || before.count(guid)) {
        continue;
      }
      bound_[where.instance][guid] = BoundSplit{split, false};
      Save(where, before, tabs);
    }
  }
  // A split up and not bound here is an ordinary split: no later restore
  // binds it.
  std::set<std::string> bound;
  for (const auto& [guid, split] : SplitsOf(where.instance)) {
    bound.insert(split);
  }
  std::map<std::string, std::string> saved = store_->SplitBookmarkBindings();
  bool dropped = false;
  for (const std::string& split : splits) {
    if (bound.count(split)) {
      continue;
    }
    previous_.erase(split);
    dropped = saved.erase(split) > 0 || dropped;
  }
  if (dropped) {
    store_->SetSplitBookmarkBindings(saved);
  }
}

BookmarkView BookmarkActions::View(const Where& where,
                                   const std::vector<TabItem>& tabs,
                                   const std::string& title,
                                   bool restored) {
  if (!store_) {
    BookmarkView view;
    view.normal = tabs;
    return view;
  }
  // The bindings this report shows; one whose split was seen and is gone
  // ends.
  if (Saves(where)) {
    SettleArrivals(where, tabs, restored);
  }
  std::map<std::string, std::string> live;
  const Bindings old = SplitsOf(where.instance);
  const auto browser = bound_.find(where.instance);
  if (browser != bound_.end()) {
    std::set<std::string> present;
    for (const TabItem& tab : tabs) {
      if (!tab.split_id.empty()) {
        present.insert(tab.split_id);
      }
    }
    for (auto it = browser->second.begin(); it != browser->second.end();) {
      if (present.count(it->second.split)) {
        it->second.seen = true;
        live[it->first] = it->second.split;
      } else if (it->second.seen) {
        it = browser->second.erase(it);
        continue;
      }
      ++it;
    }
  }
  Save(where, old, tabs);
  BookmarkView view =
      BuildBookmarkView(Nodes(where), tabs, store_->ExpandedFolders(),
                        store_->RootCollapsed(where.space_id), title, live);
  std::vector<PinnedActions::IconSubject> subjects;
  // The row and, for a split's other panes, the slot (0: the row's own).
  std::vector<std::pair<size_t, size_t>> owners;
  for (size_t i = 0; i < view.section.rows.size(); ++i) {
    const BookmarkRow& row = view.section.rows[i];
    if (row.node.folder) {
      continue;
    }
    PinnedActions::IconSubject subject;
    subject.guid = row.node.guid;
    subject.url = row.node.url;
    // The open page's favicon comes first.
    subject.shown_elsewhere = row.tab != 0 && row.favicon != 0;
    subject.refresh = row.tab == 0;
    subjects.push_back(std::move(subject));
    owners.emplace_back(i, 0);
    // A split's other panes (Mac BookmarkCellView.swift:830-865): the
    // favicon of each pane's URL; no record keeps it, so the key is the
    // row's guid and the slot.
    for (size_t slot = 1; slot <= row.node.panes.size(); ++slot) {
      PinnedActions::IconSubject pane;
      pane.guid = row.node.guid + "~" + base::NumberToString(slot);
      pane.url = row.node.panes[slot - 1].url;
      subjects.push_back(std::move(pane));
      owners.emplace_back(i, slot);
    }
    view.section.rows[i].pane_stored.assign(row.node.panes.size(), 0);
  }
  pinned_->ResolveIconsFor(where, "bm", &subjects);
  for (size_t i = 0; i < subjects.size(); ++i) {
    if (subjects[i].shown_elsewhere) {
      continue;
    }
    BookmarkRow& row = view.section.rows[owners[i].first];
    if (owners[i].second == 0) {
      row.stored = subjects[i].stored;
    } else {
      row.pane_stored[owners[i].second - 1] = subjects[i].stored;
    }
  }
  return view;
}

std::vector<PinnedActions::LiveIcon> BookmarkActions::LiveIcons(
    const BookmarkView& view) {
  std::vector<PinnedActions::LiveIcon> live;
  live.reserve(view.bound.size());
  for (const BookmarkRow& row : view.bound) {
    PinnedActions::LiveIcon icon;
    icon.guid = row.node.guid;
    icon.kind = "bm";
    icon.saved_url = row.node.url;
    icon.tab = row.tab;
    icon.favicon = row.favicon;
    icon.tab_url = row.tab_url;
    live.push_back(std::move(icon));
  }
  return live;
}

void BookmarkActions::Click(const Where& where,
                            const std::vector<TabItem>& tabs,
                            const std::string& guid) {
  if (!store_) {
    return;
  }
  const std::vector<BookmarkNode> nodes = Nodes(where);
  const BookmarkNode* node = FindNode(nodes, guid);
  if (!node) {
    return;
  }
  if (node->folder) {
    store_->SetFolderExpanded(guid, store_->ExpandedFolders().count(guid) == 0);
    return;
  }
  const std::string url = node->url;
  store_->SetLastSeen(guid);
  if (!node->panes.empty()) {
    // A split bookmark (Mac openBookmark, BrowserState+Bookmark.swift:
    // 245-260): its bound split's first pane, else the saved addresses in
    // slot order as a new split in the saved layout (side by side when none
    // is saved), bound to it.
    if (const BoundSplit* live = LiveSplit(where, tabs, guid)) {
      for (const TabItem& tab : tabs) {
        if (tab.split_id == live->split) {
          backend_->ActivateTab(where.instance, tab.id);
          return;
        }
      }
    }
    std::vector<std::string> urls = {url};
    for (const SplitPane& pane : node->panes) {
      urls.push_back(pane.url);
    }
    const int64_t instance = where.instance;
    const std::string made = OpenPagesAsSplit(*backend_, instance, urls,
                                              node->layout == "horizontal");
    if (!made.empty()) {
      BindSplit(where, tabs, guid, made);
    }
    return;
  }
  if (const TabItem* open = TabMarked(tabs, guid)) {
    backend_->ActivateTab(where.instance, open->id);
    return;
  }
  pinned_->OpenBound(where, tabs, guid, url, /*keep_loaded=*/false);
}

void BookmarkActions::ToggleRoot(const Where& where) {
  if (store_) {
    store_->SetRootCollapsed(where.space_id,
                             !store_->RootCollapsed(where.space_id));
  }
}

std::string BookmarkActions::AddPage(const Where& where,
                                     const std::string& url,
                                     const std::string& title,
                                     const std::string& parent,
                                     const FaviconBitmap* favicon) {
  if (!store_ || url.empty()) {
    return std::string();
  }
  if (!parent.empty()) {
    const std::vector<BookmarkNode> nodes = Nodes(where);
    const BookmarkNode* folder = FindNode(nodes, parent);
    if (!folder || !folder->folder) {
      return std::string();
    }
  }
  return store_->CreateBookmark(
      where.profile_id, where.space_id, parent, TrimSpaces(url), title,
      favicon && favicon->Valid() ? favicon : nullptr);
}

std::string BookmarkActions::AddTab(const Where& where,
                                    const std::vector<TabItem>& tabs,
                                    int32_t tab,
                                    const std::string& parent) {
  const TabItem* item = FindTab(tabs, tab);
  if (!store_ || !item) {
    return std::string();
  }
  FaviconBitmap favicon;
  const bool has_favicon =
      backend_->FaviconBgra(where.instance, tab, &favicon) && favicon.Valid();
  return AddPage(where, item->url, item->title, parent,
                 has_favicon ? &favicon : nullptr);
}

namespace {

// The bookmark of a split of `panes` in slot order (Mac SplitBookmarkFields,
// BrowserState+Bookmark.swift:14-43): two to four, each with a URL, or false. A
// URL is kept as a single tab's bookmark keeps it (AddPage: trimmed, the
// framework's form).
bool SplitBookmark(const std::vector<PinnedActions::Page>& panes,
                   bool stacked,
                   BookmarkNode* node) {
  if (panes.size() < 2 || panes.size() > kMaxSplitPanes ||
      std::ranges::any_of(panes, [](const PinnedActions::Page& pane) {
        return TrimSpaces(pane.url).empty();
      })) {
    return false;
  }
  node->url = TrimSpaces(panes[0].url);
  // An empty first title is the first URL (:33).
  node->title = panes[0].title.empty() ? node->url : panes[0].title;
  node->panes.clear();
  for (size_t slot = 1; slot < panes.size(); ++slot) {
    SplitPane pane;
    pane.url = TrimSpaces(panes[slot].url);
    // A title that is empty or only repeats the first pane's is not kept
    // (:30-32).
    if (panes[slot].title != panes[0].title) {
      pane.title = panes[slot].title;
    }
    node->panes.push_back(std::move(pane));
  }
  // SplitLayout's raw values (BrowserState+Split.swift:21-27): "vertical"
  // is side by side, "horizontal" stacked.
  node->layout = stacked ? "horizontal" : "vertical";
  return true;
}

// The same of the live `split`. `first` is the first pane's tab.
bool SplitBookmark(const std::vector<TabItem>& tabs,
                   const TabSplit& split,
                   BookmarkNode* node,
                   int32_t* first) {
  std::vector<PinnedActions::Page> panes;
  for (int32_t id : split.tabs) {
    const TabItem* pane = FindTab(tabs, id);
    if (!pane) {
      return false;
    }
    PinnedActions::Page page;
    page.url = pane->url;
    page.title = pane->title;
    page.tab = id;
    panes.push_back(std::move(page));
  }
  if (!SplitBookmark(panes, split.horizontal, node)) {
    return false;
  }
  *first = panes[0].tab;
  return true;
}

// Whether `tab` can become a bookmark's: it has an address and is neither a
// record's own tab nor a pane.
bool CanTakeTab(const TabItem& tab) {
  return !TrimSpaces(tab.url).empty() && tab.tag.empty() &&
         tab.split_id.empty();
}

}  // namespace

bool BookmarkActions::CanTakeSplit(const Where& where,
                                   const std::vector<TabItem>& tabs,
                                   const TabSplit& split) const {
  BookmarkNode node;
  int32_t first = 0;
  if (!SplitBookmark(tabs, split, &node, &first) ||
      !std::ranges::all_of(split.tabs, [&tabs](int32_t pane) {
        return FindTab(tabs, pane)->tag.empty();
      })) {
    return false;
  }
  const auto browser = bound_.find(where.instance);
  return browser == bound_.end() ||
         std::ranges::none_of(browser->second, [&split](const auto& bound) {
           return bound.second.split == split.id;
         });
}

std::string BookmarkActions::AddSplit(const Where& where,
                                      const std::vector<TabItem>& tabs,
                                      const TabSplit& split,
                                      const std::string& parent) {
  BookmarkNode node;
  int32_t first = 0;
  if (!store_ || !SplitBookmark(tabs, split, &node, &first)) {
    return std::string();
  }
  if (!parent.empty()) {
    const std::vector<BookmarkNode> nodes = Nodes(where);
    const BookmarkNode* folder = FindNode(nodes, parent);
    if (!folder || !folder->folder) {
      return std::string();
    }
  }
  node.parent = parent;
  // The first pane's favicon only (BrowserState+Bookmark.swift:178).
  FaviconBitmap favicon;
  const bool has_favicon =
      backend_->FaviconBgra(where.instance, first, &favicon) && favicon.Valid();
  return store_->CreateSplitBookmark(where.profile_id, where.space_id, node,
                                     has_favicon ? &favicon : nullptr);
}

std::string BookmarkActions::AddSplitToNewFolder(
    const Where& where,
    const std::vector<TabItem>& tabs,
    const TabSplit& split,
    const std::string& title) {
  // Checked first so that a split that cannot be saved makes no folder.
  BookmarkNode node;
  int32_t first = 0;
  if (!store_ || !SplitBookmark(tabs, split, &node, &first)) {
    return std::string();
  }
  std::string folder = NewFolder(where, "", title);
  if (!folder.empty() && AddSplit(where, tabs, split, folder).empty()) {
    // As AddPageToNewFolder: no empty folder is left behind.
    store_->Delete(folder);
    return std::string();
  }
  return folder;
}

bool BookmarkActions::AddActiveTab(const Where& where,
                                   const std::vector<TabItem>& tabs,
                                   const std::vector<TabSplit>& splits) {
  if (!store_) {
    return false;
  }
  const TabItem* active = nullptr;
  for (const TabItem& tab : tabs) {
    if (tab.active) {
      active = &tab;
      break;
    }
  }
  if (!active) {
    return false;
  }
  const std::string url = TrimSpaces(active->url);
  if (url.empty()) {
    return false;
  }
  // A pane of a split whose first pane has a URL: the whole split, keyed by
  // that URL, and no single page when it cannot be stored (Mac toggleBookmark,
  // SpaceSessionController+Actions.swift:290-306). Mac's
  // findSplitBookmark(byPrimaryURL:) (BookmarkModel.swift:782-787) matches a
  // bookmark with a second pane only; the saved text is compared as for a
  // single page.
  const TabSplit* split = FindSplitOfTab(splits, active->id);
  const TabItem* first_pane =
      split && !split->tabs.empty() ? FindTab(tabs, split->tabs[0]) : nullptr;
  if (first_pane && !TrimSpaces(first_pane->url).empty()) {
    BookmarkNode wanted;
    int32_t first = 0;
    if (!SplitBookmark(tabs, *split, &wanted, &first)) {
      return false;
    }
    for (const BookmarkNode& node : Nodes(where)) {
      if (!node.folder && !node.panes.empty() &&
          SameStoredUrl(node.url, wanted.url)) {
        return false;
      }
    }
    return !AddSplit(where, tabs, *split, "").empty();
  }
  // Mac findBookmark(byURL:) compares the saved text of every bookmark of
  // the Space (BookmarkModel.swift:773-776) with the tab's address as the
  // store keeps it (:949-952).
  for (const BookmarkNode& node : Nodes(where)) {
    if (!node.folder && SameStoredUrl(node.url, url)) {
      return false;
    }
  }
  return !AddTab(where, tabs, active->id, "").empty();
}

bool BookmarkActions::AddPageOnce(const Where& where,
                                  const std::string& url,
                                  const std::string& title) {
  const std::string trimmed = TrimSpaces(url);
  if (!store_ || trimmed.empty()) {
    return false;
  }
  // Mac findBookmark(byURL:), as AddActiveTab.
  for (const BookmarkNode& node : Nodes(where)) {
    if (!node.folder && SameStoredUrl(node.url, trimmed)) {
      return false;
    }
  }
  return !AddPage(where, trimmed, title, "", nullptr).empty();
}

std::string BookmarkActions::NewFolder(const Where& where,
                                       const std::string& parent,
                                       const std::string& title) {
  if (!store_) {
    return std::string();
  }
  const std::vector<BookmarkNode> nodes = Nodes(where);
  if (!parent.empty()) {
    const BookmarkNode* folder = FindNode(nodes, parent);
    if (!folder || !folder->folder) {
      return std::string();
    }
  }
  const std::string guid =
      store_->CreateFolder(where.profile_id, where.space_id, parent, title);
  if (guid.empty()) {
    return guid;
  }
  // The new row is shown: the folders above it and the section open.
  std::string up = parent;
  while (!up.empty()) {
    store_->SetFolderExpanded(up, true);
    const BookmarkNode* node = FindNode(nodes, up);
    up = node ? node->parent : std::string();
  }
  if (store_->RootCollapsed(where.space_id)) {
    store_->SetRootCollapsed(where.space_id, false);
  }
  return guid;
}

std::string BookmarkActions::AddPageToNewFolder(
    const Where& where,
    const std::string& url,
    const std::string& title,
    const FaviconBitmap* favicon,
    const std::string& folder_title) {
  if (!store_ || url.empty()) {
    return std::string();
  }
  std::string folder = NewFolder(where, "", folder_title);
  if (!folder.empty() && AddPage(where, url, title, folder, favicon).empty()) {
    // Mac makes the folder and the bookmark in one transaction
    // (createDirectoryWithBookmark): no empty folder is left behind.
    store_->Delete(folder);
    return std::string();
  }
  return folder;
}

std::string BookmarkActions::AddTabToNewFolder(const Where& where,
                                               const std::vector<TabItem>& tabs,
                                               int32_t tab,
                                               const std::string& title) {
  const TabItem* item = FindTab(tabs, tab);
  if (!store_ || !item) {
    return std::string();
  }
  FaviconBitmap favicon;
  const bool has_favicon =
      backend_->FaviconBgra(where.instance, tab, &favicon) && favicon.Valid();
  return AddPageToNewFolder(where, item->url, item->title,
                            has_favicon ? &favicon : nullptr, title);
}

bool BookmarkActions::Rename(const Where& where,
                             const std::string& guid,
                             const std::string& text) {
  if (!store_) {
    return false;
  }
  const std::vector<BookmarkNode> nodes = Nodes(where);
  const BookmarkNode* node = FindNode(nodes, guid);
  const std::string name = TrimSpaces(text);
  if (!node || name.empty() || name == node->title) {
    return false;
  }
  return store_->Rename(guid, name);
}

bool BookmarkActions::SetUrl(const Where& where,
                             const std::vector<TabItem>& tabs,
                             const std::string& guid,
                             const std::string& typed) {
  const std::optional<std::string> normalized = NormalizeEditedUrl(typed);
  if (!store_ || !normalized) {
    return false;
  }
  const std::string saved = ForFrameworkUrl(*normalized);
  const std::vector<BookmarkNode> nodes = Nodes(where);
  const BookmarkNode* node = FindNode(nodes, guid);
  if (!node || node->folder || !node->panes.empty() || saved == node->url ||
      !store_->UpdateUrl(guid, saved)) {
    return false;
  }
  if (const TabItem* open = TabMarked(tabs, guid)) {
    backend_->NavigateTabInPlace(where.instance, open->id, saved);
  }
  return true;
}

bool BookmarkActions::Delete(const Where& where,
                             const std::vector<TabItem>& tabs,
                             const std::string& guid) {
  if (!store_) {
    return false;
  }
  const std::vector<BookmarkNode> nodes = Nodes(where);
  if (!FindNode(nodes, guid)) {
    return false;
  }
  const std::set<std::string> gone = Subtree(nodes, guid);
  if (!store_->Delete(guid)) {
    return false;
  }
  // What was remembered of the folders that went goes with them.
  const std::set<std::string> expanded = store_->ExpandedFolders();
  for (const BookmarkNode& node : nodes) {
    if (node.folder && gone.count(node.guid) && expanded.count(node.guid)) {
      store_->SetFolderExpanded(node.guid, false);
    }
  }
  // Mac clears the binding and then closes the page (BS:9432-9486); a bound
  // split's every pane (BrowserState.swift:9620-9662).
  std::set<std::string> splits;
  const Bindings before = SplitsOf(where.instance);
  const auto browser = bound_.find(where.instance);
  if (browser != bound_.end()) {
    for (const std::string& node : gone) {
      const auto bound = browser->second.find(node);
      if (bound != browser->second.end()) {
        splits.insert(bound->second.split);
        browser->second.erase(bound);
      }
    }
  }
  Save(where, before, tabs);
  std::vector<std::pair<int32_t, bool>> open;  // The tab, marked.
  for (const TabItem& tab : tabs) {
    const bool marked = !tab.tag.empty() && gone.count(tab.tag) > 0;
    if (marked || (!tab.split_id.empty() && splits.count(tab.split_id))) {
      open.emplace_back(tab.id, marked);
    }
  }
  for (const auto& [tab, marked] : open) {
    if (marked) {
      backend_->SetTabTag(where.instance, tab, "");
    }
    backend_->CloseTab(where.instance, tab);
  }
  return true;
}

void BookmarkActions::Close(const Where& where,
                            const std::vector<TabItem>& tabs,
                            const std::string& guid) {
  std::vector<int32_t> open;
  if (const BoundSplit* live = LiveSplit(where, tabs, guid)) {
    // Copied before the closes: closing a pane may end the binding.
    for (const TabItem& tab : tabs) {
      if (tab.split_id == live->split) {
        open.push_back(tab.id);
      }
    }
  } else if (const TabItem* marked = TabMarked(tabs, guid)) {
    open.push_back(marked->id);
  }
  const int64_t instance = where.instance;
  for (int32_t tab : open) {
    backend_->CloseTab(instance, tab);
  }
}

bool BookmarkActions::CloseSplitSavedInSidebar(const Where& where,
                                               const std::vector<TabItem>& tabs,
                                               int32_t tab) {
  const TabItem* pane = FindTab(tabs, tab);
  const auto browser = bound_.find(where.instance);
  if (!pane || pane->split_id.empty() || browser == bound_.end()) {
    return false;
  }
  for (const auto& [guid, bound] : browser->second) {
    if (bound.split == pane->split_id) {
      // A copy: Close may end the binding.
      const std::string node = guid;
      Close(where, tabs, node);
      return true;
    }
  }
  return false;
}

void BookmarkActions::ForgetBrowser(int64_t browser) {
  bound_.erase(browser);
}

bool BookmarkActions::NeedsConfirmation(const Where& where,
                                        const std::string& guid) const {
  const std::vector<BookmarkNode> nodes = Nodes(where);
  const BookmarkNode* node = FindNode(nodes, guid);
  if (!node || !node->folder) {
    return false;
  }
  for (const BookmarkNode& other : nodes) {
    if (other.parent == guid) {
      return true;
    }
  }
  return false;
}

bool BookmarkActions::CanReplaceSavedUrl(const BookmarkRow& row) {
  // Mac replacementPageForBookmark normalizes the tab's address first
  // (BrowserState+Bookmark.swift:519-531).
  return row.tab != 0 && !row.tab_url.empty() &&
         !SameStoredUrl(row.tab_url, row.node.url);
}

void BookmarkActions::ReplaceSavedUrl(const Where& where,
                                      const std::vector<TabItem>& tabs,
                                      const std::string& guid) {
  const TabItem* open = TabMarked(tabs, guid);
  if (!store_ || !open) {
    return;
  }
  const std::vector<BookmarkNode> nodes = Nodes(where);
  const BookmarkNode* node = FindNode(nodes, guid);
  if (!node || node->folder) {
    return;
  }
  BookmarkRow row;
  row.node = *node;
  row.tab = open->id;
  row.tab_url = open->url;
  if (CanReplaceSavedUrl(row) && store_->UpdateUrl(guid, open->url)) {
    pinned_->ForgetSeen(where.instance, open->id);
  }
}

std::vector<BookmarkActions::FolderEntry> BookmarkActions::FolderList(
    const Where& where) const {
  // The tree comes parents first, depth first and in order (Nodes), so the
  // folders in that order are Mac's walk; a folder's depth is its parent's
  // plus one.
  std::vector<FolderEntry> list;
  std::map<std::string, int> depth_of;
  for (const BookmarkNode& node : Nodes(where)) {
    if (!node.folder) {
      continue;
    }
    const auto parent = depth_of.find(node.parent);
    const int depth = parent == depth_of.end() ? 1 : parent->second + 1;
    depth_of[node.guid] = depth;
    list.push_back({node.guid, node.title, depth});
  }
  return list;
}

bool BookmarkActions::Edit(const Where& where,
                           const std::vector<TabItem>& tabs,
                           const std::string& guid,
                           const std::string& title,
                           const std::string& url,
                           const std::string& folder,
                           const std::string& folder_at_open) {
  if (!store_) {
    return false;
  }
  const std::vector<BookmarkNode> nodes = Nodes(where);
  const BookmarkNode* found = FindNode(nodes, guid);
  if (!found || found->folder) {
    return false;  // Deleted while the editor was open.
  }
  const BookmarkNode node = *found;
  const auto tell = [this](const char* text) {
    if (problem_) {
      problem_(text);
    }
  };
  // Mac updateBookmark, then moveBookmark as a write of its own: the first
  // one's failure is only logged (BookmarkModel+Sidebar.swift:509-528,
  // LocalStore+Bookmark.swift:1310-1324).
  bool written = false;
  const std::optional<std::string> normalized = NormalizeEditedUrl(url);
  const std::string saved = normalized ? ForFrameworkUrl(*normalized) : "";
  if (!normalized) {
    tell("the edited bookmark's address is not a URL; name and address kept");
  } else if (!store_->Update(guid, title, saved)) {
    tell("the store refused the edited bookmark's name and address");
  } else {
    written = true;
  }
  bool moved = true;
  // Changed against the folder shown when the editor opened (Mac
  // originalParentGuid, BookmarkModel+Sidebar.swift:476, :516-517).
  if (folder != folder_at_open &&
      !store_->Move(where.profile_id, guid, folder, "")) {
    tell("the store refused to move the edited bookmark; it stays in place");
    moved = false;
  }
  // Only a changed address loads the bound tab (BookmarkModel.swift:600-613).
  if (written && saved != node.url) {
    if (const TabItem* open = TabMarked(tabs, guid)) {
      backend_->NavigateTabInPlace(where.instance, open->id, saved);
    }
  }
  return written && moved;
}

bool BookmarkActions::Move(const Where& where,
                           const std::string& guid,
                           const std::string& parent,
                           const std::string& before) {
  if (!store_ || CheckBookmarkMove(Nodes(where), guid, parent, before) !=
                     BookmarkMoveCheck::kMoves) {
    return false;
  }
  if (!store_->Move(where.profile_id, guid, parent, before)) {
    if (problem_) {
      problem_("the store refused to move a bookmark; it stays in place");
    }
    return false;
  }
  return true;
}

bool BookmarkActions::MoveTabToBookmarks(const Where& where,
                                         const std::vector<TabItem>& tabs,
                                         int32_t tab,
                                         const std::string& parent,
                                         const std::string& before,
                                         const std::vector<TabSplit>& splits) {
  const TabItem* item = FindTab(tabs, tab);
  if (!Usable() || !item || !HasPlace(where, parent, before)) {
    return false;
  }
  const bool grouped = !item->group_id.empty();
  if (const TabSplit* split = FindSplitOfTab(splits, tab)) {
    return CanTakeSplit(where, tabs, *split) &&
           MakeAt(
               where, parent, before,
               [&] { return AddSplit(where, tabs, *split, parent); },
               [&](const std::string& guid) {
                 // One call takes the split out of its group whole.
                 if (grouped &&
                     !backend_->RemoveTabFromGroup(where.instance, tab)) {
                   return false;
                 }
                 BindSplit(where, tabs, guid, split->id);
                 return true;
               },
               "the dropped split stays in the tab list");
  }
  if (!CanTakeTab(*item)) {
    return false;
  }
  return MakeAt(
      where, parent, before, [&] { return AddTab(where, tabs, tab, parent); },
      [&](const std::string& guid) {
        // Mac prepareNormalTabForBookmark (BrowserState.swift:9185-9211): a
        // marked tab is in no group.
        return (!grouped ||
                backend_->RemoveTabFromGroup(where.instance, tab)) &&
               backend_->SetTabTag(where.instance, tab, guid);
      },
      "the dropped tab stays a tab");
}

bool BookmarkActions::MoveGroupToBookmarks(
    const Where& where,
    const std::vector<TabItem>& tabs,
    const std::string& group,
    const std::string& title,
    const std::string& parent,
    const std::string& before,
    const std::vector<TabSplit>& splits) {
  // The group's tabs in their order, a split once, at its first pane's place.
  struct Member {
    int32_t tab = 0;
    const TabSplit* split = nullptr;
    std::string guid;  // Its bookmark.
  };
  std::vector<Member> members;
  const auto in_group = [&](int32_t tab) {
    return FindTab(tabs, tab)->group_id == group;
  };
  for (const TabItem& tab : tabs) {
    if (group.empty() || tab.group_id != group) {
      continue;
    }
    const TabSplit* split = FindSplitOfTab(splits, tab.id);
    if (split) {
      if (std::ranges::find(members, split, &Member::split) != members.end()) {
        continue;
      }
      if (!CanTakeSplit(where, tabs, *split) ||
          !std::ranges::all_of(split->tabs, in_group)) {
        return false;
      }
    } else if (!CanTakeTab(tab)) {
      return false;
    }
    members.push_back({tab.id, split, std::string()});
  }
  if (!Usable() || members.empty() || !HasPlace(where, parent, before)) {
    return false;
  }
  return MakeAt(
      where, parent, before,
      [&] {
        std::string folder = store_->CreateFolder(
            where.profile_id, where.space_id, parent, title);
        if (folder.empty()) {
          return folder;
        }
        for (Member& member : members) {
          member.guid = member.split
                            ? AddSplit(where, tabs, *member.split, folder)
                            : AddTab(where, tabs, member.tab, folder);
          if (member.guid.empty()) {
            store_->Delete(folder);
            return std::string();
          }
        }
        return folder;
      },
      [&](const std::string&) {
        // A marked tab is in no group. Not CloseTabGroup, which closes the
        // tabs: on Mac they have left the group by then
        // (BrowserState.swift:9185-9202, :9327-9334).
        if (!backend_->UngroupTabGroup(where.instance, group)) {
          return false;
        }
        std::vector<int32_t> marked;
        for (const Member& member : members) {
          if (member.split) {
            continue;
          }
          if (!backend_->SetTabTag(where.instance, member.tab, member.guid)) {
            for (const int32_t tab : marked) {
              backend_->SetTabTag(where.instance, tab, std::string());
            }
            return false;
          }
          marked.push_back(member.tab);
        }
        // Last, as nothing can fail any more. The split left the group whole.
        for (const Member& member : members) {
          if (member.split) {
            BindSplit(where, tabs, member.guid, member.split->id);
          }
        }
        return true;
      },
      "the dropped group's tabs stay tabs");
}

bool BookmarkActions::HasPlace(const Where& where,
                               const std::string& parent,
                               const std::string& before) const {
  const std::vector<BookmarkNode> nodes = Nodes(where);
  const BookmarkNode* folder = FindNode(nodes, parent);
  const BookmarkNode* next = FindNode(nodes, before);
  return (parent.empty() || (folder && folder->folder)) &&
         (before.empty() || (next && next->parent == parent));
}

bool BookmarkActions::MakeAt(
    const Where& where,
    const std::string& parent,
    const std::string& before,
    const std::function<std::string()>& add,
    const std::function<bool(const std::string& guid)>& take,
    const char* stays) {
  const auto refused = [&](const char* what) {
    if (problem_) {
      problem_(std::string(what) + "; " + stays);
    }
    return false;
  };
  const std::string guid = add();
  if (guid.empty()) {
    return refused("the store refused to make a bookmark");
  }
  if (!before.empty() &&
      !store_->Move(where.profile_id, guid, parent, before)) {
    store_->Delete(guid);
    return refused("the store refused to place a new bookmark");
  }
  if (!take(guid)) {
    store_->Delete(guid);
    return refused("a new bookmark could not take over what was dropped");
  }
  return true;
}

bool BookmarkActions::MoveToPinned(const Where& where,
                                   const std::vector<TabItem>& tabs,
                                   const std::string& guid,
                                   const std::string& before,
                                   const std::vector<TabSplit>& splits) {
  if (!Usable()) {
    return false;
  }
  const std::vector<BookmarkNode> nodes = Nodes(where);
  const BookmarkNode* node = FindNode(nodes, guid);
  if (!node || node->folder || node->url.empty()) {
    return false;
  }
  if (!node->panes.empty()) {
    return MoveSplitToPinned(where, tabs, *node, before, splits);
  }
  const TabItem* open = TabMarked(tabs, guid);
  // As PinnedActions::Pin refuses a pane; a grouped tab's mark would leave a
  // pinned tab in the group.
  if (open && (!open->split_id.empty() || !open->group_id.empty())) {
    return false;
  }
  // Without the tab that is the record's by then: Delete closes the others.
  std::vector<TabItem> others = tabs;
  if (open) {
    std::erase_if(others,
                  [open](const TabItem& tab) { return tab.id == open->id; });
  }
  return !pinned_
              ->PinPage(where, node->url, node->title, before,
                        open ? open->id : 0, guid,
                        [&] { return Delete(where, others, guid); })
              .empty();
}

bool BookmarkActions::MoveToTabs(const Where& where,
                                 const std::vector<TabItem>& tabs,
                                 const std::string& guid,
                                 int32_t before) {
  if (!Usable()) {
    return false;
  }
  const std::vector<BookmarkNode> nodes = Nodes(where);
  const BookmarkNode* node = FindNode(nodes, guid);
  if (!node || node->folder || TrimSpaces(node->url).empty()) {
    return false;
  }
  if (!node->panes.empty()) {
    return MoveSplitToTabs(where, tabs, *node, before);
  }
  const auto refused = [this](const char* what) {
    if (problem_) {
      problem_(std::string(what) + "; the dropped bookmark stays a bookmark");
    }
    return false;
  };
  const int64_t browser = where.instance;
  const TabItem* open = TabMarked(tabs, guid);
  if (!open) {
    // No mark, as on Mac: the page is a normal tab's from the start, so a URL
    // rule may send it to another Space. It is not lost then, and the bookmark
    // goes all the same.
    const int32_t made = backend_->OpenTab(browser, node->url);
    if (made == 0) {
      return refused("a bookmark's page could not be opened");
    }
    const bool placed =
        before == 0 || backend_->PlaceNewTabBefore(browser, made, before);
    if (!placed || !Delete(where, tabs, guid)) {
      backend_->CloseTab(browser, made);
      return refused(placed ? "a bookmark could not be deleted"
                            : "a bookmark's new tab could not be placed");
    }
    return true;
  }
  const int32_t tab = open->id;
  if (!backend_->SetTabTag(browser, tab, "")) {
    return refused("the mark of a bookmark's tab could not be cleared");
  }
  const bool moved = before == 0
                         ? backend_->MoveTabToEnd(browser, tab)
                         : backend_->MoveTabBefore(browser, tab, before);
  // Without the tab that is a normal one by then: Delete closes the others.
  std::vector<TabItem> others = tabs;
  std::erase_if(others, [tab](const TabItem& item) { return item.id == tab; });
  if (!moved || !Delete(where, others, guid)) {
    backend_->SetTabTag(browser, tab, guid);
    return refused(moved ? "a bookmark could not be deleted"
                         : "a bookmark's tab could not be moved");
  }
  return true;
}

bool BookmarkActions::AwaitsSplit(const Where& where,
                                  const std::vector<TabItem>& tabs,
                                  const std::string& guid) const {
  return !LiveSplit(where, tabs, guid) &&
         SplitsOf(where.instance).count(guid) > 0;
}

bool BookmarkActions::WithoutBinding(const Where& where,
                                     const std::vector<TabItem>& tabs,
                                     const std::string& guid,
                                     const std::function<bool()>& then) {
  const Bindings before = SplitsOf(where.instance);
  const auto was = bound_[where.instance].extract(guid);
  Save(where, before, tabs);
  if (then()) {
    return true;
  }
  if (!was.empty()) {
    const Bindings without = SplitsOf(where.instance);
    bound_[where.instance][guid] = was.mapped();
    Save(where, without, tabs);
  }
  return false;
}

bool BookmarkActions::MoveSplitToTabs(const Where& where,
                                      const std::vector<TabItem>& tabs,
                                      const BookmarkNode& node,
                                      int32_t before) {
  if (AwaitsSplit(where, tabs, node.guid)) {
    return false;
  }
  const int64_t browser = where.instance;
  const char* problem = "";
  const auto refused = [&] {
    if (problem_) {
      problem_(std::string(problem) +
               "; the dropped bookmark stays a bookmark");
    }
    return false;
  };
  if (const BoundSplit* live = LiveSplit(where, tabs, node.guid)) {
    // One move takes the whole split along. The binding goes first: Delete
    // closes the panes of a split that is still bound (Mac BrowserState.swift:
    // 9888-9898).
    const int32_t pane =
        std::ranges::find(tabs, live->split, &TabItem::split_id)->id;
    const bool done = WithoutBinding(where, tabs, node.guid, [&] {
      problem = "a bookmark's split could not be moved";
      if (!(before == 0 ? backend_->MoveTabToEnd(browser, pane)
                        : backend_->MoveTabBefore(browser, pane, before))) {
        return false;
      }
      problem = "a split bookmark could not be deleted";
      return Delete(where, tabs, node.guid);
    });
    return done || refused();
  }
  const std::string made = OpenPagesAsSplit(*backend_, browser, SplitUrls(node),
                                            node.layout == "horizontal");
  if (made.empty()) {
    problem = "a split bookmark's pages could not be opened as a split";
    return refused();
  }
  std::vector<int32_t> panes;
  TabsSnapshot now;
  if (backend_->Snapshot(browser, &now)) {
    for (const TabItem& item : now.items) {
      if (item.split_id == made) {
        panes.push_back(item.id);
      }
    }
  }
  const bool placed =
      before == 0 || (!panes.empty() &&
                      backend_->MoveTabBefore(browser, panes.front(), before));
  if (!placed || !Delete(where, tabs, node.guid)) {
    for (int32_t pane : panes) {
      backend_->CloseTab(browser, pane);
    }
    problem = placed ? "a split bookmark could not be deleted"
                     : "a split bookmark's new split could not be placed";
    return refused();
  }
  return true;
}

bool BookmarkActions::MoveSplitToPinned(const Where& where,
                                        const std::vector<TabItem>& tabs,
                                        const BookmarkNode& node,
                                        const std::string& before,
                                        const std::vector<TabSplit>& splits) {
  if (AwaitsSplit(where, tabs, node.guid)) {
    return false;
  }
  // The saved pages; a pane without a title has its address for one (Mac
  // splitPanes, BookmarkModel.swift:1056-1064).
  std::vector<PinStore::PinPane> panes = {{node.url, node.title}};
  for (const SplitPane& pane : node.panes) {
    panes.push_back({pane.url, pane.title.empty() ? pane.url : pane.title});
  }
  bool stacked = node.layout == "horizontal";
  std::vector<int32_t> open;
  if (const BoundSplit* live = LiveSplit(where, tabs, node.guid)) {
    const auto split = std::ranges::find(splits, live->split, &TabSplit::id);
    // A pane closed or added since: which record a pane is of is not known.
    if (split == splits.end() || split->tabs.size() != panes.size()) {
      return false;
    }
    stacked = split->horizontal;
    open = split->tabs;
  }
  return !pinned_
              ->PinPages(where, tabs, panes,
                         stacked ? "horizontal" : "vertical", before, open,
                         [&] {
                           return WithoutBinding(where, tabs, node.guid, [&] {
                             return Delete(where, tabs, node.guid);
                           });
                         })
              .empty();
}

bool BookmarkActions::MovePinToBookmarks(const Where& where,
                                         const std::vector<TabItem>& tabs,
                                         const std::string& guid,
                                         const std::string& parent,
                                         const std::string& before,
                                         const std::vector<TabSplit>& splits) {
  const std::optional<PinnedActions::Page> page =
      Usable() ? pinned_->PageOf(where, tabs, guid) : std::nullopt;
  if (!page) {
    return MovePinnedSplitToBookmarks(where, tabs, guid, parent, before,
                                      splits);
  }
  if (!HasPlace(where, parent, before)) {
    return false;
  }
  return MakeAt(
      where, parent, before,
      [&] {
        FaviconBitmap live;
        return AddPage(where, page->url, page->title, parent,
                       IconFor(where, *page, &live));
      },
      [&](const std::string& made) {
        return pinned_->HandOver(where, guid, page->tab, made);
      },
      "the dropped pinned tab stays pinned");
}

const FaviconBitmap* BookmarkActions::IconFor(const Where& where,
                                              const PinnedActions::Page& page,
                                              FaviconBitmap* live) const {
  const bool has_live = page.tab != 0 &&
                        backend_->FaviconBgra(where.instance, page.tab, live) &&
                        live->Valid();
  return has_live ? live : pinned_->IconOf(page.guid);
}

bool BookmarkActions::MovePinnedSplitToBookmarks(
    const Where& where,
    const std::vector<TabItem>& tabs,
    const std::string& guid,
    const std::string& parent,
    const std::string& before,
    const std::vector<TabSplit>& splits) {
  const std::optional<PinnedActions::SplitPages> pages =
      Usable() ? pinned_->SplitPagesOf(where, tabs, splits, guid)
               : std::nullopt;
  BookmarkNode node;
  if (!pages || !SplitBookmark(pages->panes, pages->stacked, &node) ||
      !HasPlace(where, parent, before)) {
    return false;
  }
  node.parent = parent;
  const bool all_open = std::ranges::none_of(
      pages->panes,
      [](const PinnedActions::Page& pane) { return pane.tab == 0; });
  return MakeAt(
      where, parent, before,
      [&] {
        FaviconBitmap live;
        return store_->CreateSplitBookmark(
            where.profile_id, where.space_id, node,
            IconFor(where, pages->panes[0], &live));
      },
      [&](const std::string& made) {
        std::string split = pages->split;
        if (all_open && split.empty()) {
          split = pinned_->JoinSplit(where, tabs, guid);
          if (split.empty()) {
            return false;
          }
        }
        if (!pinned_->HandOverSplit(where, tabs, guid)) {
          return false;
        }
        // Last, as nothing can fail any more.
        if (all_open) {
          BindSplit(where, tabs, made, split);
        }
        return true;
      },
      "the dropped pinned split stays pinned");
}

bool BookmarkActions::EditIntoNewFolder(const Where& where,
                                        const std::vector<TabItem>& tabs,
                                        const std::string& guid,
                                        const std::string& title,
                                        const std::string& url,
                                        const std::string& folder_name,
                                        const std::string& folder_at_open) {
  if (!store_) {
    return false;
  }
  // No folder is left behind for a bookmark that is gone (Mac makes it
  // first; its edit then finds no row).
  const std::vector<BookmarkNode> nodes = Nodes(where);
  const BookmarkNode* found = FindNode(nodes, guid);
  const std::string name = TrimSpaces(folder_name);
  if (!found || found->folder || name.empty()) {
    return false;
  }
  // The top level of this Space, not inside the folder that was selected
  // (BookmarkModel+Sidebar.swift:490-496).
  const std::string made = NewFolder(where, "", name);
  if (made.empty()) {
    if (problem_) {
      problem_("the store refused to make the new folder; nothing was saved");
    }
    return false;
  }
  return Edit(where, tabs, guid, title, url, made, folder_at_open);
}

void BookmarkActions::OpenInNewTab(const Where& where,
                                   const std::string& guid) {
  const std::vector<BookmarkNode> nodes = Nodes(where);
  const BookmarkNode* node = FindNode(nodes, guid);
  if (node && !node->folder) {
    backend_->OpenTab(where.instance, node->url);
  }
}

void BookmarkActions::OpenSplitInNewTab(const Where& where,
                                        const std::string& guid) {
  const std::vector<BookmarkNode> nodes = Nodes(where);
  const BookmarkNode* node = FindNode(nodes, guid);
  if (!node || node->folder || node->panes.empty()) {
    return;
  }
  // Bound to nothing, so a split already bound to the bookmark stays bound
  // (Mac openSplitInNewTab passes no bookmark guid, BookmarkModel+Sidebar.
  // swift:339-346).
  OpenPagesAsSplit(*backend_, where.instance, SplitUrls(*node),
                   node->layout == "horizontal");
}

void BookmarkActions::ConvertSplitLayout(const Where& where,
                                         const std::vector<TabItem>& tabs,
                                         const std::string& guid) {
  const std::vector<BookmarkNode> nodes = Nodes(where);
  const BookmarkNode* node = FindNode(nodes, guid);
  if (!store_ || !node || node->folder || node->panes.empty()) {
    return;
  }
  const bool to_stacked = node->layout != "horizontal";
  if (!store_->SetSplitLayout(guid, to_stacked ? "horizontal" : "vertical")) {
    return;
  }
  // A split bound to the bookmark takes the layout too (Mac
  // updateBookmarkSplitLayout, BrowserState+Bookmark.swift:296-302).
  if (const BoundSplit* live = LiveSplit(where, tabs, guid)) {
    backend_->SetSplitLayout(where.instance, live->split, to_stacked);
  }
}

}  // namespace phi_client
