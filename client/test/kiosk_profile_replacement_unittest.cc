// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#include "client/kiosk_profile_replacement.h"

#include <vector>

#include "client/profile_list.h"
#include "gtest/gtest.h"

namespace phi_client {
namespace {

using Replacement = KioskProfileReplacement;
using Action = Replacement::Action;
using Preparation = Replacement::Preparation;
using SourceClose = Replacement::SourceClose;

// Mac: KioskBrowserWindowController.swift:406-435,514-518.
// Choice: freeze both values at selection, even for a cold target.
TEST(KioskProfileReplacementSnapshotTest,
     CapturesThePageAndPreferredSpaceAtSelection) {
  Replacement replacement;
  std::vector<ProfileInfo> profiles = {{"Work", "Work", false}};
  Replacement::Request page{"Work", "https://example.test/", "space-a"};
  auto attempt = replacement.Begin({"Default", false, profiles}, page);
  ASSERT_TRUE(attempt);
  profiles.clear();
  page = {"Other", "https://changed.test/", "space-b"};
  EXPECT_EQ(attempt->profile_id, "Work");
  EXPECT_EQ(attempt->url, "https://example.test/");
  EXPECT_EQ(attempt->preferred_space_id, "space-a");
}

class KioskProfileReplacementTest : public testing::Test {
 protected:
  const std::vector<ProfileInfo> profiles_ = {{"Default", "Personal", true},
                                              {"Work", "Work", true}};
  const Replacement::Context context_{"Default", false, profiles_};
  const Replacement::Request work_{"Work", "https://example.test/", "space"};
  Replacement replacement_;
};

// Mac: KioskBrowserWindowController.swift:406-409.
TEST_F(KioskProfileReplacementTest, UsesBlankForAMissingAddress) {
  auto attempt = replacement_.Begin(context_, {"Work", "", ""});
  ASSERT_TRUE(attempt);
  EXPECT_EQ(attempt->url, "about:blank");
  EXPECT_TRUE(attempt->preferred_space_id.empty());
}

// Mac: KioskBrowserWindowController.swift:377-385,406 and
// ProfileManager.swift:112-123. Only user-assignable ids are offered.
TEST_F(KioskProfileReplacementTest,
       RequiresAnotherAssignableProfileOutsideFullscreen) {
  EXPECT_FALSE(replacement_.Begin(context_, {"Default", "", ""}));
  EXPECT_FALSE(replacement_.Begin(context_, {"Missing", "", ""}));
  EXPECT_FALSE(replacement_.Begin(context_, {"", "", ""}));
  EXPECT_FALSE(replacement_.Begin({"Default", false, {}}, work_));
  EXPECT_FALSE(replacement_.Begin({"Default", true, profiles_}, work_));
  EXPECT_TRUE(replacement_.Begin(context_, work_));
}

// Mac: KioskBrowserWindowController.swift:378-383,411.
// Choice: each source owns its pending switch, even to the same target.
TEST_F(KioskProfileReplacementTest, AllowsOnlyOneAttemptPerSource) {
  Replacement other;
  const auto first = replacement_.Begin(context_, work_);
  ASSERT_TRUE(first);
  EXPECT_FALSE(replacement_.Begin(context_, work_));
  const auto second = other.Begin(context_, work_);
  ASSERT_TRUE(second);
  EXPECT_NE(first, second);
  EXPECT_FALSE(other.Begin(context_, work_));
}

// Mac: KioskBrowserWindowController.swift:425-429,452-455.
// A failed load or creation with no confirmed window has the same effect.
TEST_F(KioskProfileReplacementTest, FailureWithoutAnOwnedWindowAllowsRetry) {
  const auto first = replacement_.Begin(context_, work_);
  ASSERT_TRUE(first);
  EXPECT_EQ(replacement_.OnPrepared(first, Preparation::kFailed, context_),
            Action::kNone);
  const auto retry = replacement_.Begin(context_, work_);
  ASSERT_TRUE(retry);
  EXPECT_NE(first, retry);
  EXPECT_EQ(replacement_.OnPrepared(first, Preparation::kFailed, context_),
            Action::kNone);
  EXPECT_FALSE(replacement_.Begin(context_, work_));
}

// Linux-differs: request a normal close on confirmation, with no timer.
// Choice: late results cannot act on an identical retry or unlock it.
TEST_F(KioskProfileReplacementTest, OnlyTheConfirmedRetryCanRequestCloseOnce) {
  const auto first = replacement_.Begin(context_, work_);
  ASSERT_TRUE(first);
  EXPECT_EQ(replacement_.OnPrepared(first, Preparation::kFailed, context_),
            Action::kNone);
  const auto retry = replacement_.Begin(context_, work_);
  ASSERT_TRUE(retry);
  EXPECT_EQ(replacement_.OnPrepared(first, Preparation::kReady, context_),
            Action::kNone);
  EXPECT_FALSE(replacement_.Begin(context_, work_));
  EXPECT_EQ(replacement_.OnPrepared(retry, Preparation::kReady, context_),
            Action::kRequestSourceClose);
  EXPECT_EQ(replacement_.OnPrepared(retry, Preparation::kReady, context_),
            Action::kNone);
  EXPECT_EQ(replacement_.OnPrepared(retry, Preparation::kFailed, context_),
            Action::kNone);
  EXPECT_FALSE(replacement_.Begin(context_, work_));
}

// Mac: KioskBrowserWindowController.swift:415-423,579-591.
// Choice: recheck the assignable list just before the handoff.
TEST_F(KioskProfileReplacementTest,
       RechecksSourceAndTargetBeforeRequestingClose) {
  for (auto current : {Replacement::Context{"Default", true, profiles_},
                       Replacement::Context{"Default", false, {}}}) {
    Replacement source;
    const auto attempt = source.Begin(context_, work_);
    ASSERT_TRUE(attempt);
    EXPECT_EQ(source.OnPrepared(attempt, Preparation::kReady, current),
              Action::kWithdrawReplacement);
    EXPECT_EQ(source.OnPrepared(attempt, Preparation::kReady, context_),
              Action::kNone);
    EXPECT_TRUE(source.Begin(context_, work_));
  }
}

// Mac: KioskBrowserWindowController.swift:458-475,489-496.
// Only a window proven to belong to this attempt may be withdrawn.
TEST_F(KioskProfileReplacementTest, WithdrawsOnlyItsOwnUnusableReplacement) {
  Replacement other;
  const auto mine = replacement_.Begin(context_, work_);
  const auto theirs = other.Begin(context_, work_);
  ASSERT_TRUE(mine);
  ASSERT_TRUE(theirs);
  EXPECT_EQ(
      replacement_.OnPrepared(theirs, Preparation::kOwnedButFailed, context_),
      Action::kNone);
  EXPECT_EQ(
      replacement_.OnPrepared(mine, Preparation::kOwnedButFailed, context_),
      Action::kWithdrawReplacement);
  const auto retry = replacement_.Begin(context_, work_);
  ASSERT_TRUE(retry);
  EXPECT_EQ(
      replacement_.OnPrepared(mine, Preparation::kOwnedButFailed, context_),
      Action::kNone);
  EXPECT_EQ(other.OnPrepared(theirs, Preparation::kReady, context_),
            Action::kRequestSourceClose);
  EXPECT_EQ(replacement_.OnPrepared(retry, Preparation::kReady, context_),
            Action::kRequestSourceClose);
}

// Mac: KioskBrowserWindowController.swift:622-630,740-742,749-770.
// Linux-differs: wait for explicit cancellation, which can be synchronous.
TEST_F(KioskProfileReplacementTest,
       SynchronousCancellationWithdrawsOnceAndAllowsRetry) {
  const auto attempt = replacement_.Begin(context_, work_);
  ASSERT_TRUE(attempt);
  auto cancel = [&] {
    return replacement_.OnSourceClose(attempt, SourceClose::kCancelled);
  };
  EXPECT_EQ(cancel(), Action::kNone);
  auto perform = [&](Action action) {
    ASSERT_EQ(action, Action::kRequestSourceClose);
    EXPECT_FALSE(replacement_.Begin(context_, work_));
    EXPECT_EQ(cancel(), Action::kWithdrawReplacement);
  };
  perform(replacement_.OnPrepared(attempt, Preparation::kReady, context_));
  EXPECT_EQ(cancel(), Action::kNone);
  const auto retry = replacement_.Begin(context_, work_);
  ASSERT_TRUE(retry);
  EXPECT_EQ(replacement_.OnPrepared(retry, Preparation::kReady, context_),
            Action::kRequestSourceClose);
  EXPECT_EQ(cancel(), Action::kNone);
  EXPECT_FALSE(replacement_.Begin(context_, work_));
  EXPECT_EQ(replacement_.OnSourceClose(retry, SourceClose::kCancelled),
            Action::kWithdrawReplacement);
}

// Mac: KioskBrowserWindowController.swift:635-664,735-739.
// Choice: a closed source cannot be reused for another switch.
TEST_F(KioskProfileReplacementTest,
       OnlyTheMatchingSourceCloseCompletesTheHandoffOnce) {
  const auto first = replacement_.Begin(context_, work_);
  ASSERT_TRUE(first);
  ASSERT_EQ(replacement_.OnPrepared(first, Preparation::kReady, context_),
            Action::kRequestSourceClose);
  ASSERT_EQ(replacement_.OnSourceClose(first, SourceClose::kCancelled),
            Action::kWithdrawReplacement);
  const auto retry = replacement_.Begin(context_, work_);
  ASSERT_TRUE(retry);
  ASSERT_EQ(replacement_.OnPrepared(retry, Preparation::kReady, context_),
            Action::kRequestSourceClose);
  EXPECT_EQ(replacement_.OnSourceClose(first, SourceClose::kClosed),
            Action::kNone);
  EXPECT_FALSE(replacement_.Begin(context_, work_));
  EXPECT_EQ(replacement_.OnSourceClose(retry, SourceClose::kClosed),
            Action::kComplete);
  EXPECT_EQ(replacement_.OnSourceClose(retry, SourceClose::kClosed),
            Action::kNone);
  EXPECT_EQ(replacement_.OnSourceClose(retry, SourceClose::kCancelled),
            Action::kNone);
  EXPECT_EQ(replacement_.OnPrepared(retry, Preparation::kReady, context_),
            Action::kNone);
  EXPECT_FALSE(replacement_.Begin(context_, work_));
}

// Mac: KioskBrowserWindowController.swift:579-591,635-640.
// Choice: losing the source before confirmation also retires this object.
TEST_F(KioskProfileReplacementTest, LosingTheSourceIsNotASuccessfulHandoff) {
  const Replacement::Context gone{"", false, profiles_};
  EXPECT_FALSE(replacement_.Begin(gone, work_));
  const auto attempt = replacement_.Begin(context_, work_);
  ASSERT_TRUE(attempt);
  EXPECT_EQ(replacement_.OnPrepared(attempt, Preparation::kReady, gone),
            Action::kWithdrawReplacement);
  EXPECT_EQ(replacement_.OnSourceClose(attempt, SourceClose::kClosed),
            Action::kNone);
  EXPECT_FALSE(replacement_.Begin(context_, work_));
}

// Choice: concurrent sources with identical requests can receive opposite
// close decisions. Neither can complete or withdraw the other's handoff.
TEST_F(KioskProfileReplacementTest, CloseDecisionsStayWithTheirSource) {
  Replacement other;
  const auto mine = replacement_.Begin(context_, work_);
  const auto theirs = other.Begin(context_, work_);
  ASSERT_TRUE(mine);
  ASSERT_TRUE(theirs);
  ASSERT_EQ(other.OnPrepared(theirs, Preparation::kReady, context_),
            Action::kRequestSourceClose);
  ASSERT_EQ(replacement_.OnPrepared(mine, Preparation::kReady, context_),
            Action::kRequestSourceClose);
  EXPECT_EQ(other.OnSourceClose(mine, SourceClose::kCancelled), Action::kNone);
  EXPECT_EQ(replacement_.OnSourceClose(theirs, SourceClose::kClosed),
            Action::kNone);
  EXPECT_EQ(other.OnSourceClose(theirs, SourceClose::kClosed),
            Action::kComplete);
  EXPECT_EQ(replacement_.OnSourceClose(mine, SourceClose::kCancelled),
            Action::kWithdrawReplacement);
  EXPECT_TRUE(replacement_.Begin(context_, work_));
  EXPECT_FALSE(other.Begin(context_, work_));
}

}  // namespace
}  // namespace phi_client
