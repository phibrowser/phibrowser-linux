// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#ifndef CLIENT_KEY_TEXT_H_
#define CLIENT_KEY_TEXT_H_

#include <functional>
#include <string>

namespace phi_client {

// The text of the key a command runs on in the user's shortcut table, as the
// menus write it ("Ctrl+Shift+T"); empty when the command has no key. A menu
// builder is given one and asks it for each row it labels.
using KeyTextFn = std::function<std::string(int command_id)>;

// The key text of `command_id`; empty for no command (0) or no table.
inline std::string KeyTextOf(const KeyTextFn& key_text, int command_id) {
  return key_text && command_id != 0 ? key_text(command_id) : std::string();
}

}  // namespace phi_client

#endif  // CLIENT_KEY_TEXT_H_
