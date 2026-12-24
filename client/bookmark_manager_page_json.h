// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#ifndef CLIENT_BOOKMARK_MANAGER_PAGE_JSON_H_
#define CLIENT_BOOKMARK_MANAGER_PAGE_JSON_H_

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace phi_client {

// The JSON half of the Bookmarks page's channel
// (client/bookmark_manager_page.h). Declared here, written in
// client/store/bookmark_manager_page_json.cc, which is compiled with the
// core's JSON reader (the rest of the client has none).

// The version every message of the channel carries ("v").
inline constexpr int kBookmarkManagerPageProtocolVersion = 1;

// A page of a split bookmark after the first.
struct BookmarkManagerPane {
  std::string title;  // As shown.
  std::string url;

  friend bool operator==(const BookmarkManagerPane&,
                         const BookmarkManagerPane&) = default;
};

// One row of the page's tree.
struct BookmarkManagerRow {
  std::string guid;
  std::string parent;  // The folder's guid, "" for the top level.
  std::string title;   // As shown.
  std::string url;     // "" for a folder.
  bool folder = false;
  bool expanded = false;  // An open folder.
  // A split bookmark's pages after the first, one to three; empty for every
  // other row. The empty braces as in BookmarkNode (bookmark_store.h).
  std::vector<BookmarkManagerPane>
      panes{};  // NOLINT(readability-redundant-member-init)
  // "vertical" (side by side) or "horizontal" (stacked); "" without panes.
  std::string layout{};  // NOLINT(readability-redundant-member-init)
  // The title as saved, which is what is edited; blank where `title` stands
  // in for it.
  std::string saved_title{};  // NOLINT(readability-redundant-member-init)

  friend bool operator==(const BookmarkManagerRow&,
                         const BookmarkManagerRow&) = default;
};

// The Space named beside the page's heading.
struct BookmarkManagerSpace {
  std::string name;
  std::string icon;  // The stored icon value (ui/src/app/PhiIcon.tsx).

  friend bool operator==(const BookmarkManagerSpace&,
                         const BookmarkManagerSpace&) = default;
};

// A message of the page.
struct BookmarkManagerPageMessage {
  enum class Kind {
    kExpand,      // bookmarks_expand: open or close the folder `guid`.
    kOpen,        // bookmarks_open: go to the bookmark `guid`'s tab.
    kOpenNewTab,  // bookmarks_open_new_tab: `guids` in tabs of their own.
    kRename,      // bookmarks_rename: `text` is the name typed for `guid`.
    kSetUrl,      // bookmarks_set_url: `text` is the address typed for it.
    kNewFolder,   // bookmarks_new_folder: in the folder `guid`.
    kEditor,      // bookmarks_editor: open the editor of the bookmark `guid`.
    kDelete,      // bookmarks_delete: the rows `guids`.
  };
  Kind kind = Kind::kExpand;
  std::string guid;  // Only kNewFolder's may be "": the top level.
  bool expanded = false;
  std::vector<std::string> guids;  // Never empty for kOpenNewTab, kDelete.
  std::string text;                // As typed.
  bool first = false;              // kNewFolder: the first in it, not the last.
};

// The message `json` is, or nullopt when it is not one: not an object of
// this version, another type, a member missing or of another kind, an empty
// guid, no guid in a list.
std::optional<BookmarkManagerPageMessage> ParseBookmarkManagerPageMessage(
    std::string_view json);

// The bookmarks_tree message for `rows`; `space` nullopt names none.
std::string BookmarksTreeMessage(
    const std::vector<BookmarkManagerRow>& rows,
    const std::optional<BookmarkManagerSpace>& space);

// The bookmarks_icons message: the page asks for its row icons under `panel`
// and, those it has not got yet, once more under a higher `epoch`.
std::string BookmarksIconsMessage(int32_t panel, int epoch);

// The bookmarks_edit message: the page edits the name of the row `guid`.
std::string BookmarksEditMessage(const std::string& guid);

}  // namespace phi_client

#endif  // CLIENT_BOOKMARK_MANAGER_PAGE_JSON_H_
