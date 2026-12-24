// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// The Bookmarks page channel's JSON (client/bookmark_manager_page_json.h). It
// sits in client/store because it reads JSON with the core's reader, whose
// include roots only that directory is compiled with.

#include "client/bookmark_manager_page_json.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/values.h"

namespace phi_client {

namespace {

base::DictValue Envelope(const char* type) {
  base::DictValue message;
  message.Set("v", kBookmarkManagerPageProtocolVersion);
  message.Set("type", type);
  return message;
}

std::string Written(base::DictValue message) {
  std::string json;
  base::JSONWriter::Write(base::Value(std::move(message)), &json);
  return json;
}

}  // namespace

std::optional<BookmarkManagerPageMessage> ParseBookmarkManagerPageMessage(
    std::string_view json) {
  const std::optional<base::Value> value =
      base::JSONReader::Read(json, base::JSON_PARSE_RFC);
  if (!value || !value->is_dict()) {
    return std::nullopt;
  }
  const base::DictValue& message = value->GetDict();
  const std::string* type = message.FindString("type");
  if (message.FindInt("v") != kBookmarkManagerPageProtocolVersion || !type) {
    return std::nullopt;
  }
  using Kind = BookmarkManagerPageMessage::Kind;
  BookmarkManagerPageMessage read;
  if (*type == "bookmarks_open_new_tab" || *type == "bookmarks_delete") {
    read.kind = *type == "bookmarks_delete" ? Kind::kDelete : Kind::kOpenNewTab;
    const base::ListValue* guids = message.FindList("guids");
    if (!guids || guids->empty()) {
      return std::nullopt;
    }
    for (const base::Value& guid : *guids) {
      if (!guid.is_string() || guid.GetString().empty()) {
        return std::nullopt;
      }
      read.guids.push_back(guid.GetString());
    }
    return read;
  }
  if (*type == "bookmarks_new_folder") {
    read.kind = Kind::kNewFolder;
    const std::string* parent = message.FindString("parent");
    const std::optional<bool> first = message.FindBool("first");
    if (!parent || !first) {
      return std::nullopt;
    }
    read.guid = *parent;
    read.first = *first;
    return read;
  }
  const std::string* guid = message.FindString("guid");
  if (!guid || guid->empty()) {
    return std::nullopt;
  }
  read.guid = *guid;
  if (*type == "bookmarks_open" || *type == "bookmarks_editor") {
    read.kind = *type == "bookmarks_open" ? Kind::kOpen : Kind::kEditor;
    return read;
  }
  if (*type == "bookmarks_rename" || *type == "bookmarks_set_url") {
    const bool rename = *type == "bookmarks_rename";
    read.kind = rename ? Kind::kRename : Kind::kSetUrl;
    const std::string* text = message.FindString(rename ? "title" : "url");
    if (!text) {
      return std::nullopt;
    }
    read.text = *text;
    return read;
  }
  const std::optional<bool> expanded = message.FindBool("expanded");
  if (*type != "bookmarks_expand" || !expanded) {
    return std::nullopt;
  }
  read.expanded = *expanded;
  return read;
}

std::string BookmarksTreeMessage(
    const std::vector<BookmarkManagerRow>& rows,
    const std::optional<BookmarkManagerSpace>& space) {
  base::ListValue list;
  for (const BookmarkManagerRow& row : rows) {
    base::DictValue item;
    item.Set("guid", row.guid);
    item.Set("parent", row.parent);
    item.Set("title", row.title);
    item.Set("url", row.url);
    item.Set("folder", row.folder);
    item.Set("expanded", row.expanded);
    base::ListValue panes;
    for (const BookmarkManagerPane& pane : row.panes) {
      base::DictValue one;
      one.Set("title", pane.title);
      one.Set("url", pane.url);
      panes.Append(std::move(one));
    }
    item.Set("panes", std::move(panes));
    item.Set("layout", row.layout);
    item.Set("saved_title", row.saved_title);
    list.Append(std::move(item));
  }
  base::DictValue message = Envelope("bookmarks_tree");
  message.Set("rows", std::move(list));
  if (space) {
    base::DictValue named;
    named.Set("name", space->name);
    named.Set("icon", space->icon);
    message.Set("space", std::move(named));
  } else {
    message.Set("space", base::Value());
  }
  return Written(std::move(message));
}

std::string BookmarksIconsMessage(int32_t panel, int epoch) {
  base::DictValue message = Envelope("bookmarks_icons");
  message.Set("panel", panel);
  message.Set("epoch", epoch);
  return Written(std::move(message));
}

std::string BookmarksEditMessage(const std::string& guid) {
  base::DictValue message = Envelope("bookmarks_edit");
  message.Set("guid", guid);
  return Written(std::move(message));
}

}  // namespace phi_client
