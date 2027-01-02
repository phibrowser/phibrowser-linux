// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// Links other programs hand to the running Phi while "Open external links in
// Kiosk" is on (Mac AppController.swift:1383-1500, KioskBrowserState.swift:
// 15-55): which the client takes, what each of them opens, and the requests
// for a profile that has no window. Driven through the controller's public
// interface with the fake framework.

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "base/json/json_reader.h"
#include "base/values.h"
#include "chrome/browser/phinomenon/phi_framework/phi_framework_api.h"
#include "chrome/browser/phinomenon/phi_framework/phi_linux_shell_api.h"
#include "client/shortcut_table.h"
#include "client/space_host.h"
#include "client/test/framework_driver.h"
#include "client/test/incognito_space_fixture.h"
#include "client/test/overlay_message.h"
#include "client/test/state_message.h"
#include "gtest/gtest.h"

namespace phi_client::incognito_space_test {
namespace {

constexpr char kNoRule[] = "http://plain.localhost:8123/a";
constexpr char kToKiosk[] = "http://kiosk.localhost:8123/b";
constexpr char kToS2[] = "http://two.localhost:8123/c";
constexpr char kToS3[] = "http://three.localhost:8123/d";
constexpr char kToIncognito[] = "http://private.localhost:8123/e";
constexpr char kToAsk[] = "http://ask.localhost:8123/f";

// The profiles: default-space and s2 are of "Default", s3 is of "Work", which
// has no window.
class ExternalLinksTest : public IncognitoSpaceTest {
 protected:
  ExternalLinksTest() {
    source_.spaces = {StyledSpace("default-space"), StyledSpace("s2"),
                      StyledSpace("s3", "Work")};
    StoreChange spaces;
    spaces.spaces = true;
    source_.FireStoreChanged(spaces);
    controller_.SetProfiles(
        {{"Default", "Personal", true}, {"Work", "Work", true}});
    controller_.SetExternalLinksInKiosk(true);
    instances_.routes = {
        {kToKiosk, R"({"kind":"kiosk"})"},
        {kToS2, R"({"kind":"space","spaceId":"s2"})"},
        {kToS3, R"({"kind":"space","spaceId":"s3"})"},
        {kToIncognito, R"({"kind":"space","spaceId":"space.incognito"})"},
        {kToAsk, R"({"kind":"ask","spaceId":"s2"})"},
    };
    // The framework makes the Kiosk inside the call.
    instances_.on_kiosk = [this] {
      if (instances_.kiosk_answer) {
        made_.push_back(MakeKiosk("Default"));
      }
    };
  }

  // The whole birth of a Kiosk of `profile`; its Browser id.
  int64_t MakeKiosk(const char* profile, bool off_the_record = false) {
    const int64_t browser = next_kiosk_++;
    kiosk_shells_[browser] =
        framework_.Create({.window = browser,
                           .kind = phi_framework::WindowKind::kKiosk,
                           .profile = profile,
                           .off_the_record = off_the_record});
    phi_framework::TabSnapshotView tab;
    tab.id = phi_framework::TabId{static_cast<int32_t>(browser + 300)};
    tab.active = true;
    tab.url = "http://127.0.0.1/page";
    tab.visible_url = tab.url;
    phi_framework::WindowSnapshotView view;
    view.window = phi_framework::WindowId{browser};
    view.profile_id = profile;
    view.version = 1;
    view.tabs = &tab;
    view.tab_count = 1;
    view.nav.url = tab.url;
    controller_.OnWindowChanged(view, phi_framework::WindowChangeReason::kTabs);
    return browser;
  }

  // Ctrl+Alt+N in the first window, which presents `shown`; the Browser the
  // new Incognito Space asked for comes as 500, off the record as the
  // framework announces it.
  void ShowIncognitoSpace(int64_t shown) {
    NewIncognitoSpace(first_, shown);
    tabs_.windows[500] = ThreeTabs();
    framework_.Create({.window = 500,
                       .token = instances_.next_token - 1,
                       .kind = phi_framework::WindowKind::kSpace,
                       .off_the_record = true});
    Settle();
  }

  bool Take(const std::vector<std::string>& urls, bool cold_start = false) {
    return controller_.TakeExternalLinks(urls, cold_start);
  }
  // What is posted posts again: a few turns of the event loop.
  void Settle() {
    for (int turn = 0; turn < 4; ++turn) {
      host_.RunTasks();
    }
  }
  void Hand(const std::vector<std::string>& urls) {
    EXPECT_TRUE(Take(urls));
    Settle();
  }

  // The framework ends the last request without a source: a Kiosk of
  // `profile`, or none for nullptr.
  void Finish(int64_t request, const char* profile) {
    const int64_t browser =
        profile && controller_.CanContinueKioskRequest(request)
            ? MakeKiosk(profile)
            : 0;
    if (browser) {
      made_.push_back(browser);
    }
    controller_.OnKioskRequestFinished(request, browser);
    Settle();
  }

  // The Space the main button of the Kiosk `browser` offers.
  std::string Offered(int64_t browser) {
    const ShellId shell = kiosk_shells_[browser];
    controller_.OnShellPageReady(shell);
    for (size_t i = host_.posts.size(); i-- > 0;) {
      if (host_.posts[i].shell != shell ||
          !HasStateSlice(host_.posts[i].json, "kiosk")) {
        continue;
      }
      const auto slice = base::JSONReader::ReadDict(
          SliceOf(host_.posts[i].json, "kiosk"), base::JSON_PARSE_RFC);
      const base::DictValue* target =
          slice ? slice->FindDict("primary_space") : nullptr;
      const std::string* id = target ? target->FindString("id") : nullptr;
      return id ? *id : "(none)";
    }
    return "(no slice)";
  }

  // The key texts the last kiosk slice posted to the Kiosk `browser`'s page
  // names: "copy_url", "open_in_space", "choose_space" to their text. Empty
  // when no slice has been posted.
  std::map<std::string, std::string> KeysPosted(int64_t browser) {
    const ShellId shell = kiosk_shells_[browser];
    std::map<std::string, std::string> keys;
    for (size_t i = host_.posts.size(); i-- > 0;) {
      if (host_.posts[i].shell != shell ||
          !HasStateSlice(host_.posts[i].json, "kiosk")) {
        continue;
      }
      const auto slice = base::JSONReader::ReadDict(
          SliceOf(host_.posts[i].json, "kiosk"), base::JSON_PARSE_RFC);
      const base::DictValue* texts = slice ? slice->FindDict("keys") : nullptr;
      if (texts) {
        for (const auto [name, text] : *texts) {
          keys[name] = text.is_string() ? text.GetString() : "(not text)";
        }
      }
      return keys;
    }
    return keys;
  }
  // How many kiosk slices `browser`'s page has been sent.
  size_t KioskSlicesSent(int64_t browser) const {
    size_t count = 0;
    for (const auto& post : host_.posts) {
      count += post.shell == kiosk_shells_.at(browser) &&
                       HasStateSlice(post.json, "kiosk")
                   ? 1
                   : 0;
    }
    return count;
  }

  std::vector<std::string> Opens() const {
    std::vector<std::string> opens;
    for (const std::string& call : tabs_.calls) {
      if (call.rfind("open", 0) == 0 || call.rfind("navigate", 0) == 0) {
        opens.push_back(call);
      }
    }
    return opens;
  }
  static std::string OpenIn(int64_t window, const char* url) {
    return "open_bypass " + std::to_string(window) + " " + url;
  }
  int Choosers() const {
    int count = 0;
    for (const auto& post : port_.posts) {
      count += post.json.find("\"kind\":\"space_chooser\"") != std::string::npos
                   ? 1
                   : 0;
    }
    return count;
  }
  // "profile url" of every request without a source Browser.
  std::vector<std::string> Requests() const {
    std::vector<std::string> out;
    for (const auto& request : host_.kiosk_requests) {
      EXPECT_EQ(request.source, 0);
      out.push_back(request.profile + " " + request.url);
    }
    return out;
  }
  void CloseMainWindow() {
    controller_.OnBrowserWindowClosing(100);
    controller_.OnShellClosed(first_);
    Settle();
  }

  using Kiosks = std::vector<std::pair<int64_t, std::string>>;
  using Strings = std::vector<std::string>;
  int64_t next_kiosk_ = 400;
  std::map<int64_t, ShellId> kiosk_shells_;
  std::vector<int64_t> made_;
};

// --- What each rule result opens --------------------------------------------

// No rule: a Kiosk of the profile the main Phi window shows, and it prefers
// no Space: its button follows the main window.
TEST_F(ExternalLinksTest, ALinkWithoutARuleOpensAKioskOfTheShownProfile) {
  Start();
  EXPECT_TRUE(Take({kNoRule}));
  EXPECT_TRUE(instances_.kiosks.empty()) << "inside the framework's call";
  Settle();
  EXPECT_EQ((Kiosks{{100, kNoRule}}), instances_.kiosks);
  ASSERT_EQ(made_.size(), 1u);
  EXPECT_EQ(Offered(made_[0]), "default-space");
  EXPECT_TRUE(Opens().empty());
  EXPECT_TRUE(Requests().empty());
}

TEST_F(ExternalLinksTest, ARuleForKioskOpensTheSame) {
  Start();
  Hand({kToKiosk});
  EXPECT_EQ((Kiosks{{100, kToKiosk}}), instances_.kiosks);
  EXPECT_TRUE(Opens().empty());
}

// Mac AppController.swift:1611-1618, :1694-1700: that Space's profile, and
// the Kiosk prefers the Space.
TEST_F(ExternalLinksTest, ARuleForASpaceOpensAKioskThatPrefersIt) {
  Start();
  Hand({kToS2});
  EXPECT_EQ((Kiosks{{100, kToS2}}), instances_.kiosks);
  ASSERT_EQ(made_.size(), 1u);
  EXPECT_EQ(Offered(made_[0]), "s2");
  EXPECT_EQ(CurrentOf(first_), "default-space");
  EXPECT_TRUE(Opens().empty());
}

TEST_F(ExternalLinksTest, ARuleForIncognitoOpensATabInTheIncognitoSpace) {
  Start();
  ShowIncognitoSpace(100);
  Key(first_, 500, kVk1, kCtrl);
  tabs_.calls.clear();
  Hand({kToIncognito});
  EXPECT_TRUE(instances_.kiosks.empty());
  EXPECT_EQ((Strings{OpenIn(500, kToIncognito)}), Opens());
  EXPECT_EQ(CurrentOf(first_), kFirst);
  EXPECT_EQ(host_.shows.back(), first_);
}

// The routing table names the window of the Incognito Space shown.
TEST_F(ExternalLinksTest, AWindowOfTheRoutingTableIsTheIncognitoSpaces) {
  Start();
  ShowIncognitoSpace(100);
  tabs_.calls.clear();
  instances_.routes[kToIncognito] = R"({"kind":"window","windowId":500})";
  Hand({kToIncognito});
  EXPECT_TRUE(instances_.kiosks.empty());
  EXPECT_EQ((Strings{OpenIn(500, kToIncognito)}), Opens());
}

// The chooser first; its answer is carried out as any other hit's.
TEST_F(ExternalLinksTest, AnAskRuleShowsTheChooserInTheMainWindow) {
  Start();
  Hand({kToAsk});
  EXPECT_TRUE(instances_.kiosks.empty());
  EXPECT_TRUE(Opens().empty());
  EXPECT_EQ(Choosers(), 1);
  EXPECT_EQ(host_.shows.back(), first_);
  const uint32_t id = OverlayId(port_.posts.back().json);
  controller_.OnOverlayMessage(
      first_, (R"({"v":1,"type":"choose","id":)" + std::to_string(id) +
               R"(,"item":"__phi_kiosk__"})")
                  .c_str());
  Settle();
  EXPECT_EQ((Kiosks{{100, kToAsk}}), instances_.kiosks);
}

// The chooser shows before the window goes to the Incognito Space, whichever
// link came first.
TEST_F(ExternalLinksTest, TheChooserComesBeforeTheIncognitoSpace) {
  Start();
  Hand({kToIncognito, kToAsk});
  EXPECT_EQ(Choosers(), 1);
  EXPECT_TRUE(instances_.kiosks.empty());
}

// A window that waits for its Browser cannot ask; another one does.
TEST_F(ExternalLinksTest, AWindowWithoutABrowserLeavesTheChooserToAnother) {
  Start();
  const ShellId second = framework_.ChromiumBrowser(300);
  Settle();
  controller_.OnOverlayReady(second);
  controller_.OnShellPageReady(second);
  Settle();
  Key(second, 300, kVk1 + 2, kCtrl);  // s3, whose Browser is asked for.
  Hand({kToAsk});
  EXPECT_EQ(Choosers(), 1);
  EXPECT_EQ(port_.posts.back().shell, first_);
}

// Of two windows the one that shows the Incognito Space takes the page.
TEST_F(ExternalLinksTest, AnIncognitoLinkGoesToTheWindowThatShowsTheSpace) {
  Start();
  ShowIncognitoSpace(100);
  const ShellId second = framework_.ChromiumBrowser(300);
  Settle();
  controller_.OnShellPageReady(second);
  Settle();
  tabs_.calls.clear();
  Hand({kToIncognito});
  EXPECT_EQ((Strings{OpenIn(500, kToIncognito)}), Opens());
  EXPECT_EQ(CurrentOf(second), "default-space");
  EXPECT_EQ(host_.shows.back(), first_);
}

// With only an incognito window the order of the links is kept.
TEST_F(ExternalLinksTest, AnAskWithoutAWindowWaitsItsTurn) {
  Start();
  framework_.Create({.window = 700, .standalone_incognito = true});
  Settle();
  CloseMainWindow();
  instances_.routes[kToAsk] = R"({"kind":"ask","spaceId":"__phi_kiosk__"})";
  Hand({kNoRule, kToAsk});
  EXPECT_EQ((Strings{std::string("Default ") + kNoRule}), Requests());
  Finish(1, "Default");
  EXPECT_EQ((Strings{std::string("Default ") + kNoRule,
                     std::string("Default ") + kToAsk}),
            Requests());
}

// Each link by itself and once: two equal ones make two Kiosks. The chooser
// and the Incognito tab come first, the Kiosks after them in their order.
TEST_F(ExternalLinksTest, AMixedBatchOpensEachLinkOnce) {
  Start();
  Hand({kNoRule, kToAsk, kToS2, kNoRule, "file:///tmp/page.html"});
  EXPECT_EQ((Kiosks{{100, kNoRule},
                    {100, kToS2},
                    {100, kNoRule},
                    {100, "file:///tmp/page.html"}}),
            instances_.kiosks);
  EXPECT_EQ(Choosers(), 1);
  EXPECT_TRUE(Opens().empty());
}

// --- The profile of a link without a rule -----------------------------------

TEST_F(ExternalLinksTest, AnIncognitoSpaceShownGivesTheSpaceBeforeIt) {
  Start();
  Key(first_, 100, kVk1 + 1, kCtrl);
  Arrives(150);
  ShowIncognitoSpace(150);
  ASSERT_EQ(CurrentOf(first_), kFirst);
  Hand({kNoRule});
  // Never the Incognito Browser.
  ASSERT_EQ(instances_.kiosks.size(), 1u);
  EXPECT_TRUE(instances_.kiosks[0].first == 100 ||
              instances_.kiosks[0].first == 150);
  // No Kiosk there: the tab goes to that Space.
  instances_.kiosk_answer = false;
  tabs_.calls.clear();
  Hand({kNoRule});
  EXPECT_EQ((Strings{OpenIn(150, kNoRule)}), Opens());
}

// Only an incognito Phi window is open: the default Space's profile, which
// has no Browser.
TEST_F(ExternalLinksTest, WithOnlyIncognitoWindowsTheDefaultSpaceDecides) {
  Start();
  framework_.Create({.window = 700, .standalone_incognito = true});
  Settle();
  CloseMainWindow();
  Hand({kNoRule});
  EXPECT_TRUE(instances_.kiosks.empty());
  EXPECT_EQ((Strings{std::string("Default ") + kNoRule}), Requests());
}

// --- What is not taken ------------------------------------------------------

TEST_F(ExternalLinksTest, WithTheSwitchOffNoLinkIsTaken) {
  Start();
  controller_.SetExternalLinksInKiosk(false);
  for (const char* url :
       {kNoRule, kToKiosk, kToS2, kToIncognito, kToAsk, kToS3}) {
    EXPECT_FALSE(Take({url})) << url;
  }
  Settle();
  EXPECT_TRUE(instances_.kiosks.empty());
  EXPECT_TRUE(instances_.resolved.empty());
  EXPECT_TRUE(Requests().empty());
  EXPECT_TRUE(Opens().empty());
}

TEST_F(ExternalLinksTest, AColdStartIsNotTaken) {
  Start();
  EXPECT_FALSE(Take({kNoRule}, /*cold_start=*/true));
}

TEST_F(ExternalLinksTest, AnEmptyCallIsNotTaken) {
  Start();
  EXPECT_FALSE(Take({}));
}

TEST_F(ExternalLinksTest, ThereIsNothingToTakeThemBeforeTheFirstWindow) {
  EXPECT_FALSE(Take({kNoRule}));
}

TEST_F(ExternalLinksTest, BehindTheLoginGateNothingIsTaken) {
  Start();
  gate_.open = false;
  EXPECT_FALSE(Take({kNoRule}));
}

TEST_F(ExternalLinksTest, WithTheLastWindowClosingNothingIsTaken) {
  Start();
  controller_.OnShellCloseRequested(first_);
  EXPECT_FALSE(Take({kNoRule}));
}

TEST_F(ExternalLinksTest, DuringAQuitNothingIsTaken) {
  Start();
  host_.quit_in_progress = true;
  EXPECT_FALSE(Take({kNoRule}));
}

// --- What changed before the task ran ---------------------------------------

// The links are the client's by then, so they open: as with the switch off.
TEST_F(ExternalLinksTest, TheSwitchTurnedOffBeforeTheTaskOpensTabs) {
  Start();
  EXPECT_TRUE(Take({kNoRule, kToS2}));
  controller_.SetExternalLinksInKiosk(false);
  Settle();
  Arrives(150);
  EXPECT_TRUE(instances_.kiosks.empty());
  EXPECT_EQ((Strings{OpenIn(100, kNoRule), OpenIn(150, kToS2)}), Opens());
}

TEST_F(ExternalLinksTest, TheGateShutBeforeTheTaskDropsThem) {
  Start();
  EXPECT_TRUE(Take({kNoRule, kToAsk}));
  gate_.open = false;
  testing::internal::CaptureStderr();
  Settle();
  const std::string log = testing::internal::GetCapturedStderr();
  EXPECT_TRUE(instances_.kiosks.empty());
  EXPECT_TRUE(Opens().empty());
  EXPECT_EQ(Choosers(), 0);
  EXPECT_NE(log.find("2 links"), std::string::npos) << log;
  EXPECT_EQ(log.find("localhost"), std::string::npos) << log;
}

TEST_F(ExternalLinksTest, AQuitBeforeTheTaskDropsThem) {
  Start();
  EXPECT_TRUE(Take({kNoRule}));
  host_.quit_in_progress = true;
  Settle();
  EXPECT_TRUE(instances_.kiosks.empty());
  EXPECT_TRUE(Opens().empty());
}

// The rules are read when the task runs: the other account's by then.
TEST_F(ExternalLinksTest, TheRulesOfTheMomentDecide) {
  Start();
  EXPECT_TRUE(Take({kNoRule}));
  instances_.routes[kNoRule] = R"({"kind":"space","spaceId":"s2"})";
  Settle();
  ASSERT_EQ(made_.size(), 1u);
  EXPECT_EQ(Offered(made_[0]), "s2");
}

// --- A profile that has no window -------------------------------------------

TEST_F(ExternalLinksTest, ASpaceWhoseProfileHasNoWindowIsRequested) {
  Start();
  Hand({kToS3});
  EXPECT_TRUE(instances_.kiosks.empty());
  EXPECT_EQ((Strings{std::string("Work ") + kToS3}), Requests());
  Finish(1, "Work");
  ASSERT_EQ(made_.size(), 1u);
  EXPECT_EQ(Offered(made_[0]), "s3");
  EXPECT_TRUE(Opens().empty());
}

// One request at a time: the next goes out when the last one has finished.
TEST_F(ExternalLinksTest, MoreLinksForOneProfileGoOneAfterAnother) {
  Start();
  const std::string first = std::string(kToS3) + "?1";
  const std::string second = std::string(kToS3) + "?2";
  const std::string third = std::string(kToS3) + "?3";
  for (const std::string& url : {first, second, third}) {
    instances_.routes[url] = R"({"kind":"space","spaceId":"s3"})";
  }
  Hand({first, second});
  EXPECT_EQ((Strings{"Work " + first}), Requests());
  Hand({third});  // A later batch waits behind them.
  EXPECT_EQ((Strings{"Work " + first}), Requests());
  Finish(1, "Work");
  EXPECT_EQ((Strings{"Work " + first, "Work " + second}), Requests());
  Finish(2, "Work");
  EXPECT_EQ((Strings{"Work " + first, "Work " + second, "Work " + third}),
            Requests());
  Finish(3, "Work");
  EXPECT_EQ(made_.size(), 3u);
  EXPECT_EQ(Requests().size(), 3u);
  EXPECT_TRUE(Opens().empty());
}

// A link for another profile does not wait for it.
TEST_F(ExternalLinksTest, AnotherProfilesLinkDoesNotWait) {
  Start();
  Hand({kToS3, kNoRule});
  EXPECT_EQ(Requests().size(), 1u);
  EXPECT_EQ((Kiosks{{100, kNoRule}}), instances_.kiosks);
}

// The request fails: what waits for the profile opens as tabs in its Space,
// in order, and nothing is asked for again.
TEST_F(ExternalLinksTest, AFailureInTheMiddleOpensTheRestAsTabs) {
  Start();
  const std::string second = std::string(kToS3) + "?2";
  const std::string third = std::string(kToS3) + "?3";
  instances_.routes[second] = R"({"kind":"space","spaceId":"s3"})";
  instances_.routes[third] = R"({"kind":"space","spaceId":"s3"})";
  Hand({kToS3, second, third});
  Finish(1, "Work");
  Finish(2, nullptr);
  EXPECT_EQ(Requests().size(), 2u);
  EXPECT_EQ(CurrentOf(first_), "s3");
  tabs_.windows[160] = ThreeTabs();
  framework_.RequestedBrowser(160, instances_.next_token - 1, "Work");
  Settle();
  EXPECT_EQ((Strings{OpenIn(160, second.c_str()), OpenIn(160, third.c_str())}),
            Opens());
  EXPECT_EQ(made_.size(), 1u);
  // The next link starts over.
  Hand({kToS3});
  EXPECT_EQ(instances_.kiosks.back(), (Kiosks::value_type{160, kToS3}));
}

TEST_F(ExternalLinksTest, ARefusedRequestOpensATabInTheSpace) {
  Start();
  host_.next_kiosk_request = 0;
  Hand({kToS3});
  EXPECT_EQ(CurrentOf(first_), "s3");
  tabs_.windows[160] = ThreeTabs();
  framework_.RequestedBrowser(160, instances_.next_token - 1, "Work");
  Settle();
  EXPECT_EQ((Strings{OpenIn(160, kToS3)}), Opens());
}

// Another account: its windows are not the ones these links were for.
TEST_F(ExternalLinksTest, AnAccountChangeEmptiesTheQueue) {
  Start();
  const std::string again = std::string(kToS3) + "#again";
  instances_.routes[again] = R"({"kind":"space","spaceId":"s3"})";
  Hand({kToS3, again});
  GuardedSource other;
  other.spaces = source_.spaces;
  controller_.SetSpaces(&other, &instances_);
  EXPECT_FALSE(controller_.CanContinueKioskRequest(1));
  testing::internal::CaptureStderr();
  Finish(1, nullptr);
  const std::string log = testing::internal::GetCapturedStderr();
  EXPECT_EQ(log.find("localhost"), std::string::npos) << log;
  EXPECT_EQ(Requests().size(), 1u);
  EXPECT_TRUE(Opens().empty());
  controller_.SetSpaces(&source_, &instances_);
}

// A Kiosk that was made after all for the account before is closed again.
TEST_F(ExternalLinksTest, AKioskOfTheAccountBeforeIsClosed) {
  Start();
  Hand({kToS3});
  ASSERT_TRUE(controller_.CanContinueKioskRequest(1));
  const int64_t browser = MakeKiosk("Work");
  GuardedSource other;
  other.spaces = source_.spaces;
  controller_.SetSpaces(&other, &instances_);
  controller_.OnKioskRequestFinished(1, browser);
  Settle();
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{kiosk_shells_[browser]});
  EXPECT_TRUE(Opens().empty());
  controller_.SetSpaces(&source_, &instances_);
}

TEST_F(ExternalLinksTest, AQuitEmptiesTheQueue) {
  Start();
  Hand({kToS3, kToS3});
  host_.quit_in_progress = true;
  EXPECT_FALSE(controller_.CanContinueKioskRequest(1));
  Finish(1, nullptr);
  EXPECT_EQ(Requests().size(), 1u);
  EXPECT_TRUE(Opens().empty());
  // The user stayed after all: nothing of it comes back.
  host_.quit_in_progress = false;
  Settle();
  EXPECT_EQ(Requests().size(), 1u);
  EXPECT_TRUE(Opens().empty());
}

// The last main window goes while the profile loads: no Kiosk comes after it.
TEST_F(ExternalLinksTest, NoKioskComesAfterTheLastWindowClosed) {
  Start();
  Hand({kToS3});
  EXPECT_TRUE(controller_.CanContinueKioskRequest(1));
  controller_.OnShellCloseRequested(first_);
  EXPECT_FALSE(controller_.CanContinueKioskRequest(1));
  // Nor a tab, which would keep the window open.
  const size_t browsers = instances_.requested_profiles.size();
  Finish(1, nullptr);
  EXPECT_TRUE(Opens().empty());
  EXPECT_EQ(instances_.requested_profiles.size(), browsers);
  EXPECT_EQ(CurrentOf(first_), "default-space");
}

TEST_F(ExternalLinksTest, ARequestEndsWhenItsProfileIsGone) {
  Start();
  Hand({kToS3});
  controller_.SetProfiles({{"Default", "Personal", true}});
  EXPECT_FALSE(controller_.CanContinueKioskRequest(1));
}

// The same account's store opened again: the request ends, and its page is
// asked for again, before the ones behind it.
TEST_F(ExternalLinksTest, AReplacedStoreAsksAgainInOrder) {
  Start();
  const std::string second = std::string(kToS3) + "?2";
  instances_.routes[second] = R"({"kind":"space","spaceId":"s3"})";
  Hand({kToS3, second});
  controller_.ReplaceStore(&source_);
  EXPECT_FALSE(controller_.CanContinueKioskRequest(1));
  Finish(1, nullptr);
  EXPECT_EQ(
      (Strings{std::string("Work ") + kToS3, std::string("Work ") + kToS3}),
      Requests());
  Finish(2, "Work");
  EXPECT_EQ(Requests().back(), "Work " + second);
  EXPECT_TRUE(Opens().empty());
  EXPECT_EQ(CurrentOf(first_), "default-space");
}

// A target that is no stored Space, an agent's for one: nothing is asked of
// the framework for it and the link is dropped.
TEST_F(ExternalLinksTest, ATargetThatIsNoStoredSpaceIsNeverRequested) {
  Start();
  instances_.routes[kToS3] = R"({"kind":"space","spaceId":"agentspace-1"})";
  Hand({kToS3});
  EXPECT_TRUE(Requests().empty());
  EXPECT_TRUE(instances_.kiosks.empty());
  EXPECT_TRUE(Opens().empty());
}

// The only window, an incognito one, closed before the task ran.
TEST_F(ExternalLinksTest, AnIncognitoLinkWithoutAWindowSaysThatItIsDropped) {
  Start();
  framework_.Create({.window = 700, .standalone_incognito = true});
  Settle();
  const ShellId incognito = host_.shows.back();
  CloseMainWindow();
  tabs_.calls.clear();
  Hand({kToIncognito});
  EXPECT_EQ((Strings{OpenIn(700, kToIncognito)}), Opens());
  tabs_.calls.clear();
  EXPECT_TRUE(Take({kToIncognito}));
  controller_.OnBrowserWindowClosing(700);
  controller_.OnShellClosed(incognito);
  testing::internal::CaptureStderr();
  Settle();
  const std::string log = testing::internal::GetCapturedStderr();
  EXPECT_TRUE(Opens().empty());
  EXPECT_NE(log.find("dropped"), std::string::npos) << log;
  EXPECT_EQ(log.find("localhost"), std::string::npos) << log;
}

// --- No Kiosk can be made ---------------------------------------------------

TEST_F(ExternalLinksTest, AKioskThatIsNotMadeOpensATabInTheRulesSpace) {
  Start();
  instances_.kiosk_answer = false;
  Hand({kToS2});
  EXPECT_EQ(instances_.kiosks.size(), 1u);
  EXPECT_EQ(CurrentOf(first_), "s2");
  Arrives(150);
  EXPECT_EQ((Strings{OpenIn(150, kToS2)}), Opens());
  EXPECT_EQ(host_.shows.back(), first_);
}

TEST_F(ExternalLinksTest, WithoutARuleTheTabOpensInTheShownSpace) {
  Start();
  instances_.kiosk_answer = false;
  Hand({kNoRule, kToKiosk});
  EXPECT_EQ((Strings{OpenIn(100, kNoRule), OpenIn(100, kToKiosk)}), Opens());
  EXPECT_EQ(host_.shows.back(), first_);
}

// Never another identity: the link is dropped with a line that says so.
TEST_F(ExternalLinksTest, ARuleOfASpaceThatIsGoneDropsTheLink) {
  Start();
  instances_.routes[kToS2] = R"({"kind":"space","spaceId":"gone"})";
  testing::internal::CaptureStderr();
  Hand({kToS2});
  const std::string log = testing::internal::GetCapturedStderr();
  EXPECT_TRUE(instances_.kiosks.empty());
  EXPECT_TRUE(Requests().empty());
  EXPECT_TRUE(Opens().empty());
  EXPECT_NE(log.find("dropped"), std::string::npos) << log;
  EXPECT_EQ(log.find("localhost"), std::string::npos) << log;
}

// --- The chooser without a window -------------------------------------------

// Only an incognito Phi window is left, which shows no chooser: the rule's
// target decides (Mac AppController.swift:1753-1785).
TEST_F(ExternalLinksTest, AnAskForKioskWithoutAWindowOpensAKiosk) {
  Start();
  framework_.Create({.window = 700, .standalone_incognito = true});
  Settle();
  CloseMainWindow();
  const size_t browsers = instances_.requested_profiles.size();
  // One that arrives inside Phi, and one from another program.
  controller_.AskSpaceForUrl(kNoRule, "__phi_kiosk__", 999, false);
  Settle();
  EXPECT_EQ((Strings{std::string("Default ") + kNoRule}), Requests());
  Finish(1, "Default");
  instances_.routes[kToAsk] = R"({"kind":"ask","spaceId":"__phi_kiosk__"})";
  Hand({kToAsk});
  EXPECT_EQ((Strings{std::string("Default ") + kNoRule,
                     std::string("Default ") + kToAsk}),
            Requests());
  EXPECT_EQ(Choosers(), 0);
  EXPECT_EQ(instances_.requested_profiles.size(), browsers);
}

TEST_F(ExternalLinksTest, AnAskForASpaceWithoutAWindowOpensThatSpace) {
  Start();
  framework_.Create({.window = 700, .standalone_incognito = true});
  Settle();
  CloseMainWindow();
  Hand({kToAsk});
  Arrives(800);
  EXPECT_EQ((Strings{OpenIn(800, kToAsk)}), Opens());
  EXPECT_TRUE(Requests().empty());
}

// ... and that Kiosk cannot be made either: a tab, never a dropped link.
TEST_F(ExternalLinksTest, AnAskForKioskThatFailsOpensATabInTheDefaultSpace) {
  Start();
  framework_.Create({.window = 700, .standalone_incognito = true});
  Settle();
  CloseMainWindow();
  controller_.AskSpaceForUrl(kNoRule, "__phi_kiosk__", 999, false);
  Settle();
  Finish(1, nullptr);
  Arrives(800);
  EXPECT_EQ((Strings{OpenIn(800, kNoRule)}), Opens());
}

// --- The keys the Kiosk toolbar's tooltips name ----------------------------

// The slice carries the key text of Copy URL, of the primary button's command
// and of the Space list's, as the menus and the Shortcuts pane write them
// (Mac draws the key of each command beside the title of its tooltip,
// CommandShortcutTooltipContent.swift:9-43).
TEST_F(ExternalLinksTest, TheKioskSliceNamesTheKeysOfItsTooltips) {
  Start();
  Hand({kNoRule});
  ASSERT_EQ(made_.size(), 1u);
  controller_.OnShellPageReady(kiosk_shells_[made_[0]]);
  // Copy URL has no key by default (the main window says the same).
  EXPECT_EQ(KeysPosted(made_[0]), (std::map<std::string, std::string>{
                                      {"copy_url", ""},
                                      {"open_in_space", "Ctrl+O"},
                                      {"choose_space", "Ctrl+Shift+O"}}));
}

// An Incognito page has no Space buttons, but its Copy URL button stays.
TEST_F(ExternalLinksTest, TheKioskSliceOfAnIncognitoPageNamesTheKeysToo) {
  Start();
  const int64_t browser = MakeKiosk("Default", /*off_the_record=*/true);
  controller_.OnShellPageReady(kiosk_shells_[browser]);
  ShortcutOverride custom;
  custom.kind = ShortcutOverride::Kind::kCustom;
  custom.key = {'U',
                phi_framework::kShellKeyCtrl | phi_framework::kShellKeyShift};
  controller_.SetShortcutOverrides({{kCommandIdCopyUrl, custom}});
  const auto keys = KeysPosted(browser);
  EXPECT_EQ(keys.at("copy_url"), "Ctrl+Shift+U");
  EXPECT_EQ(keys.at("open_in_space"), "Ctrl+O");
}

// A key changed in Settings reaches a Kiosk that is open already, a custom
// key in the text the pane shows, a removed key as no text, and "reset to
// default" brings the default text back.
TEST_F(ExternalLinksTest, AChangedKeyReachesAnOpenKioskAtOnce) {
  Start();
  Hand({kNoRule});
  ASSERT_EQ(made_.size(), 1u);
  const int64_t kiosk = made_[0];
  controller_.OnShellPageReady(kiosk_shells_[kiosk]);
  const size_t sent = KioskSlicesSent(kiosk);

  ShortcutOverride custom;
  custom.kind = ShortcutOverride::Kind::kCustom;
  custom.key = {'K',
                phi_framework::kShellKeyCtrl | phi_framework::kShellKeyAlt};
  controller_.SetShortcutOverrides(
      {{kCommandIdKioskOpenInSpace, custom}, {kCommandIdCopyUrl, custom}});
  EXPECT_EQ(KioskSlicesSent(kiosk), sent + 1);
  EXPECT_EQ(KeysPosted(kiosk), (std::map<std::string, std::string>{
                                   {"copy_url", "Ctrl+Alt+K"},
                                   {"open_in_space", "Ctrl+Alt+K"},
                                   {"choose_space", "Ctrl+Shift+O"}}));

  // Disabled: no text, so the page shows the plain title.
  ShortcutOverride off;
  controller_.SetShortcutOverrides({{kCommandIdKioskChooseSpace, off}});
  EXPECT_EQ(KeysPosted(kiosk),
            (std::map<std::string, std::string>{{"copy_url", ""},
                                                {"open_in_space", "Ctrl+O"},
                                                {"choose_space", ""}}));

  // Reset to default.
  controller_.SetShortcutOverrides({});
  EXPECT_EQ(KeysPosted(kiosk)["choose_space"], "Ctrl+Shift+O");
  // The same keys again send nothing more.
  const size_t again = KioskSlicesSent(kiosk);
  controller_.SetShortcutOverrides({});
  EXPECT_EQ(KioskSlicesSent(kiosk), again);
}

}  // namespace
}  // namespace phi_client::incognito_space_test
