// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// GNOME's shortcuts for the Shortcuts pane's notice (Mac
// SystemShortcutBindings.swift:11-53). The accelerators are the defaults of
// GNOME's own schemas (org.gnome.desktop.wm.keybindings, org.gnome.mutter
// .wayland.keybindings, org.gnome.shell.keybindings).

#include "client/gnome_shortcuts.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "chrome/browser/phinomenon/phi_framework/phi_linux_shell_api.h"
#include "gtest/gtest.h"

namespace phi_client {
namespace {

using phi_framework::kShellKeyAlt;
using phi_framework::kShellKeyCtrl;
using phi_framework::kShellKeyShift;
using phi_framework::PhiShellChord;

constexpr uint32_t kC = kShellKeyCtrl;
constexpr uint32_t kS = kShellKeyShift;
constexpr uint32_t kA = kShellKeyAlt;

using Key = std::pair<int, uint32_t>;

Key Parsed(const std::string& accelerator) {
  const std::optional<PhiShellChord> chord = ParseAccelerator(accelerator);
  return chord ? Key(chord->vk, chord->modifiers) : Key(-1, 0);
}

std::vector<Key> KeysOf(const std::vector<PhiShellChord>& chords) {
  std::vector<Key> keys;
  keys.reserve(chords.size());
  for (const PhiShellChord& chord : chords) {
    keys.emplace_back(chord.vk, chord.modifiers);
  }
  return keys;
}

TEST(GnomeShortcutsTest, ParsesModifiersAndKeys) {
  EXPECT_EQ(Key(0x25, kC | kA), Parsed("<Control><Alt>Left"));
  EXPECT_EQ(Key(0x70, kC | kA), Parsed("<Primary><Alt>F1"));
  EXPECT_EQ(Key(0x75, kS | kA), Parsed("<Shift><Alt>F6"));
  EXPECT_EQ(Key(0x20, kA), Parsed("<Alt>space"));
  EXPECT_EQ(Key(0x1B, kC | kA), Parsed("<Control><Alt>Escape"));
  EXPECT_EQ(Key('T', kC), Parsed("<control>T"));
  EXPECT_EQ(Key('T', kC | kS), Parsed("<Ctrl><Shft>t"));
  EXPECT_EQ(Key('5', kC | kA), Parsed("<Ctl><Mod1>5"));
  EXPECT_EQ(Key(0x79, 0), Parsed("F10"));
  EXPECT_EQ(Key(0x87, 0), Parsed("F24"));
}

// The code Chromium gives the Print Screen key (VKEY_SNAPSHOT,
// keyboard_code_conversion_x.cc XK_Print), not VKEY_PRINT.
TEST(GnomeShortcutsTest, PrintIsThePrintScreenKey) {
  EXPECT_EQ(Key(0x2C, kA), Parsed("<Alt>Print"));
}

TEST(GnomeShortcutsTest, ParsesTheNamedKeysOfTheUsLayout) {
  const std::vector<std::pair<const char*, int>> named = {
      {"Up", 0x26},          {"Right", 0x27},       {"Down", 0x28},
      {"Page_Up", 0x21},     {"Prior", 0x21},       {"Page_Down", 0x22},
      {"Next", 0x22},        {"Home", 0x24},        {"End", 0x23},
      {"Insert", 0x2D},      {"Delete", 0x2E},      {"BackSpace", 0x08},
      {"Tab", 0x09},         {"Return", 0x0D},      {"minus", 0xBD},
      {"equal", 0xBB},       {"comma", 0xBC},       {"period", 0xBE},
      {"slash", 0xBF},       {"semicolon", 0xBA},   {"apostrophe", 0xDE},
      {"grave", 0xC0},       {"bracketleft", 0xDB}, {"backslash", 0xDC},
      {"bracketright", 0xDD}};
  for (const auto& [name, vk] : named) {
    EXPECT_EQ(Key(vk, kC), Parsed("<Control>" + std::string(name))) << name;
  }
}

// An entry of the settings daemon's list of the user's own shortcuts: a
// settings path, no key.
constexpr char kCustomPath[] = "/org/gnome/custom-keybindings/custom0/";

TEST(GnomeShortcutsTest, SkipsWhatCannotBeRecorded) {
  for (const char* accelerator : {"<Super>Page_Up",
                                  "<Super><Alt>Left",
                                  "<Meta>a",
                                  "<Hyper>a",
                                  "<Mod4>a",
                                  "<Release><Control>a",
                                  "XF86Keyboard",
                                  "<Super>Above_Tab",
                                  "<Alt>Above_Tab",
                                  "KP_Add",
                                  "<Control>plus",
                                  "F0",
                                  "F25",
                                  "F1x",
                                  "FF",
                                  "",
                                  "disabled",
                                  "<Control",
                                  "<Control>",
                                  "<>a",
                                  "Control>a",
                                  kCustomPath}) {
    EXPECT_EQ(Key(-1, 0), Parsed(accelerator)) << accelerator;
  }
}

// ---- The reader -----------------------------------------------------------

// A stand-in for GIO: schemas of keys, each with its type and its strings.
// Every object handed over is counted until it is freed.
struct FakeKey {
  std::string type = "as";
  std::vector<std::string> values;
};
using FakeSchema = std::map<std::string, FakeKey>;

struct Object {
  std::string kind;
  std::string id;
  std::string type;
};

struct FakeGio {
  bool no_source = false;
  std::map<std::string, FakeSchema> installed;
  std::vector<std::string> looked_up;
  std::vector<std::string> opened;
  std::vector<std::string> read;
  std::set<Object*> live;
  std::set<char**> live_lists;
  int bad_frees = 0;
};
FakeGio* g_gio = nullptr;

void* Make(const std::string& kind,
           const std::string& id,
           const std::string& type = "") {
  Object* made = new Object{kind, id, type};
  g_gio->live.insert(made);
  return made;
}

// Frees `object`, which must be a live one of `kind`.
void Free(void* object, const std::string& kind) {
  Object* it = static_cast<Object*>(object);
  if (g_gio->live.erase(it) == 0 || it->kind != kind) {
    ++g_gio->bad_frees;
    return;
  }
  delete it;
}

char** MakeList(const std::vector<std::string>& values) {
  char** list = new char*[values.size() + 1];
  for (size_t i = 0; i < values.size(); ++i) {
    list[i] = new char[values[i].size() + 1];
    std::memcpy(list[i], values[i].c_str(), values[i].size() + 1);
  }
  list[values.size()] = nullptr;
  g_gio->live_lists.insert(list);
  return list;
}

std::shared_ptr<const GioApi> FakeApi() {
  auto api = std::make_shared<GioApi>();
  api->schema_source_get_default = []() -> void* {
    // Not handed over: GLib keeps the default source.
    return g_gio->no_source ? nullptr : g_gio;
  };
  api->schema_source_lookup = [](void* source, const char* id,
                                 int recursive) -> void* {
    EXPECT_EQ(g_gio, source);
    EXPECT_NE(0, recursive);
    g_gio->looked_up.emplace_back(id);
    return g_gio->installed.count(id) ? Make("schema", id) : nullptr;
  };
  api->schema_list_keys = [](void* schema) {
    std::vector<std::string> names;
    for (const auto& [name, key] :
         g_gio->installed[static_cast<Object*>(schema)->id]) {
      names.push_back(name);
    }
    return MakeList(names);
  };
  api->schema_get_key = [](void* schema, const char* name) {
    return Make("key", name,
                g_gio->installed[static_cast<Object*>(schema)->id][name].type);
  };
  api->schema_key_get_value_type = [](void* key) -> const void* {
    return static_cast<Object*>(key)->type.c_str();
  };
  api->schema_key_unref = [](void* key) { Free(key, "key"); };
  api->schema_unref = [](void* schema) { Free(schema, "schema"); };
  api->variant_type_equal = [](const void* a, const void* b) -> int {
    return std::strcmp(static_cast<const char*>(a),
                       static_cast<const char*>(b)) == 0;
  };
  api->settings_new_full = [](void* schema, void* backend, const char* path) {
    EXPECT_EQ(nullptr, backend);
    EXPECT_EQ(nullptr, path);
    const std::string id = static_cast<Object*>(schema)->id;
    g_gio->opened.push_back(id);
    return Make("settings", id);
  };
  api->settings_get_strv = [](void* settings, const char* key) {
    const std::string id = static_cast<Object*>(settings)->id;
    g_gio->read.push_back(id + " " + key);
    return MakeList(g_gio->installed[id][key].values);
  };
  api->strfreev = [](char** list) {
    if (g_gio->live_lists.erase(list) == 0) {
      ++g_gio->bad_frees;
      return;
    }
    for (char** it = list; *it; ++it) {
      delete[] *it;
    }
    delete[] list;
  };
  api->object_unref = [](void* object) { Free(object, "settings"); };
  return api;
}

constexpr char kWm[] = "org.gnome.desktop.wm.keybindings";
constexpr char kMutter[] = "org.gnome.mutter.keybindings";
constexpr char kWayland[] = "org.gnome.mutter.wayland.keybindings";
constexpr char kShell[] = "org.gnome.shell.keybindings";
constexpr char kMediaKeys[] = "org.gnome.settings-daemon.plugins.media-keys";

class GnomeShortcutsReadTest : public testing::Test {
 protected:
  GnomeShortcutsReadTest() { g_gio = &gio_; }
  ~GnomeShortcutsReadTest() override {
    EXPECT_TRUE(gio_.live.empty());
    EXPECT_TRUE(gio_.live_lists.empty());
    EXPECT_EQ(0, gio_.bad_frees);
    g_gio = nullptr;
  }

  GnomeShortcuts Reader(const std::string& desktop = "ubuntu:GNOME") {
    return {desktop, [this](std::string*) {
              ++loads_;
              return FakeApi();
            }};
  }

  FakeGio gio_;
  int loads_ = 0;
};

TEST_F(GnomeShortcutsReadTest, ReadsTheKeysOfEveryInstalledSchema) {
  gio_.installed[kWm]["switch-to-workspace-right"].values = {
      "<Super>Page_Down", "<Super><Alt>Right", "<Control><Alt>Right"};
  gio_.installed[kWayland]["switch-to-session-1"].values = {"<Primary><Alt>F1"};
  gio_.installed[kShell]["screenshot"].values = {"<Shift>Print"};
  gio_.installed[kMediaKeys]["logout"].values = {"<Control><Alt>Delete"};
  gio_.installed[kMutter]["none"].values = {};
  GnomeShortcuts reader = Reader();
  EXPECT_EQ((std::vector<Key>{
                {0x27, kC | kA}, {0x70, kC | kA}, {0x2C, kS}, {0x2E, kC | kA}}),
            KeysOf(reader.Read()));
  // Read again each time, loaded once.
  gio_.installed[kWm]["switch-to-workspace-right"].values = {};
  EXPECT_EQ(3u, reader.Read().size());
  EXPECT_EQ(1, loads_);
}

TEST_F(GnomeShortcutsReadTest, OffGnomeReadsNothing) {
  gio_.installed[kWm]["close"].values = {"<Alt>F4"};
  for (const char* desktop : {"", "KDE", "GNOME-Flashback", "gnome", "XFCE:"}) {
    GnomeShortcuts reader = Reader(desktop);
    EXPECT_TRUE(reader.Read().empty()) << desktop;
  }
  EXPECT_EQ(0, loads_);
  EXPECT_TRUE(gio_.looked_up.empty());
  for (const char* desktop : {"GNOME", "ubuntu:GNOME", "GNOME-Classic:GNOME"}) {
    GnomeShortcuts reader = Reader(desktop);
    EXPECT_EQ(1u, reader.Read().size()) << desktop;
  }
}

// Creating settings for a schema that is not installed ends the process.
TEST_F(GnomeShortcutsReadTest, AMissingSchemaIsNeverOpened) {
  gio_.installed[kWm]["close"].values = {"<Alt>F4"};
  gio_.installed[kMediaKeys]["logout"].values = {"<Control><Alt>Delete"};
  GnomeShortcuts reader = Reader();
  EXPECT_EQ(2u, reader.Read().size());
  EXPECT_EQ(
      (std::vector<std::string>{kWm, kMutter, kWayland, kShell, kMediaKeys}),
      gio_.looked_up);
  EXPECT_EQ((std::vector<std::string>{kWm, kMediaKeys}), gio_.opened);
}

// Reading a key of another type as a string array ends the process too.
TEST_F(GnomeShortcutsReadTest, OnlyStringArrayKeysAreRead) {
  gio_.installed[kMediaKeys]["active"] = {"b", {"<Control>a"}};
  gio_.installed[kMediaKeys]["calculator"] = {"s", {"<Control>b"}};
  gio_.installed[kMediaKeys]["logout"].values = {"<Control>c"};
  GnomeShortcuts reader = Reader();
  EXPECT_EQ((std::vector<Key>{{'C', kC}}), KeysOf(reader.Read()));
  EXPECT_EQ((std::vector<std::string>{std::string(kMediaKeys) + " logout"}),
            gio_.read);
}

TEST_F(GnomeShortcutsReadTest, AFailedLoadLogsOnceAndShowsNothing) {
  int loads = 0;
  GnomeShortcuts reader("GNOME", [&loads](std::string* error) {
    ++loads;
    *error = "no such library";
    return std::shared_ptr<const GioApi>();
  });
  testing::internal::CaptureStderr();
  EXPECT_TRUE(reader.Read().empty());
  EXPECT_TRUE(reader.Read().empty());
  EXPECT_EQ("[PhiClient] GNOME's shortcuts cannot be read: no such library\n",
            testing::internal::GetCapturedStderr());
  EXPECT_EQ(1, loads);
}

TEST_F(GnomeShortcutsReadTest, NoSchemaSourceLogsOnceAndShowsNothing) {
  gio_.no_source = true;
  GnomeShortcuts reader = Reader();
  testing::internal::CaptureStderr();
  EXPECT_TRUE(reader.Read().empty());
  EXPECT_TRUE(reader.Read().empty());
  EXPECT_EQ(
      "[PhiClient] GNOME's shortcuts cannot be read: no settings schemas "
      "are installed\n",
      testing::internal::GetCapturedStderr());
}

}  // namespace
}  // namespace phi_client
