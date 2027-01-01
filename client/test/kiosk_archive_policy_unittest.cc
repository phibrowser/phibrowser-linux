// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#include "client/kiosk_archive_policy.h"

#include <cstdint>
#include <limits>
#include <vector>

#include "client/space_model.h"
#include "client/store/tab_archive_store.h"
#include "gtest/gtest.h"

namespace phi_client {
namespace {

// Mac: PhiPreferences.swift:322-332 and TabArchiveRecord.swift:145-150,163-166.
TEST(KioskArchivePolicyTest, AlreadyIdleWindowGetsAFullHourAfterEnabling) {
  constexpr int64_t kEnabledAtMs = 1'796'600'000'000;
  constexpr int64_t kHourMs = 3'600'000;
  constexpr int64_t kLastUsedMs = kEnabledAtMs - 2 * kHourMs;
  const TabArchivePreference off;
  const auto preference = ChangeKioskArchiveInterval(off, 60, kEnabledAtMs);

  EXPECT_FALSE(preference.IsDue(kLastUsedMs, kEnabledAtMs));
  EXPECT_FALSE(preference.IsDue(kLastUsedMs, kEnabledAtMs + kHourMs - 1));
  EXPECT_TRUE(preference.IsDue(kLastUsedMs, kEnabledAtMs + kHourMs));
}

constexpr int64_t kStart = 1'796'600'000'000;
constexpr int64_t kHour = 3'600'000;

// Mac: PhiPreferences.swift:322-332 and TabArchiveTests.swift:365-373.
TEST(KioskArchivePolicyTest, ChangingIntervalsKeepsTheOriginalStart) {
  const auto six = ChangeKioskArchiveInterval({}, 360, kStart);
  const auto one = ChangeKioskArchiveInterval(six, 60, kStart + 60'000);
  const auto twelve = ChangeKioskArchiveInterval(one, 720, kStart + 90'000);
  EXPECT_EQ(one.enabled_at_ms, kStart);
  EXPECT_EQ(twelve.enabled_at_ms, kStart);
  EXPECT_TRUE(one.IsDue(kStart, kStart + kHour));

  // Mac: TabArchiveRecord.swift:145-150,163-166. A later use wins.
  constexpr int64_t kUse = kStart + 100'000;
  EXPECT_FALSE(six.IsDue(kUse, kUse + 6 * kHour - 1));
  EXPECT_TRUE(six.IsDue(kUse, kUse + 6 * kHour));
  EXPECT_FALSE(twelve.IsDue(kUse, kUse + 12 * kHour - 1));
  EXPECT_TRUE(twelve.IsDue(kUse, kUse + 12 * kHour));
}

// Mac: PhiPreferences.swift:315-332 and TabArchiveRecord.swift:163-166.
TEST(KioskArchivePolicyTest, ChangingIntervalsCannotRepairAMissingStart) {
  const auto changed = ChangeKioskArchiveInterval({60, 0}, 360, kStart);
  EXPECT_EQ(changed.idle_minutes, 360);
  EXPECT_FALSE(changed.IsDue(kStart, kStart + 6 * kHour));
}

// Mac: PhiPreferences.swift:315-332 and TabArchiveRecord.swift:138-147.
// Only the release intervals are offered.
TEST(KioskArchivePolicyTest, OffAndInvalidIntervalsClearTheStart) {
  const auto on = ChangeKioskArchiveInterval({}, 60, kStart);
  for (int minutes : {0, -15, 1, 61, 1440}) {
    SCOPED_TRACE(minutes);
    const auto off = ChangeKioskArchiveInterval(on, minutes, kStart + 100);
    EXPECT_EQ(off.idle_minutes, 0);
    EXPECT_EQ(off.enabled_at_ms, 0);
    const auto again = ChangeKioskArchiveInterval(off, 60, kStart + 210'000);
    EXPECT_FALSE(again.IsDue(kStart, kStart + 3'809'999));
    EXPECT_TRUE(again.IsDue(kStart, kStart + 3'810'000));
    const auto from_disk =
        ChangeKioskArchiveInterval({minutes, kStart}, 60, kStart + 500);
    EXPECT_EQ(from_disk.enabled_at_ms, kStart + 500);
  }
}

SpaceInfo Space(const char* id, const char* profile) {
  SpaceInfo space;
  space.id = id;
  space.profile_id = profile;
  return space;
}

KioskArchiveProtection ProtectionFor(int32_t tab_id, int64_t elapsed_ms = -1) {
  return {.tab_id = tab_id, .state = {.elapsed_ms = elapsed_ms}};
}

class KioskArchivePolicyWindowTest : public testing::Test {
 protected:
  KioskArchiveDecision Observe(int64_t now_ms = kStart + kHour) const {
    return EvaluateKioskArchive(window_, preference_, spaces_, now_ms);
  }

  TabArchivePreference preference_{60, kStart};
  std::vector<SpaceInfo> spaces_{Space("b", "work"), Space("x", "other"),
                                 Space("a", "work")};
  KioskArchiveWindow window_{
      .live_in_current_store = true,
      .profile_id = "work",
      .preferred_space_id = "a",
      .initial_space_id = "b",
      .tabs = {{7, "https://example.test/", "Page", false, true}},
      .protection = ProtectionFor(7),
      .last_used_ms = kStart};
};

// Mac: TabArchiveCoordinator.swift:186-190,365-380,397-400,481-495.
TEST_F(KioskArchivePolicyWindowTest, FirstObservationStartsAFreshHour) {
  window_.last_used_ms.reset();
  window_.protection = ProtectionFor(7, 24 * kHour);
  const auto first = Observe(kStart + 30'000);
  EXPECT_EQ(first.last_used_ms, kStart + 30'000);
  EXPECT_FALSE(first.source);
  window_.last_used_ms = first.last_used_ms;
  window_.protection = ProtectionFor(7);
  EXPECT_FALSE(Observe(kStart + 30'000 + kHour - 1).source);
  EXPECT_TRUE(Observe(kStart + 30'000 + kHour).source);
}

// Mac: TabArchiveCoordinator.swift:371-379,481-495. Linux marks unknown
// elapsed time with a negative value (phi_framework_api.h:2284-2293).
TEST_F(KioskArchivePolicyWindowTest, OnlyNewerSamplesAdvanceWindowActivity) {
  constexpr int64_t kMax = std::numeric_limits<int64_t>::max();
  constexpr int64_t kMin = std::numeric_limits<int64_t>::min();
  for (int64_t elapsed :
       {kHour + 1, kHour, int64_t{-1}, kMin, kMax, kMax - 1}) {
    SCOPED_TRACE(elapsed);
    window_.protection = ProtectionFor(7, elapsed);
    const auto result = Observe();
    EXPECT_EQ(result.last_used_ms, kStart);
    EXPECT_TRUE(result.source);
  }

  window_.protection = ProtectionFor(7, kHour - 1);
  const auto recent = Observe();
  EXPECT_EQ(recent.last_used_ms, kStart + 1);
  EXPECT_FALSE(recent.source);

  window_.protection = ProtectionFor(7, 0);
  const auto current = Observe();
  EXPECT_EQ(current.last_used_ms, kStart + kHour);
  EXPECT_FALSE(current.source);
}

// Mac: TabArchiveCoordinator.swift:379 and TabArchiveRecord.swift:163-166.
TEST_F(KioskArchivePolicyWindowTest, ClockRollbackClipsUseButNotEnableTime) {
  window_.last_used_ms = kStart + 100;
  const auto rolled_back = Observe(kStart - 100);
  EXPECT_EQ(rolled_back.last_used_ms, kStart - 100);
  EXPECT_FALSE(rolled_back.source);
  window_.last_used_ms = rolled_back.last_used_ms;
  EXPECT_FALSE(Observe(kStart + kHour - 1).source);
  EXPECT_TRUE(Observe().source);
}

// Mac: TabArchiveCoordinator.swift:81-87,186-194,373-375,397-400.
// The only tab is active even after the window has lost focus.
TEST_F(KioskArchivePolicyWindowTest, OnlyAKeyWindowInTheActiveAppIsInUse) {
  auto& facts = window_.protection.emplace(ProtectionFor(7));
  facts.key_window = true;
  EXPECT_TRUE(Observe().source);
  facts.app_active = true;
  const auto in_use = Observe();
  EXPECT_FALSE(in_use.source);
  EXPECT_EQ(in_use.last_used_ms, kStart + kHour);
  facts.key_window = false;
  EXPECT_TRUE(Observe().source);
}

// Mac: TabArchiveCoordinator.swift:186-194,373-375,397-400.
TEST_F(KioskArchivePolicyWindowTest, EachProtectionRestartsIdleTime) {
  auto& facts = window_.protection.emplace(ProtectionFor(7));
  const auto check = [this](const char* name, bool& flag) {
    SCOPED_TRACE(name);
    flag = true;
    const auto protected_now = Observe();
    EXPECT_FALSE(protected_now.source);
    EXPECT_EQ(protected_now.last_used_ms, kStart + kHour);
    flag = false;
    window_.last_used_ms = protected_now.last_used_ms;
    EXPECT_FALSE(Observe(kStart + 2 * kHour - 1).source);
    EXPECT_TRUE(Observe(kStart + 2 * kHour).source);
    window_.last_used_ms = kStart;
  };
  check("audible", facts.state.audible);
  check("capturing", facts.state.capturing);
  check("sharing", facts.state.sharing);
  check("fullscreen", facts.state.fullscreen);
  check("paired chat", facts.paired_chat_generating);
  check("agent", facts.agent_active);
}

// Linux-differs: no proof of protection or ownership means no candidate.
// Mac: TabArchiveCoordinator.swift:166-170,186-194,368-376.
TEST_F(KioskArchivePolicyWindowTest, NeedsProtectionFactsForThisTab) {
  window_.protection = ProtectionFor(8);
  EXPECT_FALSE(Observe().source);
  window_.protection.reset();
  EXPECT_FALSE(Observe().source);
  EXPECT_EQ(Observe().last_used_ms, kStart);
}

// Mac: TabArchiveCoordinator.swift:309-329,365-369. Only a live window
// in the current store retains activity while archiving is on.
TEST_F(KioskArchivePolicyWindowTest, DropsActivityOutsideTheLiveSet) {
  window_.live_in_current_store = false;
  EXPECT_FALSE(Observe().last_used_ms);
  EXPECT_FALSE(Observe().source);
  window_.live_in_current_store = true;
  for (int minutes : {0, 61}) {
    preference_ = {minutes, kStart};
    const auto result = Observe(kStart + 2 * kHour);
    EXPECT_FALSE(result.last_used_ms);
    EXPECT_FALSE(result.source);
  }
}

// Mac: TabArchiveCoordinator.swift:166-170,212-216,365-369 and
// TabArchiveRecord.swift:56-72. Ineligible windows are not sampled.
TEST_F(KioskArchivePolicyWindowTest, SkipsIneligiblePagesWithoutLosingUse) {
  const auto check = [this](const char* reason) {
    SCOPED_TRACE(reason);
    const auto result = Observe();
    EXPECT_FALSE(result.source);
    EXPECT_EQ(result.last_used_ms, kStart);
  };
  window_.incognito = true;
  check("incognito");
  window_.incognito = false;
  window_.replacing_profile = true;
  check("replacing profile");
  window_.replacing_profile = false;
  window_.closing = true;
  check("closing");
  window_.closing = false;
  const auto page = window_.tabs.front();
  for (const char* url :
       {"", "about:blank", "data:,page", "blob:test", "javascript:void(0)",
        "chrome://newtab/", "http://"}) {
    window_.tabs.front().url = url;
    check(url);
  }
  window_.tabs.front() = page;
  window_.tabs.push_back(page);
  check("multiple pages");
  window_.tabs.clear();
  check("no page");
  window_.tabs.push_back(page);
  window_.tabs.front().id = 0;
  window_.protection = ProtectionFor(0);
  check("unknown page id");

  window_.tabs.front() = page;
  window_.protection = ProtectionFor(7, 0);
  window_.replacing_profile = true;
  check("recent sample during replacement");
}

// Mac: TabArchiveCoordinator.swift:81-87,124-129,365-380,481-495.
TEST_F(KioskArchivePolicyWindowTest, SameUrlWindowsKeepSeparateFocusLossTimes) {
  auto other = window_;
  other.tabs.front().id = 9;
  other.protection = ProtectionFor(9);
  other.last_used_ms = kStart + 500'000;
  EXPECT_TRUE(Observe().source);
  EXPECT_FALSE(EvaluateKioskArchive(other, preference_, spaces_,
                                    kStart + kHour + 499'999)
                   .source);
  EXPECT_TRUE(EvaluateKioskArchive(other, preference_, spaces_,
                                   kStart + kHour + 500'000)
                  .source);
}

// Mac: TabArchiveCoordinator.swift:145-149,173-179,217-223.
TEST_F(KioskArchivePolicyWindowTest, PrefersTheSameProfileThenInitialSpace) {
  spaces_.back().name = "Original";
  EXPECT_EQ(Observe().source, spaces_.back());
  window_.preferred_space_id = "x";
  window_.initial_space_id = "a";
  EXPECT_EQ(Observe().source, spaces_.back());
  window_.preferred_space_id = "deleted";
  EXPECT_EQ(Observe().source, spaces_.back());
}

// Mac: TabArchiveCoordinator.swift:174-179. Preserve store order.
TEST_F(KioskArchivePolicyWindowTest, FallsBackToFirstRegularSpaceInProfile) {
  window_.preferred_space_id = "deleted";
  window_.initial_space_id = "x";
  spaces_.insert(spaces_.begin(), {Space("space.incognito.1", "work"),
                                   Space("agentspace-1", "work")});
  EXPECT_EQ(Observe().source, Space("b", "work"));
  spaces_ = {Space("a", "work"), Space("b", "work")};
  EXPECT_EQ(Observe().source, spaces_.front());
}

// Mac: TabArchiveCoordinator.swift:145-149,217-219,365-380.
TEST_F(KioskArchivePolicyWindowTest, WaitsForSourceWithoutResettingActivity) {
  spaces_.clear();
  const auto unloaded = Observe();
  EXPECT_FALSE(unloaded.source);
  EXPECT_EQ(unloaded.last_used_ms, kStart);
  spaces_ = {Space("a", "other"), Space("b", "other")};
  EXPECT_FALSE(Observe().source);
  spaces_ = {Space("", "work"), Space("agentspace-2", "work")};
  EXPECT_FALSE(Observe().source);
  spaces_.push_back(Space("b", "work"));
  EXPECT_EQ(Observe().source, spaces_.back());
  window_.profile_id = "";
  spaces_ = {Space("b", "")};
  EXPECT_FALSE(Observe().source);
}

// Mac: TabArchiveCoordinator.swift:371-379. Linux reserves zero wall
// time for a missing timestamp (tab_archive_store.h:39-45,56-57).
TEST_F(KioskArchivePolicyWindowTest, MissingWallTimeCannotExpireAWindow) {
  window_.last_used_ms = 0;
  const auto first = Observe();
  EXPECT_FALSE(first.source);
  EXPECT_EQ(first.last_used_ms, kStart + kHour);
  window_.last_used_ms = kStart;
  preference_.enabled_at_ms = 0;
  const auto missing_start = Observe();
  EXPECT_FALSE(missing_start.source);
  EXPECT_EQ(missing_start.last_used_ms, kStart);
}

// Mac: TabArchiveCoordinator.swift:81-87,220-223,481-495. Enabling
// limits the due date without changing the window's last use.
TEST_F(KioskArchivePolicyWindowTest, KeepsFocusLossBeforeEnabling) {
  window_.last_used_ms = kStart - 2 * kHour;
  EXPECT_FALSE(Observe(kStart + kHour - 1).source);
  const auto due = Observe();
  EXPECT_TRUE(due.source);
  EXPECT_EQ(due.last_used_ms, kStart - 2 * kHour);
}

}  // namespace
}  // namespace phi_client
