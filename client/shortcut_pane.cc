// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#include "client/shortcut_pane.h"

#include <algorithm>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "chrome/browser/phinomenon/phi_framework/phi_linux_shell_api.h"
#include "client/shell_json.h"
#include "client/shortcut_table.h"

namespace phi_client {

namespace {

using phi_framework::kShellKeyAlt;
using phi_framework::kShellKeyCtrl;
using phi_framework::kShellKeyShift;
using phi_framework::PhiShellChord;

// Mac lists "Go to Space" rows for the nine Spaces the number keys reach.
constexpr size_t kMaxSpaceRows = 9;

struct NamedKey {
  int vk;
  const char* name;
};

// The keys with a word or a character of their own (Windows virtual key
// codes). The text matches the Linux menus' (app_menu.cc).
constexpr NamedKey kNamedKeys[] = {
    {0x08, "Backspace"},
    {0x09, "Tab"},
    {0x0D, "Enter"},
    {0x1B, "Esc"},
    {0x20, "Space"},
    {0x21, "PageUp"},
    {0x22, "PageDown"},
    {0x23, "End"},
    {0x24, "Home"},
    {0x25, "Left"},
    {0x26, "Up"},
    {0x27, "Right"},
    {0x28, "Down"},
    {0x2D, "Insert"},
    {0x2E, "Delete"},
    {0x12, "Alt"},  // The Alt keys by themselves (Chromium focuses the
    {0xA4, "Alt"},  // menu bar on them), whichever side.
    {0xA5, "Alt"},
    {0x2A, "Print"},
    {0x2C, "Print Screen"},
    {0x60, "Numpad 0"},
    {0x61, "Numpad 1"},
    {0x62, "Numpad 2"},
    {0x63, "Numpad 3"},
    {0x64, "Numpad 4"},
    {0x65, "Numpad 5"},
    {0x66, "Numpad 6"},
    {0x67, "Numpad 7"},
    {0x68, "Numpad 8"},
    {0x69, "Numpad 9"},
    {0x6B, "Numpad +"},
    {0x6D, "Numpad -"},
    {0xBA, ";"},
    {0xBB, "="},
    {0xBC, ","},
    {0xBD, "-"},
    {0xBE, "."},
    {0xBF, "/"},
    {0xC0, "`"},
    {0xDB, "["},
    {0xDC, "\\"},
    {0xDD, "]"},
    {0xDE, "'"},
    // The dedicated keys some keyboards have, which Chromium binds itself
    // (its accelerator table); the media keys read as Chromium names them.
    {0xA6, "Back Key"},
    {0xA7, "Forward Key"},
    {0xA8, "Refresh Key"},
    {0xA9, "Stop Key"},
    {0xAA, "Search Key"},
    {0xAB, "Favorites Key"},
    {0xAC, "Home Key"},
    {0xEB, "New Key"},
    {0xEC, "Close Key"},
    {0xB0, "Media Next Track"},
    {0xB1, "Media Previous Track"},
    {0xB2, "Media Stop"},
    {0xB3, "Media Play/Pause"},
};

std::string KeyName(int vk) {
  if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z')) {
    return std::string(1, static_cast<char>(vk));
  }
  if (vk >= 0x70 && vk <= 0x87) {  // VK_F1 to VK_F24.
    return "F" + std::to_string(vk - 0x70 + 1);
  }
  for (const NamedKey& named : kNamedKeys) {
    if (named.vk == vk) {
      return named.name;
    }
  }
  return "Key" + std::to_string(vk);
}

// The text a keycap sorts by: the modifiers in Mac's order (control, option,
// shift: Shortcuts+Custom.swift:607-616), then the key.
std::string SortText(const SettingsKeycap& keycap) {
  std::string text;
  if (keycap.ctrl) {
    text += "Ctrl+";
  }
  if (keycap.alt) {
    text += "Alt+";
  }
  if (keycap.shift) {
    text += "Shift+";
  }
  return text + keycap.key;
}

struct GroupSpec {
  const char* id;
  std::vector<int> commands;
};

// Mac's `commands` then `discoveredCommands` of each group: the client's
// commands and the Chromium commands the shortcut table lets the user change.
// Quit and the F12 toggle are fixed, and select-tab is no row here.
const std::vector<GroupSpec>& Groups() {
  static const std::vector<GroupSpec> kGroups = {
      {"app", {kCommandIdOpenSettings}},
      {"file",
       {kCommandIdNewTab, kCommandIdNewWindow, kCommandIdNewIncognitoWindow,
        kCommandIdNewIncognitoSpace, kCommandIdReopenClosedTab,
        kCommandIdOpenFile, kCommandIdFocusAddressBar, kCommandIdCloseWindow,
        kCommandIdCloseTab, kCommandIdPrint, kCommandIdSavePage,
        kCommandIdBasicPrint}},
      {"edit", {kCommandIdCopyUrl, kCommandIdFind}},
      {"view",
       {kCommandIdStop, kCommandIdReload, kCommandIdForceReload,
        kCommandIdZoomNormal, kCommandIdZoomPlus, kCommandIdZoomMinus,
        kCommandIdViewSource, kCommandIdDevTools, kCommandIdDevToolsInspect,
        kCommandIdDevToolsConsole, kCommandIdToggleSidebar,
        kCommandIdToggleBalancedLayout, kCommandIdToggleReaderView,
        kCommandIdFullscreen}},
      {"history",
       {kCommandIdHome, kCommandIdBack, kCommandIdForward,
        kCommandIdShowHistory, kCommandIdClearBrowsingData}},
      {"bookmarks", {kCommandIdBookmarkTab, kCommandIdShowBookmarkManager}},
      {"window",
       {kCommandIdManageExtensions, kCommandIdDownloads,
        kCommandIdTaskManager}},
      {"tab",
       {kCommandIdSplitWithNewTab, kCommandIdNextTab, kCommandIdPreviousTab,
        kCommandIdMoveTabLeft, kCommandIdMoveTabRight, kCommandIdDuplicateTab,
        kCommandIdMuteSite, kCommandIdTabSearch, kCommandIdCloseOtherTabs,
        kCommandIdCloseTabsToRight, kCommandIdMoveTabToNewWindow,
        kCommandIdCreateNewTabGroup}},
      {"spaces", {kCommandIdNextSpace, kCommandIdPreviousSpace}},
      // Mac Shortcuts+Custom.swift:190-201,321.
      {"kiosk", {kCommandIdKioskOpenInSpace, kCommandIdKioskChooseSpace}},
  };
  return kGroups;
}

// Whether command `id` is the selection of a Space that is not listed: it
// owns nothing (Mac shouldShow, ShortcutsViewModel.swift:379-385).
bool IsAbsentSpace(int id, size_t space_count) {
  const int index = id - kCommandIdSelectSpace0;
  return index >= 0 && index < static_cast<int>(kMaxSpaceRows) &&
         static_cast<size_t>(index) >= space_count;
}

// The other commands that have one of the keys of command `id`, by id, each
// with the keys they share (Mac findConflictingCommands and conflicts(for:),
// ShortcutsViewModel.swift:183-201, :371-377: every key of the command, both
// ways). A Chromium command whose binding the client's default keys replace
// owns nothing there, and the keys of such a command are not its own.
std::vector<SettingsShortcutConflict> ConflictsOf(const ShortcutTable& table,
                                                  int id,
                                                  size_t space_count) {
  std::map<int, std::vector<SettingsKeycap>> by_owner;
  for (const PhiShellChord chord : table.KeysOf(id)) {
    if (table.ClientReplacesChromiumBinding(chord, id)) {
      continue;
    }
    for (const int owner : table.OwnersOf(chord)) {
      if (owner == id || !ShortcutScopesOverlap(id, owner) ||
          IsAbsentSpace(owner, space_count) ||
          table.ClientReplacesChromiumBinding(chord, owner)) {
        continue;
      }
      std::vector<SettingsKeycap>& keys = by_owner[owner];
      const SettingsKeycap keycap = KeycapOf(chord);
      if (std::find(keys.begin(), keys.end(), keycap) == keys.end()) {
        keys.push_back(keycap);
      }
    }
  }
  std::vector<SettingsShortcutConflict> conflicts;
  for (auto& [owner, keys] : by_owner) {
    std::stable_sort(keys.begin(), keys.end(),
                     [](const SettingsKeycap& a, const SettingsKeycap& b) {
                       return SortText(a) < SortText(b);
                     });
    conflicts.push_back({owner, std::move(keys)});
  }
  return conflicts;
}

// Whether command `id` has one of `system_keys` among its own keys: a key
// Chromium binds to the same command besides the client's (a twin) is left
// out, as the desktop runs the same command on it (Mac looks at the one key
// of the row, ShortcutsViewModel.swift:788-790).
bool HasSystemConflict(const ShortcutTable& table,
                       int id,
                       const std::vector<PhiShellChord>& system_keys) {
  for (const PhiShellChord chord : table.OwnKeysOf(id)) {
    if (!table.ClientReplacesChromiumBinding(chord, id) &&
        std::any_of(system_keys.begin(), system_keys.end(),
                    [chord](const PhiShellChord& key) {
                      return key.vk == chord.vk &&
                             key.modifiers == chord.modifiers;
                    })) {
      return true;
    }
  }
  return false;
}

SettingsShortcutRow RowOf(const ShortcutTable& table,
                          int id,
                          size_t space_count,
                          const std::vector<PhiShellChord>& system_keys) {
  SettingsShortcutRow row;
  row.command_id = id;
  row.overridden = table.OverrideOf(id) != nullptr;
  row.conflicts = ConflictsOf(table, id, space_count);
  row.system_conflict = HasSystemConflict(table, id, system_keys);
  // A key of Chromium's that a row of the client took is not this command's
  // any more (Save Page's Ctrl+S is the sidebar's).
  std::vector<PhiShellChord> chords;
  for (const PhiShellChord chord : table.KeysOf(id)) {
    if (!table.ClientReplacesChromiumBinding(chord, id)) {
      chords.push_back(chord);
    }
  }
  if (chords.empty()) {
    return row;
  }
  row.key = KeycapOf(chords.front());
  // Mac's detail leaves the main key out of the aliases
  // (ShortcutRecordingSection.swift:18-20).
  for (size_t i = 1; i < chords.size(); ++i) {
    SettingsKeycap alias = KeycapOf(chords[i]);
    const auto reads_the_same = [&alias](const SettingsKeycap& other) {
      return SortText(other) == SortText(alias);
    };
    if (reads_the_same(*row.key) ||
        std::any_of(row.aliases.begin(), row.aliases.end(), reads_the_same)) {
      continue;
    }
    row.aliases.push_back(std::move(alias));
  }
  std::stable_sort(row.aliases.begin(), row.aliases.end(),
                   [](const SettingsKeycap& a, const SettingsKeycap& b) {
                     return SortText(a) < SortText(b);
                   });
  return row;
}

}  // namespace

std::string ChordText(PhiShellChord chord) {
  return SortText(KeycapOf(chord));
}

std::string KeyText(const ShortcutTable& table, int command_id) {
  const std::optional<PhiShellChord> key = table.KeyOf(command_id);
  // The pane lists no Chromium key that a client row has by default, and
  // Mac gives Save Page no key then: a menu row says the same.
  if (!key || table.ClientReplacesChromiumBinding(*key, command_id)) {
    return std::string();
  }
  return ChordText(*key);
}

SettingsKeycap KeycapOf(PhiShellChord chord) {
  SettingsKeycap keycap;
  keycap.vk = chord.vk;
  keycap.ctrl = (chord.modifiers & kShellKeyCtrl) != 0;
  keycap.shift = (chord.modifiers & kShellKeyShift) != 0;
  keycap.alt = (chord.modifiers & kShellKeyAlt) != 0;
  keycap.key = KeyName(chord.vk);
  return keycap;
}

std::vector<SettingsShortcutGroup> BuildShortcutGroups(
    const ShortcutTable& table,
    const std::vector<std::string>& space_names,
    const std::vector<PhiShellChord>& system_keys) {
  const size_t space_count = std::min(space_names.size(), kMaxSpaceRows);
  std::vector<SettingsShortcutGroup> groups;
  for (const GroupSpec& spec : Groups()) {
    SettingsShortcutGroup group;
    group.id = spec.id;
    for (int id : spec.commands) {
      group.rows.push_back(RowOf(table, id, space_count, system_keys));
    }
    if (group.id == "spaces") {
      for (size_t i = 0; i < space_count; ++i) {
        SettingsShortcutRow row =
            RowOf(table, kCommandIdSelectSpace0 + static_cast<int>(i),
                  space_count, system_keys);
        row.space_name = space_names[i];
        group.rows.push_back(std::move(row));
      }
    }
    groups.push_back(std::move(group));
  }
  return groups;
}

std::vector<SettingsReservedShortcut> BuildReservedShortcuts(
    const ShortcutTable& table,
    const std::vector<std::string>& space_names) {
  const size_t space_count = std::min(space_names.size(), kMaxSpaceRows);
  std::vector<SettingsReservedShortcut> lines;
  for (const ReadOnlyBinding& binding : table.ReadOnlyBindings()) {
    SettingsReservedShortcut line;
    line.command_id = binding.id;
    for (const PhiShellChord chord : binding.keys) {
      line.keys.push_back(KeycapOf(chord));
    }
    std::stable_sort(line.keys.begin(), line.keys.end(),
                     [](const SettingsKeycap& a, const SettingsKeycap& b) {
                       return SortText(a) < SortText(b);
                     });
    // Keys that read the same (the Alt keys) show once.
    line.keys.erase(
        std::unique(line.keys.begin(), line.keys.end(),
                    [](const SettingsKeycap& a, const SettingsKeycap& b) {
                      return SortText(a) == SortText(b);
                    }),
        line.keys.end());
    line.conflicts = !ConflictsOf(table, binding.id, space_count).empty();
    lines.push_back(std::move(line));
  }
  return lines;
}

bool HasShortcutRow(const std::vector<SettingsShortcutGroup>& groups, int id) {
  for (const SettingsShortcutGroup& group : groups) {
    for (const SettingsShortcutRow& row : group.rows) {
      if (row.command_id == id) {
        return true;
      }
    }
  }
  return false;
}

}  // namespace phi_client
