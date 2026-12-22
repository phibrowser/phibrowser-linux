// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#ifndef CLIENT_GNOME_SHORTCUTS_H_
#define CLIENT_GNOME_SHORTCUTS_H_

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "chrome/browser/phinomenon/phi_framework/phi_linux_shell_api.h"

namespace phi_client {

// GNOME's own shortcuts, for the Shortcuts pane's notice (Mac
// SystemShortcutBindings.swift:11-53 reads the system's hotkeys for its own).
// Read only: nothing is registered or changed.

// The GIO functions the reader calls, under their GLib names without the
// "g_" ("g_settings_schema_" is "schema_"). GLib's types are opaque here. A
// table of pointers, so that the client library does not link GLib and a test
// can stand in for it.
struct GioApi {
  void* (*schema_source_get_default)();
  void* (*schema_source_lookup)(void* source, const char* id, int recursive);
  char** (*schema_list_keys)(void* schema);
  void* (*schema_get_key)(void* schema, const char* name);
  const void* (*schema_key_get_value_type)(void* key);
  void (*schema_key_unref)(void* key);
  void (*schema_unref)(void* schema);
  int (*variant_type_equal)(const void* a, const void* b);
  void* (*settings_new_full)(void* schema, void* backend, const char* path);
  char** (*settings_get_strv)(void* settings, const char* key);
  void (*strfreev)(char** list);
  void (*object_unref)(void* object);
};

// Whether `desktop`, a value of XDG_CURRENT_DESKTOP, names GNOME: one of its
// parts between colons is "GNOME" (Chromium's test, base/nix/xdg_util.cc).
bool IsGnomeDesktop(std::string_view desktop);

// A GTK accelerator ("<Control><Alt>Left") as a key the pane can compare, or
// nothing when a recorded shortcut cannot be that key: one with Super, a
// media or numpad key, "disabled", or a string that is no accelerator. Key
// names are read as on the US layout.
std::optional<phi_framework::PhiShellChord> ParseAccelerator(
    std::string_view accelerator);

// Reads the keys of GNOME's shortcuts from its settings. UI thread.
class GnomeShortcuts {
 public:
  // Gives the functions, or null and the reason.
  using LoadGio =
      std::function<std::shared_ptr<const GioApi>(std::string* error)>;

  // The process's desktop and the libgio the browser has loaded.
  GnomeShortcuts();
  GnomeShortcuts(std::string desktop, LoadGio load);

  // The keys as they are set now; empty off GNOME, where nothing is loaded
  // or read, and when the settings cannot be read (one log line). Empty is
  // no proof that a key is free.
  std::vector<phi_framework::PhiShellChord> Read();

 private:
  void LogFailureOnce(const std::string& reason);

  std::string desktop_;
  LoadGio load_;
  bool load_tried_ = false;
  bool failure_logged_ = false;
  std::shared_ptr<const GioApi> gio_;
};

}  // namespace phi_client

#endif  // CLIENT_GNOME_SHORTCUTS_H_
