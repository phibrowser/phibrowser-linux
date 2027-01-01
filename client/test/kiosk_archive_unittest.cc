// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// An idle Kiosk from the scan to its record, over the fake framework of
// auto_archive_fakes.h (no sleeps) and a real archive store in a temporary
// directory. Expected behaviour is Mac's TabArchiveCoordinator.swift (TAC)
// and PhiPreferences.swift at 5dfdfad3. Times are seconds from kWallStart.

#include <unistd.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "chrome/browser/phinomenon/phi_framework/phi_linux_shell_api.h"
#include "client/auto_archive.h"
#include "client/auto_archiver.h"
#include "client/kiosk_archive_policy.h"
#include "client/space_model.h"
#include "client/store/tab_archive_store.h"
#include "client/test/auto_archive_fakes.h"
#include "gtest/gtest.h"

namespace phi_client {
namespace {

namespace fs = std::filesystem;

constexpr int64_t kKiosk = 40;
constexpr int64_t kOther = 41;
constexpr int32_t kTab = 400;
constexpr int32_t kOtherTab = 410;
constexpr int64_t kMain = 11;
constexpr int64_t kMainShell = 501;
const char kUrl[] = "https://page.test/";

int64_t Ms(double seconds) {
  return kWallStart + static_cast<int64_t>(seconds * 1000);
}

SpaceInfo Space(const std::string& id,
                const std::string& profile,
                const std::string& name) {
  SpaceInfo space;
  space.id = id;
  space.profile_id = profile;
  space.name = name;
  return space;
}

// Hands each due unit on, after `before`.
class Relay : public AutoArchiveSink {
 public:
  void OnDue(const AutoArchiveDueUnit& unit) override {
    units.push_back(unit);
    if (before) {
      before();
    }
    if (archiver) {
      archiver->OnDue(unit);
    }
  }
  void OnScanEnd() override {
    if (archiver) {
      archiver->OnScanEnd();
    }
  }
  std::vector<AutoArchiveDueUnit> units;
  std::function<void()> before;
  AutoArchiver* archiver = nullptr;
};

class KioskArchiveTest : public testing::Test {
 protected:
  void SetUp() override {
    root_ = fs::temp_directory_path() /
            ("phi_kiosk_archive_" + std::to_string(::getpid()) + "_" +
             testing::UnitTest::GetInstance()->current_test_info()->name());
    fs::remove_all(root_);
    fs::create_directories(root_ / "a");
    fs::create_directories(root_ / "b");
    ASSERT_EQ(store_.Open((root_ / "a").string()),
              TabArchiveStore::OpenResult::kOk);
    port_.store = &store_;
    port_.spaces = {Space("other", "q", "Other"), Space("home", "p", "Home"),
                    Space("work", "p", "Work")};
    port_.kiosk_preference = {60, Ms(0)};
    Add(kKiosk, kTab);
    scanner_ = std::make_unique<AutoArchive>(port_, sink_);
  }
  void TearDown() override {
    store_.SetOnRecordsChanged(nullptr);
    scanner_.reset();
    archiver_.reset();
    store_.Close();
    fs::remove_all(root_);
  }

  void Add(int64_t window, int32_t tab) {
    AutoArchiveKiosk kiosk;
    kiosk.window = window;
    kiosk.profile_id = "p";
    kiosk.preferred_space_id = "work";
    kiosk.initial_space_id = "home";
    AutoArchiveTab page;
    page.id = tab;
    page.url = kUrl;
    page.title = "Page";
    page.active = true;  // A Kiosk's only tab always is.
    kiosk.tabs = {page};
    port_.kiosks[window] = kiosk;
    port_.states[tab] = {};  // A row with no known time.
  }
  // An ordinary window of the same profile, for the notice.
  void AddMain() {
    AutoArchiveWindow window;
    window.window = kMain;
    window.profile_id = "p";
    window.space_id = "home";
    window.stored_space = true;
    window.presented = true;
    window.in_front = true;
    port_.windows[kMain] = window;
    port_.shells[kMain] = kMainShell;
  }
  AutoArchiveKiosk& K(int64_t window = kKiosk) { return port_.kiosks[window]; }
  // The framework last saw the page used `ms` ago.
  void Elapsed(int64_t ms, int32_t tab = kTab) {
    port_.states[tab].active_at = port_.mono - ms;
  }
  void Unknown(int32_t tab = kTab) { port_.states[tab].active_at.reset(); }
  void Focus(double at, int64_t window = kKiosk) {
    port_.wall = Ms(at);
    scanner_->OnKioskFocus(window);
  }
  // The windows a scan at `at` finds due.
  std::vector<int64_t> Scan(double at) {
    port_.wall = Ms(at);
    sink_.units.clear();
    scanner_->ScanForTest();
    std::vector<int64_t> out;
    out.reserve(sink_.units.size());
    for (const AutoArchiveDueUnit& unit : sink_.units) {
      out.push_back(unit.window);
    }
    return out;
  }
  void Set(int minutes, double at) {
    port_.kiosk_preference =
        ChangeKioskArchiveInterval(port_.kiosk_preference, minutes, Ms(at));
    port_.wall = Ms(at);
    scanner_->OnPreferenceChanged();
  }

  // --- The archiver ---
  void StartArchiver() {
    archiver_ = std::make_unique<AutoArchiver>(port_);
    archiver_->SetScanner(scanner_.get());
    sink_.archiver = archiver_.get();
  }
  // The Kiosk was left at 100 and is found due at 3700.
  void Due() {
    StartArchiver();
    Focus(100);
    Scan(3700);
  }
  // The window goes: its last tab first, then its Browser.
  void Goes(int64_t window = kKiosk) {
    K(window).tabs.clear();
    archiver_->OnWindowChanged(window);
    port_.kiosks.erase(window);
    scanner_->OnWindowClosed(window);
    archiver_->OnWindowClosed(window);
  }
  std::vector<TabArchiveRecord> Records(bool pending = true) {
    return store_.List("", pending);
  }
  // Runs `change` once, right after the draft was written.
  void AfterDraft(std::function<void()> change) {
    store_.SetOnRecordsChanged([this, change = std::move(change)] {
      if (!changed_) {
        changed_ = true;
        change();
      }
    });
  }

  using Windows = std::vector<int64_t>;
  fs::path root_;
  TabArchiveStore store_;
  AutoArchiveFakePort port_;
  Relay sink_;
  std::unique_ptr<AutoArchiver> archiver_;
  std::unique_ptr<AutoArchive> scanner_;
  bool changed_ = false;
};

// --- When it is due (TAC:365-380, TabArchiveRecord.swift:163-166) ---

TEST_F(KioskArchiveTest, TheFirstObservationStartsTheTime) {
  Elapsed(24 * kHour);
  EXPECT_EQ(Scan(30), Windows{});
  Unknown();
  EXPECT_EQ(Scan(3629.999), Windows{});
  EXPECT_EQ(Scan(3630), Windows{kKiosk});
  EXPECT_EQ(Scan(3630.001), Windows{kKiosk});
}

// The scans are Auto Archive's own: 30 s after the change and every 300 s.
TEST_F(KioskArchiveTest, TheSwitchAloneRunsTheExistingScans) {
  scanner_->OnPreferenceChanged();
  EXPECT_TRUE(scanner_->armed());
  port_.RunFor(3899 * kSecond);
  EXPECT_TRUE(sink_.units.empty());
  port_.RunFor(1 * kSecond);
  ASSERT_EQ(sink_.units.size(), 1u);
  EXPECT_EQ(sink_.units[0].last_active_at_ms, Ms(30));
}

TEST_F(KioskArchiveTest, WithEverythingOffNothingIsArmed) {
  port_.kiosk_preference = {};
  scanner_->OnPreferenceChanged();
  EXPECT_FALSE(scanner_->armed());
  Set(60, 5);
  EXPECT_TRUE(scanner_->armed());
  Set(0, 6);
  port_.RunFor(30 * kSecond);
  EXPECT_FALSE(scanner_->armed());
}

TEST_F(KioskArchiveTest, AWindowLeftBeforeEnablingGetsAFullInterval) {
  port_.kiosk_preference = {};
  Focus(-600);
  Set(60, 0);
  EXPECT_EQ(Scan(30), Windows{});
  EXPECT_EQ(Scan(3599.999), Windows{});
  EXPECT_EQ(Scan(3600), Windows{kKiosk});
  EXPECT_EQ(sink_.units[0].last_active_at_ms, Ms(-600));
}

TEST_F(KioskArchiveTest, TheWindowWithTheKeyboardIsInUse) {
  Focus(30);
  K().key = true;
  EXPECT_EQ(Scan(3655), Windows{});
  K().key = false;
  Focus(4000);
  EXPECT_EQ(Scan(7599.999), Windows{});
  EXPECT_EQ(Scan(7600), Windows{kKiosk});
}

TEST_F(KioskArchiveTest, AShortVisitBetweenTwoScansCounts) {
  Focus(55);
  Scan(300);
  Focus(3500);
  Focus(3510);
  EXPECT_EQ(Scan(3655), Windows{});
  EXPECT_EQ(Scan(7109.999), Windows{});
  EXPECT_EQ(Scan(7110), Windows{kKiosk});
}

TEST_F(KioskArchiveTest, AnInteractionTheFrameworkSawCounts) {
  for (const auto& [elapsed, due] :
       {std::pair{kHour + 1, true}, {kHour, true}, {kHour - 1, false}}) {
    SCOPED_TRACE(elapsed);
    Focus(100);
    Elapsed(elapsed);
    EXPECT_EQ(Scan(3700), due ? Windows{kKiosk} : Windows{});
  }
  Elapsed(kHour);
  EXPECT_EQ(Scan(3700.001), Windows{kKiosk});
}

// TAC:371-373: "Missing Chromium timing does not postpone a Kiosk".
TEST_F(KioskArchiveTest, AnUnknownTimeDoesNotPostponeIt) {
  Focus(100);
  Unknown();
  EXPECT_EQ(Scan(3700), Windows{kKiosk});
  Elapsed(std::numeric_limits<int64_t>::max());
  EXPECT_EQ(Scan(3700), Windows{kKiosk});
  Elapsed(24 * kHour);
  EXPECT_EQ(Scan(3700), Windows{kKiosk});
}

TEST_F(KioskArchiveTest, AUseRightNowRestartsTheTime) {
  Focus(100);
  Elapsed(0);
  EXPECT_EQ(Scan(3700), Windows{});
  Unknown();
  EXPECT_EQ(Scan(7299.999), Windows{});
  EXPECT_EQ(Scan(7300), Windows{kKiosk});
}

// With no row there is no evidence about sound, capture or fullscreen.
TEST_F(KioskArchiveTest, APageWithNoStateIsLeftForTheNextScan) {
  Focus(100);
  port_.states.erase(kTab);
  EXPECT_EQ(Scan(3700), Windows{});
  port_.states[kTab] = {};
  EXPECT_EQ(Scan(4000), Windows{kKiosk});
  EXPECT_EQ(sink_.units[0].last_active_at_ms, Ms(100));
}

TEST_F(KioskArchiveTest, EachProtectionRestartsTheTime) {
  const std::vector<std::pair<std::string, std::function<void(bool)>>> cases = {
      {"sound", [this](bool on) { port_.states[kTab].audible = on; }},
      {"capture", [this](bool on) { port_.states[kTab].capturing = on; }},
      {"share", [this](bool on) { port_.states[kTab].sharing = on; }},
      {"fullscreen", [this](bool on) { port_.states[kTab].fullscreen = on; }},
      {"agent",
       [this](bool on) {
         if (on) {
           port_.driven.insert(kTab);
         } else {
           port_.driven.erase(kTab);
         }
       }},
  };
  for (const auto& [name, set] : cases) {
    SCOPED_TRACE(name);
    Focus(100);
    set(true);
    EXPECT_EQ(Scan(3700), Windows{});
    set(false);
    EXPECT_EQ(Scan(7299.999), Windows{});
    EXPECT_EQ(Scan(7300), Windows{kKiosk});
  }
}

TEST_F(KioskArchiveTest, ANavigationAloneIsNoUse) {
  Focus(100);
  Scan(300);
  K().tabs[0].url = "https://next.test/";
  EXPECT_EQ(Scan(3700), Windows{kKiosk});
  EXPECT_EQ(sink_.units[0].members[0].url, "https://next.test/");
}

TEST_F(KioskArchiveTest, AnInteractionWithANavigationCounts) {
  Focus(100);
  K().tabs[0].url = "https://next.test/";
  Elapsed(500);
  EXPECT_EQ(Scan(3700), Windows{});
  Unknown();
  EXPECT_EQ(Scan(7299.499), Windows{});
  EXPECT_EQ(Scan(7299.5), Windows{kKiosk});
}

TEST_F(KioskArchiveTest, TwoWindowsAtOneAddressKeepTheirOwnTime) {
  Add(kOther, kOtherTab);
  AddMain();
  ASSERT_TRUE(store_.SetPreference("p", kTwelveHours, Ms(0)));
  AutoArchiveTab same = K().tabs[0];
  same.id = 5;
  port_.windows[kMain].tabs = {same};
  port_.states[5].active_at = port_.mono;
  Focus(100);
  Focus(600, kOther);
  EXPECT_EQ(Scan(3700), Windows{kKiosk});
  port_.kiosks.erase(kKiosk);
  EXPECT_EQ(Scan(4199.999), Windows{});
  EXPECT_EQ(Scan(4200), Windows{kOther});
}

TEST_F(KioskArchiveTest, ChangingTheIntervalKeepsTheStart) {
  Set(0, -1);
  Set(360, 0);
  Focus(100);
  EXPECT_EQ(Scan(3700), Windows{});
  Set(60, 3701);
  EXPECT_EQ(Scan(3701), Windows{kKiosk});
  Set(360, 3702);
  EXPECT_EQ(Scan(21699.999), Windows{});
  EXPECT_EQ(Scan(21700), Windows{kKiosk});
  Set(720, 21701);
  EXPECT_EQ(Scan(43299.999), Windows{});
  EXPECT_EQ(Scan(43300), Windows{kKiosk});
}

// Only the scans the product runs (Mac TAC:74-87, :109-122: one 30 s after
// the change finds it off and forgets the use).
TEST_F(KioskArchiveTest, OffAndOnAgainStartsTheTimeAgain) {
  const auto to = [this](double at) { port_.RunFor(Ms(at) - port_.wall); };
  port_.wall = Ms(0);
  scanner_->OnPreferenceChanged();
  to(100);
  Focus(100);
  to(200);
  Set(0, 200);
  to(1000);
  EXPECT_TRUE(port_.tasks.empty());  // That one scan, and no more.
  Set(60, 1000);
  to(1030);
  sink_.units.clear();
  // The use before the Off is gone: the time runs from that scan.
  EXPECT_EQ(Scan(4600), Windows{});
  EXPECT_EQ(Scan(4629.999), Windows{});
  EXPECT_EQ(Scan(4630), Windows{kKiosk});
}

TEST_F(KioskArchiveTest, AShortOffKeepsTheUseInTheScansThatRun) {
  const auto to = [this](double at) { port_.RunFor(Ms(at) - port_.wall); };
  port_.wall = Ms(0);
  scanner_->OnPreferenceChanged();
  to(100);
  Focus(100);
  to(200);
  Set(0, 200);
  to(210);
  Set(60, 210);
  to(3800);
  EXPECT_TRUE(sink_.units.empty());
  EXPECT_EQ(Scan(3809.999), Windows{});
  EXPECT_EQ(Scan(3810), Windows{kKiosk});
  EXPECT_EQ(sink_.units[0].last_active_at_ms, Ms(100));
}

TEST_F(KioskArchiveTest, OffAndOnWithNoScanBetweenCountsFromTheSecondStart) {
  Focus(100);
  Scan(150);
  Set(0, 200);
  Set(60, 210);
  EXPECT_EQ(Scan(3809.999), Windows{});
  EXPECT_EQ(Scan(3810), Windows{kKiosk});
  EXPECT_EQ(sink_.units[0].last_active_at_ms, Ms(100));
}

TEST_F(KioskArchiveTest, AnUnusableSettingArchivesNothing) {
  Focus(100);
  port_.kiosk_preference = {61, Ms(0)};
  EXPECT_EQ(Scan(50000), Windows{});
  port_.kiosk_preference = {60, 0};
  Focus(100);
  EXPECT_EQ(Scan(50000), Windows{});
}

TEST_F(KioskArchiveTest, AClockSetBackKeepsNoUseInTheFuture) {
  Focus(500);
  EXPECT_EQ(Scan(400), Windows{});
  EXPECT_EQ(Scan(3999.999), Windows{});
  EXPECT_EQ(Scan(4000), Windows{kKiosk});
}

// The uses are wall time, so a clock set forward makes a window due early,
// as on Mac; one in use is not.
TEST_F(KioskArchiveTest, AClockSetForwardCountsUnlessTheWindowIsInUse) {
  Focus(100);
  K().key = true;
  EXPECT_EQ(Scan(90000), Windows{});
  K().key = false;
  EXPECT_EQ(Scan(90001), Windows{});
  EXPECT_EQ(Scan(180000), Windows{kKiosk});
}

// The framework's clock stops in a sleep, the wall clock does not.
TEST_F(KioskArchiveTest, ASleepCountsAsIdleTime) {
  Focus(100);
  Elapsed(4000 * kSecond);
  EXPECT_EQ(Scan(4100), Windows{kKiosk});
  Focus(100);
  Elapsed(400 * kSecond);
  EXPECT_EQ(Scan(4100), Windows{});
  Focus(100);
  Unknown();
  EXPECT_EQ(Scan(4100), Windows{kKiosk});
}

TEST_F(KioskArchiveTest, AScanAfterASleepWaitsForTheSettleTime) {
  Focus(0);
  scanner_->OnPreferenceChanged();
  port_.RunFor(60 * kSecond);
  port_.Sleep(2 * kHour);
  port_.RunFor(240 * kSecond);
  EXPECT_TRUE(sink_.units.empty());
  port_.RunFor(30 * kSecond);
  EXPECT_EQ(sink_.units.size(), 1u);
}

TEST_F(KioskArchiveTest, WhatMayNotBeArchivedKeepsItsTime) {
  const AutoArchiveKiosk good = K();
  const std::vector<std::pair<std::string, std::function<void()>>> cases = {
      {"no page", [this] { K().tabs.clear(); }},
      {"two pages", [this] { K().tabs.push_back(K().tabs[0]); }},
      {"busy", [this] { K().busy = true; }},
      {"incognito", [this] { K().incognito = true; }},
      {"blank", [this] { K().tabs[0].url = "about:blank"; }},
      {"new tab", [this] { K().tabs[0].url = "chrome://newtab/"; }},
  };
  for (const auto& [name, change] : cases) {
    SCOPED_TRACE(name);
    Focus(100);
    change();
    EXPECT_EQ(Scan(3700), Windows{});
    K() = good;
    EXPECT_EQ(Scan(3701), Windows{kKiosk});
    EXPECT_EQ(sink_.units[0].last_active_at_ms, Ms(100));
  }
}

// --- Whose record it is (TAC:173-179) ---

TEST_F(KioskArchiveTest, TheRecordGoesToASpaceOfItsOwnProfile) {
  struct Case {
    const char* name;
    std::string preferred, initial, expected;
    std::vector<SpaceInfo> spaces;
  };
  const SpaceInfo a = Space("a", "p", "A");
  const SpaceInfo b = Space("b", "p", "B");
  const SpaceInfo x = Space("x", "q", "X");
  const std::vector<Case> cases = {
      {"the preferred one", "a", "b", "a", {b, x, a}},
      {"preferred in another profile", "x", "a", "a", {b, x, a}},
      {"the first in the store's order", "x", "gone", "b", {b, x, a}},
      {"another order", "", "", "a", {a, b}},
      {"only another profile's", "a", "b", "", {x}},
      {"not loaded", "a", "b", "", {}},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    K().preferred_space_id = c.preferred;
    K().initial_space_id = c.initial;
    port_.spaces = c.spaces;
    Focus(100);
    EXPECT_EQ(Scan(3700).size(), c.expected.empty() ? 0u : 1u);
    if (!c.expected.empty() && !sink_.units.empty()) {
      EXPECT_EQ(sink_.units[0].space_id, c.expected);
      EXPECT_EQ(sink_.units[0].profile_id, "p");
      EXPECT_TRUE(sink_.units[0].kiosk);
    }
  }
  port_.spaces = {a};
  EXPECT_EQ(Scan(4000), Windows{kKiosk});
  EXPECT_EQ(sink_.units[0].last_active_at_ms, Ms(100));
}

// --- The record and the close (TAC:199-262) ---

TEST_F(KioskArchiveTest, ADueKioskIsDraftedClosedAndRecorded) {
  AddMain();
  Due();
  ASSERT_EQ(port_.kiosk_closes.size(), 1u);
  EXPECT_EQ(port_.kiosk_closes[0], (std::pair{kKiosk, kTab}));
  EXPECT_TRUE(port_.closes.empty());
  EXPECT_TRUE(Records(false).empty());
  ASSERT_EQ(Records().size(), 1u);
  EXPECT_EQ(archiver_->ClosingRecordIds().size(), 1u);
  Goes();
  EXPECT_TRUE(Records(false).empty());
  archiver_->OnKioskAnswer(kKiosk, true);
  ASSERT_EQ(Records(false).size(), 1u);
  const TabArchiveRecord record = Records(false)[0];
  EXPECT_TRUE(record.from_kiosk);
  EXPECT_EQ(record.source_profile_id, "p");
  EXPECT_EQ(record.source_space_id, "work");
  EXPECT_EQ(record.source_space_name, "Work");
  EXPECT_EQ(record.last_active_at_ms, Ms(100));
  EXPECT_EQ(record.archived_at_ms, Ms(3700));
  EXPECT_EQ(record.reason, "autoArchived");
  ASSERT_EQ(record.members.size(), 1u);
  EXPECT_EQ(record.members[0].url, kUrl);
  EXPECT_EQ(record.members[0].title, "Page");
  EXPECT_TRUE(archiver_->ClosingRecordIds().empty());
  ASSERT_EQ(port_.notices.size(), 1u);
  EXPECT_EQ(port_.notices[0].shell, kMainShell);
  // A second answer changes nothing and is not counted.
  archiver_->OnKioskAnswer(kKiosk, true);
  archiver_->OnKioskAnswer(kKiosk, false);
  EXPECT_EQ(Records(false).size(), 1u);
  EXPECT_EQ(port_.notices.size(), 1u);
}

TEST_F(KioskArchiveTest, ARefusedCloseKeepsThePageAndWithdrawsTheDraft) {
  AddMain();
  Due();
  archiver_->OnKioskAnswer(kKiosk, false);
  EXPECT_TRUE(Records().empty());
  EXPECT_TRUE(port_.notices.empty());
  EXPECT_FALSE(archiver_->InFlight(kTab));
  // The user answered in the window, so it was used again.
  Focus(3710);
  EXPECT_EQ(Scan(7309.999), Windows{});
  Scan(7310);
  EXPECT_EQ(port_.kiosk_closes.size(), 2u);
  archiver_->OnKioskAnswer(kKiosk, true);
  EXPECT_EQ(Records(false).size(), 1u);
}

TEST_F(KioskArchiveTest, WhileThePageAsksNothingIsDecided) {
  Due();
  port_.dialogs[{kKiosk, kTab}] = phi_framework::kTabDialogBeforeUnload;
  const size_t tasks = port_.tasks.size();
  port_.RunFor(2 * kMinute);
  EXPECT_EQ(Records().size(), 1u);
  EXPECT_TRUE(Records(false).empty());
  EXPECT_EQ(port_.tasks.size(), tasks);  // No deadline of its own.
  Scan(4000);
  EXPECT_EQ(port_.kiosk_closes.size(), 1u);
  EXPECT_EQ(Records().size(), 1u);
  archiver_->OnKioskAnswer(kKiosk, false);
  EXPECT_TRUE(Records().empty());
}

TEST_F(KioskArchiveTest, AnAnswerInsideTheRequestIsTaken) {
  for (const bool closed : {true, false}) {
    SCOPED_TRACE(closed);
    Add(kKiosk, kTab);
    port_.on_kiosk_close = [this, closed](int64_t window) {
      if (closed) {
        Goes(window);
      }
      archiver_->OnKioskAnswer(window, closed);
      scanner_->ScanForTest();  // No scan inside a scan.
    };
    Due();
    EXPECT_EQ(Records().size(), closed ? 1u : 0u);
    EXPECT_EQ(Records(false).size(), closed ? 1u : 0u);
    for (const TabArchiveRecord& record : Records()) {
      store_.Delete({record.id}, "");
    }
  }
}

TEST_F(KioskArchiveTest, ACloseThatIsNotStartedLeavesNothing) {
  port_.kiosk_close_ok = false;
  Due();
  EXPECT_EQ(port_.kiosk_closes.size(), 1u);
  EXPECT_TRUE(Records().empty());
  EXPECT_FALSE(archiver_->InFlight(kTab));
}

TEST_F(KioskArchiveTest, NoDraftNoClose) {
  StartArchiver();
  sink_.before = [this] { store_.Close(); };
  Focus(100);
  Scan(3700);
  EXPECT_EQ(sink_.units.size(), 1u);
  EXPECT_TRUE(port_.kiosk_closes.empty());
  EXPECT_TRUE(port_.kiosks.count(kKiosk));
}

TEST_F(KioskArchiveTest, WhatChangesAfterTheDraftWithdrawsIt) {
  const AutoArchiveKiosk good = K();
  const std::vector<std::pair<std::string, std::function<void()>>> cases = {
      {"left again", [this] { scanner_->OnKioskFocus(kKiosk); }},
      {"in use", [this] { K().key = true; }},
      {"clicked", [this] { Elapsed(0); }},
      {"sound", [this] { port_.states[kTab].audible = true; }},
      {"no state", [this] { port_.states.erase(kTab); }},
      {"setting off", [this] { port_.kiosk_preference = {}; }},
      {"longer", [this] { port_.kiosk_preference.idle_minutes = 360; }},
      {"another address", [this] { K().tabs[0].url = "https://next.test/"; }},
      {"another page", [this] { K().tabs[0].id = 9; }},
      {"switching profile or moving", [this] { K().busy = true; }},
      {"gone", [this] { port_.kiosks.erase(kKiosk); }},
      {"its Space deleted", [this] { port_.spaces.pop_back(); }},
      {"its Space another profile's",
       [this] { port_.spaces.back().profile_id = "q"; }},
      {"quitting", [this] { port_.quitting = true; }},
  };
  const std::vector<SpaceInfo> spaces = port_.spaces;
  StartArchiver();
  for (const auto& [name, change] : cases) {
    SCOPED_TRACE(name);
    K() = good;
    port_.states[kTab] = {};
    port_.kiosk_preference = {60, Ms(0)};
    port_.spaces = spaces;
    port_.quitting = false;
    changed_ = false;
    Focus(100);
    port_.wall = Ms(3700);
    const int ids = port_.record_ids;
    AfterDraft(change);
    Scan(3700);
    EXPECT_TRUE(changed_);
    EXPECT_EQ(port_.record_ids, ids + 1);
    EXPECT_TRUE(port_.kiosk_closes.empty());
    EXPECT_TRUE(Records().empty());
  }
}

// Due again by the time of the re-check, but used since the draft was made:
// the draft's own last use is no longer the window's.
TEST_F(KioskArchiveTest, AUseAfterTheDraftWithdrawsItEvenWhenDueAgain) {
  StartArchiver();
  Focus(100);
  AfterDraft([this] {
    Focus(8001);
    port_.wall = Ms(11601);
  });
  Scan(8000);
  EXPECT_TRUE(changed_);
  EXPECT_TRUE(port_.kiosk_closes.empty());
  EXPECT_TRUE(Records().empty());
}

TEST_F(KioskArchiveTest, AStoreReplacedAfterTheDraftIsLeftAlone) {
  StartArchiver();
  Focus(100);
  AfterDraft([this] {
    TabArchiveRecord same = Records()[0];
    ASSERT_EQ(store_.Open((root_ / "b").string()),
              TabArchiveStore::OpenResult::kOk);
    same.archived_at_ms = Ms(1);
    ASSERT_TRUE(store_.AddPending(same));
    archiver_->OnStoreChanged();
    scanner_->OnStoreChanged();
  });
  Scan(3700);
  EXPECT_TRUE(changed_);
  EXPECT_TRUE(port_.kiosk_closes.empty());
  ASSERT_EQ(Records().size(), 1u);
  EXPECT_EQ(Records()[0].archived_at_ms, Ms(1));
}

// The same while the page's state is read for the re-check.
TEST_F(KioskArchiveTest, AStoreReplacedInTheReCheckIsLeftAlone) {
  StartArchiver();
  Focus(100);
  AfterDraft([this] {
    port_.on_state_read = [this](int64_t) {
      port_.on_state_read = nullptr;
      TabArchiveRecord same = Records()[0];
      ASSERT_EQ(store_.Open((root_ / "b").string()),
                TabArchiveStore::OpenResult::kOk);
      same.archived_at_ms = Ms(1);
      ASSERT_TRUE(store_.AddPending(same));
      archiver_->OnStoreChanged();
      scanner_->OnStoreChanged();
    };
  });
  Scan(3700);
  EXPECT_TRUE(changed_);
  EXPECT_TRUE(port_.kiosk_closes.empty());
  ASSERT_EQ(Records().size(), 1u);
  EXPECT_EQ(Records()[0].archived_at_ms, Ms(1));
}

TEST_F(KioskArchiveTest, TheSamePageInsideItsDraftIsNotTakenTwice) {
  StartArchiver();
  Focus(100);
  AfterDraft([this] {
    const AutoArchiveDueUnit unit = sink_.units[0];
    archiver_->OnDue(unit);
  });
  Scan(3700);
  EXPECT_TRUE(changed_);
  EXPECT_EQ(Records().size(), 1u);
  EXPECT_EQ(port_.kiosk_closes.size(), 1u);
}

TEST_F(KioskArchiveTest, ADraftThatCannotBeWithdrawnStaysHidden) {
  Due();
  ASSERT_EQ(Records().size(), 1u);
  const std::string id = Records()[0].id;
  store_.Close();  // Nothing can be removed.
  archiver_->OnKioskAnswer(kKiosk, /*closed=*/false);
  ASSERT_EQ(store_.Open((root_ / "a").string()),
            TabArchiveStore::OpenResult::kOk);
  ASSERT_EQ(Records().size(), 1u);
  EXPECT_EQ(archiver_->ClosingRecordIds(), std::set<std::string>{id});
  EXPECT_FALSE(archiver_->InFlight(kTab));
  Focus(3800);
  Scan(3900);  // The next scan removes it.
  EXPECT_TRUE(Records().empty());
  EXPECT_TRUE(archiver_->ClosingRecordIds().empty());
}

// Also by the last scan after everything was turned off.
TEST_F(KioskArchiveTest, TheLastScanRemovesADraftThatWasLeft) {
  Due();
  ASSERT_EQ(Records().size(), 1u);
  Set(0, 3701);
  store_.Close();
  archiver_->OnKioskAnswer(kKiosk, /*closed=*/false);
  ASSERT_EQ(store_.Open((root_ / "a").string()),
            TabArchiveStore::OpenResult::kOk);
  ASSERT_EQ(Records().size(), 1u);
  port_.RunFor(30 * kSecond);
  EXPECT_FALSE(scanner_->armed());
  EXPECT_TRUE(Records().empty());
  EXPECT_TRUE(archiver_->ClosingRecordIds().empty());
}

// Mac inserts closingArchiveIds before the save (TAC:216).
TEST_F(KioskArchiveTest, ADraftIsHiddenFromTheMomentItIsStored) {
  StartArchiver();
  Focus(100);
  std::set<std::string> hidden;
  std::string id;
  AfterDraft([this, &hidden, &id] {
    hidden = archiver_->ClosingRecordIds();
    id = Records()[0].id;
  });
  Scan(3700);
  ASSERT_TRUE(changed_);
  EXPECT_EQ(hidden, std::set<std::string>{id});
  Goes();
  archiver_->OnKioskAnswer(kKiosk, /*closed=*/true);
  EXPECT_TRUE(archiver_->ClosingRecordIds().empty());
}

TEST_F(KioskArchiveTest, AWindowClosedOrMovedBeforeTheDraftIsNotRecorded) {
  StartArchiver();
  Focus(100);
  sink_.before = [this] { Goes(); };
  Scan(3700);
  EXPECT_EQ(port_.record_ids, 0);
  Add(kKiosk, kTab);
  Focus(100);
  sink_.before = [this] { K().busy = true; };
  Scan(3700);
  EXPECT_EQ(port_.record_ids, 0);
  EXPECT_TRUE(port_.kiosk_closes.empty());
}

TEST_F(KioskArchiveTest, TurningTheSettingOffDoesNotUndoAStartedClose) {
  Due();
  Set(0, 3701);
  port_.RunFor(30 * kSecond);  // The last scan, which forgets the uses.
  EXPECT_FALSE(scanner_->armed());
  Goes();
  archiver_->OnKioskAnswer(kKiosk, true);
  EXPECT_EQ(Records(false).size(), 1u);
}

// A page that is in another window was not archived: one record of it would
// be a second copy. Also when the browser is already quitting.
TEST_F(KioskArchiveTest, APageThatMovedAwayWithdrawsTheDraft) {
  for (const bool quitting : {false, true}) {
    for (const bool told : {false, true}) {
      SCOPED_TRACE(quitting ? "quitting" : "running");
      SCOPED_TRACE(told ? "the target reports it" : "the window goes first");
      Add(kKiosk, kTab);
      AddMain();
      port_.quitting = false;
      Due();
      ASSERT_EQ(Records().size(), 1u);
      port_.windows[kMain].tabs = K().tabs;
      port_.quitting = quitting;
      if (told) {
        archiver_->OnWindowChanged(kMain);
        EXPECT_TRUE(Records().empty());
      }
      Goes();
      archiver_->OnKioskAnswer(kKiosk, true);
      EXPECT_TRUE(Records().empty());
    }
  }
}

TEST_F(KioskArchiveTest, AnotherWindowsChangeDoesNotSettleIt) {
  AddMain();
  Due();
  archiver_->OnWindowChanged(kMain);
  archiver_->OnWindowClosed(kMain);
  EXPECT_EQ(Records().size(), 1u);
  EXPECT_TRUE(Records(false).empty());
}

// --- The store and the quit ---

TEST_F(KioskArchiveTest, AnotherStoreIsNeitherWrittenNorCleaned) {
  Due();
  const std::string draft = Records()[0].id;
  ASSERT_EQ(store_.Open((root_ / "b").string()),
            TabArchiveStore::OpenResult::kOk);
  TabArchiveRecord same;
  same.id = draft;
  same.archived_at_ms = Ms(1);
  same.source_profile_id = "p";
  same.source_space_id = "home";
  same.source_space_name = "Home";
  same.members = {{kUrl, "Page"}};
  ASSERT_TRUE(store_.AddPending(same));
  archiver_->OnStoreChanged();
  scanner_->OnStoreChanged();
  Goes();
  archiver_->OnKioskAnswer(kKiosk, true);
  ASSERT_EQ(Records().size(), 1u);
  EXPECT_TRUE(Records()[0].pending);
  ASSERT_EQ(store_.Open((root_ / "a").string()),
            TabArchiveStore::OpenResult::kOk);
  ASSERT_EQ(Records().size(), 1u);
  EXPECT_TRUE(Records()[0].pending);
}

TEST_F(KioskArchiveTest, AnotherStoreStartsTheTimeAgain) {
  Focus(100);
  port_.wall = Ms(3000);
  scanner_->OnStoreChanged();
  EXPECT_EQ(Scan(3700), Windows{});
  EXPECT_EQ(Scan(7300), Windows{kKiosk});
}

TEST_F(KioskArchiveTest, AStoreReplacedDuringTheScanEndsIt) {
  Add(kOther, kOtherTab);
  Focus(100);
  Focus(100, kOther);
  sink_.before = [this] { scanner_->OnStoreChanged(); };
  EXPECT_EQ(Scan(3700).size(), 1u);
}

TEST_F(KioskArchiveTest, NothingIsScannedWithoutAStoreOrWhileQuitting) {
  Focus(100);
  port_.quitting = true;
  EXPECT_EQ(Scan(3700), Windows{});
  port_.quitting = false;
  port_.store = nullptr;
  EXPECT_EQ(Scan(3700), Windows{});
  port_.store = &store_;
  EXPECT_EQ(Scan(3700), Windows{kKiosk});
}

// As an ordinary tab's: a quit writes and removes nothing. The next start
// finds the one draft, lists it once, and makes no second record of it.
TEST_F(KioskArchiveTest, AQuitDuringTheCloseLeavesOneRecordForTheNextStart) {
  Due();
  const std::string draft = Records()[0].id;
  port_.quitting = true;
  Goes();
  archiver_->OnKioskAnswer(kKiosk, true);
  ASSERT_EQ(Records().size(), 1u);
  EXPECT_TRUE(Records()[0].pending);
  scanner_->Stop();
  archiver_->Stop();
  scanner_.reset();
  archiver_.reset();
  sink_.archiver = nullptr;
  store_.Close();

  ASSERT_EQ(store_.Open((root_ / "a").string()),
            TabArchiveStore::OpenResult::kOk);
  port_.quitting = false;
  scanner_ = std::make_unique<AutoArchive>(port_, sink_);
  StartArchiver();
  scanner_->OnStoreChanged();
  port_.RunFor(2 * kHour);
  ASSERT_EQ(Records().size(), 1u);
  EXPECT_EQ(Records()[0].id, draft);
  // History hides only what is closing now, so it lists this one.
  EXPECT_TRUE(archiver_->ClosingRecordIds().empty());
}

TEST_F(KioskArchiveTest, AStayThatAlsoEndsTheQuitWithdrawsTheDraft) {
  Due();
  port_.quitting = true;
  archiver_->OnKioskAnswer(kKiosk, false);
  EXPECT_TRUE(Records().empty());
}

TEST_F(KioskArchiveTest, ATaskOfAGoneObjectDoesNothing) {
  Due();
  scanner_->OnPreferenceChanged();
  ASSERT_FALSE(port_.tasks.empty());
  archiver_->SetScanner(nullptr);
  scanner_.reset();
  archiver_->Stop();
  archiver_->OnKioskAnswer(kKiosk, true);
  sink_.archiver = nullptr;
  archiver_.reset();
  port_.RunFor(kHour);
  ASSERT_EQ(Records().size(), 1u);
  EXPECT_TRUE(Records()[0].pending);
}

TEST_F(KioskArchiveTest, TwoKiosksAreCountedInOneNotice) {
  AddMain();
  Add(kOther, kOtherTab);
  StartArchiver();
  Focus(100);
  Focus(100, kOther);
  Scan(3700);
  EXPECT_EQ(Records().size(), 2u);
  Goes();
  archiver_->OnKioskAnswer(kKiosk, true);
  EXPECT_TRUE(port_.notices.empty());
  archiver_->OnKioskAnswer(kOther, false);
  ASSERT_EQ(port_.notices.size(), 1u);
  EXPECT_NE(port_.notices[0].text.find('1'), std::string::npos);
  EXPECT_EQ(Records().size(), 1u);
}

}  // namespace
}  // namespace phi_client
