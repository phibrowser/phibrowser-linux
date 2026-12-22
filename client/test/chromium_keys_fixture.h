// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#ifndef CLIENT_TEST_CHROMIUM_KEYS_FIXTURE_H_
#define CLIENT_TEST_CHROMIUM_KEYS_FIXTURE_H_

#include <string>
#include <utility>
#include <vector>

#include "client/key_text.h"
#include "client/shortcut_pane.h"
#include "client/shortcut_table.h"

namespace phi_client {

// The rows of Chromium's Linux accelerator table (accelerator_table.cc) that
// the menus show a key for and the client's own table does not hold.
inline std::vector<ChromiumAccelerator> ChromiumKeysOfTheMenus() {
  using phi_framework::kShellKeyCtrl;
  using phi_framework::kShellKeyShift;
  return {
      {35003, {'P', kShellKeyCtrl}, false},    // Print
      {37000, {'F', kShellKeyCtrl}, false},    // Find
      {38001, {0xBB, kShellKeyCtrl}, false},   // Zoom in
      {38003, {0xBD, kShellKeyCtrl}, false},   // Zoom out
      {38002, {'0', kShellKeyCtrl}, false},    // Actual size
      {35002, {'U', kShellKeyCtrl}, false},    // View source
      {35004, {'S', kShellKeyCtrl}, false},    // Save page
      {40286, {0x1B, kShellKeyShift}, false},  // Task manager
  };
}

// A table of the defaults and Chromium's keys of the menus, with
// `overrides` on top.
inline ShortcutTable TableOfTheMenus(const ShortcutOverrides& overrides = {}) {
  ShortcutTable table(ChromiumKeysOfTheMenus());
  table.SetOverrides(overrides);
  return table;
}

// What a menu builder is given: the key text of a command in `table`.
inline KeyTextFn KeyTextsOf(const ShortcutTable& table) {
  return [table](int command_id) { return KeyText(table, command_id); };
}

}  // namespace phi_client

#endif  // CLIENT_TEST_CHROMIUM_KEYS_FIXTURE_H_
