// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#include "client/gnome_shortcuts.h"

#include <dlfcn.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "chrome/browser/phinomenon/phi_framework/phi_linux_shell_api.h"

namespace phi_client {

using phi_framework::kShellKeyAlt;
using phi_framework::kShellKeyCtrl;
using phi_framework::kShellKeyShift;
using phi_framework::PhiShellChord;

namespace {

// The schemas GNOME keeps its shortcuts in: the window manager's, mutter's
// two, the shell's and the settings daemon's.
constexpr const char* kSchemas[] = {
    "org.gnome.desktop.wm.keybindings",
    "org.gnome.mutter.keybindings",
    "org.gnome.mutter.wayland.keybindings",
    "org.gnome.shell.keybindings",
    "org.gnome.settings-daemon.plugins.media-keys",
};

struct Name {
  std::string_view name;
  int32_t vk;
};

// X key names and the Windows key codes of their keys on the US layout.
constexpr Name kKeys[] = {
    {"BackSpace", 0x08},  {"Tab", 0x09},          {"Return", 0x0D},
    {"Escape", 0x1B},     {"space", 0x20},        {"Page_Up", 0x21},
    {"Prior", 0x21},      {"Page_Down", 0x22},    {"Next", 0x22},
    {"End", 0x23},        {"Home", 0x24},         {"Left", 0x25},
    {"Up", 0x26},         {"Right", 0x27},        {"Down", 0x28},
    {"Print", 0x2C},      {"Insert", 0x2D},       {"Delete", 0x2E},
    {"semicolon", 0xBA},  {"equal", 0xBB},        {"comma", 0xBC},
    {"minus", 0xBD},      {"period", 0xBE},       {"slash", 0xBF},
    {"grave", 0xC0},      {"bracketleft", 0xDB},  {"backslash", 0xDC},
    {"apostrophe", 0xDE}, {"bracketright", 0xDD},
};

std::string Lower(std::string_view text) {
  std::string lower(text);
  for (char& c : lower) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
  }
  return lower;
}

// The modifier between the angle brackets; none for one a recorded shortcut
// cannot have (Super and the like).
std::optional<uint32_t> Modifier(std::string_view name) {
  const std::string lower = Lower(name);
  if (lower == "control" || lower == "ctrl" || lower == "ctl" ||
      lower == "primary") {
    return kShellKeyCtrl;
  }
  if (lower == "shift" || lower == "shft") {
    return kShellKeyShift;
  }
  if (lower == "alt" || lower == "mod1") {
    return kShellKeyAlt;
  }
  return std::nullopt;
}

std::optional<int32_t> KeyCode(std::string_view name) {
  if (name.size() == 1) {
    const char c = name[0];
    if (c >= 'a' && c <= 'z') {
      return c - 'a' + 'A';
    }
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
      return c;
    }
    return std::nullopt;
  }
  for (int i = 1; i <= 24; ++i) {
    if (name == "F" + std::to_string(i)) {
      return 0x70 + i - 1;  // VK_F1.
    }
  }
  for (const Name& key : kKeys) {
    if (key.name == name) {
      return key.vk;
    }
  }
  return std::nullopt;
}

// The browser links GIO itself, so this opens the copy it has loaded; it is
// never closed. A handle finds the symbols of the libraries its library
// needs too: GObject's and GLib's.
std::shared_ptr<const GioApi> LoadLibGio(std::string* error) {
  void* handle = dlopen("libgio-2.0.so.0", RTLD_NOW | RTLD_LOCAL);
  if (!handle) {
    const char* message = dlerror();
    *error = message ? message : "libgio-2.0.so.0 cannot be opened";
    return nullptr;
  }
  auto api = std::make_shared<GioApi>();
  const char* missing = nullptr;
  auto find = [&](auto* field, const char* name) {
    void* symbol = dlsym(handle, name);
    *field =
        reinterpret_cast<std::remove_reference_t<decltype(*field)>>(symbol);
    if (!symbol && !missing) {
      missing = name;
    }
  };
  find(&api->schema_source_get_default, "g_settings_schema_source_get_default");
  find(&api->schema_source_lookup, "g_settings_schema_source_lookup");
  find(&api->schema_list_keys, "g_settings_schema_list_keys");
  find(&api->schema_get_key, "g_settings_schema_get_key");
  find(&api->schema_key_get_value_type, "g_settings_schema_key_get_value_type");
  find(&api->schema_key_unref, "g_settings_schema_key_unref");
  find(&api->schema_unref, "g_settings_schema_unref");
  find(&api->variant_type_equal, "g_variant_type_equal");
  find(&api->settings_new_full, "g_settings_new_full");
  find(&api->settings_get_strv, "g_settings_get_strv");
  find(&api->strfreev, "g_strfreev");
  find(&api->object_unref, "g_object_unref");
  if (missing) {
    *error = std::string("libgio-2.0.so.0 has no ") + missing;
    return nullptr;
  }
  return api;
}

// Adds the keys of one installed schema to `keys`.
void ReadSchema(const GioApi& gio,
                void* schema,
                std::vector<PhiShellChord>* keys) {
  void* settings = gio.settings_new_full(schema, nullptr, nullptr);
  char** names = gio.schema_list_keys(schema);
  for (char** name = names; name && *name; ++name) {
    void* key = gio.schema_get_key(schema, *name);
    // A GVariantType is its type string; "as" is an array of strings. Asking
    // for a string array of any other key ends the process.
    const bool strings =
        gio.variant_type_equal(gio.schema_key_get_value_type(key), "as") != 0;
    gio.schema_key_unref(key);
    if (!strings) {
      continue;
    }
    char** values = gio.settings_get_strv(settings, *name);
    for (char** value = values; value && *value; ++value) {
      if (const std::optional<PhiShellChord> chord = ParseAccelerator(*value)) {
        keys->push_back(*chord);
      }
    }
    gio.strfreev(values);
  }
  gio.strfreev(names);
  gio.object_unref(settings);
}

std::string CurrentDesktop() {
  const char* desktop = std::getenv("XDG_CURRENT_DESKTOP");
  return desktop ? desktop : "";
}

}  // namespace

bool IsGnomeDesktop(std::string_view desktop) {
  while (!desktop.empty()) {
    const size_t colon = desktop.find(':');
    if (desktop.substr(0, colon) == "GNOME") {
      return true;
    }
    if (colon == std::string_view::npos) {
      break;
    }
    desktop.remove_prefix(colon + 1);
  }
  return false;
}

std::optional<PhiShellChord> ParseAccelerator(std::string_view accelerator) {
  PhiShellChord chord = {0, 0};
  while (!accelerator.empty() && accelerator.front() == '<') {
    const size_t end = accelerator.find('>');
    if (end == std::string_view::npos) {
      return std::nullopt;
    }
    const std::optional<uint32_t> modifier =
        Modifier(accelerator.substr(1, end - 1));
    if (!modifier) {
      return std::nullopt;
    }
    chord.modifiers |= *modifier;
    accelerator.remove_prefix(end + 1);
  }
  const std::optional<int32_t> vk = KeyCode(accelerator);
  if (!vk) {
    return std::nullopt;
  }
  chord.vk = *vk;
  return chord;
}

GnomeShortcuts::GnomeShortcuts()
    : GnomeShortcuts(CurrentDesktop(), &LoadLibGio) {}

GnomeShortcuts::GnomeShortcuts(std::string desktop, LoadGio load)
    : desktop_(std::move(desktop)), load_(std::move(load)) {}

std::vector<PhiShellChord> GnomeShortcuts::Read() {
  if (!IsGnomeDesktop(desktop_)) {
    return {};
  }
  if (!load_tried_) {
    load_tried_ = true;
    std::string error;
    gio_ = load_(&error);
    if (!gio_) {
      LogFailureOnce(error);
    }
  }
  if (!gio_) {
    return {};
  }
  void* source = gio_->schema_source_get_default();
  if (!source) {
    LogFailureOnce("no settings schemas are installed");
    return {};
  }
  std::vector<PhiShellChord> keys;
  for (const char* id : kSchemas) {
    // Looked up first: settings for a schema that is not installed end the
    // process.
    if (void* schema = gio_->schema_source_lookup(source, id, 1)) {
      ReadSchema(*gio_, schema, &keys);
      gio_->schema_unref(schema);
    }
  }
  return keys;
}

void GnomeShortcuts::LogFailureOnce(const std::string& reason) {
  if (failure_logged_) {
    return;
  }
  failure_logged_ = true;
  std::fprintf(stderr, "[PhiClient] GNOME's shortcuts cannot be read: %s\n",
               reason.c_str());
}

}  // namespace phi_client
