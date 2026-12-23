// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#ifndef CLIENT_BOOKMARK_MANAGER_PAGE_JSON_H_
#define CLIENT_BOOKMARK_MANAGER_PAGE_JSON_H_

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

// One row of the page's tree.
struct BookmarkManagerRow {
  std::string guid;
  std::string parent;  // The folder's guid, "" for the top level.
  std::string title;   // As shown.
  std::string url;     // "" for a folder.
  bool folder = false;
  bool expanded = false;  // An open folder.
};

// The one message of the page, bookmarks_expand: open or close a folder.
struct BookmarkManagerPageMessage {
  std::string guid;
  bool expanded = false;
};

// The message `json` is, or nullopt when it is not one: not an object of
// this version, another type, a member missing or of another kind, an empty
// guid.
std::optional<BookmarkManagerPageMessage> ParseBookmarkManagerPageMessage(
    std::string_view json);

// The bookmarks_tree message for `rows`.
std::string BookmarksTreeMessage(const std::vector<BookmarkManagerRow>& rows);

}  // namespace phi_client

#endif  // CLIENT_BOOKMARK_MANAGER_PAGE_JSON_H_
