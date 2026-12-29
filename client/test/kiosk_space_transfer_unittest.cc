// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#include "client/kiosk_space_transfer.h"

#include <cstdint>
#include <string>
#include <vector>

#include "client/space_model.h"
#include "gtest/gtest.h"

namespace phi_client {
namespace {

SpaceInfo Space(const char* id, const char* profile = "Default") {
  SpaceInfo space;
  space.id = id;
  space.profile_id = profile;
  return space;
}

SpaceModel::AgentSpace Agent(const char* id, int64_t host) {
  SpaceModel::AgentSpace agent;
  agent.info = Space(id);
  agent.host = host;
  return agent;
}

// Mac: KioskBrowserToolbar.swift:764-774 and SpaceManager.swift:9326-9353.
TEST(KioskSpaceTransferTest,
     KeepsIncognitoInPlaceAndListsAgentsFromEveryWindow) {
  SpaceModel model;
  model.SetSpaces({Space("work"), Space("home")});
  const std::string incognito = model.AddIncognitoSpace();
  model.PlaceIncognitoSpaces({"work", incognito, "home"});
  model.SetAgentSpaces({Agent("agentspace-2", 8), Agent("agentspace-1", 5)});

  std::vector<std::string> ids;
  for (const auto& space : KioskSpaceTargets(model, false, true)) {
    ids.push_back(space.id);
  }
  EXPECT_EQ(ids, (std::vector<std::string>{"work", incognito, "home",
                                           "agentspace-2", "agentspace-1"}));
}

// Mac: KioskBrowserToolbar.swift:764-774.
TEST(KioskSpaceTransferTest, RequiresRegularSourceAndEnabledSpaces) {
  SpaceModel model;
  model.SetSpaces({Space("home")});
  ASSERT_EQ(KioskSpaceTargets(model, false, true).size(), 1u);
  EXPECT_TRUE(KioskSpaceTargets(model, true, true).empty());
  EXPECT_TRUE(KioskSpaceTargets(model, false, false).empty());
  EXPECT_TRUE(KioskSpaceTargets(SpaceModel(), false, true).empty());
}

// Mac: KioskBrowserToolbar.swift:809-812, KioskBrowserStateTests.swift:93-113.
TEST(KioskSpaceTransferTest, FallsBackToFirstTargetOrNone) {
  const std::vector<SpaceInfo> targets = {Space("first"), Space("last")};
  EXPECT_EQ(KioskPrimarySpaceId(targets, "gone", "", "missing"), "first");
  EXPECT_TRUE(KioskPrimarySpaceId({}, "first", "last", "first").empty());
}

// Mac: KioskBrowserToolbar.swift:792-812, KioskBrowserStateTests.swift:93-158.
TEST(KioskSpaceTransferTest, PrefersRuleThenActiveThenCurrentDefault) {
  const std::vector<SpaceInfo> targets = {
      Space("first"), Space("home"), Space("current"), Space("work", "Work")};
  EXPECT_EQ(KioskPrimarySpaceId(targets, "work", "current", "home"), "work");
  EXPECT_EQ(KioskPrimarySpaceId(targets, "gone", "current", "home"), "current");
  EXPECT_EQ(KioskPrimarySpaceId(targets, "gone", "stale", "home"), "home");
}

// Mac: SpaceManager.swift:6364-6388,6449-6459.
TEST(KioskSpaceTransferTest, MovesLivePageIntoActiveSpaceEvenWithoutUrl) {
  const std::vector<SpaceInfo> targets = {Space("home")};
  const KioskPage page{.profile_id = "Default", .has_contents = true};
  EXPECT_EQ(PlanKioskSpaceTransfer(targets, "home", "home", page),
            KioskSpaceTransfer::kMoveLivePage);
}

// Mac: KioskBrowserToolbar.swift:1040-1043, SpaceManager.swift:6355-6358.
TEST(KioskSpaceTransferTest, DoesNotRedirectASelectionThatDisappeared) {
  SpaceModel model;
  model.SetSpaces({Space("home")});
  const auto selected = model.AddIncognitoSpace();
  ASSERT_TRUE(model.RemoveIncognitoSpace(selected));
  const KioskPage page{"Default", true, true};
  const auto targets = KioskSpaceTargets(model, false, true);
  EXPECT_EQ(KioskPrimarySpaceId(targets, selected, "home", "home"), "home");
  EXPECT_EQ(PlanKioskSpaceTransfer(targets, "home", "home", page),
            KioskSpaceTransfer::kMoveLivePage);
  EXPECT_FALSE(PlanKioskSpaceTransfer(targets, selected, "home", page));
  EXPECT_FALSE(PlanKioskSpaceTransfer({}, "home", "home", page));
}

// Mac: SpaceManager.swift:6376-6388. A URL cannot replace missing contents.
TEST(KioskSpaceTransferTest, LiveMoveRequiresContents) {
  const KioskPage page{.profile_id = "Default", .has_url = true};
  EXPECT_FALSE(PlanKioskSpaceTransfer({Space("home")}, "home", "home", page));
  EXPECT_EQ(PlanKioskSpaceTransfer({Space("home")}, "home", "home",
                                   {"Default", true, true}),
            KioskSpaceTransfer::kMoveLivePage);
}

// Mac: SpaceManager.swift:6275-6281,6371-6388,6459-6490.
// The active id can be missing even when the button has a default target.
TEST(KioskSpaceTransferTest, ChangingSpaceOrHavingNoActiveSpaceRequiresAUrl) {
  const std::vector<SpaceInfo> targets = {Space("home"), Space("other"),
                                          Space("work", "Work")};
  const KioskPage page{.profile_id = "Default", .has_url = true};
  const KioskPage no_url{.profile_id = "Default", .has_contents = true};
  for (const auto* active : {"home", ""}) {
    for (const auto* target : {"other", "work"}) {
      EXPECT_EQ(PlanKioskSpaceTransfer(targets, target, active, page),
                KioskSpaceTransfer::kReopenUrl);
      EXPECT_FALSE(PlanKioskSpaceTransfer(targets, target, active, no_url));
    }
  }
}

// Mac: SpaceManager.swift:6364-6388,6508-6515.
TEST(KioskSpaceTransferTest, ActiveSpaceInAnotherProfileNeedsACopyWithAUrl) {
  const std::vector<SpaceInfo> targets = {Space("work", "Work")};
  const KioskPage page{.profile_id = "Default", .has_url = true};
  EXPECT_EQ(PlanKioskSpaceTransfer(targets, "work", "work", page),
            KioskSpaceTransfer::kCopyToProfile);
  const KioskPage no_url{.profile_id = "Default", .has_contents = true};
  EXPECT_FALSE(PlanKioskSpaceTransfer(targets, "work", "work", no_url));
  EXPECT_EQ(
      PlanKioskSpaceTransfer(targets, "work", "work", {"Work", true, false}),
      KioskSpaceTransfer::kMoveLivePage);
}

// Mac: KioskBrowserToolbar.swift:792-812,978-985,1015-1043;
// SpaceManager.swift:176-181,6364-6388,6396-6404.
TEST(KioskSpaceTransferTest,
     BothButtonAndMenuCanTargetAgentAndIncognitoSpaces) {
  SpaceModel model;
  model.SetSpaces({Space("home")});
  model.SetAgentSpaces({Agent("agentspace-1", 5)});
  const std::string agent = "agentspace-1";
  const std::string incognito = model.AddIncognitoSpace();
  const auto targets = KioskSpaceTargets(model, false, true);
  const KioskPage page{"Default", true, true};

  EXPECT_EQ(KioskPrimarySpaceId(targets, agent, "home", "home"), agent);
  EXPECT_EQ(KioskPrimarySpaceId(targets, "", incognito, "home"), incognito);
  EXPECT_EQ(PlanKioskSpaceTransfer(targets, agent, agent, page),
            KioskSpaceTransfer::kMoveLivePage);
  EXPECT_EQ(PlanKioskSpaceTransfer(targets, incognito, incognito, page),
            KioskSpaceTransfer::kCopyToProfile);
  EXPECT_EQ(PlanKioskSpaceTransfer(targets, agent, "home", page),
            KioskSpaceTransfer::kReopenUrl);
  EXPECT_EQ(PlanKioskSpaceTransfer(targets, incognito, "home", page),
            KioskSpaceTransfer::kReopenUrl);
}

}  // namespace
}  // namespace phi_client
