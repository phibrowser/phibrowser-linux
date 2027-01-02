// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#include "client/shortcut_table.h"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "chrome/browser/phinomenon/phi_framework/phi_linux_shell_api.h"
#include "client/key_commands.h"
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

constexpr int32_t kTab = 0x09;
constexpr int32_t kPageUp = 0x21;
constexpr int32_t kPageDown = 0x22;
constexpr int32_t kHome = 0x24;
constexpr int32_t kLeft = 0x25;
constexpr int32_t kRight = 0x27;
constexpr int32_t kEscape = 0x1B;
constexpr int32_t kDelete = 0x2E;
constexpr int32_t kNumpad0 = 0x60;
constexpr int32_t kNumpadAdd = 0x6B;
constexpr int32_t kNumpadSubtract = 0x6D;
constexpr int32_t kF4 = 0x73;
constexpr int32_t kF5 = 0x74;
constexpr int32_t kF9 = 0x78;
constexpr int32_t kF11 = 0x7A;
constexpr int32_t kF12 = 0x7B;
constexpr int32_t kPlus = 0xBB;
constexpr int32_t kComma = 0xBC;
constexpr int32_t kMinus = 0xBD;
constexpr int32_t kBackslash = 0xDC;
constexpr int32_t kBrowserBack = 0xA6;
constexpr int32_t kBrowserRefresh = 0xA8;
constexpr int32_t kBrowserHome = 0xAC;
constexpr int32_t kVkNew = 0xEB;    // ui::VKEY_NEW
constexpr int32_t kVkClose = 0xEC;  // ui::VKEY_CLOSE

// Chromium's IDC_ numbers (chrome/app/chrome_command_ids.h).
constexpr int kIdcHome = 33003;
constexpr int kIdcStop = 33006;
constexpr int kIdcForceReload = 33007;
constexpr int kIdcDuplicateTab = 34027;
constexpr int kIdcCloseTabsToRight = 35022;
constexpr int kIdcCloseOtherTabs = 35023;
constexpr int kIdcDevToolsConsole = 40005;
constexpr int kIdcDevToolsInspect = 40023;
constexpr int kIdcManageExtensions = 40022;
constexpr int kIdcFindNext = 37001;
constexpr int kIdcOpenFile = 40000;
constexpr int kIdcBasicPrint = 35007;
constexpr int kIdcMuteSite = 35012;
constexpr int kIdcMoveTabToNewWindow = 34056;
constexpr int kIdcCreateNewTabGroup = 34101;
constexpr int kIdcBookmarkAllTabs = 35001;
constexpr int kIdcToggleBookmarkBar = 40009;
constexpr int kIdcSearchTheWeb = 39002;
constexpr int kIdcPinTab = 35013;
constexpr int kIdcAddNewTabToGroup = 34100;
constexpr int kIdcGroupTab = 35014;
constexpr int kIdcCloseTabGroup = 34104;
constexpr int kIdcFocusNextTabGroup = 34102;
constexpr int kIdcFocusPreviousTabGroup = 34103;
constexpr int kIdcMoveTabRight = 34032;
constexpr int kIdcMoveTabLeft = 34033;
constexpr int kIdcCloseFindOrStop = 37003;
constexpr int kIdcFocusNextPane = 39004;
constexpr int kIdcBack = 33000;
constexpr int kIdcForward = 33001;
constexpr int kIdcReload = 33002;
constexpr int kIdcNewWindow = 34000;
constexpr int kIdcNewIncognitoWindow = 34001;
constexpr int kIdcCloseWindow = 34012;
constexpr int kIdcNewTab = 34014;
constexpr int kIdcCloseTab = 34015;
constexpr int kIdcSelectNextTab = 34016;
constexpr int kIdcSelectPreviousTab = 34017;
constexpr int kIdcSelectTab0 = 34018;
constexpr int kIdcSelectLastTab = 34026;
constexpr int kIdcRestoreTab = 34028;
constexpr int kIdcFullscreen = 34030;
constexpr int kIdcToggleVerticalTabsCollapse = 34061;
constexpr int kIdcCycleToNextTab = 34062;
constexpr int kIdcCycleToPrevTab = 34063;
constexpr int kIdcBookmarkThisTab = 35000;
constexpr int kIdcViewSource = 35002;
constexpr int kIdcPrint = 35003;
constexpr int kIdcSavePage = 35004;
constexpr int kIdcFind = 37000;
constexpr int kIdcZoomPlus = 38001;
constexpr int kIdcZoomNormal = 38002;
constexpr int kIdcZoomMinus = 38003;
constexpr int kIdcFocusLocation = 39001;
constexpr int kIdcDevTools = 40004;
constexpr int kIdcTaskManager = 40006;
constexpr int kIdcShowHistory = 40010;
constexpr int kIdcShowBookmarkManager = 40011;
constexpr int kIdcShowDownloads = 40012;
constexpr int kIdcClearBrowsingData = 40013;
constexpr int kIdcDevToolsToggle = 40237;
constexpr int kIdcTaskManagerShortcut = 40286;
constexpr int kIdcTabSearch = 52500;

ChromiumAccelerator Row(int command,
                        int32_t vk,
                        uint32_t modifiers,
                        bool reserved = false) {
  return {command, {vk, modifiers}, reserved};
}

// The rows of Chromium's Linux table (framework chrome/browser/ui/
// accelerator_table.cc) that meet the client's keys, written out by hand:
// "reserved" is its kReservedCommandIds (:355-376).
std::vector<ChromiumAccelerator> LinuxRows() {
  return {
      Row(kIdcDevToolsToggle, kF12, 0),                   // :158
      Row(kIdcDevTools, 'I', kC | kS),                    // :160
      Row(kIdcBookmarkThisTab, 'D', kC),                  // :57
      Row(kIdcCloseTab, 'W', kC, true),                   // :60
      Row(kIdcCloseWindow, 'W', kC | kS, true),           // :61-62
      Row(kIdcFind, 'F', kC),                             // :63
      Row(kIdcTabSearch, 'A', kC | kS),                   // :64-65
      Row(kIdcFocusLocation, 'L', kC),                    // :69
      Row(kIdcNewTab, 'T', kC, true),                     // :70
      Row(kIdcPrint, 'P', kC),                            // :72
      Row(kIdcReload, 'R', kC),                           // :73
      Row(kIdcForceReload, 'R', kC | kS),                 // :74-75
      Row(kIdcFindNext, 'G', kC),                         // :66
      Row(kIdcMoveTabRight, kPageDown, kC | kS),          // :254
      Row(kIdcMoveTabLeft, kPageUp, kC | kS),             // :255-256
      Row(kIdcOpenFile, 'O', kC),                         // :71
      Row(kIdcSavePage, 'S', kC),                         // :76
      Row(kIdcBasicPrint, 'P', kC | kS),                  // :176
      Row(kIdcCreateNewTabGroup, 'P', kA | kS),           // :326
      Row(kIdcSelectLastTab, '9', kC),                    // :77
      Row(kIdcCycleToNextTab, kTab, kC, true),            // :81
      Row(kIdcSelectNextTab, kPageDown, kC, true),        // :82
      Row(kIdcCycleToPrevTab, kTab, kC | kS, true),       // :83-84
      Row(kIdcSelectPreviousTab, kPageUp, kC, true),      // :85
      Row(kIdcSelectTab0, '1', kC),                       // :86
      Row(kIdcSelectTab0 + 1, '2', kC),                   // :88
      Row(kIdcZoomMinus, kMinus, kC),                     // :104
      Row(kIdcZoomMinus, kNumpadSubtract, kC),            // :105
      Row(kIdcZoomNormal, '0', kC),                       // :106
      Row(kIdcZoomNormal, kNumpad0, kC),                  // :107
      Row(kIdcZoomPlus, kPlus, kC),                       // :108
      Row(kIdcZoomPlus, kNumpadAdd, kC),                  // :109
      Row(kIdcCloseTab, kF4, kC, true),                   // :114
      Row(kIdcCloseWindow, kF4, kA, true),                // :115
      Row(kIdcForceReload, kF5, kC),                      // :117
      Row(kIdcForceReload, kF5, kS),                      // :118
      Row(kIdcHome, kHome, kA),                           // :147
      Row(kIdcDevToolsConsole, 'J', kC | kS),             // :161-162
      Row(kIdcDevToolsInspect, 'C', kC | kS),             // :163-164
      Row(kIdcReload, kF5, 0),                            // :116
      Row(kIdcFullscreen, kF11, 0),                       // :123
      Row(kIdcNewIncognitoWindow, 'N', kC | kS, true),    // :128-129
      Row(kIdcNewWindow, 'N', kC, true),                  // :130
      Row(kIdcRestoreTab, 'T', kC | kS, true),            // :131-132
      Row(kIdcBack, kLeft, kA),                           // :138
      Row(kIdcFocusLocation, 'D', kA),                    // :141
      Row(kIdcForward, kRight, kA),                       // :145
      Row(kIdcShowBookmarkManager, 'O', kC | kS),         // :150-151
      Row(kIdcShowDownloads, 'J', kC),                    // :152
      Row(kIdcShowHistory, 'H', kC),                      // :153
      Row(kIdcViewSource, 'U', kC),                       // :165
      Row(kIdcToggleVerticalTabsCollapse, 'L', kC | kS),  // :173-174
      Row(kIdcClearBrowsingData, kDelete, kC | kS),       // :195-196
      Row(kIdcTaskManagerShortcut, kEscape, kS),          // :197
      Row(kIdcZoomMinus, kMinus, kC | kS),                // :202-203
      Row(kIdcZoomPlus, kPlus, kC | kS),                  // :204
      Row(kIdcBack, kBrowserBack, 0),                     // :241
      Row(kIdcReload, kBrowserRefresh, 0),                // :244
      Row(kIdcHome, kBrowserHome, 0),                     // :243
      Row(kIdcForceReload, kBrowserRefresh, kC),          // :245
      Row(kIdcForceReload, kBrowserRefresh, kS),          // :246
      Row(kIdcCloseTab, kVkClose, 0, true),               // :247
      Row(kIdcNewTab, kVkNew, 0, true),                   // :248
  };
}

// Today's answer for every key of the client's table (key_commands.cc
// before the effective table), written out by hand.
struct Baseline {
  int32_t vk;
  uint32_t mods;
  Command command;
  int space;
  bool reserved;
};

constexpr Baseline kToday[] = {
    {'T', kC, Command::kNewTab, 0, true},
    {'W', kC, Command::kCloseTab, 0, true},
    {'T', kC | kS, Command::kReopenClosedTab, 0, true},
    {'N', kC, Command::kNewWindow, 0, true},
    {'W', kC | kS, Command::kCloseWindow, 0, true},
    {'L', kC, Command::kFocusAddressBar, 0, false},
    {'R', kC, Command::kReload, 0, false},
    {kF5, 0, Command::kReload, 0, false},
    {kF11, 0, Command::kToggleFullscreen, 0, false},
    {'D', kC, Command::kBookmarkTab, 0, false},
    {'J', kC, Command::kDownloads, 0, false},
    {'H', kC, Command::kShowHistory, 0, false},
    {kLeft, kA, Command::kBack, 0, false},
    {kRight, kA, Command::kForward, 0, false},
    {'1', kC, Command::kSelectSpace, 0, true},
    {'2', kC, Command::kSelectSpace, 1, true},
    {'3', kC, Command::kSelectSpace, 2, true},
    {'4', kC, Command::kSelectSpace, 3, true},
    {'5', kC, Command::kSelectSpace, 4, true},
    {'6', kC, Command::kSelectSpace, 5, true},
    {'7', kC, Command::kSelectSpace, 6, true},
    {'8', kC, Command::kSelectSpace, 7, true},
    {'9', kC, Command::kSelectSpace, 8, true},
    {kLeft, kC | kA, Command::kPreviousSpace, 0, true},
    {kRight, kC | kA, Command::kNextSpace, 0, true},
    {kPageUp, kC | kA, Command::kPreviousSpace, 0, true},
    {kPageDown, kC | kA, Command::kNextSpace, 0, true},
    {'Q', kC, Command::kQuit, 0, true},
    {kComma, kC, Command::kOpenSettings, 0, false},
    {'N', kC | kS, Command::kNewIncognitoWindow, 0, true},
    {'N', kC | kA, Command::kNewIncognitoSpace, 0, true},
    {'O', kC | kS, Command::kShowBookmarkManager, 0, false},
    {'A', kC | kS, Command::kTabSearch, 0, false},
    {'L', kC | kS, Command::kToggleBalancedLayout, 0, false},
    {'S', kC, Command::kToggleSidebar, 0, false},
    {'R', kC | kA, Command::kToggleReaderView, 0, false},
    {kF12, 0, Command::kToggleDevTools, 0, false},
    {'I', kC | kS, Command::kDevTools, 0, false},
    {kBackslash, kC | kS, Command::kSplitWithNewTab, 0, false},
    {kPageDown, kC, Command::kNextTab, 0, true},
    {kTab, kC, Command::kNextTab, 0, true},
    {kPageUp, kC, Command::kPreviousTab, 0, true},
    {kTab, kC | kS, Command::kPreviousTab, 0, true},
    {kPageDown, kC | kS, Command::kMoveTabRight, 0, false},
    {kPageUp, kC | kS, Command::kMoveTabLeft, 0, false},
};

using ChordSet = std::set<std::pair<int32_t, uint32_t>>;

ChordSet Declared(const ShortcutTable& table) {
  ChordSet chords;
  for (const PhiShellChord& chord : table.ReservedChords()) {
    EXPECT_TRUE(chords.insert({chord.vk, chord.modifiers}).second)
        << "declared twice: vk " << chord.vk << " mods " << chord.modifiers;
  }
  return chords;
}

ChordSet TodaysReservedSet() {
  ChordSet chords;
  for (const Baseline& row : kToday) {
    if (row.reserved) {
      chords.insert({row.vk, row.mods});
    }
  }
  return chords;
}

void ExpectToday(const ShortcutTable& table) {
  for (const Baseline& row : kToday) {
    KeyCommand got{Command::kQuit, -1};
    ASSERT_TRUE(table.MapChord(row.vk, row.mods, &got))
        << "vk " << row.vk << " mods " << row.mods;
    EXPECT_EQ(row.command, got.command) << "vk " << row.vk;
    EXPECT_EQ(row.space, got.space_index) << "vk " << row.vk;
  }
  EXPECT_EQ(25u, TodaysReservedSet().size());
  EXPECT_EQ(TodaysReservedSet(), Declared(table));
}

// With no override the table answers as the fixed table did.
TEST(ShortcutTableTest, WithNoOverrideEveryKeyAnswersAsToday) {
  ExpectToday(ShortcutTable());
}

// Chromium's rows change nothing until a command is moved: Ctrl+F4 and the
// other keys Chromium binds stay Chromium's, none is declared.
TEST(ShortcutTableTest, ChromiumsRowsAloneChangeNothing) {
  const ShortcutTable table(LinuxRows());
  ExpectToday(table);
  KeyCommand got{Command::kQuit, 0};
  EXPECT_FALSE(table.MapChord(kF4, kC, &got));      // IDC_CLOSE_TAB
  EXPECT_FALSE(table.MapChord(kF4, kA, &got));      // IDC_CLOSE_WINDOW
  EXPECT_FALSE(table.MapChord(kVkClose, 0, &got));  // IDC_CLOSE_TAB
  EXPECT_FALSE(table.MapChord('D', kA, &got));      // IDC_FOCUS_LOCATION
  EXPECT_FALSE(table.MapChord('F', kC, &got));      // IDC_FIND
  EXPECT_FALSE(table.MapChord(kBrowserRefresh, 0, &got));
}

ShortcutOverride Custom(int32_t vk, uint32_t mods) {
  return {ShortcutOverride::Kind::kCustom, {vk, mods}};
}
ShortcutOverride Disabled() {
  return {ShortcutOverride::Kind::kDisabled, {0, 0}};
}

ChordSet AsSet(const std::vector<PhiShellChord>& chords) {
  ChordSet set;
  for (const PhiShellChord& chord : chords) {
    set.insert({chord.vk, chord.modifiers});
  }
  return set;
}

KeyCommand Map(const ShortcutTable& table, int32_t vk, uint32_t mods) {
  KeyCommand got{Command::kChromiumCommand, -1, -1};
  EXPECT_TRUE(table.MapChord(vk, mods, &got)) << "vk " << vk << " " << mods;
  return got;
}

bool Maps(const ShortcutTable& table, int32_t vk, uint32_t mods) {
  return table.MapChord(vk, mods, nullptr);
}

// The three states (Mac ShortcutConfiguration.swift:8-33): no
// override is the default key and its aliases, disabled is no key, custom
// is exactly one key.
TEST(ShortcutTableTest, ACommandHasItsDefaultsNoKeyOrExactlyItsCustomKey) {
  ShortcutTable table(LinuxRows());
  EXPECT_EQ(AsSet(table.KeysOf(kCommandIdReload)),
            (ChordSet{{'R', kC}, {kF5, 0}, {kBrowserRefresh, 0}}));
  table.SetOverrides({{kCommandIdReload, Disabled()}});
  EXPECT_TRUE(table.KeysOf(kCommandIdReload).empty());
  table.SetOverrides({{kCommandIdReload, Custom('R', kC | kA | kS)}});
  EXPECT_EQ(AsSet(table.KeysOf(kCommandIdReload)),
            (ChordSet{{'R', kC | kA | kS}}));
  EXPECT_EQ(Command::kReload, Map(table, 'R', kC | kA | kS).command);
}

// Mac Preferences/Shortcuts/README.md:537-547: a custom key replaces every
// alias, the client's (F5) and Chromium's (Ctrl+F4); disabling clears them;
// restoring brings them back.
TEST(ShortcutTableTest, ACustomKeyReplacesEveryAliasAndRestoringBringsThem) {
  ShortcutTable table(LinuxRows());
  table.SetOverrides({{kCommandIdReload, Custom('E', kC | kA)}});
  EXPECT_EQ(Command::kReload, Map(table, 'E', kC | kA).command);
  // The old keys run nothing now: F5 is the client's alias, Ctrl+R, F5 and
  // the keyboard's refresh key are Chromium's keys of the same command.
  EXPECT_EQ(Command::kInert, Map(table, kF5, 0).command);
  EXPECT_EQ(Command::kInert, Map(table, 'R', kC).command);
  EXPECT_EQ(Command::kInert, Map(table, kBrowserRefresh, 0).command);
  table.SetOverrides({{kCommandIdNextTab, Disabled()}});
  EXPECT_TRUE(table.KeysOf(kCommandIdNextTab).empty());
  EXPECT_EQ(Command::kInert, Map(table, kTab, kC).command);
  EXPECT_EQ(Command::kInert, Map(table, kPageDown, kC).command);
  table.SetOverrides({});
  EXPECT_EQ(AsSet(table.KeysOf(kCommandIdNextTab)),
            (ChordSet{{kTab, kC}, {kPageDown, kC}}));
  ExpectToday(table);
  EXPECT_FALSE(Maps(table, kBrowserRefresh, 0));  // Chromium's again.
}

// Mac Shortcuts+Custom.swift:401-413: recording the default key is
// no override, so the alias comes back with it.
TEST(ShortcutTableTest, ACustomKeyEqualToTheDefaultIsNoOverride) {
  ShortcutTable table(LinuxRows());
  table.SetOverrides(
      {{kCommandIdReload, Custom('R', kC)}, {kIdcFind, Custom('F', kC)}});
  EXPECT_TRUE(table.overrides().empty());
  EXPECT_EQ(Command::kReload, Map(table, kF5, 0).command);
  // The alias is no default: F5 alone is a custom key.
  table.SetOverrides({{kCommandIdReload, Custom(kF5, 0)}});
  EXPECT_EQ(1u, table.overrides().size());
  EXPECT_FALSE(Maps(table, 'R', kC) &&
               Map(table, 'R', kC).command == Command::kReload);
}

// Mac Preferences/Shortcuts/README.md:296-301, Shortcuts+Custom.swift:161,
// :668-682: Quit
// and the editing commands are not the user's to change, but their keys
// stay in the owner lookup.
TEST(ShortcutTableTest, QuitAndTheEditingKeysCannotChangeButStayOwners) {
  ShortcutTable table(LinuxRows());
  table.SetOverrides({{kCommandIdQuit, Disabled()},
                      {50150, Custom('C', kC | kA)},
                      {50154, Disabled()}});
  EXPECT_TRUE(table.overrides().empty());
  EXPECT_EQ(Command::kQuit, Map(table, 'Q', kC).command);
  EXPECT_EQ(std::vector<int>{kCommandIdQuit}, table.OwnersOf({'Q', kC}));
  const struct {
    int id;
    PhiShellChord key;
  } editing[] = {
      {50154, {'Z', kC}},      {50155, {'Z', kC | kS}}, {50155, {'Y', kC}},
      {50151, {'X', kC}},      {50150, {'C', kC}},      {50152, {'V', kC}},
      {50157, {'V', kC | kS}}, {50156, {'A', kC}},
  };
  for (const auto& row : editing) {
    EXPECT_EQ(std::vector<int>{row.id}, table.OwnersOf(row.key)) << row.id;
    // The page edits: never the client's key.
    EXPECT_FALSE(Maps(table, row.key.vk, row.key.modifiers)) << row.id;
  }
  // A command recorded on an editing key conflicts with it.
  table.SetOverrides({{kCommandIdReload, Custom('C', kC)}});
  EXPECT_EQ((std::vector<int>{kCommandIdReload, 50150}),
            table.OwnersOf({'C', kC}));
}

// Mac Shortcuts.swift:18-161: the ids are Mac's, and each of the
// nine Space keys is a command of its own.
TEST(ShortcutTableTest, CommandIdsAreMacsAndEachSpaceKeyIsACommand) {
  ShortcutTable table;
  EXPECT_EQ(std::vector<int>{34014}, table.OwnersOf({'T', kC}));
  EXPECT_EQ(std::vector<int>{90000}, table.OwnersOf({'S', kC}));
  EXPECT_EQ(std::vector<int>{90032}, table.OwnersOf({'L', kC | kS}));
  EXPECT_EQ(std::vector<int>{90023}, table.OwnersOf({'N', kC | kA}));
  for (int i = 0; i < 9; ++i) {
    EXPECT_EQ(std::vector<int>{90010 + i}, table.OwnersOf({'1' + i, kC}));
  }
  table.SetOverrides({{90012, Custom('3', kC | kA)}});
  const KeyCommand moved = Map(table, '3', kC | kA);
  EXPECT_EQ(Command::kSelectSpace, moved.command);
  EXPECT_EQ(2, moved.space_index);
  EXPECT_FALSE(Maps(table, '3', kC));
  EXPECT_EQ(1, Map(table, '2', kC).space_index);
  EXPECT_EQ(3, Map(table, '4', kC).space_index);
}

// Copy URL is a row with Mac's id and no default key; a key given
// to it is its own.
TEST(ShortcutTableTest, CopyUrlHasARowAndNoDefaultKey) {
  ShortcutTable table(LinuxRows());
  EXPECT_TRUE(table.KeysOf(kCommandIdCopyUrl).empty());
  table.SetOverrides({{kCommandIdCopyUrl, Custom('U', kC | kS)}});
  EXPECT_EQ(1u, table.overrides().size());
  EXPECT_EQ(Command::kCopyUrl, Map(table, 'U', kC | kS).command);
}

// The key a recorded one is compared with (Mac Shortcuts+Custom.swift:
// 405-408): the command's own first key, whatever the overrides say.
TEST(ShortcutTableTest, TheDefaultKeyOfACommand) {
  ShortcutTable table({Row(kIdcFind, 'F', kC), Row(kIdcFind, 'G', kC | kA)});
  const auto is = [&table](int id, int32_t vk, uint32_t modifiers) {
    const std::optional<PhiShellChord> key = table.DefaultKeyOf(id);
    return key && key->vk == vk && key->modifiers == modifiers;
  };
  EXPECT_TRUE(is(kIdcNewTab, 'T', kC));
  EXPECT_TRUE(is(kIdcReload, 'R', kC));
  EXPECT_TRUE(is(kCommandIdQuit, 'Q', kC));
  EXPECT_TRUE(is(kIdcFind, 'F', kC));
  EXPECT_FALSE(table.DefaultKeyOf(kCommandIdCopyUrl));
  EXPECT_FALSE(table.DefaultKeyOf(kIdcSavePage));  // Not in the rows.
  table.SetOverrides({{kIdcNewTab, {ShortcutOverride::Kind::kDisabled, {}}}});
  EXPECT_TRUE(is(kIdcNewTab, 'T', kC));
}

// Mac Preferences/Shortcuts/README.md:198-200: F12 is Chromium's
// built-in toggle and stays when Open DevTools moves; it cannot change.
TEST(ShortcutTableTest, F12StaysWhenOpenDevToolsChanges) {
  ShortcutTable table(LinuxRows());
  table.SetOverrides({{kCommandIdDevTools, Disabled()},
                      {kCommandIdToggleDevTools, Custom(kF12, kC)}});
  EXPECT_EQ(1u, table.overrides().size());
  EXPECT_EQ(Command::kToggleDevTools, Map(table, kF12, 0).command);
  EXPECT_FALSE(Maps(table, kF12, kC));
  EXPECT_EQ(std::vector<int>{kCommandIdToggleDevTools},
            table.OwnersOf({kF12, 0}));
}

// Quit and F12 cannot change (Mac Shortcuts+Custom.swift:161,
// Preferences/Shortcuts/README.md:198-200): a command given their key does
// not take it from them, whatever its id.
TEST(ShortcutTableTest, AFixedKeyStaysWithItsCommand) {
  ShortcutTable table(LinuxRows());
  table.SetOverrides(
      {{kCommandIdBack, Custom('Q', kC)}, {kCommandIdReload, Custom(kF12, 0)}});
  EXPECT_EQ(Command::kQuit, Map(table, 'Q', kC).command);
  EXPECT_EQ(Command::kToggleDevTools, Map(table, kF12, 0).command);
  EXPECT_EQ(1u, Declared(table).count({'Q', kC}));
}

// A key of a client command and of a Chromium command is the
// client's (Mac CommandDispatcher.swift:444-459: Phi's bindings come before
// Chromium's hidden accelerators); of two client commands, the smaller id
// takes it (a choice: Mac keeps one command for a key, :70-77, and resolves
// equivalent bindings so, :539-546).
TEST(ShortcutTableTest, AClientCommandWinsAndOfTwoTheSmallerIdWins) {
  ShortcutTable table(LinuxRows());
  // Save Page's default and a Chromium command given the same key: the
  // sidebar's.
  table.SetOverrides({{kIdcFind, Custom('S', kC)}});
  EXPECT_EQ(Command::kToggleSidebar, Map(table, 'S', kC).command);
  // Downloads (40012) recorded on New Tab's key (34014): New Tab keeps it.
  table.SetOverrides({{kCommandIdDownloads, Custom('T', kC)}});
  EXPECT_EQ(Command::kNewTab, Map(table, 'T', kC).command);
  // New Tab recorded on Downloads' key: New Tab takes it from Downloads.
  table.SetOverrides({{kCommandIdNewTab, Custom('J', kC)}});
  EXPECT_EQ(Command::kNewTab, Map(table, 'J', kC).command);
  // Save Page's Ctrl+S stays the sidebar's when Print moves next to it.
  table.SetOverrides({{kIdcPrint, Custom('S', kC | kA)}});
  EXPECT_EQ(Command::kToggleSidebar, Map(table, 'S', kC).command);
  const KeyCommand print = Map(table, 'S', kC | kA);
  EXPECT_EQ(Command::kChromiumCommand, print.command);
  EXPECT_EQ(kIdcPrint, print.chromium_id);
  // Bookmark Manager's Ctrl+Shift+O is a client command's key like another:
  // a Chromium command given it does not take it, a client command with a
  // smaller id does, and one with a larger id does not.
  table.SetOverrides({{kIdcFind, Custom('O', kC | kS)}});
  EXPECT_EQ(Command::kShowBookmarkManager, Map(table, 'O', kC | kS).command);
  table.SetOverrides({{kCommandIdTabSearch, Custom('O', kC | kS)}});
  EXPECT_EQ(Command::kShowBookmarkManager, Map(table, 'O', kC | kS).command);
  table.SetOverrides({{kCommandIdNewTab, Custom('O', kC | kS)}});
  EXPECT_EQ(Command::kNewTab, Map(table, 'O', kC | kS).command);
  // Moved off the key, Bookmark Manager leaves it to the command given it.
  table.SetOverrides({{kCommandIdTabSearch, Custom('O', kC | kS)},
                      {kCommandIdShowBookmarkManager, Custom(kF9, kC)}});
  EXPECT_EQ(Command::kTabSearch, Map(table, 'O', kC | kS).command);
  EXPECT_EQ(Command::kShowBookmarkManager, Map(table, kF9, kC).command);
}

// A reserved command is reserved on its new key; a
// command that is not reserved declares a new key that Chromium reserves,
// or Chromium's reserved path runs its own command first.
TEST(ShortcutTableTest, TheReservedPropertyFollowsTheCommand) {
  ShortcutTable table(LinuxRows());
  table.SetOverrides({{kCommandIdNewTab, Custom('T', kC | kA)},
                      {kCommandIdDownloads, Custom('T', kC)},
                      {kCommandIdShowHistory, Custom('H', kC | kA)}});
  const ChordSet declared = Declared(table);
  EXPECT_EQ(1u, declared.count({'T', kC | kA}));  // New Tab's new key.
  EXPECT_EQ(1u, declared.count({'T', kC}));       // Chromium reserves it.
  EXPECT_EQ(Command::kDownloads, Map(table, 'T', kC).command);
  EXPECT_EQ(0u, declared.count({'H', kC | kA}));  // Neither reserves it.
  EXPECT_EQ(0u, declared.count({'J', kC}));
}

// Windows phi_keyboard_accelerators.cc:444-452: a
// default key Chromium reserves stays declared and runs nothing once its
// command moved, Chromium's twins too; a command recorded there later runs.
TEST(ShortcutTableTest, AMovedReservedDefaultIsADeadKey) {
  ShortcutTable table(LinuxRows());
  table.SetOverrides({{kCommandIdCloseTab, Custom('W', kC | kA)}});
  ChordSet declared = Declared(table);
  for (const PhiShellChord key :
       {PhiShellChord{'W', kC}, PhiShellChord{kF4, kC},
        PhiShellChord{kVkClose, 0}}) {
    EXPECT_EQ(1u, declared.count({key.vk, key.modifiers})) << key.vk;
    EXPECT_EQ(Command::kInert, Map(table, key.vk, key.modifiers).command)
        << key.vk;
  }
  EXPECT_EQ(Command::kCloseTab, Map(table, 'W', kC | kA).command);
  EXPECT_EQ(1u, declared.count({'W', kC | kA}));
  // Ctrl+Tab is Chromium's IDC_CYCLE_TO_NEXT_TAB, reserved: dead too.
  table.SetOverrides({{kCommandIdNextTab, Disabled()}});
  declared = Declared(table);
  EXPECT_EQ(1u, declared.count({kTab, kC}));
  EXPECT_EQ(1u, declared.count({kPageDown, kC}));
  EXPECT_EQ(Command::kInert, Map(table, kTab, kC).command);
  // A command recorded on the dead key runs.
  table.SetOverrides({{kCommandIdCloseTab, Custom('W', kC | kA)},
                      {kCommandIdSplitWithNewTab, Custom('W', kC)}});
  EXPECT_EQ(Command::kSplitWithNewTab, Map(table, 'W', kC).command);
  EXPECT_EQ(1u, Declared(table).count({'W', kC}));
}

// A key the client declared but Chromium does
// not reserve is the page's once its command moved; the page and Chromium
// get it as if the client had no table (Ctrl+2 selects the second tab).
TEST(ShortcutTableTest, AClientReservedKeyChromiumLeavesGoesBackToThePage) {
  ShortcutTable table(LinuxRows());
  table.SetOverrides({{kCommandIdSelectSpace0 + 1, Custom('2', kC | kA)},
                      {kCommandIdNewIncognitoSpace, Disabled()},
                      {kCommandIdNextSpace, Custom('M', kC | kA)}});
  const ChordSet declared = Declared(table);
  for (const PhiShellChord key :
       {PhiShellChord{'2', kC}, PhiShellChord{'N', kC | kA},
        PhiShellChord{kRight, kC | kA}, PhiShellChord{kPageDown, kC | kA}}) {
    EXPECT_EQ(0u, declared.count({key.vk, key.modifiers})) << key.vk;
    EXPECT_FALSE(Maps(table, key.vk, key.modifiers)) << key.vk;
  }
  EXPECT_EQ(1u, declared.count({'2', kC | kA}));
  EXPECT_EQ(1u, declared.count({'M', kC | kA}));
  EXPECT_EQ(1u, declared.count({'1', kC}));
}

// Mac Preferences/Shortcuts/README.md:505, :537-547: an old key that is not
// reserved goes to the page first; one Chromium binds to the moved command
// is then taken and runs nothing; any other is Chromium's (Save Page on
// Ctrl+S) or nobody's.
TEST(ShortcutTableTest, AnOldPageFirstKeyIsTakenOnlyWhenItIsATwin) {
  ShortcutTable table(LinuxRows());
  table.SetOverrides({{kCommandIdShowHistory, Custom('H', kC | kA)},
                      {kCommandIdToggleSidebar, Custom('S', kC | kA)},
                      {kCommandIdSplitWithNewTab, Disabled()},
                      {kCommandIdToggleBalancedLayout, Disabled()},
                      {kCommandIdFocusAddressBar, Custom('L', kC | kA)}});
  const ChordSet declared = Declared(table);
  // Twins: taken after the page, never declared.
  for (const PhiShellChord key :
       {PhiShellChord{'H', kC}, PhiShellChord{'L', kC},
        PhiShellChord{'D', kA}}) {
    EXPECT_EQ(Command::kInert, Map(table, key.vk, key.modifiers).command)
        << key.vk;
    EXPECT_EQ(0u, declared.count({key.vk, key.modifiers})) << key.vk;
  }
  // Another Chromium command, or none: not the client's.
  EXPECT_FALSE(Maps(table, 'S', kC));              // IDC_SAVE_PAGE
  EXPECT_FALSE(Maps(table, 'L', kC | kS));         // vertical tabs
  EXPECT_FALSE(Maps(table, kBackslash, kC | kS));  // unused
  EXPECT_EQ(0u, declared.count({'S', kC}));
}

// A Chromium command given a key is the client's to run
// there; its own keys are old keys as the client's are.
TEST(ShortcutTableTest, AChromiumCommandRunsOnItsNewKeyAndItsOldKeysStop) {
  ShortcutTable table(LinuxRows());
  table.SetOverrides({{kIdcFind, Custom('F', kC | kS)}});
  const KeyCommand find = Map(table, 'F', kC | kS);
  EXPECT_EQ(Command::kChromiumCommand, find.command);
  EXPECT_EQ(kIdcFind, find.chromium_id);
  EXPECT_EQ(Command::kInert, Map(table, 'F', kC).command);
  const ChordSet declared = Declared(table);
  EXPECT_EQ(0u, declared.count({'F', kC | kS}));
  EXPECT_EQ(0u, declared.count({'F', kC}));
  EXPECT_EQ(AsSet(table.KeysOf(kIdcFind)), (ChordSet{{'F', kC | kS}}));
  // On a key Chromium reserves (New Tab moved away) the key is declared.
  table.SetOverrides(
      {{kCommandIdNewTab, Custom('T', kC | kA)}, {kIdcFind, Custom('T', kC)}});
  EXPECT_EQ(kIdcFind, Map(table, 'T', kC).chromium_id);
  EXPECT_EQ(1u, Declared(table).count({'T', kC}));
  // Disabled: every old key stops.
  table.SetOverrides({{kIdcZoomMinus, Disabled()}});
  EXPECT_TRUE(table.KeysOf(kIdcZoomMinus).empty());
  EXPECT_EQ(Command::kInert, Map(table, kMinus, kC).command);
  EXPECT_EQ(Command::kInert, Map(table, kNumpadSubtract, kC).command);
  EXPECT_EQ(Command::kInert, Map(table, kMinus, kC | kS).command);
}

// Which of Chromium's commands the user may give a key is a list: the rows of
// the Shortcuts pane. An override of any other id does nothing.
TEST(ShortcutTableTest, OnlyTheAllowedChromiumIdsTakeAnOverride) {
  ShortcutTable table(LinuxRows());
  table.SetOverrides(
      {{kIdcPrint, Custom(kF9, kC)}, {kCommandIdNewTab, Custom(kF9, kC | kA)}});
  EXPECT_NE(nullptr, table.OverrideOf(kIdcPrint));
  EXPECT_NE(nullptr, table.OverrideOf(kCommandIdNewTab));
  for (const int id :
       {kIdcManageExtensions, kIdcForceReload, kIdcHome, kIdcDevToolsConsole,
        kIdcDevToolsInspect, kIdcDuplicateTab, kIdcCloseTabsToRight,
        kIdcCloseOtherTabs, kIdcStop, kIdcSavePage, kIdcOpenFile,
        kIdcBasicPrint, kIdcMuteSite, kIdcMoveTabToNewWindow,
        kIdcCreateNewTabGroup}) {
    table.SetOverrides({{id, Custom(kF9, kC)}});
    EXPECT_NE(nullptr, table.OverrideOf(id)) << id;
    EXPECT_TRUE(Maps(table, kF9, kC)) << id;
  }
  table.SetOverrides(
      {{kIdcPrint, Custom(kF9, kC)}, {kCommandIdNewTab, Custom(kF9, kC | kA)}});
  // Select tab 1 and the last tab; the Ctrl+Tab commands, which Mac releases
  // for good (Shortcuts+Custom.swift:166-181); Save Page; the fixed F12
  // toggle; Shift+Esc's own number, which is Task Manager's.
  // Chromium's commands that stay as they are: Find Next and Previous, Close
  // Find or Stop, Focus Next Pane, and the ones whose effect nothing in Phi
  // shows (Bookmark All Tabs and the bookmark bar, Search the Web, Pin Tab
  // and the group commands but Create New Tab Group).
  for (const int id :
       {kIdcSelectTab0, kIdcSelectLastTab, kIdcCycleToNextTab,
        kIdcCycleToPrevTab, kIdcDevToolsToggle, kIdcTaskManagerShortcut,
        kIdcFindNext, kIdcCloseFindOrStop, kIdcFocusNextPane,
        kIdcBookmarkAllTabs, kIdcToggleBookmarkBar, kIdcSearchTheWeb,
        kIdcPinTab, kIdcAddNewTabToGroup, kIdcGroupTab, kIdcCloseTabGroup,
        kIdcFocusNextTabGroup, kIdcFocusPreviousTabGroup}) {
    table.SetOverrides({{id, Custom(kF9, kC)}});
    EXPECT_TRUE(table.overrides().empty()) << id;
    EXPECT_FALSE(Maps(table, kF9, kC)) << id;
    table.SetOverrides({{id, Disabled()}});
    EXPECT_TRUE(table.overrides().empty()) << id;
  }
  ExpectToday(table);
}

// Move Tab Left and Right: Chromium disables both in this build, so they are
// commands of the client's own, on Chromium's keys and page-first as there.
TEST(ShortcutTableTest, MoveTabLeftAndRightAreTheClientsOnChromiumsKeys) {
  struct Move {
    int id;
    int32_t key;
    Command command;
  };
  for (const Move& move :
       {Move{kIdcMoveTabLeft, kPageUp, Command::kMoveTabLeft},
        Move{kIdcMoveTabRight, kPageDown, Command::kMoveTabRight}}) {
    ShortcutTable table(LinuxRows());
    EXPECT_EQ(AsSet(table.KeysOf(move.id)), (ChordSet{{move.key, kC | kS}}));
    EXPECT_EQ(move.command, Map(table, move.key, kC | kS).command);
    EXPECT_EQ(0u, Declared(table).count({move.key, kC | kS}));
    for (const ReadOnlyBinding& binding : table.ReadOnlyBindings()) {
      EXPECT_NE(move.id, binding.id);
    }
    // Moved: the page gets the old key first, then nothing runs.
    table.SetOverrides({{move.id, Custom(kF9, kC)}});
    EXPECT_NE(nullptr, table.OverrideOf(move.id));
    EXPECT_EQ(move.command, Map(table, kF9, kC).command);
    EXPECT_EQ(Command::kInert, Map(table, move.key, kC | kS).command);
    EXPECT_EQ(0u, Declared(table).count({move.key, kC | kS}));
    table.SetOverrides({{move.id, Disabled()}});
    EXPECT_EQ(Command::kInert, Map(table, move.key, kC | kS).command);
  }
}

// Mac: Shortcuts.swift:155-156,738-739, PhiBrowserTests.swift:202-244.
// Linux-differs: Ctrl for Cmd, page first in the main window.
TEST(ShortcutTableTest, KioskRowsLeaveOrdinaryKeysAndReservationsAlone) {
  ShortcutTable table(LinuxRows());
  EXPECT_EQ(AsSet(table.KeysOf(90025)), (ChordSet{{'O', kC}}));
  EXPECT_EQ(AsSet(table.KeysOf(90026)), (ChordSet{{'O', kC | kS}}));
  EXPECT_FALSE(table.ClientReplacesChromiumBinding({'O', kC}, kIdcOpenFile));
  EXPECT_FALSE(Maps(table, 'O', kC));
  ExpectToday(table);

  table.SetOverrides({{90025, Custom(kF9, kC)}, {90026, Custom('T', kC)}});
  EXPECT_EQ(AsSet(table.KeysOf(90025)), (ChordSet{{kF9, kC}}));
  EXPECT_EQ(AsSet(table.KeysOf(90026)), (ChordSet{{'T', kC}}));
  EXPECT_FALSE(Maps(table, kF9, kC));
  EXPECT_FALSE(Maps(table, 'O', kC));
  ExpectToday(table);

  table.SetOverrides({{90025, Disabled()}, {90026, Disabled()}});
  EXPECT_TRUE(table.KeysOf(90025).empty());
  EXPECT_TRUE(table.KeysOf(90026).empty());
  ExpectToday(table);
  table.SetOverrides({{90025, Custom('O', kC)}, {90026, Custom('O', kC | kS)}});
  EXPECT_TRUE(table.overrides().empty());
  EXPECT_EQ(AsSet(table.KeysOf(90025)), (ChordSet{{'O', kC}}));
  EXPECT_EQ(AsSet(table.KeysOf(90026)), (ChordSet{{'O', kC | kS}}));
}

// Mac: Shortcuts+Custom.swift:748-769 and
// KioskBrowserWindowController.swift:326-327. Linux also keeps Bookmark
// Manager out of the Kiosk. Cover defaults, aliases and user assignments.
TEST(ShortcutTableTest, KioskTakesUnavailableCommandsWithoutRunningThem) {
  auto rows = LinuxRows();
  rows.push_back(Row(kIdcToggleBookmarkBar, 'B', kC | kS));
  rows.push_back(Row(kIdcSelectTab0, '1', kA));
  rows.push_back(Row(kIdcPinTab, kF9, kA));
  ShortcutTable table(rows);
  table.SetOverrides({{90025, Disabled()},
                      {90026, Disabled()},
                      {kIdcDuplicateTab, Custom(kF9, kC)}});
  for (const int id : {kIdcOpenFile,
                       kIdcToggleBookmarkBar,
                       kIdcPinTab,
                       kIdcShowBookmarkManager,
                       kCommandIdToggleSidebar,
                       kCommandIdToggleBalancedLayout,
                       kCommandIdSplitWithNewTab,
                       kIdcTabSearch,
                       kIdcDuplicateTab,
                       kIdcDevTools,
                       kIdcDevToolsToggle,  // Linux also blocks F12 here.
                       kIdcDevToolsInspect,
                       kIdcDevToolsConsole,
                       kIdcSelectNextTab,
                       kIdcSelectPreviousTab,
                       kIdcSelectTab0,
                       kIdcSelectLastTab,
                       kIdcCycleToNextTab,
                       kIdcCycleToPrevTab,
                       kCommandIdNextSpace,
                       kCommandIdPreviousSpace,
                       kCommandIdSelectSpace0,
                       kCommandIdSelectSpace0 + 8}) {
    SCOPED_TRACE(id);
    ASSERT_FALSE(table.KeysOf(id).empty());
    for (const auto chord : table.KeysOf(id)) {
      KeyCommand key{Command::kNewTab, 0};
      EXPECT_TRUE(table.MapChord(chord.vk, chord.modifiers, &key,
                                 ShortcutTable::Context::kKiosk));
      EXPECT_EQ(Command::kInert, key.command);
    }
  }
  EXPECT_FALSE(
      table.MapChord('P', kC, nullptr, ShortcutTable::Context::kKiosk));
  EXPECT_FALSE(Maps(table, 'O', kC));
  EXPECT_EQ(Command::kDevTools, Map(table, 'I', kC | kS).command);
}

// Mac PeekPanelController.swift:1324-1346 takes the first row only.
// Linux-differs: Bookmark Manager shares the menu key outside Kiosks.
TEST(ShortcutTableTest, KioskAndPeekLookUpTheirOwnCommandsFirst) {
  using Context = ShortcutTable::Context;
  ShortcutTable table(LinuxRows());
  KeyCommand key{Command::kInert, 0};
  EXPECT_FALSE(table.MapChord('O', kC, &key));
  EXPECT_TRUE(table.KeyOf(90025));
  EXPECT_TRUE(table.KeyOf(90026));
  for (Context context : {Context::kKiosk, Context::kPeek}) {
    ASSERT_TRUE(table.MapChord('O', kC, &key, context));
    EXPECT_EQ(Command::kKioskOpenInSpace, key.command);
    ASSERT_TRUE(table.MapChord('O', kC | kS, &key, context));
    EXPECT_EQ(context == Context::kKiosk ? Command::kKioskChooseSpace
                                         : Command::kShowBookmarkManager,
              key.command);
  }
  table.SetOverrides({{90025, Custom('T', kC)}, {90026, Custom('T', kC)}});
  EXPECT_EQ(Command::kNewTab, Map(table, 'T', kC).command);
  EXPECT_FALSE(table.MapChord('O', kC, &key, Context::kPeek));
  for (Context context : {Context::kKiosk, Context::kPeek}) {
    ASSERT_TRUE(table.MapChord('T', kC, &key, context));
    EXPECT_EQ(Command::kKioskOpenInSpace, key.command);
  }
  table.SetOverrides({{90025, Disabled()}, {90026, Custom('T', kC)}});
  ASSERT_TRUE(table.MapChord('T', kC, &key, Context::kPeek));
  EXPECT_EQ(Command::kNewTab, key.command);
  ASSERT_TRUE(table.MapChord('T', kC, &key, Context::kKiosk));
  EXPECT_EQ(Command::kKioskChooseSpace, key.command);
  EXPECT_FALSE(table.MapChord('O', kC, &key, Context::kPeek));
}

// Mac PeekPanelController.swift:1324-1346. Linux also has Chromium's
// Close Tab alias. If delivered, it precedes expansion, but the new
// binding alone must not add it to the global reserved set.
TEST(ShortcutTableTest, PeekGivesCloseTabItsAliasBeforeExpansion) {
  ShortcutTable table(LinuxRows());
  table.SetOverrides({{90025, Custom(kF4, kC)}});
  ExpectToday(table);
  KeyCommand key{Command::kInert, 0};
  ASSERT_TRUE(table.MapChord(kF4, kC, &key, ShortcutTable::Context::kPeek));
  EXPECT_EQ(Command::kCloseTab, key.command);
  table.SetOverrides({{90025, Custom(kF4, kC)}, {kIdcCloseTab, Disabled()}});
  ASSERT_TRUE(table.MapChord(kF4, kC, &key, ShortcutTable::Context::kPeek));
  EXPECT_EQ(Command::kKioskOpenInSpace, key.command);
}

// Bookmark Manager is a command of the client on Chromium's Ctrl+Shift+O (Mac
// Option+Cmd+B, Shortcuts.swift:675): not reserved, the page gets the key
// first. It can be moved, turned off and reset like Show History.
TEST(ShortcutTableTest, BookmarkManagerIsACommandThatCanBeChangedAndReset) {
  ShortcutTable table(LinuxRows());
  EXPECT_EQ(AsSet(table.KeysOf(kIdcShowBookmarkManager)),
            (ChordSet{{'O', kC | kS}}));
  EXPECT_EQ(Command::kShowBookmarkManager, Map(table, 'O', kC | kS).command);
  EXPECT_EQ(0u, Declared(table).count({'O', kC | kS}));
  for (const ReadOnlyBinding& binding : table.ReadOnlyBindings()) {
    EXPECT_NE(kIdcShowBookmarkManager, binding.id);
  }
  // Moved: the new key runs it, the old one runs nothing.
  table.SetOverrides({{kIdcShowBookmarkManager, Custom(kF9, kC)}});
  EXPECT_NE(nullptr, table.OverrideOf(kIdcShowBookmarkManager));
  EXPECT_EQ(Command::kShowBookmarkManager, Map(table, kF9, kC).command);
  EXPECT_EQ(Command::kInert, Map(table, 'O', kC | kS).command);
  // Turned off: Chromium's own command does not run on the key either.
  table.SetOverrides({{kIdcShowBookmarkManager, Disabled()}});
  EXPECT_EQ(Command::kInert, Map(table, 'O', kC | kS).command);
  // Reset: the default is no override.
  table.SetOverrides({{kIdcShowBookmarkManager, Custom('O', kC | kS)}});
  EXPECT_TRUE(table.overrides().empty());
  EXPECT_EQ(Command::kShowBookmarkManager, Map(table, 'O', kC | kS).command);
  // A command with a smaller id that was given the key takes it.
  table.SetOverrides({{kCommandIdNewTab, Custom('O', kC | kS)}});
  EXPECT_EQ(Command::kNewTab, Map(table, 'O', kC | kS).command);
}

// The commands that take no override still own Chromium's keys, for the
// conflict checks.
TEST(ShortcutTableTest, AnUnlistedChromiumIdStillOwnsItsKeys) {
  ShortcutTable table(LinuxRows());
  EXPECT_EQ((std::vector<int>{kIdcSelectTab0, kCommandIdSelectSpace0}),
            table.OwnersOf({'1', kC}));
  EXPECT_EQ(AsSet(table.KeysOf(kIdcSelectTab0)), (ChordSet{{'1', kC}}));
}

// Mac's Task Manager command has no key; Chromium's Linux Shift+Esc runs a
// number of its own that opens the same window. The two are one command.
TEST(ShortcutTableTest, TaskManagerOwnsChromiumsShiftEscape) {
  ShortcutTable table(LinuxRows());
  EXPECT_EQ(AsSet(table.KeysOf(kIdcTaskManager)), (ChordSet{{kEscape, kS}}));
  EXPECT_EQ(std::vector<int>{kIdcTaskManager}, table.OwnersOf({kEscape, kS}));
  EXPECT_FALSE(Maps(table, kEscape, kS));  // Chromium runs it.
  // The default is no override.
  table.SetOverrides({{kIdcTaskManager, Custom(kEscape, kS)}});
  EXPECT_TRUE(table.overrides().empty());
  table.SetOverrides({{kIdcTaskManager, Custom(kF9, kC)}});
  EXPECT_EQ(kIdcTaskManager, Map(table, kF9, kC).chromium_id);
  EXPECT_EQ(Command::kInert, Map(table, kEscape, kS).command);
  EXPECT_TRUE(table.OwnersOf({kEscape, kS}).empty());
  table.SetOverrides({{kIdcTaskManager, Disabled()}});
  EXPECT_EQ(Command::kInert, Map(table, kEscape, kS).command);
  // The rows read after the overrides are joined the same way.
  ShortcutTable late;
  late.SetOverrides({{kIdcTaskManager, Custom(kF9, kC)}});
  late.SetChromiumAccelerators(LinuxRows());
  EXPECT_EQ(Command::kInert, Map(late, kEscape, kS).command);
}

struct ChromiumCommandKeys {
  const char* name;
  int id;
  std::vector<PhiShellChord> old_keys;  // Chromium's, the default first.
};

class ShortcutTableChromiumCommandTest
    : public testing::TestWithParam<ChromiumCommandKeys> {};

// Each Chromium command of the pane: its default keys are Chromium's; on a
// custom key the client runs it, and its old keys go to the page first and
// then run nothing (none is a key Chromium reserves).
TEST_P(ShortcutTableChromiumCommandTest, RunsOnACustomKeyAndItsOldKeysStop) {
  const ChromiumCommandKeys& command = GetParam();
  ShortcutTable table(LinuxRows());
  EXPECT_EQ(AsSet(table.KeysOf(command.id)), AsSet(command.old_keys));
  const PhiShellChord first =
      table.DefaultKeyOf(command.id).value_or(PhiShellChord{0, 0});
  EXPECT_EQ(command.old_keys[0].vk, first.vk);
  EXPECT_EQ(command.old_keys[0].modifiers, first.modifiers);

  table.SetOverrides({{command.id, Custom(kF9, kC)}});
  const KeyCommand run = Map(table, kF9, kC);
  EXPECT_EQ(Command::kChromiumCommand, run.command);
  EXPECT_EQ(command.id, run.chromium_id);
  const ChordSet declared = Declared(table);
  EXPECT_EQ(0u, declared.count({kF9, kC}));
  for (const PhiShellChord& key : command.old_keys) {
    EXPECT_EQ(Command::kInert, Map(table, key.vk, key.modifiers).command)
        << key.vk;
    EXPECT_EQ(0u, declared.count({key.vk, key.modifiers})) << key.vk;
  }
}

INSTANTIATE_TEST_SUITE_P(
    All,
    ShortcutTableChromiumCommandTest,
    testing::Values(
        ChromiumCommandKeys{"Print", kIdcPrint, {{'P', kC}}},
        ChromiumCommandKeys{"Find", kIdcFind, {{'F', kC}}},
        ChromiumCommandKeys{"ZoomPlus",
                            kIdcZoomPlus,
                            {{kPlus, kC}, {kNumpadAdd, kC}, {kPlus, kC | kS}}},
        ChromiumCommandKeys{
            "ZoomMinus",
            kIdcZoomMinus,
            {{kMinus, kC}, {kNumpadSubtract, kC}, {kMinus, kC | kS}}},
        ChromiumCommandKeys{"ZoomNormal",
                            kIdcZoomNormal,
                            {{'0', kC}, {kNumpad0, kC}}},
        ChromiumCommandKeys{"ViewSource", kIdcViewSource, {{'U', kC}}},
        ChromiumCommandKeys{"TaskManager", kIdcTaskManager, {{kEscape, kS}}},
        ChromiumCommandKeys{"ClearBrowsingData",
                            kIdcClearBrowsingData,
                            {{kDelete, kC | kS}}},
        ChromiumCommandKeys{"ForceReload",
                            kIdcForceReload,
                            {{'R', kC | kS},
                             {kF5, kC},
                             {kF5, kS},
                             {kBrowserRefresh, kC},
                             {kBrowserRefresh, kS}}},
        ChromiumCommandKeys{"Home", kIdcHome, {{kHome, kA}, {kBrowserHome, 0}}},
        ChromiumCommandKeys{"DevToolsConsole",
                            kIdcDevToolsConsole,
                            {{'J', kC | kS}}},
        ChromiumCommandKeys{"DevToolsInspect",
                            kIdcDevToolsInspect,
                            {{'C', kC | kS}}},
        ChromiumCommandKeys{"OpenFile", kIdcOpenFile, {{'O', kC}}},
        ChromiumCommandKeys{"BasicPrint", kIdcBasicPrint, {{'P', kC | kS}}},
        ChromiumCommandKeys{"CreateNewTabGroup",
                            kIdcCreateNewTabGroup,
                            {{'P', kA | kS}}}),
    [](const testing::TestParamInfo<ChromiumCommandKeys>& param) {
      return param.param.name;
    });

// The commands that Chromium has no key for on Linux: no row of the export,
// no default key; a custom key runs the command.
class ShortcutTableKeylessCommandTest : public testing::TestWithParam<int> {};

TEST_P(ShortcutTableKeylessCommandTest, RunsOnACustomKey) {
  const int id = GetParam();
  ShortcutTable table(LinuxRows());
  EXPECT_TRUE(table.KeysOf(id).empty());
  EXPECT_FALSE(table.DefaultKeyOf(id).has_value());
  table.SetOverrides({{id, Custom(kF9, kC)}});
  const KeyCommand run = Map(table, kF9, kC);
  EXPECT_EQ(Command::kChromiumCommand, run.command);
  EXPECT_EQ(id, run.chromium_id);
}

INSTANTIATE_TEST_SUITE_P(All,
                         ShortcutTableKeylessCommandTest,
                         testing::Values(kIdcManageExtensions,
                                         kIdcStop,
                                         kIdcDuplicateTab,
                                         kIdcCloseTabsToRight,
                                         kIdcCloseOtherTabs,
                                         kIdcMuteSite,
                                         kIdcMoveTabToNewWindow));

// Save Page has a Chromium key (Ctrl+S) that a row of the client took: the
// command shows no key of its own, a custom key runs it, and the old key
// stays the client's.
TEST(ShortcutTableTest, ACommandWhoseChromiumKeyIsTheClientsRunsOnACustomKey) {
  for (const int id : {kIdcSavePage}) {
    ShortcutTable table(LinuxRows());
    EXPECT_FALSE(table.KeyOf(id).has_value()) << id;
    table.SetOverrides({{id, Custom(kF9, kC)}});
    const KeyCommand run = Map(table, kF9, kC);
    EXPECT_EQ(Command::kChromiumCommand, run.command) << id;
    EXPECT_EQ(id, run.chromium_id) << id;
  }
  ShortcutTable table(LinuxRows());
  table.SetOverrides({{kIdcSavePage, Custom(kF9, kC)}});
  EXPECT_EQ(Command::kToggleSidebar, Map(table, 'S', kC).command);
}

// Shell interface rule 67: the exported rows as the framework writes them.
TEST(ShortcutTableTest, ParsesTheExportedRows) {
  const std::vector<ChromiumAccelerator> rows = ParseChromiumAccelerators(
      R"([{"command":34014,"vk":84,"ctrl":true,"shift":false,"alt":false,)"
      R"("reserved":true},)"
      R"({"command":33000,"vk":37,"ctrl":false,"shift":false,"alt":true,)"
      R"("reserved":false}])");
  ASSERT_EQ(2u, rows.size());
  EXPECT_EQ(34014, rows[0].command);
  EXPECT_EQ('T', rows[0].chord.vk);
  EXPECT_EQ(kC, rows[0].chord.modifiers);
  EXPECT_TRUE(rows[0].reserved);
  EXPECT_EQ(33000, rows[1].command);
  EXPECT_EQ(kLeft, rows[1].chord.vk);
  EXPECT_EQ(kA, rows[1].chord.modifiers);
  EXPECT_FALSE(rows[1].reserved);
}

// A text that is no array gives no row; a row without its members is left
// out, the others stay.
TEST(ShortcutTableTest, LeavesOutWhatIsNotARow) {
  EXPECT_TRUE(ParseChromiumAccelerators("").empty());
  EXPECT_TRUE(ParseChromiumAccelerators("{}").empty());
  EXPECT_TRUE(ParseChromiumAccelerators("[1,").empty());
  const std::vector<ChromiumAccelerator> rows = ParseChromiumAccelerators(
      R"([1,{"command":34014,"vk":84},)"
      R"({"command":"x","vk":84,"ctrl":true,"shift":false,"alt":false,)"
      R"("reserved":true},)"
      R"({"command":37000,"vk":70,"ctrl":true,"shift":false,"alt":false,)"
      R"("reserved":false}])");
  ASSERT_EQ(1u, rows.size());
  EXPECT_EQ(37000, rows[0].command);
}

// A command's key for a menu is its first key that runs it when pressed.
TEST(ShortcutTableKeyOfTest, TheDefaultKeyOfAClientCommand) {
  const ShortcutTable table;
  const PhiShellChord key =
      table.KeyOf(kCommandIdNewTab).value_or(PhiShellChord{0, 0});
  EXPECT_EQ('T', key.vk);
  EXPECT_EQ(kC, key.modifiers);
}

TEST(ShortcutTableKeyOfTest, ACustomKeyReplacesItAndADisabledCommandHasNone) {
  ShortcutTable table;
  ShortcutOverride custom;
  custom.kind = ShortcutOverride::Kind::kCustom;
  custom.key = {0x78, kC};
  table.SetOverrides({{kCommandIdNewTab, custom},
                      {kCommandIdToggleReaderView, ShortcutOverride()}});
  const PhiShellChord key =
      table.KeyOf(kCommandIdNewTab).value_or(PhiShellChord{0, 0});
  EXPECT_EQ(0x78, key.vk);
  EXPECT_FALSE(table.KeyOf(kCommandIdToggleReaderView).has_value());
}

// A Chromium binding on a key a row of the client has by default is replaced
// for good (Mac's framework drops it, accelerators_cocoa.mm:50-53), also when
// the row moves; a binding on any other key is not, and neither is a key the
// user gave the command.
TEST(ShortcutTableTest, TheClientReplacesChromiumBindingsOnItsDefaultKeys) {
  ShortcutTable table(LinuxRows());
  EXPECT_TRUE(table.ClientReplacesChromiumBinding({'S', kC}, kIdcSavePage));
  EXPECT_TRUE(table.ClientReplacesChromiumBinding({'1', kC}, kIdcSelectTab0));
  // Not Chromium's binding there, or not a client key.
  EXPECT_FALSE(table.ClientReplacesChromiumBinding({'S', kC}, kIdcFind));
  EXPECT_FALSE(table.ClientReplacesChromiumBinding({'P', kC}, kIdcPrint));
  EXPECT_FALSE(
      table.ClientReplacesChromiumBinding({'1', kC}, kCommandIdNewTab));
  // A client command's own id is never "Chromium's".
  EXPECT_FALSE(table.ClientReplacesChromiumBinding({'T', kC}, kIdcNewTab));
  table.SetOverrides({{kCommandIdToggleSidebar, Custom('S', kC | kA)},
                      {kIdcPrint, Custom('S', kC)}});
  EXPECT_TRUE(table.ClientReplacesChromiumBinding({'S', kC}, kIdcSavePage));
  EXPECT_FALSE(table.ClientReplacesChromiumBinding({'S', kC}, kIdcPrint));
}

// The read-only section: what Chromium would run and the fixed commands.
TEST(ShortcutTableTest, TheReadOnlyBindingsAreWhatChromiumRunsAndTheFixedKeys) {
  std::vector<ChromiumAccelerator> rows = LinuxRows();
  rows.push_back(Row(kIdcSelectTab0, '1', kA));
  const ShortcutTable table(rows);
  std::map<int, std::vector<PhiShellChord>> by_id;
  int last = 0;
  for (const ReadOnlyBinding& binding : table.ReadOnlyBindings()) {
    EXPECT_GT(binding.id, last);
    last = binding.id;
    EXPECT_FALSE(binding.keys.empty()) << binding.id;
    by_id[binding.id] = binding.keys;
  }
  // The sidebar's key, the Spaces' keys: Chromium runs none of them.
  EXPECT_EQ(0u, by_id.count(kIdcSavePage));
  ASSERT_EQ(1u, by_id.count(kIdcSelectTab0));
  for (const PhiShellChord& key : by_id[kIdcSelectTab0]) {
    EXPECT_NE(kC, key.modifiers) << key.vk;
  }
  // F12 is the client's and fixed; Quit and the rows are not listed.
  ASSERT_EQ(1u, by_id.count(kCommandIdToggleDevTools));
  EXPECT_EQ(0u, by_id.count(kCommandIdQuit));
  EXPECT_EQ(0u, by_id.count(kIdcFind));
  EXPECT_EQ(0u, by_id.count(kIdcPrint));
  EXPECT_EQ(0u, by_id.count(kIdcNewTab));
  EXPECT_EQ(0u, by_id.count(50150));
}

TEST(ShortcutTableTest, AKeyTheClientRunsOrAMovedKeyIsNoReadOnlyKey) {
  ShortcutTable table(
      {Row(kIdcFindNext, 'S', kC), Row(60001, 'K', kC), Row(60001, 'K', kA)});
  table.SetOverrides({{kCommandIdToggleSidebar, Custom('S', kC | kA)},
                      {kCommandIdNewWindow, Custom('K', kC)}});
  std::map<int, std::vector<PhiShellChord>> by_id;
  for (const ReadOnlyBinding& binding : table.ReadOnlyBindings()) {
    by_id[binding.id] = binding.keys;
  }
  // Toggle Sidebar left Ctrl+S: Chromium runs Find Next there now.
  ASSERT_EQ(1u, by_id.count(kIdcFindNext));
  EXPECT_EQ(1u, by_id[kIdcFindNext].size());
  // Ctrl+K runs New Window: only Alt+K stays.
  ASSERT_EQ(1u, by_id.count(60001));
  EXPECT_EQ(1u, by_id[60001].size());
  EXPECT_EQ(kA, by_id[60001][0].modifiers);
}

TEST(ShortcutTableKeyOfTest, AChromiumKeyThatARowOfTheClientTookRunsNothing) {
  // Chromium binds Ctrl+S to Save Page As (35004); the client's Toggle
  // Sidebar has Ctrl+S, so pressing it does not save the page.
  const ShortcutTable table({{35004, {'S', kC}, false}});
  EXPECT_FALSE(table.KeyOf(35004).has_value());
  EXPECT_TRUE(table.KeyOf(kCommandIdToggleSidebar).has_value());
}

TEST(ShortcutTableKeyOfTest, AChromiumCommandKeepsItsKeyUntilTheUserMovesIt) {
  ShortcutTable table({{37000, {'F', kC}, false}});
  const PhiShellChord key = table.KeyOf(37000).value_or(PhiShellChord{0, 0});
  EXPECT_EQ('F', key.vk);
  ShortcutOverride custom;
  custom.kind = ShortcutOverride::Kind::kCustom;
  custom.key = {'G', kC | kA};
  table.SetOverrides({{37000, custom}});
  const PhiShellChord moved = table.KeyOf(37000).value_or(PhiShellChord{0, 0});
  EXPECT_EQ('G', moved.vk);
  table.SetOverrides({{37000, ShortcutOverride()}});
  EXPECT_FALSE(table.KeyOf(37000).has_value());
}

TEST(ShortcutTableKeyOfTest, AMovedCommandHasItsNewKeyNotTheOldOne) {
  // New Tab moved off Ctrl+T: the old key is dead where Chromium binds it,
  // and no command of the client has it.
  ShortcutTable table({{kCommandIdNewTab, {'T', kC}, false}});
  ShortcutOverride custom;
  custom.kind = ShortcutOverride::Kind::kCustom;
  custom.key = {0x78, kC};
  table.SetOverrides({{kCommandIdNewTab, custom}});
  const PhiShellChord key =
      table.KeyOf(kCommandIdNewTab).value_or(PhiShellChord{0, 0});
  EXPECT_EQ(0x78, key.vk);
}

}  // namespace
}  // namespace phi_client
