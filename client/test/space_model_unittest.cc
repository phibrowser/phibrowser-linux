// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#include "client/space_model.h"

#include <string>
#include <vector>

#include "gtest/gtest.h"

namespace phi_client {
namespace {

SpaceInfo S(const char* id) {
  SpaceInfo info;
  info.id = id;
  info.name = id;
  info.profile_id = "Default";
  return info;
}

SpaceModel Three() {
  SpaceModel model;
  model.SetSpaces({S("a"), S("b"), S("c")});
  return model;
}

// Mac: KioskBrowserToolbar.swift:764-774 and SpaceManager.swift:8057-8075.
// Both menus see all agents. A window strip sees only its own.
TEST(SpaceModelTest, AllSpaceTargetsPreserveTheStripAndAllAgentHosts) {
  auto model = Three();
  const auto incognito = model.AddIncognitoSpace();
  model.PlaceIncognitoSpaces({"a", incognito, "b", "c"});
  SpaceModel::AgentSpace left;
  left.info = S("agentspace-1");
  left.host = 8;
  SpaceModel::AgentSpace right;
  right.info = S("agentspace-2");
  right.host = 9;
  model.SetAgentSpaces({right, left});
  auto expected = model.listed();
  ASSERT_EQ(expected.at(1).id, incognito);
  expected.push_back(right.info);
  expected.push_back(left.info);
  EXPECT_EQ(model.AllSpaceTargets(), expected);
  auto local = model.listed();
  local.push_back(left.info);
  EXPECT_EQ(model.ListedIn(8), local);
}

// What a Space may store as its icon (Mac IconPickerSelection.fromStorageValue,
// IconPickerSelection.swift:40-56): a Phi icon value, or "emoji:" and an id
// of the emoji catalog, exactly (:48-53; EmojiCatalog.text(for:) is exact).
TEST(SpaceIconValueTest, APhiIconOrACatalogEmoji) {
  EXPECT_TRUE(IsSpaceIconValue("phi:phi-icon-mail"));
  EXPECT_TRUE(IsSpaceIconValue("emoji:1F680"));             // Base.
  EXPECT_TRUE(IsSpaceIconValue("emoji:1F44D-1F3FB"));       // Skin variant.
  EXPECT_TRUE(IsSpaceIconValue("emoji:1F469-200D-1F4BB"));  // ZWJ sequence.
  EXPECT_TRUE(IsSpaceIconValue("emoji:1F1EF-1F1F5"));       // Flag.
  // The built-in Incognito and agent Space icons.
  EXPECT_TRUE(IsSpaceIconValue("emoji:1F977"));
  EXPECT_TRUE(IsSpaceIconValue("emoji:1F916"));
}

TEST(SpaceIconValueTest, AnythingElseIsRefused) {
  EXPECT_FALSE(IsSpaceIconValue("emoji:1f680"));  // Lower case: not an id.
  EXPECT_FALSE(IsSpaceIconValue("emoji:2764"));   // Not in the catalog.
  EXPECT_FALSE(IsSpaceIconValue("emoji:1F680-"));
  EXPECT_FALSE(IsSpaceIconValue("emoji:"));
  EXPECT_FALSE(IsSpaceIconValue("emoji:\xF0\x9F\x9A\x80"));  // The text.
  EXPECT_FALSE(IsSpaceIconValue("1F680"));
  EXPECT_FALSE(IsSpaceIconValue("Emoji:1F680"));
  EXPECT_FALSE(IsSpaceIconValue("phi:phi-icon-"));
  EXPECT_FALSE(IsSpaceIconValue("javascript:alert(1)"));
  EXPECT_FALSE(IsSpaceIconValue(""));
}

TEST(SpaceModelTest, KeepsTheListInOrderAndFindsById) {
  SpaceModel model = Three();
  ASSERT_EQ(model.spaces().size(), 3u);
  EXPECT_EQ(model.spaces()[1].id, "b");
  ASSERT_NE(model.Find("c"), nullptr);
  EXPECT_EQ(model.Find("c")->profile_id, "Default");
  EXPECT_EQ(model.Find("zzz"), nullptr);
}

TEST(SpaceModelTest, PositionKeysPickTheSpaceByPosition) {
  SpaceModel model = Three();
  EXPECT_EQ(model.IdAtPosition(0), "a");
  EXPECT_EQ(model.IdAtPosition(2), "c");
  EXPECT_EQ(model.IdAtPosition(3), "");
  EXPECT_EQ(model.IdAtPosition(-1), "");
}

TEST(SpaceModelTest, NextAndPreviousWrapAtTheEnds) {
  SpaceModel model = Three();
  EXPECT_EQ(model.NextId("a"), "b");
  EXPECT_EQ(model.NextId("c"), "a");
  EXPECT_EQ(model.PreviousId("b"), "a");
  EXPECT_EQ(model.PreviousId("a"), "c");
  EXPECT_EQ(model.NextId("gone"), "a");
  EXPECT_EQ(model.PreviousId("gone"), "c");
  SpaceModel empty;
  EXPECT_EQ(empty.NextId("a"), "");
  EXPECT_EQ(empty.PreviousId("a"), "");
}

TEST(SpaceModelTest, OneSpaceWrapsOntoItself) {
  SpaceModel model;
  model.SetSpaces({S("only")});
  EXPECT_EQ(model.NextId("only"), "only");
  EXPECT_EQ(model.PreviousId("only"), "only");
}

TEST(SpaceModelTest, InstancesAreKeyedByShellAndSpace) {
  SpaceModel model = Three();
  EXPECT_EQ(model.InstanceOf(1, "a"), 0);
  EXPECT_TRUE(model.AddInstance(1, "a", 101));
  EXPECT_TRUE(model.AddInstance(1, "b", 102));
  EXPECT_TRUE(model.AddInstance(2, "a", 201));   // Same Space, other window.
  EXPECT_FALSE(model.AddInstance(1, "a", 103));  // One per key.
  EXPECT_EQ(model.InstanceOf(1, "a"), 101);
  EXPECT_EQ(model.InstanceOf(2, "a"), 201);
  EXPECT_EQ(model.SpaceOfWindow(102), "b");
  EXPECT_EQ(model.SpaceOfWindow(999), "");
}

TEST(SpaceModelTest, ARemovedInstanceIsCreatedAgainOnTheNextVisit) {
  SpaceModel model = Three();
  model.AddInstance(1, "a", 101);
  EXPECT_EQ(model.RemoveInstance(101), "a");
  EXPECT_EQ(model.InstanceOf(1, "a"), 0);
  EXPECT_EQ(model.RemoveInstance(101), "");
  EXPECT_TRUE(model.AddInstance(1, "a", 150));
}

TEST(SpaceModelTest, RemoveShellDropsOnlyItsInstances) {
  SpaceModel model = Three();
  model.AddInstance(1, "a", 101);
  model.AddInstance(2, "a", 201);
  model.RemoveShell(1);
  EXPECT_EQ(model.InstanceOf(1, "a"), 0);
  EXPECT_EQ(model.InstanceOf(2, "a"), 201);
}

// --- Incognito Spaces --------------------------------------------------------
// Runtime records beside the stored list (Mac incognitoSpaces,
// SpaceManager.swift:181-185); the combined list is the stored Spaces, then
// the Incognito Spaces by number until they are placed (:9245-9255).

std::vector<std::string> ListedIds(const SpaceModel& model) {
  std::vector<std::string> ids;
  for (const SpaceInfo& space : model.listed()) {
    ids.push_back(space.id);
  }
  return ids;
}

std::vector<std::string> ListedNames(const SpaceModel& model) {
  std::vector<std::string> names;
  for (const SpaceInfo& space : model.listed()) {
    names.push_back(space.name);
  }
  return names;
}

TEST(SpaceModelIncognitoTest, OneAloneIsCalledIncognitoWithItsLook) {
  SpaceModel model = Three();
  const std::string id = model.AddIncognitoSpace();
  EXPECT_TRUE(IsIncognitoSpaceId(id));
  const SpaceInfo* made = model.Find(id);
  ASSERT_NE(made, nullptr);
  // SpaceManager.swift:353-367, :155-164 (no profile name).
  EXPECT_EQ(made->name, "Incognito");
  EXPECT_EQ(made->icon, "emoji:1F977");
  EXPECT_EQ(made->color, "#5F6368");
  EXPECT_EQ(made->profile_id, "PhiIncognitoSpace");
  EXPECT_EQ(made->profile_name, "");
  EXPECT_EQ(made->theme, "");
}

TEST(SpaceModelIncognitoTest, SeveralAreNumberedAndStandAfterTheStoredOnes) {
  SpaceModel model = Three();
  const std::string first = model.AddIncognitoSpace();
  const std::string second = model.AddIncognitoSpace();
  EXPECT_NE(first, second);
  EXPECT_EQ(ListedIds(model),
            (std::vector<std::string>{"a", "b", "c", first, second}));
  EXPECT_EQ(
      ListedNames(model),
      (std::vector<std::string>{"a", "b", "c", "Incognito 1", "Incognito 2"}));
}

TEST(SpaceModelIncognitoTest, TheNumberIsTheLowestFreeAndNeverChanges) {
  SpaceModel model = Three();
  const std::string one = model.AddIncognitoSpace();
  const std::string two = model.AddIncognitoSpace();
  const std::string three = model.AddIncognitoSpace();
  EXPECT_TRUE(model.RemoveIncognitoSpace(one));
  // The others keep their numbers (SpaceManager.swift:8726-8729).
  EXPECT_EQ(model.Find(two)->name, "Incognito 2");
  EXPECT_EQ(model.Find(three)->name, "Incognito 3");
  // The lowest free one, and it stands by its number.
  const std::string again = model.AddIncognitoSpace();
  EXPECT_NE(again, one);  // An id is never used twice.
  EXPECT_EQ(model.Find(again)->name, "Incognito 1");
  EXPECT_EQ(ListedIds(model),
            (std::vector<std::string>{"a", "b", "c", again, two, three}));
}

TEST(SpaceModelIncognitoTest, NumberingStartsAtOneAgainOnceAllAreGone) {
  SpaceModel model = Three();
  const std::string one = model.AddIncognitoSpace();
  const std::string two = model.AddIncognitoSpace();
  model.RemoveIncognitoSpace(two);
  // Alone again: "Incognito", whatever its number.
  EXPECT_EQ(model.Find(one)->name, "Incognito");
  model.RemoveIncognitoSpace(one);
  EXPECT_FALSE(model.RemoveIncognitoSpace(one));
  model.AddIncognitoSpace();
  const std::string next = model.AddIncognitoSpace();
  EXPECT_EQ(model.Find(next)->name, "Incognito 2");
  model.ClearIncognitoSpaces();
  EXPECT_EQ(ListedIds(model), (std::vector<std::string>{"a", "b", "c"}));
  EXPECT_EQ(model.Find(next), nullptr);
}

TEST(SpaceModelIncognitoTest, TheStoredListNeverHoldsOne) {
  SpaceModel model = Three();
  const std::string id = model.AddIncognitoSpace();
  EXPECT_EQ(model.spaces().size(), 3u);
  EXPECT_EQ(model.FindStored(id), nullptr);
  ASSERT_NE(model.FindStored("b"), nullptr);
  // A new stored list (the store read again) keeps the runtime records.
  model.SetSpaces({S("a"), S("d")});
  EXPECT_EQ(ListedIds(model), (std::vector<std::string>{"a", "d", id}));
}

TEST(SpaceModelIncognitoTest, ThePositionAndNeighbourKeysCountThem) {
  SpaceModel model = Three();
  const std::string one = model.AddIncognitoSpace();
  const std::string two = model.AddIncognitoSpace();
  EXPECT_EQ(model.IdAtPosition(3), one);
  EXPECT_EQ(model.IdAtPosition(4), two);
  EXPECT_EQ(model.NextId("c"), one);
  EXPECT_EQ(model.NextId(two), "a");
  EXPECT_EQ(model.PreviousId("a"), two);
  EXPECT_EQ(model.PreviousId(one), "c");
  EXPECT_EQ(model.PreviousId("zzz"), two);
}

// A place among the listed Spaces, given by a drag in the strip: an index in
// the whole order (Mac SpaceManager.swift:7601-7605).
TEST(SpaceModelIncognitoTest, APlacedOneStandsAtItsIndexAndTheKeysFollow) {
  SpaceModel model;
  model.SetSpaces({S("a"), S("b")});
  const std::string one = model.AddIncognitoSpace();
  model.PlaceIncognitoSpaces({one, "a", "b"});
  EXPECT_EQ(ListedIds(model), (std::vector<std::string>{one, "a", "b"}));
  EXPECT_EQ(model.IdAtPosition(0), one);
  EXPECT_EQ(model.IdAtPosition(2), "b");
  EXPECT_EQ(model.NextId(one), "a");
  EXPECT_EQ(model.NextId("b"), one);
  EXPECT_EQ(model.PreviousId("a"), one);
  EXPECT_EQ(model.spaces(), (std::vector<SpaceInfo>{S("a"), S("b")}));
  // One made later has no place: after the others (:9252).
  const std::string two = model.AddIncognitoSpace();
  EXPECT_EQ(ListedIds(model), (std::vector<std::string>{one, "a", "b", two}));
}

TEST(SpaceModelIncognitoTest, EveryOneOfThePlacedOrderGetsItsIndex) {
  SpaceModel model = Three();
  const std::string one = model.AddIncognitoSpace();
  const std::string two = model.AddIncognitoSpace();
  model.PlaceIncognitoSpaces({"a", two, "b", one, "c"});
  EXPECT_EQ(ListedIds(model),
            (std::vector<std::string>{"a", two, "b", one, "c"}));
  // One the order does not name keeps its place.
  model.PlaceIncognitoSpaces({two, "a"});
  EXPECT_EQ(ListedIds(model),
            (std::vector<std::string>{two, "a", "b", one, "c"}));
  // On the same index the lower number is inserted first, so the other one
  // stands before it (:9245-9254).
  model.PlaceIncognitoSpaces({one});
  EXPECT_EQ(ListedIds(model),
            (std::vector<std::string>{two, one, "a", "b", "c"}));
}

// The place is an index, whatever the stored Spaces around it become; past
// the end it is the end (:9253).
TEST(SpaceModelIncognitoTest, APlaceOutlivesAnotherStoredList) {
  SpaceModel model = Three();
  const std::string one = model.AddIncognitoSpace();
  model.PlaceIncognitoSpaces({"a", "b", one, "c"});
  model.SetSpaces({S("c"), S("x"), S("a"), S("b")});
  EXPECT_EQ(ListedIds(model),
            (std::vector<std::string>{"c", "x", one, "a", "b"}));
  model.SetSpaces({S("c")});
  EXPECT_EQ(ListedIds(model), (std::vector<std::string>{"c", one}));
  model.SetSpaces({S("a"), S("b"), S("c")});
  EXPECT_EQ(ListedIds(model), (std::vector<std::string>{"a", "b", one, "c"}));
  EXPECT_TRUE(model.SetIncognitoSpaceIcon(one, "phi:phi-icon-mail"));
  EXPECT_EQ(model.IdAtPosition(2), one);
}

TEST(SpaceModelIncognitoTest, APlaceGoesWithItsSpace) {
  SpaceModel model = Three();
  const std::string one = model.AddIncognitoSpace();
  model.PlaceIncognitoSpaces({one});
  EXPECT_TRUE(model.RemoveIncognitoSpace(one));
  const std::string next = model.AddIncognitoSpace();
  EXPECT_EQ(ListedIds(model), (std::vector<std::string>{"a", "b", "c", next}));
  model.PlaceIncognitoSpaces({next});
  EXPECT_EQ(model.IdAtPosition(0), next);
  model.ClearIncognitoSpaces();
  const std::string last = model.AddIncognitoSpace();
  EXPECT_EQ(ListedIds(model), (std::vector<std::string>{"a", "b", "c", last}));
}

}  // namespace
}  // namespace phi_client
