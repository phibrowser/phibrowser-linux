// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// A hit of a URL rule marked "ask every time": the Space
// chooser in the source Phi window, as Mac's presentChooser builds and runs
// it (PhiChromiumCoordinator.swift:2113-2304, SpaceChooserView.swift), and
// what each answer opens (SpaceManager.swift:8018-8162). Driven through the
// controller's public interface with the fake framework; the chooser's page
// is answered with the overlay page's messages.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "client/overlay_content.h"
#include "client/overlay_json.h"
#include "client/tab_state.h"
#include "client/test/framework_driver.h"
#include "client/test/incognito_space_fixture.h"
#include "client/test/overlay_message.h"
#include "gtest/gtest.h"

namespace phi_client::incognito_space_test {
namespace {

constexpr char kUrl[] = "http://ask.localhost:8123/page?name=hit";
constexpr char kOtherUrl[] = "http://ask.localhost:8123/other";

class UrlRuleAskTest : public IncognitoSpaceTest {
 protected:
  void Ask(int64_t source,
           bool new_tab = false,
           const char* url = kUrl,
           const char* rule_target = "s2") {
    controller_.AskSpaceForUrl(url, rule_target, source, new_tab);
    host_.RunTasks();
  }
  // The posts of the space choosers told to `shell`'s overlay page.
  std::vector<std::string> Choosers(ShellId shell) const {
    std::vector<std::string> out;
    for (const auto& post : port_.posts) {
      if (post.shell == shell &&
          post.json.find("\"kind\":\"space_chooser\"") != std::string::npos) {
        out.push_back(post.json);
      }
    }
    return out;
  }
  static uint32_t IdOf(const std::string& open) { return OverlayId(open); }
  uint32_t LastChooser(ShellId shell) const {
    const std::vector<std::string> all = Choosers(shell);
    return all.empty() ? 0 : IdOf(all.back());
  }
  void Answer(ShellId shell, const std::string& json) {
    controller_.OnOverlayMessage(shell, json.c_str());
    host_.RunTasks();
  }
  void Choose(ShellId shell, const std::string& item) {
    Answer(shell, "{\"v\":1,\"type\":\"choose\",\"id\":" +
                      std::to_string(LastChooser(shell)) + ",\"item\":\"" +
                      item + "\"}");
  }
  void Dismiss(ShellId shell, const char* reason) {
    Answer(shell, "{\"v\":1,\"type\":\"dismiss\",\"id\":" +
                      std::to_string(LastChooser(shell)) + ",\"reason\":\"" +
                      reason + "\"}");
  }
  std::vector<std::string> Opens() const {
    std::vector<std::string> opens;
    for (const std::string& call : tabs_.calls) {
      if (call.rfind("open", 0) == 0 || call.rfind("navigate", 0) == 0 ||
          call.rfind("inplace", 0) == 0) {
        opens.push_back(call);
      }
    }
    return opens;
  }
  static std::string OpenIn(int64_t window, const char* url = kUrl) {
    return "open_bypass " + std::to_string(window) + " " + url;
  }
  static std::string InPlace(int64_t window, const char* url = kUrl) {
    return "navigate_bypass " + std::to_string(window) + " " + url;
  }
  // The first window has Browser 150 for s2 too, and shows default-space.
  void WithS2Browser() {
    Key(first_, 100, kVk1 + 1, kCtrl);
    Arrives(150);
    Key(first_, 150, kVk1, kCtrl);
    tabs_.calls.clear();
  }
  static SpaceChooserItem Row(const char* id, bool current = false) {
    return {id, std::string("Name ") + id, "phi:phi-icon-mail", "mint",
            current};
  }
  static SpaceChooserItem IncognitoRow(bool current = false) {
    return {"space.incognito", "Incognito", "emoji:1F977", "", current};
  }
  static SpaceChooserItem KioskRow() {
    return {"__phi_kiosk__",   "Kiosk",        "phi:phi-icon-window", "",
            /*current=*/false, /*action=*/true};
  }
  using Kiosks = std::vector<std::pair<int64_t, std::string>>;
};

// --- What the chooser lists -------------------------------------------------

// Mac :2165-2186: the current Space first (marked Current), the other user
// Spaces in their order, then one generic Incognito, and Kiosk last, an
// action set apart (:535-571). The first row is selected
// (SpaceChooserView.swift:59), which the page does. The box takes the current
// Space's theme (:2226-2230). Nothing opens yet.
TEST_F(UrlRuleAskTest, AHitShowsTheChooserInTheSourceWindow) {
  Start();
  tabs_.calls.clear();
  Ask(100);
  const std::vector<std::string> choosers = Choosers(first_);
  ASSERT_EQ(choosers.size(), 1u);
  SpaceChooserSpec expected;
  expected.theme = "mint";
  expected.items = {Row("default-space", true), Row("s2"), Row("s3"),
                    IncognitoRow(), KioskRow()};
  EXPECT_EQ(choosers[0],
            MakeOverlayOpenSpaceChooser(IdOf(choosers[0]), expected));
  EXPECT_TRUE(Opens().empty());
  EXPECT_EQ(CurrentOf(first_), "default-space");
}

// Not inside the framework's callback: from a task, as the other routing
// callbacks (Mac hops to the main actor, :2093-2100).
TEST_F(UrlRuleAskTest, TheChooserComesFromATask) {
  Start();
  controller_.AskSpaceForUrl(kUrl, "s2", 100, false);
  EXPECT_TRUE(Choosers(first_).empty());
  host_.RunTasks();
  EXPECT_EQ(Choosers(first_).size(), 1u);
}

// The only user Space is the current one: it, Incognito and Kiosk.
TEST_F(UrlRuleAskTest, WithOneSpaceTheChooserHasItIncognitoAndKiosk) {
  source_.spaces = {StyledSpace("default-space")};
  controller_.SetSpaces(&source_, &instances_);
  Start();
  Ask(100);
  SpaceChooserSpec expected;
  expected.theme = "mint";
  expected.items = {Row("default-space", true), IncognitoRow(), KioskRow()};
  ASSERT_EQ(Choosers(first_).size(), 1u);
  EXPECT_EQ(Choosers(first_)[0],
            MakeOverlayOpenSpaceChooser(LastChooser(first_), expected));
}

// From an Incognito Space (the framework itself never asks off the record,
// throttle :718-720; Mac lists it anyway, :2179-2183, :2213-2215): the
// Incognito row leads and is the current one.
TEST_F(UrlRuleAskTest, FromAnIncognitoSpaceTheIncognitoRowLeads) {
  Start();
  NewIncognitoSpace(first_, 100);
  Arrives(200);
  Ask(200);
  SpaceChooserSpec expected;
  expected.items = {IncognitoRow(true), Row("default-space"), Row("s2"),
                    Row("s3"), KioskRow()};
  ASSERT_EQ(Choosers(first_).size(), 1u);
  EXPECT_EQ(Choosers(first_)[0],
            MakeOverlayOpenSpaceChooser(LastChooser(first_), expected));
}

// --- What an answer opens ---------------------------------------------------

// Mac :90 and :66-69 then SpaceManager.swift:8084-8091: Escape keeps the
// URL here, a new foreground tab of the source Browser by the bypassing
// open.
TEST_F(UrlRuleAskTest, EscapeKeepsItHereInANewTab) {
  Start();
  tabs_.calls.clear();
  Ask(100);
  Dismiss(first_, "escape");
  EXPECT_EQ(std::vector<std::string>{OpenIn(100)}, Opens());
  EXPECT_EQ(CurrentOf(first_), "default-space");
  EXPECT_TRUE(commands_.calls.empty()) << "never the routed NewTab";
}

TEST_F(UrlRuleAskTest, APressOnTheDimmedGroundKeepsItHere) {
  Start();
  tabs_.calls.clear();
  Ask(100);
  Dismiss(first_, "outside");
  EXPECT_EQ(std::vector<std::string>{OpenIn(100)}, Opens());
}

// The hit came from a new tab (the framework's source_is_new_tab): kept
// here, it opens in that tab (Mac :8084-8087).
TEST_F(UrlRuleAskTest, KeptFromANewTabItOpensInThatTab) {
  Start();
  tabs_.calls.clear();
  Ask(100, /*new_tab=*/true);
  Dismiss(first_, "escape");
  EXPECT_EQ(std::vector<std::string>{InPlace(100)}, Opens());
}

// Mac also takes the focused tab being a stranded new tab (:8058-8059).
TEST_F(UrlRuleAskTest, KeptWithAStrandedNewTabFocusedItOpensThere) {
  Start();
  TabsSnapshot snapshot = ThreeTabs();
  snapshot.items[0].url = "chrome://newtab/";
  tabs_.windows[100] = snapshot;
  tabs_.calls.clear();
  Ask(100);
  Dismiss(first_, "escape");
  EXPECT_EQ(std::vector<std::string>{InPlace(100)}, Opens());
}

// A focused tab still loading the link it was opened for is no stranded new
// tab (Mac isStrandedNewTab reads the shown address, SpaceManager.swift:
// 8302-8304, Tab.swift:558-562): kept, the URL gets a tab of its own.
TEST_F(UrlRuleAskTest, KeptWithATabLoadingALinkFocusedItOpensANewTab) {
  Start();
  TabsSnapshot snapshot = ThreeTabs();
  snapshot.items[0].url = "";
  snapshot.items[0].visible_url = "http://127.0.0.1:8123/page?name=first";
  snapshot.items[0].loading = true;
  tabs_.windows[100] = snapshot;
  tabs_.calls.clear();
  Ask(100);
  Dismiss(first_, "escape");
  EXPECT_EQ(std::vector<std::string>{OpenIn(100)}, Opens());
}

// A New Tab page as the framework reports it (shown, committed under
// Chromium's own address, phi_framework_impl.cc:981-984) is still taken in
// place (Mac :8084-8087, isStrandedNewTab :8302-8304).
TEST_F(UrlRuleAskTest, KeptWithANewTabPageShownItOpensThere) {
  Start();
  TabsSnapshot snapshot = ThreeTabs();
  snapshot.items[0].url = "chrome://new-tab-page/";
  snapshot.items[0].visible_url = "chrome://newtab/";
  tabs_.windows[100] = snapshot;
  tabs_.calls.clear();
  Ask(100);
  Dismiss(first_, "escape");
  EXPECT_EQ(std::vector<std::string>{InPlace(100)}, Opens());
}

// The current row chosen is the same as keeping it.
TEST_F(UrlRuleAskTest, TheCurrentRowKeepsItHere) {
  Start();
  tabs_.calls.clear();
  Ask(100);
  Choose(first_, "default-space");
  EXPECT_EQ(std::vector<std::string>{OpenIn(100)}, Opens());
}

// Another Space chosen: the window goes there and the URL opens in its
// Browser (the silent rule's route, Mac :8102-8144).
TEST_F(UrlRuleAskTest, AnotherSpaceChosenOpensThere) {
  Start();
  WithS2Browser();
  Ask(100);
  Choose(first_, "s2");
  EXPECT_EQ(CurrentOf(first_), "s2");
  EXPECT_EQ(std::vector<std::string>{OpenIn(150)}, Opens());
}

// From a new tab, the new tab is reset before the window leaves (Mac
// :8098-8100).
TEST_F(UrlRuleAskTest, AnotherSpaceChosenFromANewTabResetsIt) {
  Start();
  WithS2Browser();
  TabsSnapshot snapshot = ThreeTabs();
  snapshot.items[0].url = "chrome://newtab/";
  tabs_.windows[100] = snapshot;
  Ask(100, /*new_tab=*/true);
  Choose(first_, "s2");
  EXPECT_EQ(
      (std::vector<std::string>{"inplace 100 1 chrome://newtab", OpenIn(150)}),
      Opens());
}

// The Incognito row: resolved as a silent rule's is, none yet so one is made
// in the
// window (Mac :8050-8054).
TEST_F(UrlRuleAskTest, TheIncognitoRowGoesToAnIncognitoSpace) {
  Start();
  tabs_.calls.clear();
  Ask(100);
  Choose(first_, "space.incognito");
  EXPECT_EQ(1, instances_.incognito_requests);
  Arrives(200);
  EXPECT_EQ(std::vector<std::string>{OpenIn(200)}, Opens());
}

// The rule's own target does not change the rows or the first one.
TEST_F(UrlRuleAskTest, ARuleForKioskStillStartsOnTheCurrentSpace) {
  Start();
  Ask(100, false, kUrl, "__phi_kiosk__");
  SpaceChooserSpec expected;
  expected.theme = "mint";
  expected.items = {Row("default-space", true), Row("s2"), Row("s3"),
                    IncognitoRow(), KioskRow()};
  ASSERT_EQ(Choosers(first_).size(), 1u);
  EXPECT_EQ(Choosers(first_)[0],
            MakeOverlayOpenSpaceChooser(LastChooser(first_), expected));
  EXPECT_TRUE(instances_.kiosks.empty());
}

// --- Kiosk -------------------------------------------------------------------

// SpaceManager.swift:8142-8149: a Kiosk of the source Browser's profile, and
// the source stays as it is.
TEST_F(UrlRuleAskTest, TheKioskRowOpensOneKioskFromTheSource) {
  Start();
  tabs_.calls.clear();
  Ask(100);
  Choose(first_, "__phi_kiosk__");
  EXPECT_EQ((Kiosks{{100, kUrl}}), instances_.kiosks);
  EXPECT_TRUE(Opens().empty());
  EXPECT_TRUE(commands_.calls.empty());
  EXPECT_EQ(CurrentOf(first_), "default-space");
}

// :8147-8149: a stranded new tab stays, a clean New Tab page.
TEST_F(UrlRuleAskTest, TheKioskRowFromANewTabResetsIt) {
  Start();
  TabsSnapshot snapshot = ThreeTabs();
  snapshot.items[0].url = "chrome://newtab/";
  tabs_.windows[100] = snapshot;
  tabs_.calls.clear();
  Ask(100, /*new_tab=*/true);
  Choose(first_, "__phi_kiosk__");
  EXPECT_EQ((Kiosks{{100, kUrl}}), instances_.kiosks);
  EXPECT_EQ(std::vector<std::string>{"inplace 100 1 chrome://newtab"}, Opens());
}

// :8150-8155: no Kiosk was made: the URL stays in the source window, in a
// new tab, or in the stranded new tab it came from.
TEST_F(UrlRuleAskTest, AKioskThatIsNotMadeKeepsItHere) {
  Start();
  instances_.kiosk_answer = false;
  tabs_.calls.clear();
  Ask(100);
  Choose(first_, "__phi_kiosk__");
  EXPECT_EQ((Kiosks{{100, kUrl}}), instances_.kiosks) << "not tried again";
  EXPECT_EQ(std::vector<std::string>{OpenIn(100)}, Opens());

  tabs_.calls.clear();
  Ask(100, /*new_tab=*/true, kOtherUrl);
  Choose(first_, "__phi_kiosk__");
  EXPECT_EQ(std::vector<std::string>{InPlace(100, kOtherUrl)}, Opens());
}

// The next ask of the Browser shows once the Kiosk answer is settled.
TEST_F(UrlRuleAskTest, AfterAKioskTheNextAskShows) {
  Start();
  tabs_.calls.clear();
  Ask(100);
  Ask(100, false, kOtherUrl);
  Choose(first_, "__phi_kiosk__");
  ASSERT_EQ(Choosers(first_).size(), 2u);
  Dismiss(first_, "escape");
  EXPECT_EQ((Kiosks{{100, kUrl}}), instances_.kiosks);
  EXPECT_EQ(std::vector<std::string>{OpenIn(100, kOtherUrl)}, Opens());
}

// The only window goes inside the call that makes the Kiosk: nothing is done
// to the gone source, and the ask that waited has no window left.
TEST_F(UrlRuleAskTest, TheWindowMayGoWhileItsKioskIsMade) {
  Start();
  // From a stranded new tab, which would be reset if its window were there.
  TabsSnapshot snapshot = ThreeTabs();
  snapshot.items[0].url = "chrome://newtab/";
  tabs_.windows[100] = snapshot;
  tabs_.calls.clear();
  Ask(100, /*new_tab=*/true);
  Ask(100, false, kOtherUrl);
  instances_.on_kiosk = [this] {
    controller_.OnBrowserWindowClosing(100);
    controller_.OnShellClosed(first_);
  };
  Choose(first_, "__phi_kiosk__");
  EXPECT_EQ(instances_.kiosks.size(), 1u);
  EXPECT_TRUE(Opens().empty());
  EXPECT_EQ(Choosers(first_).size(), 1u);
}

// Mac :492-508: the source Browser is gone and the rule is for Kiosk: a
// Kiosk from the normal Phi window used last, and no chooser.
TEST_F(UrlRuleAskTest, AGoneSourceOfAKioskRuleOpensAKioskFromTheLastWindow) {
  Start();
  const ShellId second = framework_.ChromiumBrowser(300);
  host_.RunTasks();
  controller_.OnOverlayReady(second);
  controller_.OnShellPageReady(second);
  host_.RunTasks();
  tabs_.windows[300] = ThreeTabs();
  tabs_.calls.clear();
  Ask(999, false, kUrl, "__phi_kiosk__");
  EXPECT_EQ((Kiosks{{300, kUrl}}), instances_.kiosks);
  EXPECT_TRUE(Choosers(first_).empty());
  EXPECT_TRUE(Choosers(second).empty());
  EXPECT_TRUE(Opens().empty());
}

// :501-506: that Kiosk is not made: the default Space takes the URL.
TEST_F(UrlRuleAskTest, AGoneSourceWhoseKioskFailsGoesToTheDefaultSpace) {
  Start();
  WithS2Browser();
  Key(first_, 100, kVk1 + 1, kCtrl);
  ASSERT_EQ(CurrentOf(first_), "s2");
  tabs_.calls.clear();
  instances_.kiosk_answer = false;
  Ask(999, false, kUrl, "__phi_kiosk__");
  EXPECT_EQ((Kiosks{{150, kUrl}}), instances_.kiosks);
  EXPECT_EQ(CurrentOf(first_), "default-space");
  EXPECT_EQ(std::vector<std::string>{OpenIn(100)}, Opens());
}

// Only an incognito Phi window is left, which is no window to open from: a
// Kiosk of the default Space's profile is asked for (Mac AppController.swift:
// 1753-1785), and with none a new normal window on that Space takes the URL.
TEST_F(UrlRuleAskTest, AGoneSourceWithNoNormalWindowAsksForAKioskOfTheDefault) {
  Start();
  framework_.Create({.window = 700, .standalone_incognito = true});
  host_.RunTasks();
  controller_.OnBrowserWindowClosing(100);
  controller_.OnShellClosed(first_);
  host_.RunTasks();
  const size_t requests = instances_.requested_profiles.size();
  tabs_.calls.clear();
  Ask(999, false, kUrl, "__phi_kiosk__");
  EXPECT_TRUE(instances_.kiosks.empty());
  EXPECT_EQ(instances_.requested_profiles.size(), requests);
  ASSERT_EQ(host_.kiosk_requests.size(), 1u);
  EXPECT_EQ(host_.kiosk_requests[0].source, 0);
  EXPECT_EQ(host_.kiosk_requests[0].profile, "Default");
  controller_.OnKioskRequestFinished(1, 0);
  host_.RunTasks();
  ASSERT_EQ(instances_.requested_profiles.size(), requests + 1);
  Arrives(800);
  EXPECT_EQ(std::vector<std::string>{OpenIn(800)}, Opens());
}

// No Phi window is left: nothing opens and no window is made.
TEST_F(UrlRuleAskTest, AGoneSourceWithNoWindowAtAllOpensNothing) {
  Start();
  controller_.OnBrowserWindowClosing(100);
  controller_.OnShellClosed(first_);
  host_.RunTasks();
  const size_t requests = instances_.requested_profiles.size();
  tabs_.calls.clear();
  Ask(999, false, kUrl, "__phi_kiosk__");
  EXPECT_TRUE(instances_.kiosks.empty());
  EXPECT_EQ(instances_.requested_profiles.size(), requests);
  EXPECT_TRUE(Opens().empty());
}

// --- One at a time, and the window -----------------------------------------

// Mac :2114-2121, :2282-2295: a second hit of the same source waits; the
// next one shows once the first is answered.
TEST_F(UrlRuleAskTest, ASecondHitWaitsForTheFirstAnswer) {
  Start();
  tabs_.calls.clear();
  Ask(100);
  Ask(100, false, kOtherUrl);
  EXPECT_EQ(Choosers(first_).size(), 1u);
  Dismiss(first_, "escape");
  EXPECT_EQ(std::vector<std::string>{OpenIn(100)}, Opens());
  ASSERT_EQ(Choosers(first_).size(), 2u);
  Dismiss(first_, "escape");
  EXPECT_EQ((std::vector<std::string>{OpenIn(100), OpenIn(100, kOtherUrl)}),
            Opens());
  EXPECT_EQ(Choosers(first_).size(), 2u);
}

// While it shows, the window's shortcuts do nothing (as for a dialog): no
// Space switch from under it.
TEST_F(UrlRuleAskTest, TheShortcutsWaitForTheChooser) {
  Start();
  Ask(100);
  Key(first_, 100, kVk1 + 1, kCtrl);
  EXPECT_EQ(CurrentOf(first_), "default-space");
}

// Mac :2154-2163: the source Space is not the one its window shows: no
// chooser, the URL stays in its Space (a new tab of its Browser).
TEST_F(UrlRuleAskTest, AHiddenSourceKeepsItWithoutAsking) {
  Start();
  WithS2Browser();
  Ask(150);
  EXPECT_TRUE(Choosers(first_).empty());
  EXPECT_EQ(std::vector<std::string>{OpenIn(150)}, Opens());
  EXPECT_EQ(CurrentOf(first_), "default-space");
}

// Mac SpaceSessionController.swift:1302-1306 and :2367-2383: the window
// shows another Space while it asks (here a silent rule's hit of the same
// Browser switches it): the shown ask and the waiting ones are kept here,
// in order.
TEST_F(UrlRuleAskTest, TheSpaceLeavingTheWindowKeepsEveryAskHere) {
  Start();
  WithS2Browser();
  Ask(100);
  Ask(100, false, kOtherUrl);
  controller_.RouteUrlToSpace("s2", "http://silent.localhost/", 100);
  host_.RunTasks();  // The route, which ends the chooser,
  host_.RunTasks();  // then the chooser's answer.
  EXPECT_EQ(CurrentOf(first_), "s2");
  const std::vector<std::string> opens = Opens();
  EXPECT_EQ(1, std::count(opens.begin(), opens.end(), OpenIn(100)));
  EXPECT_EQ(1, std::count(opens.begin(), opens.end(), OpenIn(100, kOtherUrl)));
  EXPECT_LT(std::find(opens.begin(), opens.end(), OpenIn(100)),
            std::find(opens.begin(), opens.end(), OpenIn(100, kOtherUrl)));
  EXPECT_EQ(Choosers(first_).size(), 1u) << "the second never showed";
}

// Mac :2264-2278, :2297-2304: the window closes while it asks: nothing
// opens, and what waited is dropped.
TEST_F(UrlRuleAskTest, AClosingWindowDropsTheAsks) {
  Start();
  tabs_.calls.clear();
  Ask(100);
  Ask(100, false, kOtherUrl);
  controller_.OnShellClosed(first_);
  host_.RunTasks();
  EXPECT_TRUE(Opens().empty());
}

// Mac :2123-2153: the source Browser is gone before the task ran: the
// rule's target takes it, in the window used last.
TEST_F(UrlRuleAskTest, AGoneSourceGoesToTheRulesTarget) {
  Start();
  WithS2Browser();
  Ask(999);
  EXPECT_TRUE(Choosers(first_).empty());
  EXPECT_EQ(CurrentOf(first_), "s2");
  EXPECT_EQ(std::vector<std::string>{OpenIn(150)}, Opens());
}

// Each Phi window asks on its own (Mac's queue is per source window).
TEST_F(UrlRuleAskTest, TwoWindowsAskAtTheSameTime) {
  Start();
  const ShellId second = framework_.ChromiumBrowser(300);
  host_.RunTasks();
  controller_.OnOverlayReady(second);
  controller_.OnShellPageReady(second);
  host_.RunTasks();
  tabs_.windows[300] = ThreeTabs();
  tabs_.calls.clear();
  Ask(100);
  Ask(300, false, kOtherUrl);
  EXPECT_EQ(Choosers(first_).size(), 1u);
  EXPECT_EQ(Choosers(second).size(), 1u);
  Dismiss(second, "escape");
  EXPECT_EQ(std::vector<std::string>{OpenIn(300, kOtherUrl)}, Opens());
}

}  // namespace
}  // namespace phi_client::incognito_space_test
