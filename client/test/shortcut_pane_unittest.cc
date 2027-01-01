// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#include "client/shortcut_pane.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "chrome/browser/phinomenon/phi_framework/phi_linux_shell_api.h"
#include "client/shell_json.h"
#include "client/shortcut_table.h"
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

const SettingsShortcutGroup* GroupOf(
    const std::vector<SettingsShortcutGroup>& groups,
    const std::string& id) {
  for (const SettingsShortcutGroup& group : groups) {
    if (group.id == id) {
      return &group;
    }
  }
  return nullptr;
}

const SettingsShortcutRow* RowOf(
    const std::vector<SettingsShortcutGroup>& groups,
    int command_id) {
  for (const SettingsShortcutGroup& group : groups) {
    for (const SettingsShortcutRow& row : group.rows) {
      if (row.command_id == command_id) {
        return &row;
      }
    }
  }
  return nullptr;
}

std::vector<int> IdsOf(const SettingsShortcutGroup& group) {
  std::vector<int> ids;
  ids.reserve(group.rows.size());
  for (const SettingsShortcutRow& row : group.rows) {
    ids.push_back(row.command_id);
  }
  return ids;
}

ShortcutOverride Custom(int32_t vk, uint32_t modifiers) {
  ShortcutOverride custom;
  custom.kind = ShortcutOverride::Kind::kCustom;
  custom.key = {vk, modifiers};
  return custom;
}

ShortcutOverride Disabled() {
  return {};
}

SettingsKeycap Cap(int vk, bool ctrl, bool shift, bool alt, std::string key) {
  SettingsKeycap keycap;
  keycap.vk = vk;
  keycap.ctrl = ctrl;
  keycap.shift = shift;
  keycap.alt = alt;
  keycap.key = std::move(key);
  return keycap;
}

// Mac Shortcuts+Custom.swift:190-201,321.
TEST(ShortcutPaneTest, TheGroupsAndRowsFollowMacsOrderWithoutAnyOverride) {
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(ShortcutTable(), {});

  std::vector<std::string> ids;
  ids.reserve(groups.size());
  for (const SettingsShortcutGroup& group : groups) {
    ids.push_back(group.id);
  }
  EXPECT_EQ(ids, (std::vector<std::string>{"app", "file", "edit", "view",
                                           "history", "bookmarks", "window",
                                           "tab", "spaces", "kiosk"}));
  EXPECT_EQ(IdsOf(*GroupOf(groups, "app")), (std::vector<int>{40015}));
  EXPECT_EQ(IdsOf(*GroupOf(groups, "file")),
            (std::vector<int>{34014, 34000, 34001, 90023, 34028, 40000, 39001,
                              34012, 34015, 35003, 35004, 35007}));
  EXPECT_EQ(IdsOf(*GroupOf(groups, "edit")), (std::vector<int>{90020, 37000}));
  EXPECT_EQ(
      IdsOf(*GroupOf(groups, "view")),
      (std::vector<int>{33006, 33002, 33007, 38002, 38001, 38003, 35002, 40004,
                        40023, 40005, 90000, 90032, 90021, 34030}));
  EXPECT_EQ(IdsOf(*GroupOf(groups, "history")),
            (std::vector<int>{33003, 33000, 33001, 40010, 40013}));
  EXPECT_EQ(IdsOf(*GroupOf(groups, "bookmarks")),
            (std::vector<int>{35000, 40011}));
  EXPECT_EQ(IdsOf(*GroupOf(groups, "window")),
            (std::vector<int>{40022, 40012, 40006}));
  EXPECT_EQ(IdsOf(*GroupOf(groups, "tab")),
            (std::vector<int>{90030, 34016, 34017, 34033, 34032, 34027, 35012,
                              52500, 35023, 35022, 34056, 34101}));
  EXPECT_EQ(IdsOf(*GroupOf(groups, "spaces")),
            (std::vector<int>{90005, 90006}));
  ASSERT_NE(nullptr, GroupOf(groups, "kiosk"));
  EXPECT_EQ(IdsOf(*GroupOf(groups, "kiosk")), (std::vector<int>{90025, 90026}));
}

// Every row of the list, a Chromium command's too, takes an override, or it
// could not be changed.
TEST(ShortcutPaneTest, EveryRowTakesAnOverride) {
  for (const SettingsShortcutGroup& group :
       BuildShortcutGroups(ShortcutTable(), {"A"})) {
    for (const SettingsShortcutRow& row : group.rows) {
      ShortcutTable table;
      table.SetOverrides({{row.command_id, Disabled()}});
      EXPECT_NE(nullptr, table.OverrideOf(row.command_id)) << row.command_id;
    }
  }
}

TEST(ShortcutPaneTest, ZoomAliasesHaveNames) {
  // Chromium's Linux keys of the three zoom commands (accelerator_table.cc).
  const ShortcutTable table({{38001, {0xBB, kC}, false},
                             {38001, {0x6B, kC}, false},
                             {38001, {0xBB, kC | kS}, false},
                             {38003, {0xBD, kC}, false},
                             {38003, {0x6D, kC}, false},
                             {38003, {0xBD, kC | kS}, false},
                             {38002, {'0', kC}, false},
                             {38002, {0x60, kC}, false}});
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(table, {});
  const struct {
    int id;
    SettingsKeycap key;
    std::vector<SettingsKeycap> aliases;
  } rows[] = {
      {38001,
       Cap(0xBB, true, false, false, "="),
       {Cap(0x6B, true, false, false, "Numpad +"),
        Cap(0xBB, true, true, false, "=")}},
      {38003,
       Cap(0xBD, true, false, false, "-"),
       {Cap(0x6D, true, false, false, "Numpad -"),
        Cap(0xBD, true, true, false, "-")}},
      {38002,
       Cap('0', true, false, false, "0"),
       {Cap(0x60, true, false, false, "Numpad 0")}},
  };
  for (const auto& wanted : rows) {
    const SettingsShortcutRow* row = RowOf(groups, wanted.id);
    ASSERT_NE(row, nullptr) << wanted.id;
    EXPECT_EQ(row->key, std::make_optional(wanted.key)) << wanted.id;
    EXPECT_EQ(row->aliases, wanted.aliases) << wanted.id;
  }
}

TEST(ShortcutPaneTest, FixedCommandsHaveNoRow) {
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(ShortcutTable(), {"A", "B"});
  EXPECT_EQ(RowOf(groups, kCommandIdQuit), nullptr);
  EXPECT_EQ(RowOf(groups, kCommandIdToggleDevTools), nullptr);
}

TEST(ShortcutPaneTest, CopyUrlHasARowAndNoDefaultKey) {
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(ShortcutTable(), {});
  const SettingsShortcutRow* row = RowOf(groups, kCommandIdCopyUrl);
  ASSERT_NE(row, nullptr);
  EXPECT_FALSE(row->key.has_value());
  EXPECT_TRUE(row->aliases.empty());
  EXPECT_FALSE(row->overridden);
}

TEST(ShortcutPaneTest, TheMainKeyIsFirstAndTheOthersAreAliases) {
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(ShortcutTable(), {});
  const SettingsShortcutRow* row = RowOf(groups, kCommandIdReload);
  ASSERT_NE(row, nullptr);
  EXPECT_EQ(row->key, std::make_optional(Cap('R', true, false, false, "R")));
  EXPECT_EQ(
      row->aliases,
      (std::vector<SettingsKeycap>{Cap(0x74, false, false, false, "F5")}));
  EXPECT_FALSE(row->overridden);
}

TEST(ShortcutPaneTest, AliasesIncludeChromiumsKeysOfTheSameCommandSorted) {
  ShortcutTable table({{kCommandIdCloseTab, {0x73, kC}, true},  // Ctrl+F4
                       {kCommandIdCloseTab, {'W', kC}, true}});
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(table, {});
  const SettingsShortcutRow* row = RowOf(groups, kCommandIdCloseTab);
  ASSERT_NE(row, nullptr);
  EXPECT_EQ(row->key, std::make_optional(Cap('W', true, false, false, "W")));
  EXPECT_EQ(row->aliases,
            (std::vector<SettingsKeycap>{Cap(0x73, true, false, false, "F4")}));
}

TEST(ShortcutPaneTest, AliasesAreSortedByTheirKeyText) {
  // Chromium binds Alt+F4 and Ctrl+F4 to Close Window, which has Ctrl+Shift+W.
  ShortcutTable table({{kCommandIdCloseWindow, {0x73, kA}, true},
                       {kCommandIdCloseWindow, {0x73, kC}, true}});
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(table, {});
  const SettingsShortcutRow* row = RowOf(groups, kCommandIdCloseWindow);
  ASSERT_NE(row, nullptr);
  ASSERT_EQ(row->aliases.size(), 2u);
  // "Alt+F4" sorts before "Ctrl+F4".
  EXPECT_EQ(row->aliases[0], Cap(0x73, false, false, true, "F4"));
  EXPECT_EQ(row->aliases[1], Cap(0x73, true, false, false, "F4"));
}

TEST(ShortcutPaneTest, ACustomKeyIsTheOnlyKeyAndMarksTheRowOverridden) {
  ShortcutTable table;
  table.SetOverrides({{kCommandIdReload, Custom('E', kC | kA)}});
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(table, {});
  const SettingsShortcutRow* row = RowOf(groups, kCommandIdReload);
  ASSERT_NE(row, nullptr);
  EXPECT_EQ(row->key, std::make_optional(Cap('E', true, false, true, "E")));
  EXPECT_TRUE(row->aliases.empty());
  EXPECT_TRUE(row->overridden);
}

TEST(ShortcutPaneTest, ADisabledCommandHasNoKeyAndStaysOverridden) {
  ShortcutTable table;
  table.SetOverrides({{kCommandIdReload, Disabled()}});
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(table, {});
  const SettingsShortcutRow* row = RowOf(groups, kCommandIdReload);
  ASSERT_NE(row, nullptr);
  EXPECT_FALSE(row->key.has_value());
  EXPECT_TRUE(row->aliases.empty());
  EXPECT_TRUE(row->overridden);
}

TEST(ShortcutPaneTest, NoSpaceRowsWithoutListedSpaces) {
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(ShortcutTable(), {});
  EXPECT_EQ(RowOf(groups, kCommandIdSelectSpace0), nullptr);
}

TEST(ShortcutPaneTest, ThreeSpacesGiveThreeRowsWithTheirNamesInOrder) {
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(ShortcutTable(), {"Work", "Home", "Incognito 1"});
  const SettingsShortcutGroup* spaces = GroupOf(groups, "spaces");
  ASSERT_NE(spaces, nullptr);
  EXPECT_EQ(IdsOf(*spaces),
            (std::vector<int>{90005, 90006, 90010, 90011, 90012}));
  EXPECT_EQ(spaces->rows[2].space_name, "Work");
  EXPECT_EQ(spaces->rows[3].space_name, "Home");
  EXPECT_EQ(spaces->rows[4].space_name, "Incognito 1");
  EXPECT_EQ(spaces->rows[2].key,
            std::make_optional(Cap('1', true, false, false, "1")));
  EXPECT_TRUE(spaces->rows[0].space_name.empty());
}

TEST(ShortcutPaneTest, NoMoreThanNineSpaceRows) {
  std::vector<std::string> names;
  names.reserve(12);
  for (int i = 0; i < 12; ++i) {
    names.push_back("Space " + std::to_string(i));
  }
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(ShortcutTable(), names);
  const SettingsShortcutGroup* spaces = GroupOf(groups, "spaces");
  ASSERT_NE(spaces, nullptr);
  EXPECT_EQ(spaces->rows.size(), 2u + 9u);
  EXPECT_EQ(spaces->rows.back().command_id, kCommandIdSelectSpace0 + 8);
  EXPECT_EQ(spaces->rows.back().space_name, "Space 8");
}

TEST(ShortcutPaneTest, KeyNamesOfLettersDigitsAndFunctionKeys) {
  EXPECT_EQ(KeycapOf({'A', 0}).key, "A");
  EXPECT_EQ(KeycapOf({'Z', 0}).key, "Z");
  EXPECT_EQ(KeycapOf({'0', 0}).key, "0");
  EXPECT_EQ(KeycapOf({'9', 0}).key, "9");
  EXPECT_EQ(KeycapOf({0x70, 0}).key, "F1");
  EXPECT_EQ(KeycapOf({0x7B, 0}).key, "F12");
  EXPECT_EQ(KeycapOf({0x87, 0}).key, "F24");
}

TEST(ShortcutPaneTest, KeyNamesOfTheNamedKeys) {
  const std::pair<int, const char*> named[] = {
      {0x25, "Left"},   {0x27, "Right"},     {0x26, "Up"},
      {0x28, "Down"},   {0x24, "Home"},      {0x23, "End"},
      {0x21, "PageUp"}, {0x22, "PageDown"},  {0x20, "Space"},
      {0x0D, "Enter"},  {0x08, "Backspace"}, {0x2E, "Delete"},
      {0x2D, "Insert"}, {0x09, "Tab"},
  };
  for (const auto& [vk, name] : named) {
    EXPECT_EQ(KeycapOf({vk, 0}).key, name) << vk;
  }
}

TEST(ShortcutPaneTest, KeyNamesOfPunctuationAreTheUsKeysOwnCharacter) {
  const std::pair<int, const char*> punctuation[] = {
      {0xBC, ","}, {0xBD, "-"}, {0xBB, "="}, {0xDC, "\\"},
      {0xDB, "["}, {0xDD, "]"}, {0xBA, ";"}, {0xDE, "'"},
      {0xBF, "/"}, {0xBE, "."}, {0xC0, "`"},
  };
  for (const auto& [vk, name] : punctuation) {
    EXPECT_EQ(KeycapOf({vk, 0}).key, name) << vk;
  }
}

TEST(ShortcutPaneTest, TheKeyboardsDedicatedKeysHaveNames) {
  const std::pair<int, const char*> named[] = {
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
  for (const auto& [vk, name] : named) {
    EXPECT_EQ(KeycapOf({vk, 0}).key, name) << vk;
  }
}

// Chromium's own table as the framework reports it for the dedicated keys.
ShortcutTable TableWithBrowserKeys() {
  return ShortcutTable({{kCommandIdNewTab, {0xEB, 0}, true},
                        {kCommandIdCloseTab, {0xEC, 0}, true},
                        {kCommandIdReload, {0xA8, 0}, true},
                        {kCommandIdBack, {0xA6, 0}, true},
                        {kCommandIdForward, {0xA7, 0}, true}});
}

TEST(ShortcutPaneTest, TheRowsOfTheBrowserKeysShowTheirNamesAsAliases) {
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(TableWithBrowserKeys(), {});
  const std::pair<int, const char*> expected[] = {
      {kCommandIdNewTab, "New Key"},      {kCommandIdCloseTab, "Close Key"},
      {kCommandIdReload, "Refresh Key"},  {kCommandIdBack, "Back Key"},
      {kCommandIdForward, "Forward Key"},
  };
  for (const auto& [command, name] : expected) {
    const SettingsShortcutRow* row = RowOf(groups, command);
    ASSERT_NE(row, nullptr) << command;
    bool found = false;
    for (const SettingsKeycap& alias : row->aliases) {
      found |= alias.key == name;
    }
    EXPECT_TRUE(found) << command;
  }
}

TEST(ShortcutPaneTest, NoDefaultKeyIsNamedKeyAndANumber) {
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(TableWithBrowserKeys(), {});
  auto raw = [](const SettingsKeycap& cap) {
    return cap.key.size() > 3 && cap.key.compare(0, 3, "Key") == 0 &&
           cap.key[3] >= '0' && cap.key[3] <= '9';
  };
  for (const SettingsShortcutGroup& group : groups) {
    for (const SettingsShortcutRow& row : group.rows) {
      if (row.key) {
        EXPECT_FALSE(raw(*row.key)) << row.command_id;
      }
      for (const SettingsKeycap& alias : row.aliases) {
        EXPECT_FALSE(raw(alias)) << row.command_id << " " << alias.key;
      }
    }
  }
}

TEST(ShortcutPaneTest, KeyNamesOfTheNumpadAltAndPrintKeys) {
  for (int digit = 0; digit <= 9; ++digit) {
    EXPECT_EQ(KeycapOf({0x60 + digit, 0}).key,
              "Numpad " + std::to_string(digit));
  }
  EXPECT_EQ(KeycapOf({0x6B, 0}).key, "Numpad +");
  EXPECT_EQ(KeycapOf({0x6D, 0}).key, "Numpad -");
  EXPECT_EQ(KeycapOf({0x12, 0}).key, "Alt");
  EXPECT_EQ(KeycapOf({0xA4, 0}).key, "Alt");
  EXPECT_EQ(KeycapOf({0xA5, 0}).key, "Alt");
  EXPECT_EQ(KeycapOf({0x2A, 0}).key, "Print");
}

// Every key code of Chromium's accelerator table that can be bound on Linux
// (chrome/browser/ui/accelerator_table.cc of the framework: the key of each
// row, the non-ChromeOS and non-Mac parts, with the dedicated keys), plus the
// keys of the client's own commands (key_commands.h).
TEST(ShortcutPaneTest, EveryKeyOfTheAcceleratorTableHasAName) {
  const int codes[] = {
      0x08, 0x09, 0x1B, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x2A,
      0x2E, 0x12, 0xA4, 0xA5, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67,
      0x68, 0x69, 0x6B, 0x6D, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77,
      0x78, 0x79, 0x7A, 0x7B, 0xBB, 0xBC, 0xBD, 0xBE, 0xBF, 0xDC, 0xA6, 0xA7,
      0xA8, 0xA9, 0xAA, 0xAB, 0xAC, 0xEB, 0xEC, 0xB0, 0xB1, 0xB2, 0xB3,
  };
  for (const int vk : codes) {
    const std::string name = KeycapOf({vk, 0}).key;
    const bool raw = name.size() > 3 && name.compare(0, 3, "Key") == 0 &&
                     name[3] >= '0' && name[3] <= '9';
    EXPECT_FALSE(raw) << vk << " " << name;
  }
}

TEST(ShortcutPaneTest, AKeyWithNoNameIsKeyAndItsCode) {
  EXPECT_EQ(KeycapOf({0xE8, 0}).key, "Key232");
  EXPECT_EQ(KeycapOf({0x1B, 0}).key, "Esc");
}

TEST(ShortcutPaneTest, ModifiersBecomeFlags) {
  const SettingsKeycap keycap = KeycapOf({'N', kC | kS | kA});
  EXPECT_EQ(keycap, Cap('N', true, true, true, "N"));
  EXPECT_EQ(KeycapOf({'N', 0}), Cap('N', false, false, false, "N"));
  EXPECT_EQ(KeycapOf({'N', kS}), Cap('N', false, true, false, "N"));
}

TEST(ShortcutPaneTest, EscapeIsEsc) {
  EXPECT_EQ("Shift+Esc", ChordText({0x1B, kS}));
}

TEST(ShortcutPaneTest, AChordIsWrittenCtrlAltShiftThenTheKey) {
  EXPECT_EQ("Ctrl+Alt+Shift+F9", ChordText({0x78, kC | kA | kS}));
  EXPECT_EQ("Ctrl+Alt+Right", ChordText({0x27, kC | kA}));
  EXPECT_EQ("Ctrl+,", ChordText({0xBC, kC}));
}

TEST(ShortcutPaneTest, TheKeyTextIsTheFirstKeyThatRunsTheCommand) {
  ShortcutTable table({{35004, {'S', kC}, false}});
  EXPECT_EQ("Ctrl+T", KeyText(table, kCommandIdNewTab));
  EXPECT_EQ("", KeyText(table, 35004));
  EXPECT_EQ("", KeyText(table, kCommandIdCopyUrl));
  table.SetOverrides({{kCommandIdNewTab, Custom(0x78, kC)},
                      {kCommandIdToggleReaderView, Disabled()}});
  EXPECT_EQ("Ctrl+F9", KeyText(table, kCommandIdNewTab));
  EXPECT_EQ("", KeyText(table, kCommandIdToggleReaderView));
}

TEST(ShortcutPaneTest, ACommandHasARowOrNot) {
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(ShortcutTable(), {"Work"});
  EXPECT_TRUE(HasShortcutRow(groups, kCommandIdNewTab));
  EXPECT_TRUE(HasShortcutRow(groups, kCommandIdCopyUrl));
  EXPECT_TRUE(HasShortcutRow(groups, kCommandIdSelectSpace0));
  EXPECT_FALSE(HasShortcutRow(groups, kCommandIdSelectSpace0 + 1));
  EXPECT_FALSE(HasShortcutRow(groups, kCommandIdQuit));
  EXPECT_FALSE(HasShortcutRow(groups, kCommandIdToggleDevTools));
  EXPECT_FALSE(HasShortcutRow(groups, 0));
}

// Chromium's rows that meet the client's keys, as the Linux shell exports
// them: Find and Print (rows of the pane), Save Page (Ctrl+S, the sidebar's
// key), Select Tab 1 to 8 and Select Last Tab (Ctrl+number, the Spaces'
// keys, and Alt+number) and the F12 toggle.
std::vector<ChromiumAccelerator> ExportRows() {
  std::vector<ChromiumAccelerator> rows = {
      {40000, {'O', kC}, false},      {40011, {'O', kC | kS}, false},
      {40004, {'I', kC | kS}, false}, {37000, {'F', kC}, false},
      {35003, {'P', kC}, false},      {35004, {'S', kC}, false},
      {40237, {0x7B, 0}, false},
  };
  for (int i = 0; i < 8; ++i) {
    rows.push_back({34018 + i, {'1' + i, kC}, false});
    rows.push_back({34018 + i, {'1' + i, kA}, false});
  }
  rows.push_back({34026, {'9', kC}, false});
  rows.push_back({34026, {'9', kA}, false});
  return rows;
}

std::vector<std::string> NineSpaces() {
  return {"A", "B", "C", "D", "E", "F", "G", "H", "I"};
}

std::vector<int> ConflictIds(const std::vector<SettingsShortcutGroup>& groups,
                             int command_id) {
  std::vector<int> ids;
  const SettingsShortcutRow* row = RowOf(groups, command_id);
  EXPECT_NE(nullptr, row) << command_id;
  if (row) {
    for (const SettingsShortcutConflict& conflict : row->conflicts) {
      ids.push_back(conflict.command_id);
    }
  }
  return ids;
}

const SettingsReservedShortcut* LineOf(
    const std::vector<SettingsReservedShortcut>& lines,
    int command_id) {
  for (const SettingsReservedShortcut& line : lines) {
    if (line.command_id == command_id) {
      return &line;
    }
  }
  return nullptr;
}

// Mac ShortcutInventory.swift:79-91, Shortcuts+Custom.swift:740-769.
// Linux also leaves Bookmark Manager out of a Kiosk.
TEST(ShortcutPaneTest, KioskSharesOnlyWithCommandsActiveThere) {
  ShortcutTable table(ExportRows());
  auto groups = BuildShortcutGroups(table, NineSpaces());
  ASSERT_NE(nullptr, RowOf(groups, 90025));
  ASSERT_NE(nullptr, RowOf(groups, 90026));
  EXPECT_EQ(RowOf(groups, 90025)->key, Cap('O', true, false, false, "O"));
  EXPECT_EQ(RowOf(groups, 90026)->key, Cap('O', true, true, false, "O"));
  EXPECT_EQ(RowOf(groups, 40000)->key, RowOf(groups, 90025)->key);
  EXPECT_EQ(RowOf(groups, 40011)->key, RowOf(groups, 90026)->key);

  table.SetOverrides({{90026, Custom('O', kC)}, {90020, Custom('O', kC)}});
  groups = BuildShortcutGroups(table, NineSpaces());
  EXPECT_EQ(ConflictIds(groups, 90025), (std::vector<int>{90020, 90026}));
  EXPECT_EQ(ConflictIds(groups, 90026), (std::vector<int>{90020, 90025}));
  EXPECT_EQ(ConflictIds(groups, 90020),
            (std::vector<int>{40000, 90025, 90026}));
  EXPECT_EQ(ConflictIds(groups, 40000), (std::vector<int>{90020}));

  table.SetOverrides({{90025, Custom('T', kC)}, {90026, Custom('I', kC | kS)}});
  groups = BuildShortcutGroups(table, NineSpaces(), {{'T', kC}});
  EXPECT_EQ(ConflictIds(groups, 90025), (std::vector<int>{34014}));
  EXPECT_EQ(ConflictIds(groups, 34014), (std::vector<int>{90025}));
  EXPECT_TRUE(ConflictIds(groups, 90026).empty());
  EXPECT_TRUE(ConflictIds(groups, 40004).empty());
  EXPECT_TRUE(RowOf(groups, 90025)->system_conflict);
  EXPECT_FALSE(RowOf(groups, 90026)->system_conflict);

  table.SetOverrides({{90025, Custom('1', kA)}, {90026, Custom('1', kC)}});
  groups = BuildShortcutGroups(table, NineSpaces());
  EXPECT_TRUE(ConflictIds(groups, 90025).empty());
  EXPECT_TRUE(ConflictIds(groups, 90026).empty());
  EXPECT_TRUE(ConflictIds(groups, kCommandIdSelectSpace0).empty());
  const auto lines = BuildReservedShortcuts(table, NineSpaces());
  ASSERT_NE(LineOf(lines, 34018), nullptr);
  EXPECT_FALSE(LineOf(lines, 34018)->conflicts);
}

TEST(ShortcutPaneTest, ARecordedChromiumKeyConflictsWithTheChromiumCommand) {
  ShortcutTable table(ExportRows());
  table.SetOverrides({{kCommandIdNewWindow, Custom('F', kC)}});
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(table, {});
  const SettingsShortcutRow* row = RowOf(groups, kCommandIdNewWindow);
  ASSERT_NE(nullptr, row);
  ASSERT_EQ(1u, row->conflicts.size());
  EXPECT_EQ(37000, row->conflicts[0].command_id);
  EXPECT_EQ((std::vector<SettingsKeycap>{Cap('F', true, false, false, "F")}),
            row->conflicts[0].keys);
  // Both directions: Find's row lists New Window.
  EXPECT_EQ((std::vector<int>{kCommandIdNewWindow}),
            ConflictIds(groups, 37000));
}

TEST(ShortcutPaneTest, AFixedAndAnEditingKeyConflict) {
  ShortcutTable table(ExportRows());
  table.SetOverrides({{kCommandIdNewWindow, Custom('Q', kC)}});
  EXPECT_EQ((std::vector<int>{kCommandIdQuit}),
            ConflictIds(BuildShortcutGroups(table, {}), kCommandIdNewWindow));
  table.SetOverrides({{kCommandIdNewWindow, Custom('C', kC)}});
  EXPECT_EQ((std::vector<int>{50150}),
            ConflictIds(BuildShortcutGroups(table, {}), kCommandIdNewWindow));
}

TEST(ShortcutPaneTest, EveryAliasTakesPart) {
  ShortcutTable table(ExportRows());
  table.SetOverrides({{kCommandIdNewWindow, Custom(0x74, 0)}});  // F5
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(table, {});
  EXPECT_EQ((std::vector<int>{kCommandIdReload}),
            ConflictIds(groups, kCommandIdNewWindow));
  EXPECT_EQ((std::vector<int>{kCommandIdNewWindow}),
            ConflictIds(groups, kCommandIdReload));
}

TEST(ShortcutPaneTest, AnAbsentSpaceOwnsNothing) {
  ShortcutTable table(ExportRows());
  table.SetOverrides({{kCommandIdNewWindow, Custom('3', kC)}});
  // Two Spaces: Space 3 does not exist, and Select Tab 3 (34020) lost
  // Ctrl+3 to the client's row.
  EXPECT_TRUE(
      ConflictIds(BuildShortcutGroups(table, {"A", "B"}), kCommandIdNewWindow)
          .empty());
  EXPECT_EQ((std::vector<int>{kCommandIdSelectSpace0 + 2}),
            ConflictIds(BuildShortcutGroups(table, {"A", "B", "C"}),
                        kCommandIdNewWindow));
}

TEST(ShortcutPaneTest, NoRowConflictsAtTheDefaults) {
  const ShortcutTable table(ExportRows());
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(table, NineSpaces());
  int rows = 0;
  for (const SettingsShortcutGroup& group : groups) {
    for (const SettingsShortcutRow& row : group.rows) {
      EXPECT_TRUE(row.conflicts.empty()) << row.command_id;
      ++rows;
    }
  }
  EXPECT_GT(rows, 40);
  // Save Page (35004) and Select Tab 1 (34018) are no owners of the keys the
  // client took.
  EXPECT_TRUE(ConflictIds(groups, kCommandIdToggleSidebar).empty());
  EXPECT_TRUE(ConflictIds(groups, kCommandIdSelectSpace0).empty());
}

// Chromium binds Ctrl+S to Save Page; a row of the client took the key. Save
// Page is a row of the list with no key of its own, also when the client's
// row moves.
TEST(ShortcutPaneTest, ARowWhoseChromiumKeyTheClientTookShowsNoKey) {
  ShortcutTable table(ExportRows());
  table.SetOverrides({{kCommandIdToggleSidebar, Custom('S', kC | kA)}});
  for (const ShortcutTable& shown : {ShortcutTable(ExportRows()), table}) {
    const std::vector<SettingsShortcutGroup> groups =
        BuildShortcutGroups(shown, {});
    const SettingsShortcutRow* save = RowOf(groups, 35004);
    ASSERT_NE(nullptr, save);
    EXPECT_FALSE(save->key.has_value());
    EXPECT_TRUE(save->aliases.empty());
    EXPECT_TRUE(save->conflicts.empty());
  }
}

TEST(ShortcutPaneTest, AKeyAClientDefaultTookIsNoChromiumOwner) {
  ShortcutTable table(ExportRows());
  table.SetOverrides({{kCommandIdNewWindow, Custom('S', kC)}});
  EXPECT_EQ((std::vector<int>{kCommandIdToggleSidebar}),
            ConflictIds(BuildShortcutGroups(table, {}), kCommandIdNewWindow));
  table.SetOverrides({{kCommandIdNewWindow, Custom('S', kC)},
                      {kCommandIdToggleSidebar, Custom('S', kC | kA)}});
  EXPECT_TRUE(
      ConflictIds(BuildShortcutGroups(table, {}), kCommandIdNewWindow).empty());
}

TEST(ShortcutPaneTest, ACustomKeyStillConflictsWithChromiumsCommand) {
  ShortcutTable table(ExportRows());
  table.SetOverrides({{kCommandIdNewWindow, Custom('P', kC)}});
  EXPECT_EQ((std::vector<int>{kCommandIdPrint}),
            ConflictIds(BuildShortcutGroups(table, {}), kCommandIdNewWindow));
}

TEST(ShortcutPaneTest, OwnersComeInIdOrderEachWithItsSharedKeys) {
  ShortcutTable table(ExportRows());
  // Find moved onto the key of New Window and Reload both: Ctrl+N then.
  table.SetOverrides({{kCommandIdFind, Custom('N', kC)}});
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(table, {});
  EXPECT_EQ((std::vector<int>{kCommandIdNewWindow}),
            ConflictIds(groups, kCommandIdFind));
  const SettingsShortcutRow* row = RowOf(groups, kCommandIdFind);
  ASSERT_NE(nullptr, row);
  EXPECT_EQ((std::vector<SettingsKeycap>{Cap('N', true, false, false, "N")}),
            row->conflicts[0].keys);
}

// Mac ShortcutsViewModel.swift:324: a key of the system flags the row, and is
// no line of its conflicts (ShortcutDetailSection.swift:46).
TEST(ShortcutPaneTest, ARowWithAGnomeKeyIsFlagged) {
  const ShortcutTable table(ExportRows());
  // GNOME's defaults: <Control><Alt>Right, and F5 as a key the user chose.
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(table, {"A"}, {{0x27, kC | kA}, {0x74, 0}});
  std::vector<int> flagged;
  for (const SettingsShortcutGroup& group : groups) {
    for (const SettingsShortcutRow& row : group.rows) {
      if (row.system_conflict) {
        flagged.push_back(row.command_id);
      }
      EXPECT_TRUE(row.conflicts.empty()) << row.command_id;
    }
  }
  // Reload by its alias F5, Next Space by its main key.
  EXPECT_EQ((std::vector<int>{kCommandIdReload, kCommandIdNextSpace}), flagged);
}

// The key counts where the user put it, not at the row it left.
TEST(ShortcutPaneTest, TheSystemFlagFollowsTheUsersKey) {
  ShortcutTable table(ExportRows());
  table.SetOverrides({{kCommandIdNextSpace, Custom('Y', kC | kA)},
                      {kCommandIdNewTab, Custom(0x27, kC | kA)}});
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(table, {}, {{0x27, kC | kA}});
  ASSERT_NE(nullptr, RowOf(groups, kCommandIdNewTab));
  EXPECT_TRUE(RowOf(groups, kCommandIdNewTab)->system_conflict);
  EXPECT_FALSE(RowOf(groups, kCommandIdNextSpace)->system_conflict);
}

// Chromium binds Alt+F4 to Close Window as well as the client's key. The
// desktop's close key does what the command does, so it is no conflict; the
// row's own keys still count.
std::vector<ChromiumAccelerator> ExportRowsWithAltF4() {
  std::vector<ChromiumAccelerator> rows = ExportRows();
  rows.push_back({kCommandIdCloseWindow, {0x73, kA}, false});
  return rows;
}

TEST(ShortcutPaneTest, AKeyChromiumAddsToACommandIsNoSystemConflict) {
  const ShortcutTable table(ExportRowsWithAltF4());
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(table, {}, {{0x73, kA}});
  ASSERT_NE(nullptr, RowOf(groups, kCommandIdCloseWindow));
  EXPECT_FALSE(RowOf(groups, kCommandIdCloseWindow)->system_conflict);
}

TEST(ShortcutPaneTest, AClientDefaultKeyStillCountsAsASystemConflict) {
  const ShortcutTable table(ExportRowsWithAltF4());
  EXPECT_TRUE(RowOf(BuildShortcutGroups(table, {}, {{0x27, kC | kA}}),
                    kCommandIdNextSpace)
                  ->system_conflict);
  EXPECT_TRUE(RowOf(BuildShortcutGroups(table, {}, {{'W', kC | kS}}),
                    kCommandIdCloseWindow)
                  ->system_conflict);
}

TEST(ShortcutPaneTest, TheUsersKeyCountsEvenWhenChromiumBindsItToo) {
  ShortcutTable table(ExportRowsWithAltF4());
  table.SetOverrides({{kCommandIdCloseWindow, Custom(0x73, kA)}});
  EXPECT_TRUE(
      RowOf(BuildShortcutGroups(table, {}, {{0x73, kA}}), kCommandIdCloseWindow)
          ->system_conflict);
}

// A Chromium command without a row has only Chromium's keys: they count.
TEST(ShortcutPaneTest, AChromiumCommandKeepsItsKeysForTheSystemConflict) {
  const ShortcutTable table(ExportRows());
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(table, {}, {{'P', kC}});
  const SettingsShortcutRow* print = RowOf(groups, kCommandIdPrint);
  ASSERT_NE(nullptr, print);
  EXPECT_TRUE(print->system_conflict);
}

TEST(ShortcutPaneTest, ThePrintScreenKeyHasAName) {
  EXPECT_EQ("Alt+Print Screen", ChordText({0x2C, kA}));
}

TEST(ShortcutPaneTest, TheReadOnlyListLeavesOutKeysTheClientTook) {
  const ShortcutTable table(ExportRows());
  const std::vector<SettingsReservedShortcut> lines =
      BuildReservedShortcuts(table, NineSpaces());
  // Save Page: its key is the sidebar's.
  EXPECT_EQ(nullptr, LineOf(lines, 35004));
  // Select Tab 1 keeps Alt+1 and loses Ctrl+1; the last tab likewise.
  const SettingsReservedShortcut* tab1 = LineOf(lines, 34018);
  ASSERT_NE(nullptr, tab1);
  EXPECT_EQ((std::vector<SettingsKeycap>{Cap('1', false, false, true, "1")}),
            tab1->keys);
  EXPECT_FALSE(tab1->conflicts);
  const SettingsReservedShortcut* last = LineOf(lines, 34026);
  ASSERT_NE(nullptr, last);
  EXPECT_EQ((std::vector<SettingsKeycap>{Cap('9', false, false, true, "9")}),
            last->keys);
  // The F12 toggle is listed, Quit and the editing commands are not, and a
  // command of the list's rows never is.
  const SettingsReservedShortcut* f12 = LineOf(lines, kCommandIdToggleDevTools);
  ASSERT_NE(nullptr, f12);
  EXPECT_EQ(
      (std::vector<SettingsKeycap>{Cap(0x7B, false, false, false, "F12")}),
      f12->keys);
  EXPECT_EQ(nullptr, LineOf(lines, kCommandIdQuit));
  // Bookmark Manager is a row of the Bookmarks group, not a read-only line.
  EXPECT_EQ(nullptr, LineOf(lines, 40011));
  EXPECT_EQ(nullptr, LineOf(lines, 50150));
  EXPECT_EQ(nullptr, LineOf(lines, kCommandIdFind));
  EXPECT_EQ(nullptr, LineOf(lines, kCommandIdPrint));
  EXPECT_EQ(nullptr, LineOf(lines, kCommandIdNewTab));
  // In id order.
  for (size_t i = 1; i < lines.size(); ++i) {
    EXPECT_LT(lines[i - 1].command_id, lines[i].command_id);
  }
}

// A Chromium command that is a row has left the read-only list and shows its
// key in its group; one that is not a row stays in the list with its keys.
TEST(ShortcutPaneTest, ARowLeavesTheReadOnlyListAndAStayedCommandKeepsItsLine) {
  const std::vector<ChromiumAccelerator> rows = {
      {33007, {'R', kC | kS}, false},   // Force Reload Page.
      {33003, {0x24, kA}, false},       // Home.
      {40005, {'J', kC | kS}, false},   // Dev Tools Console.
      {40023, {'C', kC | kS}, false},   // Dev Tools Inspect.
      {37001, {'G', kC}, false},        // Find Next.
      {37001, {0x72, 0}, false},        // Find Next, F3.
      {34032, {0x22, kC | kS}, false},  // Move Tab Right.
      {34033, {0x21, kC | kS}, false},  // Move Tab Left.
      {34101, {'P', kA | kS}, false},   // Create New Tab Group.
      {40000, {'O', kC}, false},        // Open File.
      {35007, {'P', kC | kS}, false},   // Basic Print.
      {35001, {'D', kC | kS}, false},   // Bookmark All Tabs.
      {34104, {'W', kA | kS}, false},   // Close Tab Group.
  };
  const ShortcutTable table(rows);
  const std::vector<SettingsShortcutGroup> groups =
      BuildShortcutGroups(table, {});
  const std::vector<SettingsReservedShortcut> lines =
      BuildReservedShortcuts(table, {});
  for (const int id :
       {33007, 33003, 40005, 40023, 34101, 40000, 35007, 34032, 34033}) {
    EXPECT_EQ(nullptr, LineOf(lines, id)) << id;
    const SettingsShortcutRow* row = RowOf(groups, id);
    ASSERT_NE(nullptr, row) << id;
    EXPECT_TRUE(row->key.has_value()) << id;
  }
  const SettingsShortcutRow* force_reload = RowOf(groups, 33007);
  ASSERT_NE(nullptr, force_reload);
  EXPECT_EQ(std::optional<SettingsKeycap>(Cap('R', true, true, false, "R")),
            force_reload->key);
  for (const int id : {37001, 35001, 34104}) {
    EXPECT_NE(nullptr, LineOf(lines, id)) << id;
    EXPECT_EQ(nullptr, RowOf(groups, id)) << id;
  }
  EXPECT_EQ(2u, LineOf(lines, 37001)->keys.size());
}

TEST(ShortcutPaneTest, AReadOnlyLineShowsKeysThatReadTheSameOnce) {
  std::vector<ChromiumAccelerator> rows = ExportRows();
  rows.push_back({60010, {0x12, 0}, false});
  rows.push_back({60010, {0xA4, 0}, false});
  rows.push_back({60010, {0xA5, 0}, false});
  rows.push_back({60010, {0x79, 0}, false});
  const ShortcutTable table(rows);
  const std::vector<SettingsReservedShortcut> lines =
      BuildReservedShortcuts(table, {});
  const SettingsReservedShortcut* line = LineOf(lines, 60010);
  ASSERT_NE(nullptr, line);
  ASSERT_EQ(2u, line->keys.size());
  EXPECT_EQ("Alt", line->keys[0].key);
  EXPECT_EQ("F10", line->keys[1].key);
}

TEST(ShortcutPaneTest, AReadOnlyLineConflictsOnAnyOfItsKeys) {
  std::vector<ChromiumAccelerator> rows = ExportRows();
  rows.push_back({60001, {'K', kC}, false});
  rows.push_back({60001, {'K', kA}, false});
  rows.push_back({60002, {'M', kA}, false});
  rows.push_back({60003, {'M', kA}, false});
  ShortcutTable table(rows);
  std::vector<SettingsReservedShortcut> lines =
      BuildReservedShortcuts(table, {});
  // Two commands of Chromium's on Alt+M: both listed, both conflict.
  ASSERT_NE(nullptr, LineOf(lines, 60002));
  ASSERT_NE(nullptr, LineOf(lines, 60003));
  EXPECT_TRUE(LineOf(lines, 60002)->conflicts);
  EXPECT_TRUE(LineOf(lines, 60003)->conflicts);
  ASSERT_NE(nullptr, LineOf(lines, 60001));
  EXPECT_FALSE(LineOf(lines, 60001)->conflicts);
  // New Window takes Ctrl+K: that key of 60001 runs the client's command, the
  // line keeps Alt+K, and it conflicts on the key it lost as well.
  table.SetOverrides({{kCommandIdNewWindow, Custom('K', kC)}});
  lines = BuildReservedShortcuts(table, {});
  EXPECT_EQ((std::vector<SettingsKeycap>{Cap('K', false, false, true, "K")}),
            LineOf(lines, 60001)->keys);
  EXPECT_TRUE(LineOf(lines, 60001)->conflicts);
  EXPECT_EQ((std::vector<int>{60001}),
            ConflictIds(BuildShortcutGroups(table, {}), kCommandIdNewWindow));
}

}  // namespace
}  // namespace phi_client
