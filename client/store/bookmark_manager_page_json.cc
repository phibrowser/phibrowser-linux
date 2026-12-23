// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// The Bookmarks page channel's JSON (client/bookmark_manager_page_json.h). It
// sits in client/store because it reads JSON with the core's reader, whose
// include roots only that directory is compiled with.

#include "client/bookmark_manager_page_json.h"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/values.h"

namespace phi_client {

std::optional<BookmarkManagerPageMessage> ParseBookmarkManagerPageMessage(
    std::string_view json) {
  const std::optional<base::Value> value =
      base::JSONReader::Read(json, base::JSON_PARSE_RFC);
  if (!value || !value->is_dict()) {
    return std::nullopt;
  }
  const base::DictValue& message = value->GetDict();
  const std::string* type = message.FindString("type");
  const std::string* guid = message.FindString("guid");
  const std::optional<bool> expanded = message.FindBool("expanded");
  if (message.FindInt("v") != kBookmarkManagerPageProtocolVersion || !type ||
      *type != "bookmarks_expand" || !guid || guid->empty() || !expanded) {
    return std::nullopt;
  }
  return BookmarkManagerPageMessage{*guid, *expanded};
}

std::string BookmarksTreeMessage(const std::vector<BookmarkManagerRow>& rows) {
  base::ListValue list;
  for (const BookmarkManagerRow& row : rows) {
    base::DictValue item;
    item.Set("guid", row.guid);
    item.Set("parent", row.parent);
    item.Set("title", row.title);
    item.Set("url", row.url);
    item.Set("folder", row.folder);
    item.Set("expanded", row.expanded);
    list.Append(std::move(item));
  }
  base::DictValue message;
  message.Set("v", kBookmarkManagerPageProtocolVersion);
  message.Set("type", "bookmarks_tree");
  message.Set("rows", std::move(list));
  std::string json;
  base::JSONWriter::Write(base::Value(std::move(message)), &json);
  return json;
}

}  // namespace phi_client
