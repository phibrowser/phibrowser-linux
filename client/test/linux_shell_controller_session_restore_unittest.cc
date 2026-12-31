// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// Session restore: every Phi window on screen at quit comes back showing its
// Space, from
// the record the client keeps (Mac slotsRestoreSnapshot). The plan is not
// armed: every Browser of the last session arrives, with its previous id as
// `restored_from` (as measured).

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "chrome/browser/phinomenon/phi_framework/phi_framework_api.h"
#include "chrome/browser/phinomenon/phi_framework/phi_linux_shell_api.h"
#include "client/linux_shell_controller.h"
#include "client/session_restore/restore_record.h"
#include "client/test/fake_command_host.h"
#include "client/test/fake_shell_host.h"
#include "client/test/fake_space_host.h"
#include "client/test/framework_driver.h"
#include "client/test/overlay_message.h"
#include "gtest/gtest.h"

namespace phi_client {
namespace {

using phi_framework::ShellId;
using session_restore::RestoreEntry;
using session_restore::RestoreRecord;

constexpr int32_t kVkDigit1 = 0x31;
constexpr int32_t kVkQ = 0x51;
constexpr int32_t kVkF11 = 0x7A;
// A modifier key pressed by itself, as Chromium codes it on Linux (X11:
// ui/events/keycodes/keyboard_code_conversion_x.cc; Wayland:
// ui/events/keycodes/dom_us_layout_data.h kDomKeyToKeyboardCodeMap).
constexpr int32_t kVkShift = 0x10;
constexpr int32_t kVkControl = 0x11;
constexpr int32_t kVkAlt = 0x12;

RestoreEntry Entry(std::map<int64_t, std::string> map,
                   std::string active,
                   bool landing = false) {
  RestoreEntry entry;
  entry.window_map = std::move(map);
  entry.active_space = std::move(active);
  entry.landing = landing;
  return entry;
}

class SessionRestoreTest : public testing::Test {
 protected:
  SessionRestoreTest() : controller_(&host_, &NoResource, 10, 7) {
    source_.spaces = {Space("default-space"), Space("s2"), Space("s3"),
                      Space("w1", "Profile 1")};
    source_.last_active = "s3";
    controller_.SetSpaces(&source_, &instances_);
    controller_.SetCommandHost(&commands_);
  }
  void TearDown() override { host_.RunTasks(); }

  // The account's first window opens (OnProfileLoaded).
  ShellId Open() {
    controller_.OnProfileLoaded();
    return host_.shows.empty() ? 0 : host_.shows[0];
  }
  // The user presses Ctrl+`vk` in `window`'s page.
  void Key(int64_t window, int32_t vk) {
    bool handled = false;
    controller_.OnPageKey(window, vk, /*ctrl=*/true, /*shift=*/false,
                          /*alt=*/false, &handled);
    EXPECT_TRUE(handled);
    host_.RunTasks();
  }
  // The user's quit: Ctrl+Q asks, Ctrl+Q again confirms.
  void QuitChord(int64_t window) {
    Key(window, kVkQ);
    Key(window, kVkQ);
  }
  // The modifier `vk` pressed by itself in `window`'s page and left by the
  // page: it comes with its own modifier bit (SR-K measured vk=0x11 mods=1
  // for Ctrl) and is no shortcut.
  void BareModifierFromPage(int64_t window, int32_t vk) {
    bool handled = false;
    controller_.OnPageKey(window, vk, /*ctrl=*/vk == kVkControl,
                          /*shift=*/vk == kVkShift, /*alt=*/vk == kVkAlt,
                          &handled);
    EXPECT_FALSE(handled);
    host_.RunTasks();
  }
  // The shell page of `shell` sends `json`.
  void Page(ShellId shell, const std::string& json) {
    controller_.OnShellPageMessage(shell, json.c_str());
    host_.RunTasks();
  }
  // The Space `shell` shows: the "current" member of the last spaces slice
  // posted to it, once its page is ready (which sends the whole state).
  std::string CurrentPostedTo(ShellId shell) {
    controller_.OnShellPageReady(shell);
    for (size_t i = host_.posts.size(); i-- > 0;) {
      const FakeShellHost::Post& post = host_.posts[i];
      size_t at = post.json.find("\"current\":\"");
      if (post.shell == shell &&
          post.json.find("\"spaces\"") != std::string::npos &&
          at != std::string::npos) {
        at += 11;
        return post.json.substr(at, post.json.find('"', at) - at);
      }
    }
    return "<none>";
  }
  // The window the last PresentInstance in `shell` named.
  int64_t PresentedIn(ShellId shell) {
    for (size_t i = host_.presents.size(); i-- > 0;) {
      if (host_.presents[i].shell == shell) {
        return host_.presents[i].window;
      }
    }
    return 0;
  }
  std::string BoundSpace(int64_t window) {
    for (const auto& [id, space] : instances_.bound) {
      if (id == window) {
        return space;
      }
    }
    return "<none>";
  }
  // Two Phi windows at the last quit: W1 showed s2 with a Default-space
  // sibling and had the keyboard; W2 showed s3.
  void TwoWindowRecord() {
    source_.record = {
        Entry({{7, "s2"}, {8, "default-space"}}, "s2", /*landing=*/true),
        Entry({{9, "s3"}}, "s3")};
  }
  // The restore of TwoWindowRecord, W2's Browser first (the order the
  // framework replays in is its own).
  void RestoreTwoWindows() {
    TwoWindowRecord();
    first_ = Open();
    second_ = framework_.SessionRestoredBrowser(100, 9);
    framework_.SessionRestoredBrowser(200, 7);
    framework_.SessionRestoredBrowser(300, 8);
    host_.RunTasks();
  }

  ShellId ShowKiosk(int64_t id, const char* profile = "Default") {
    const auto shell =
        framework_.Create({.window = id,
                           .kind = phi_framework::WindowKind::kKiosk,
                           .profile = profile});
    EXPECT_NE(shell, 0);
    phi_framework::WindowSnapshotView view;
    view.window = phi_framework::WindowId{id};
    phi_framework::TabSnapshotView tab;
    tab.active = true;
    view.tabs = &tab;
    view.tab_count = 1;
    controller_.OnWindowChanged(view, phi_framework::WindowChangeReason::kTabs);
    return shell;
  }

  int64_t Prepare(int64_t id, std::vector<int64_t>& results) {
    return controller_.PrepareKioskReplacement(
        id, {"Work", "", "preferred"},
        [&results](int64_t window) { results.push_back(window); });
  }

  FakeShellHost host_;
  FakeSpaceSource source_;
  FakeInstanceHost instances_;
  FakeCommandHost commands_;
  LinuxShellController controller_;
  FrameworkDriver framework_{&controller_, &host_};
  ShellId first_ = 0;
  ShellId second_ = 0;
};

// Mac: BrowserWindowControllersManager.swift:510-512,534-543. The
// Kiosk has its own controller and never occupies a restored Space slot.
TEST_F(SessionRestoreTest, KioskNeverTakesARestoreSlot) {
  RestoreTwoWindows();
  const auto bindings = instances_.bound;
  const auto shown = host_.shows;
  const ShellId kiosk = framework_.Create(
      {.window = 400, .kind = phi_framework::WindowKind::kKiosk});
  ASSERT_NE(kiosk, 0);
  EXPECT_NE(kiosk, first_);
  EXPECT_NE(kiosk, second_);
  EXPECT_EQ(host_.kinds[kiosk], 4);
  EXPECT_EQ(instances_.bound, bindings);
  EXPECT_EQ(instances_.marked, std::vector<int64_t>{400});
  EXPECT_EQ(host_.shows, shown);
  EXPECT_EQ(PresentedIn(kiosk), 400);
  EXPECT_EQ(PresentedIn(first_), 200);
  EXPECT_EQ(PresentedIn(second_), 100);
  QuitChord(200);
  EXPECT_EQ(source_.record.size(), 2u);
  EXPECT_EQ(BoundSpace(400), "<none>");
}

TEST_F(SessionRestoreTest, KioskProfileAdmission) {
  RestoreTwoWindows();
  controller_.SetProfiles(
      {{"Default", "Personal", true}, {"Work", "Work", true}});
  ASSERT_NE(framework_.Create(
                {.window = 400, .kind = phi_framework::WindowKind::kKiosk}),
            0);
  phi_framework::WindowSnapshotView view;
  view.window = phi_framework::WindowId{400};
  phi_framework::TabSnapshotView tab;
  tab.active = true;
  view.tabs = &tab;
  view.tab_count = 1;
  controller_.OnWindowChanged(view, phi_framework::WindowChangeReason::kTabs);
  EXPECT_GT(controller_.PrepareKioskReplacement(400, {"Work", "", ""},
                                                [](int64_t) {}),
            0);
}

TEST_F(SessionRestoreTest, KioskProfileReverseAndReentry) {
  RestoreTwoWindows();
  controller_.SetProfiles({{"Work", "Work", false}});
  ShowKiosk(400);
  ShowKiosk(401);
  std::vector<int64_t> results;
  const auto a = Prepare(400, results);
  const auto b = Prepare(401, results);
  ASSERT_GT(a, 0);
  ASSERT_GT(b, a);
  EXPECT_EQ(Prepare(400, results), 0);
  ASSERT_EQ(host_.kiosk_requests.size(), 2u);
  EXPECT_EQ(host_.kiosk_requests.front().url, "about:blank");
  EXPECT_EQ(host_.kiosk_requests.back().source, 401);
  EXPECT_TRUE(controller_.CanContinueKioskRequest(a));
  EXPECT_TRUE(controller_.CanContinueKioskRequest(b));
  ShowKiosk(410, "Work");
  ShowKiosk(411, "Work");
  controller_.OnKioskRequestFinished(b, 411);
  controller_.OnKioskRequestFinished(b, 410);
  controller_.OnKioskRequestFinished(a, 410);
  EXPECT_EQ(results, (std::vector<int64_t>{411, 410}));
  EXPECT_FALSE(controller_.CanContinueKioskRequest(b));
  EXPECT_TRUE(host_.close_requests.empty());
}

TEST_F(SessionRestoreTest, KioskProfileStoreChangedBeforeAndAfterCreation) {
  RestoreTwoWindows();
  controller_.SetProfiles({{"Work", "Work", true}});
  ShowKiosk(400);
  std::vector<int64_t> results;
  auto a = Prepare(400, results);
  ASSERT_GT(a, 0);
  ASSERT_TRUE(controller_.CanContinueKioskRequest(a));
  controller_.ReplaceStore(&source_);
  EXPECT_FALSE(controller_.CanContinueKioskRequest(a));
  controller_.OnKioskRequestFinished(a, 0);
  auto b = Prepare(400, results);
  ASSERT_GT(b, a);
  auto old = ShowKiosk(410, "Work");
  controller_.ReplaceStore(&source_);
  EXPECT_FALSE(controller_.CanContinueKioskRequest(b));
  controller_.OnKioskRequestFinished(b, 410);
  auto retry = Prepare(400, results);
  ASSERT_GT(retry, b);
  ShowKiosk(411, "Work");
  controller_.OnKioskRequestFinished(b, 411);
  EXPECT_TRUE(controller_.CanContinueKioskRequest(retry));
  controller_.OnKioskRequestFinished(retry, 411);
  EXPECT_EQ(results, (std::vector<int64_t>{0, 0, 411}));
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{old});
}

TEST_F(SessionRestoreTest, KioskProfileRechecksIdentityAndClose) {
  RestoreTwoWindows();
  controller_.SetProfiles({{"Work", "Work", true}});
  const auto shell = ShowKiosk(400);
  std::vector<int64_t> results;
  const auto id = Prepare(400, results);
  ASSERT_GT(id, 0);
  controller_.SetProfiles({});
  EXPECT_FALSE(controller_.CanContinueKioskRequest(id));
  controller_.OnKioskRequestFinished(id, 0);
  controller_.SetProfiles({{"Work", "Work", true}});
  controller_.OnShellFrame(shell, phi_framework::kShellFrameFullscreen, "");
  EXPECT_EQ(Prepare(400, results), 0);
  controller_.OnShellFrame(shell, 0, "");
  const auto retry = Prepare(400, results);
  ASSERT_GT(retry, id);
  const auto other = ShowKiosk(410, "Work");
  controller_.OnBrowserWindowClosing(400);
  EXPECT_FALSE(controller_.CanContinueKioskRequest(retry));
  controller_.OnKioskRequestFinished(retry, 410);
  EXPECT_EQ(results, (std::vector<int64_t>{0, 0}));
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{other});
}

TEST_F(SessionRestoreTest, KioskProfileNoForeignOrDeadClose) {
  RestoreTwoWindows();
  controller_.SetProfiles({{"Work", "Work", true}});
  ShowKiosk(400);
  ShowKiosk(401, "Work");
  std::vector<int64_t> results;
  host_.next_kiosk_request = 0;
  EXPECT_EQ(Prepare(400, results), 0);
  EXPECT_TRUE(results.empty());
  host_.next_kiosk_request = 3;
  auto id = Prepare(400, results);
  ASSERT_GT(id, 0);
  controller_.OnKioskRequestFinished(id, 401);
  id = Prepare(400, results);
  ASSERT_GT(id, 0);
  ShowKiosk(410, "Work");
  controller_.OnBrowserWindowClosing(410);
  controller_.OnKioskRequestFinished(id, 410);
  EXPECT_EQ(results, (std::vector<int64_t>{0, 0}));
  EXPECT_TRUE(host_.close_requests.empty());
}

TEST_F(SessionRestoreTest, KioskProfileNewAccountAndQuit) {
  RestoreTwoWindows();
  controller_.SetProfiles({{"Work", "Work", true}});
  ShowKiosk(400);
  std::vector<int64_t> results;
  auto id = Prepare(400, results);
  ASSERT_GT(id, 0);
  FakeSpaceSource other;
  controller_.SetSpaces(&other, &instances_);
  EXPECT_FALSE(controller_.CanContinueKioskRequest(id));
  controller_.OnKioskRequestFinished(id, 0);
  controller_.SetSpaces(&source_, &instances_);
  id = Prepare(400, results);
  ASSERT_GT(id, 0);
  host_.quit_in_progress = true;
  EXPECT_FALSE(controller_.CanContinueKioskRequest(id));
  controller_.OnKioskRequestFinished(id, 0);
  EXPECT_EQ(Prepare(400, results), 0);
  host_.quit_in_progress = false;
  EXPECT_GT(Prepare(400, results), id);
  EXPECT_TRUE(host_.close_requests.empty());
}

// Linux shell rules 12-19 and 70: presentation can re-enter, a veto
// leaves the same window usable and a later retry can complete.
TEST_F(SessionRestoreTest, KioskWaitsForItsFirstTabAndSurvivesACancel) {
  RestoreTwoWindows();
  bool handled = false;
  host_.on_present = [&](ShellId, int64_t id) {
    controller_.OnHostedWindowShow(id, true, &handled);
  };
  const ShellId kiosk = framework_.Create(
      {.window = 400, .kind = phi_framework::WindowKind::kKiosk});
  ASSERT_NE(kiosk, 0);
  EXPECT_TRUE(handled);
  phi_framework::WindowSnapshotView view;
  view.window = phi_framework::WindowId{400};
  controller_.OnWindowChanged(view, phi_framework::WindowChangeReason::kTabs);
  EXPECT_EQ(host_.shows.size(), 2u);
  phi_framework::TabSnapshotView tab;
  tab.active = true;
  view.tabs = &tab;
  view.tab_count = 1;
  controller_.OnWindowChanged(view, phi_framework::WindowChangeReason::kTabs);
  controller_.OnWindowChanged(view, phi_framework::WindowChangeReason::kBulk);
  EXPECT_EQ(host_.shows.size(), 3u);
  EXPECT_EQ(host_.shows.back(), kiosk);
  EXPECT_TRUE(host_.last_activate);
  controller_.OnShellCloseRequested(kiosk);
  controller_.OnShellCloseRequested(kiosk);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{kiosk});
  controller_.OnShellCloseCancelled(kiosk);
  controller_.OnShellCloseRequested(kiosk);
  EXPECT_EQ(host_.close_requests, (std::vector<ShellId>{kiosk, kiosk}));
  host_.KillWindow(400);
  controller_.OnBrowserWindowClosing(400);
  host_.Destroy(kiosk);
  controller_.OnShellClosed(kiosk);
  host_.RunTasks();
  EXPECT_EQ(host_.dead_id_calls, 0);
  EXPECT_EQ(host_.quit_requests, 0);
  EXPECT_EQ(host_.close_requests.size(), 2u);
}

// A failed first insertion is followed by Browser closing, even without
// a user close request. A late close must never target the next window.
TEST_F(SessionRestoreTest, KioskFailedNavigationClosesOnlyItsOwnShell) {
  RestoreTwoWindows();
  const ShellId failed = framework_.Create(
      {.window = 400, .kind = phi_framework::WindowKind::kKiosk});
  host_.KillWindow(400);
  controller_.OnBrowserWindowClosing(400);
  const ShellId next = framework_.Create(
      {.window = 401, .kind = phi_framework::WindowKind::kKiosk});
  ASSERT_NE(failed, next);
  host_.RunTasks();
  EXPECT_TRUE(host_.close_requests.empty());
  host_.Destroy(failed);
  controller_.OnShellClosed(failed);
  controller_.OnBrowserWindowClosing(400);
  host_.RunTasks();
  EXPECT_TRUE(host_.close_requests.empty());
  EXPECT_EQ(PresentedIn(next), 401);
}

// Linux closes the last main window and its auxiliaries together. Use
// the same all-or-nothing beforeunload negotiation as an explicit quit.
TEST_F(SessionRestoreTest, KioskDoesNotKeepTheLastMainWindowOpen) {
  const auto main = Open();
  framework_.ChromiumBrowser(100);
  ASSERT_NE(framework_.Create(
                {.window = 400, .kind = phi_framework::WindowKind::kKiosk}),
            0);
  controller_.OnShellCloseRequested(main);
  EXPECT_EQ(host_.quit_requests, 1);
  EXPECT_TRUE(host_.close_requests.empty());
}

// Ctrl+Shift+W and the page-drawn frame must negotiate the same quit
// as a window-manager close. A non-last main window still closes alone.
TEST_F(SessionRestoreTest, KioskMainShortcutAndFrameAllowAVeto) {
  RestoreTwoWindows();
  ASSERT_NE(framework_.Create(
                {.window = 400, .kind = phi_framework::WindowKind::kKiosk}),
            0);
  Page(second_, R"({"v":1,"type":"window_close"})");
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{second_});
  EXPECT_EQ(host_.quit_requests, 0);
  bool handled = false;
  controller_.OnPageKey(200, 'W', true, true, false, &handled);
  host_.RunTasks();
  EXPECT_TRUE(handled);
  EXPECT_EQ(host_.quit_requests, 1);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{second_});
  // Stay, then a click on the close button with no intervening key.
  Page(first_, R"({"v":1,"type":"window_close"})");
  EXPECT_EQ(host_.quit_requests, 2);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{second_});
  EXPECT_EQ(PresentedIn(first_), 200);
}

// Stay does not notify the client for a global quit. A link can route
// directly from the source page, without a key or shell-page action.
TEST_F(SessionRestoreTest, KioskAfterStayCanOpenFromALinkWithoutAKey) {
  const auto main = Open();
  framework_.ChromiumBrowser(100);
  const auto first = framework_.Create(
      {.window = 400, .kind = phi_framework::WindowKind::kKiosk});
  ASSERT_NE(first, 0);
  controller_.OnShellCloseRequested(main);
  ASSERT_TRUE(host_.quit_in_progress);
  EXPECT_EQ(controller_.OnKioskNeedsShell(401, "Default", false), 0);
  host_.quit_in_progress = false;
  const auto next = framework_.Create(
      {.window = 402, .kind = phi_framework::WindowKind::kKiosk});
  ASSERT_NE(next, 0);
  EXPECT_EQ(PresentedIn(next), 402);
  EXPECT_EQ(PresentedIn(first), 400);
  EXPECT_EQ(PresentedIn(main), 100);
}

// A normal close also leaves the shell alive while a prompt is up.
TEST_F(SessionRestoreTest, KioskCannotOpenWhileLastMainCloses) {
  const auto main = Open();
  framework_.ChromiumBrowser(100);
  controller_.OnShellCloseRequested(main);
  ASSERT_FALSE(host_.quit_in_progress);
  EXPECT_EQ(controller_.OnKioskNeedsShell(400, "Default", false), 0);
  controller_.OnShellCloseCancelled(main);
  EXPECT_NE(controller_.OnKioskNeedsShell(401, "Default", false), 0);
}

// A page close button takes the same path as Ctrl+Shift+W. It leaves
// a live but closing shell until the framework answers.
TEST_F(SessionRestoreTest, KioskCannotUseAClosingMainAsItsLastSource) {
  const auto main = Open();
  framework_.ChromiumBrowser(100);
  bool handled = false;
  controller_.OnPageKey(100, 'W', true, true, false, &handled);
  host_.RunTasks();
  ASSERT_TRUE(handled);
  ASSERT_EQ(host_.close_requests, std::vector<ShellId>{main});
  EXPECT_FALSE(host_.quit_in_progress);
  EXPECT_EQ(controller_.OnKioskNeedsShell(400, "Default", false), 0);
  controller_.OnShellCloseCancelled(main);
  EXPECT_NE(controller_.OnKioskNeedsShell(401, "Default", false), 0);
}

TEST_F(SessionRestoreTest, KioskCreationRechecksTheLastMainWindow) {
  const auto main = Open();
  framework_.ChromiumBrowser(100);
  host_.on_create = [&] { Page(main, R"({"v":1,"type":"window_close"})"); };
  EXPECT_EQ(controller_.OnKioskNeedsShell(400, "Default", false), 0);
  // The pending reservation already participates in quit negotiation.
  EXPECT_EQ(host_.quit_requests, 1);
  EXPECT_TRUE(host_.close_requests.empty());
  ASSERT_EQ(host_.closes.size(), 1u);
  EXPECT_NE(host_.closes.front(), main);
  EXPECT_EQ(host_.shows.size(), 1u);
}

TEST_F(SessionRestoreTest, KioskCanStillOpenWithAnotherMainStaying) {
  RestoreTwoWindows();
  controller_.OnShellCloseRequested(second_);
  ASSERT_EQ(host_.close_requests, std::vector<ShellId>{second_});
  const auto kiosk = framework_.Create(
      {.window = 400, .kind = phi_framework::WindowKind::kKiosk});
  ASSERT_NE(kiosk, 0);
  EXPECT_EQ(PresentedIn(first_), 200);
  EXPECT_EQ(PresentedIn(kiosk), 400);
  EXPECT_EQ(host_.quit_requests, 0);
}

// The posted close belongs to a page only if the global quit has not
// taken it over by the time it runs, even during synchronous restore.
TEST_F(SessionRestoreTest, KioskControlQuitBeginsBeforeThePostedClose) {
  Open();
  framework_.ChromiumBrowser(100);
  host_.KillWindow(100);
  controller_.OnBrowserWindowClosing(100);
  host_.quit_in_progress = true;
  host_.RunTasks();
  EXPECT_TRUE(host_.close_requests.empty());
}

TEST_F(SessionRestoreTest, KioskControlAfterStayScriptCloseStillWorks) {
  const auto main = Open();
  framework_.ChromiumBrowser(100);
  QuitChord(100);
  host_.quit_in_progress = false;
  host_.KillWindow(100);
  controller_.OnBrowserWindowClosing(100);
  host_.RunTasks();
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{main});
}

TEST_F(SessionRestoreTest, KioskRejectsDeferredQuitBeforeAndDuringCreation) {
  RestoreTwoWindows();
  host_.quit_in_progress = true;
  EXPECT_EQ(controller_.OnKioskNeedsShell(400, "Default", false), 0);
  host_.quit_in_progress = false;
  host_.on_create = [&] { host_.quit_in_progress = true; };
  EXPECT_EQ(controller_.OnKioskNeedsShell(401, "Default", false), 0);
  EXPECT_EQ(host_.closes.size(), 1u);
  EXPECT_EQ(host_.shows.size(), 2u);
}

// A synchronous callback cannot reserve the same Browser twice. A
// failed reservation must not take the next Browser's place.
TEST_F(SessionRestoreTest, KioskReservesOnlyItsOwnBrowser) {
  EXPECT_EQ(controller_.OnKioskNeedsShell(400, "Default", false), 0);
  RestoreTwoWindows();
  EXPECT_EQ(controller_.OnKioskNeedsShell(100, "Default", false), 0);
  host_.create_succeeds = false;
  EXPECT_EQ(controller_.OnKioskNeedsShell(400, "Default", false), 0);
  host_.create_succeeds = true;
  host_.on_create = [&] {
    EXPECT_EQ(controller_.OnKioskNeedsShell(401, "Default", false), 0);
  };
  const auto shell =
      framework_.Create({.window = 401,
                         .kind = phi_framework::WindowKind::kKiosk,
                         .off_the_record = true});
  ASSERT_NE(shell, 0);
  EXPECT_EQ(PresentedIn(shell), 401);
  EXPECT_EQ(host_.last_width, 560);
  EXPECT_EQ(host_.last_height, 650);
  EXPECT_EQ(controller_.OnKioskNeedsShell(401, "Default", true), 0);
  QuitChord(200);
  EXPECT_EQ(controller_.OnKioskNeedsShell(402, "Default", false), 0);
}

// The announcement must match the early callback, including the
// private profile bit. The creator will close the unpresented Browser.
TEST_F(SessionRestoreTest, KioskRejectsAnUnrelatedAnnouncement) {
  RestoreTwoWindows();
  using Kind = phi_framework::WindowKind;
  for (int64_t id = 400; id < 404; ++id) {
    const auto shell = controller_.OnKioskNeedsShell(id, "Default", false);
    ASSERT_NE(shell, 0);
    host_.Attach(id, shell);
    controller_.OnBrowserWindowCreated(
        id, id == 400 ? Kind::kUser : Kind::kKiosk, id == 401 ? 42 : 0,
        id == 402 ? "Other" : "Default", id == 403);
    EXPECT_EQ(PresentedIn(shell), 0);
    EXPECT_TRUE(instances_.marked.empty());
    EXPECT_TRUE(host_.close_requests.empty());
    host_.KillWindow(id);
    controller_.OnBrowserWindowClosing(id);
    host_.Destroy(shell);
    controller_.OnShellClosed(shell);
    host_.RunTasks();
  }
  EXPECT_TRUE(host_.close_requests.empty());
  EXPECT_EQ(host_.dead_id_calls, 0);
  EXPECT_EQ(host_.shows.size(), 2u);
  EXPECT_EQ(PresentedIn(first_), 200);
}

TEST_F(SessionRestoreTest, KioskFailedPresentationAndLateTabStayHidden) {
  RestoreTwoWindows();
  for (int64_t id : {400, 401}) {
    host_.present_succeeds = id == 401;
    const auto shell = framework_.Create(
        {.window = id, .kind = phi_framework::WindowKind::kKiosk});
    ASSERT_NE(shell, 0);
    host_.KillWindow(id);
    controller_.OnBrowserWindowClosing(id);
    phi_framework::TabSnapshotView tab;
    tab.active = true;
    phi_framework::WindowSnapshotView view;
    view.window = phi_framework::WindowId{id};
    view.tabs = &tab;
    view.tab_count = 1;
    controller_.OnWindowChanged(view, phi_framework::WindowChangeReason::kTabs);
    EXPECT_EQ(host_.shows.size(), 2u);
    host_.RunTasks();
    EXPECT_TRUE(host_.close_requests.empty());
    host_.Destroy(shell);
    controller_.OnShellClosed(shell);
  }
  EXPECT_TRUE(host_.close_requests.empty());
}

// Rule 40: closing the last main window asks to quit once. A Browser
// can disappear a task turn before the framework retires the shells.
TEST_F(SessionRestoreTest, KioskQuitOwnsBothCloseOrders) {
  const auto main = Open();
  framework_.ChromiumBrowser(100);
  const auto early = framework_.Create(
      {.window = 400, .kind = phi_framework::WindowKind::kKiosk});
  const auto late = framework_.Create(
      {.window = 401, .kind = phi_framework::WindowKind::kKiosk});
  SCOPED_TRACE(testing::Message()
               << "main=" << main << " early=" << early << " late=" << late);
  controller_.OnShellCloseRequested(main);
  ASSERT_EQ(host_.quit_requests, 1);
  for (int64_t id : {400, 401, 100}) {
    host_.KillWindow(id);
    controller_.OnBrowserWindowClosing(id);
    if (id == 400) {
      host_.Destroy(early);
      controller_.OnShellClosed(early);
    }
    host_.RunTasks();
    EXPECT_EQ(host_.close_requests, std::vector<ShellId>{})
        << "after Browser " << id;
  }
  host_.Destroy(main);
  controller_.OnShellClosed(main);
  host_.Destroy(late);
  controller_.OnShellClosed(late);
  host_.RunTasks();
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{});
  EXPECT_EQ(host_.dead_id_calls, 0);
  EXPECT_EQ(host_.quit_requests, 1);
}

TEST_F(SessionRestoreTest, KioskQuitMainBrowserGoesFirst) {
  const auto main = Open();
  framework_.ChromiumBrowser(100);
  const auto kiosk = framework_.Create(
      {.window = 400, .kind = phi_framework::WindowKind::kKiosk});
  SCOPED_TRACE(testing::Message() << "main=" << main << " kiosk=" << kiosk);
  controller_.OnShellCloseRequested(main);
  ASSERT_EQ(host_.quit_requests, 1);
  host_.KillWindow(100);
  controller_.OnBrowserWindowClosing(100);
  host_.RunTasks();
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{});
  host_.KillWindow(400);
  controller_.OnBrowserWindowClosing(400);
  host_.RunTasks();
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{});
}

TEST_F(SessionRestoreTest, KioskControlExplicitQuitWithoutKiosk) {
  const auto main = Open();
  framework_.ChromiumBrowser(100);
  SCOPED_TRACE(testing::Message() << "main=" << main);
  QuitChord(100);
  ASSERT_EQ(host_.quit_requests, 1);
  host_.KillWindow(100);
  controller_.OnBrowserWindowClosing(100);
  host_.RunTasks();
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{});
}

// A veto of a global quit has no shell-level cancellation callback.
// The next user close of a Kiosk must still work without a key first.
TEST_F(SessionRestoreTest, KioskAfterStayCanCloseSeparately) {
  const auto main = Open();
  framework_.ChromiumBrowser(100);
  const auto kiosk = framework_.Create(
      {.window = 400, .kind = phi_framework::WindowKind::kKiosk});
  controller_.OnShellCloseRequested(main);
  host_.RunTasks();
  controller_.OnShellCloseRequested(kiosk);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{kiosk});
  controller_.OnShellCloseCancelled(kiosk);
  controller_.OnShellCloseRequested(kiosk);
  host_.KillWindow(400);
  controller_.OnBrowserWindowClosing(400);
  host_.RunTasks();
  EXPECT_EQ(host_.close_requests, (std::vector<ShellId>{kiosk, kiosk}));
  EXPECT_EQ(PresentedIn(main), 100);
  EXPECT_EQ(host_.quit_requests, 1);
}

TEST_F(SessionRestoreTest, TheStartupWindowOpensOnTheLandingEntrysSpace) {
  // The startup window is the landing entry's
  // window, on its active Space, not on the Space last switched to (s3).
  TwoWindowRecord();
  const ShellId first = Open();
  EXPECT_EQ(CurrentPostedTo(first), "s2");
}

TEST_F(SessionRestoreTest, TwoWindowsEachComeBackOnTheirSpace) {
  // Mac SM:3145-3157 (every on-screen entry lands on its own active Space)
  // and the claim by id, SM:2796-2809.
  RestoreTwoWindows();
  EXPECT_EQ(host_.create_calls, 2);
  ASSERT_NE(second_, 0);
  EXPECT_NE(second_, first_);
  EXPECT_EQ(CurrentPostedTo(first_), "s2");
  EXPECT_EQ(CurrentPostedTo(second_), "s3");
  EXPECT_EQ(PresentedIn(first_), 200);
  EXPECT_EQ(PresentedIn(second_), 100);
  EXPECT_EQ(BoundSpace(100), "s3");
  EXPECT_EQ(BoundSpace(200), "s2");
  // No Browser was asked for: each came from the session.
  EXPECT_TRUE(instances_.requested_profiles.empty());
}

TEST_F(SessionRestoreTest, ARestoredWindowDoesNotTakeTheKeyboard) {
  // The landing window keeps it (Mac SM:5047-5060: the landing entry is
  // the window the user was in).
  RestoreTwoWindows();
  ASSERT_EQ(host_.shows.size(), 2u);
  EXPECT_EQ(host_.shows[1], second_);
  EXPECT_FALSE(host_.last_activate);
}

TEST_F(SessionRestoreTest, ASiblingIsRegisteredButNotShown) {
  // Mac concealsRestoredSibling (CO:2940-2948): a Browser of the window's
  // other Space joins as an instance that is not presented.
  RestoreTwoWindows();
  EXPECT_EQ(BoundSpace(300), "default-space");
  EXPECT_EQ(PresentedIn(first_), 200);
  // Switching to it shows it at once, with no Browser asked for.
  Key(200, kVkDigit1);  // Ctrl+1: default-space.
  EXPECT_EQ(PresentedIn(first_), 300);
  EXPECT_TRUE(instances_.requested_profiles.empty());
}

TEST_F(SessionRestoreTest, ASiblingsRequestToBeShownDoesNotSwitchTheWindow) {
  // Mac SM:11310-11313: a restored sibling's presentation request (its tab
  // finishing a load) is not the user's switch until it was surfaced once.
  RestoreTwoWindows();
  bool handled = false;
  controller_.OnHostedWindowShow(300, /*activate=*/true, &handled);
  host_.RunTasks();
  EXPECT_EQ(CurrentPostedTo(first_), "s2");
  EXPECT_EQ(PresentedIn(first_), 200);
  // Once surfaced, it is an ordinary instance again.
  Key(200, kVkDigit1);
  Key(300, kVkDigit1 + 1);  // Ctrl+2: back to s2.
  controller_.OnHostedWindowShow(300, true, &handled);
  EXPECT_EQ(CurrentPostedTo(first_), "default-space");
}

TEST_F(SessionRestoreTest, ALandingBrowserOfALaterProfileStillTakesTheStartup) {
  // The claim is by id, not by arrival order: the landing entry's Browser
  // goes to the startup window whichever profile replays first.
  source_.record = {Entry({{7, "s2"}}, "s2", /*landing=*/true),
                    Entry({{9, "w1"}}, "w1")};
  const ShellId first = Open();
  const ShellId work = framework_.SessionRestoredBrowser(100, 9, "Profile 1");
  EXPECT_NE(work, first);
  EXPECT_EQ(framework_.SessionRestoredBrowser(200, 7), first);
  EXPECT_EQ(CurrentPostedTo(work), "w1");
  EXPECT_EQ(PresentedIn(first), 200);
}

TEST_F(SessionRestoreTest, APositiveIdNotInTheRecordOpensAWindowOfItsOwn) {
  // Mac SM:2821-2828 and CO:2880-2903: a window not in the snapshot gets a
  // fresh window, never a hidden place in another.
  RestoreTwoWindows();
  const int creates = host_.create_calls;
  const ShellId stray = framework_.SessionRestoredBrowser(400, 55);
  EXPECT_NE(stray, 0);
  EXPECT_NE(stray, first_);
  EXPECT_NE(stray, second_);
  EXPECT_EQ(host_.create_calls, creates + 1);
  EXPECT_EQ(PresentedIn(stray), 400);
}

TEST_F(SessionRestoreTest, AnUnknownBrowserDoesNotTakeTheLandingWindow) {
  // Before the landing entry's Browser arrives, a Browser the record does not
  // know opens its own window: the startup window waits for its entry.
  TwoWindowRecord();
  const ShellId first = Open();
  const ShellId stray = framework_.SessionRestoredBrowser(400, 55);
  EXPECT_NE(stray, first);
  EXPECT_EQ(framework_.SessionRestoredBrowser(200, 7), first);
}

TEST_F(SessionRestoreTest, AReopenedBrowserIsNeverMatchedAgainstTheRecord) {
  // Mac CO:2836-2855 ranks restoredSpaceTarget above the claim: a
  // window tab restore brings back goes to its own Space in a new window,
  // and the record's window it would collide with is still claimable.
  RestoreTwoWindows();
  const ShellId reopened = framework_.Create(
      {.window = 500, .restored_space = "s3", .restored_from = 7});
  EXPECT_NE(reopened, first_);
  EXPECT_EQ(BoundSpace(500), "s3");
}

TEST_F(SessionRestoreTest, AReopenedBrowserDoesNotConsumeARecordId) {
  TwoWindowRecord();
  const ShellId first = Open();
  framework_.Create(
      {.window = 500, .restored_space = "s3", .restored_from = 7});
  EXPECT_EQ(framework_.SessionRestoredBrowser(200, 7), first);
  EXPECT_EQ(BoundSpace(200), "s2");
}

TEST_F(SessionRestoreTest, AStandInWindowTakesTheStartupWindowWhenItIsFree) {
  // A start with a record but no Browser of it (a crash: Chromium opens a
  // plain new tab window instead, as measured): one window.
  TwoWindowRecord();
  const ShellId first = Open();
  EXPECT_EQ(framework_.ChromiumBrowser(100), first);
  EXPECT_EQ(host_.create_calls, 1);
  // A stand-in window after that is not hidden in it (Mac: no claim by
  // profile matched here, so a fresh window, CO:2880-2903).
  const ShellId stand_in = framework_.SessionRestoredBrowser(150, -1);
  EXPECT_NE(stand_in, 0);
  EXPECT_NE(stand_in, first);
  EXPECT_EQ(PresentedIn(stand_in), 150);
}

// --- The record the run writes (Mac persistSlotsSnapshot, SM:5301-5560) ---

TEST_F(SessionRestoreTest, EachRegisteredBrowserWritesTheLayout) {
  // registerWindow writes (SM:13104-13108). The last write names both
  // windows, the startup one as landing (it has the keyboard).
  RestoreTwoWindows();
  ASSERT_FALSE(source_.record_writes.empty());
  RestoreEntry landing = Entry({{200, "s2"}, {300, "default-space"}}, "s2",
                               /*landing=*/true);
  landing.space_profiles = {{"s2", "Default"}, {"default-space", "Default"}};
  RestoreEntry other = Entry({{100, "s3"}}, "s3");
  other.space_profiles = {{"s3", "Default"}};
  EXPECT_EQ(source_.record, (RestoreRecord{landing, other}));
}

TEST_F(SessionRestoreTest, ASpaceSwitchWritesTheShownSpace) {
  // SM:10112-10115.
  RestoreTwoWindows();
  Key(200, kVkDigit1);
  ASSERT_EQ(source_.record.size(), 2u);
  EXPECT_EQ(source_.record[0].active_space, "default-space");
}

TEST_F(SessionRestoreTest, AWindowOpenedThisRunIsWrittenAsANewEntry) {
  // Mac SM:5481-5510: Ctrl+N's window is in the next record.
  RestoreTwoWindows();
  const ShellId fresh = framework_.ChromiumBrowser(600);
  ASSERT_NE(fresh, 0);
  ASSERT_EQ(source_.record.size(), 3u);
  EXPECT_EQ(source_.record[2].window_map.count(600), 1u);
}

TEST_F(SessionRestoreTest, IncognitoIsNeitherInAWindowMapNorAnEntry) {
  // Mac SM:5317-5323: an Incognito Space's Browser is left out of
  // its window's map, a standalone Incognito window is no entry.
  RestoreTwoWindows();
  framework_.IncognitoBrowser(700);
  host_.RunTasks();
  Key(200, kVkDigit1);  // A write after it.
  ASSERT_EQ(source_.record.size(), 2u);
  EXPECT_EQ(source_.record[0].window_map.count(700), 0u);
  EXPECT_EQ(source_.record[1].window_map.count(700), 0u);
}

TEST_F(SessionRestoreTest, AWindowClosedByHandLeavesTheRecordWhenItIsGone) {
  // Mac removeSlot writes once the cascade drained (SM:1384, refused
  // while it runs): the window being torn down writes nothing, its close
  // writes the record without it.
  RestoreTwoWindows();
  const size_t writes = source_.record_writes.size();
  controller_.OnShellCloseRequested(second_);
  controller_.OnBrowserWindowClosing(100);
  EXPECT_EQ(source_.record_writes.size(), writes);
  host_.Destroy(second_);
  controller_.OnShellClosed(second_);
  ASSERT_EQ(source_.record.size(), 1u);
  EXPECT_EQ(source_.record[0].window_map.count(200), 1u);
}

TEST_F(SessionRestoreTest, ClosingTheLastWindowNeverWritesAnEmptyRecord) {
  // Mac SM:5339-5344: the record written while the last window was
  // whole stands; an empty record never replaces it.
  RestoreTwoWindows();
  controller_.OnShellCloseRequested(second_);
  controller_.OnBrowserWindowClosing(100);
  host_.Destroy(second_);
  controller_.OnShellClosed(second_);
  const RestoreRecord whole = source_.record;
  const size_t writes = source_.record_writes.size();
  controller_.OnShellCloseRequested(first_);
  controller_.OnBrowserWindowClosing(300);
  controller_.OnBrowserWindowClosing(200);
  host_.Destroy(first_);
  controller_.OnShellClosed(first_);
  EXPECT_EQ(source_.record_writes.size(), writes);
  EXPECT_EQ(source_.record, whole);
}

TEST_F(SessionRestoreTest, AQuitFreezesTheRecordUntilTheUserActsAgain) {
  // Mac markTerminating (SM:4704-4716) at the start of the quit; Linux
  // lifts it when the user acts again (a Linux choice), as quitting_.
  RestoreTwoWindows();
  QuitChord(200);
  ASSERT_EQ(host_.quit_requests, 1);
  const size_t writes = source_.record_writes.size();
  controller_.OnBrowserWindowClosing(300);  // The quit closes Browsers.
  EXPECT_EQ(source_.record_writes.size(), writes);
  ASSERT_EQ(source_.record.size(), 2u);
  EXPECT_EQ(source_.record[0].window_map.count(300), 1u);
  // A page said "stay"; the user switches a Space: written again.
  Key(200, kVkDigit1 + 2);
  EXPECT_GT(source_.record_writes.size(), writes);
}

// The chord only asks. The dialog's Cancel leaves the
// record live (nothing frozen, no quit): a Browser that closes afterwards is
// written as any close is.
TEST_F(SessionRestoreTest, ACancelledQuitConfirmationFreezesNothing) {
  RestoreTwoWindows();
  controller_.OnOverlayReady(first_);
  Key(200, kVkQ);
  ASSERT_EQ(host_.quit_requests, 0);
  std::string id;
  for (const std::string& line : host_.overlay_log) {
    if (line.find("\"kind\":\"dialog\"") != std::string::npos) {
      id = std::to_string(OverlayId(line.substr(line.find('{'))));
    }
  }
  ASSERT_FALSE(id.empty());
  controller_.OnOverlayMessage(
      first_,
      ("{\"v\":1,\"type\":\"button\",\"id\":" + id + ",\"button\":\"cancel\"}")
          .c_str());
  host_.RunTasks();
  EXPECT_EQ(host_.quit_requests, 0);
  const size_t writes = source_.record_writes.size();
  controller_.OnBrowserWindowClosing(300);
  EXPECT_GT(source_.record_writes.size(), writes) << "the record froze";
}

// Reproduced: the Ctrl
// of the quit chord, pressed a millisecond before Q, comes back from the
// page after the quit froze the record. A modifier by itself is not the user
// acting again: the quit goes on and its closes are refused writes.
TEST_F(SessionRestoreTest, ABareModifierFromThePageKeepsTheRecordFrozen) {
  RestoreTwoWindows();
  QuitChord(200);
  ASSERT_EQ(host_.quit_requests, 1);
  const RestoreRecord whole = source_.record;
  const size_t writes = source_.record_writes.size();
  BareModifierFromPage(200, kVkControl);
  controller_.OnBrowserWindowClosing(100);  // The quit closes W2 first.
  controller_.OnBrowserWindowClosing(300);
  EXPECT_EQ(source_.record_writes.size(), writes);
  EXPECT_EQ(source_.record, whole);
}

TEST_F(SessionRestoreTest, ABareModifierFromTheShellPageKeepsTheRecordFrozen) {
  // The shell page passes its own keys to OnShellKey (shell interface rule
  // 22), a modifier by itself among them.
  RestoreTwoWindows();
  QuitChord(200);
  const RestoreRecord whole = source_.record;
  const size_t writes = source_.record_writes.size();
  bool handled = false;
  controller_.OnShellKey(first_, 200, kVkControl, phi_framework::kShellKeyCtrl,
                         &handled);
  EXPECT_FALSE(handled);
  host_.RunTasks();
  controller_.OnBrowserWindowClosing(100);
  controller_.OnBrowserWindowClosing(300);
  EXPECT_EQ(source_.record_writes.size(), writes);
  EXPECT_EQ(source_.record, whole);
}

// Each code Chromium gives a modifier pressed by itself on Linux, each in a
// fresh controller.
class BareModifierTest : public SessionRestoreTest,
                         public testing::WithParamInterface<int32_t> {};

TEST_P(BareModifierTest, KeepsTheRecordFrozen) {
  RestoreTwoWindows();
  QuitChord(200);
  const RestoreRecord whole = source_.record;
  const size_t writes = source_.record_writes.size();
  BareModifierFromPage(200, GetParam());
  controller_.OnBrowserWindowClosing(100);
  EXPECT_EQ(source_.record_writes.size(), writes);
  EXPECT_EQ(source_.record, whole);
}

// Shift, Control, Alt, Caps Lock, left and right Super, Num Lock, AltGr.
INSTANTIATE_TEST_SUITE_P(
    LinuxModifierCodes,
    BareModifierTest,
    testing::Values(0x10, 0x11, 0x12, 0x14, 0x5B, 0x5C, 0x90, 0xE1));

TEST_F(SessionRestoreTest, ABareModifierKeepsOneWindowsThreeSpacesInOneEntry) {
  // The other case: one Phi window with three Spaces;
  // the quit's closes must not rewrite its entry.
  source_.record = {Entry({{7, "s2"}, {8, "default-space"}, {9, "s3"}},
                          "default-space", /*landing=*/true)};
  first_ = Open();
  framework_.SessionRestoredBrowser(200, 7);
  framework_.SessionRestoredBrowser(300, 8);
  framework_.SessionRestoredBrowser(400, 9);
  host_.RunTasks();
  QuitChord(300);
  ASSERT_EQ(host_.quit_requests, 1);
  const RestoreRecord whole = source_.record;
  const size_t writes = source_.record_writes.size();
  BareModifierFromPage(300, kVkControl);
  controller_.OnBrowserWindowClosing(200);
  controller_.OnBrowserWindowClosing(400);
  controller_.OnBrowserWindowClosing(300);
  EXPECT_EQ(source_.record_writes.size(), writes);
  EXPECT_EQ(source_.record, whole);
}

TEST_F(SessionRestoreTest, AModifierThenALetterEndsTheQuitAsBefore) {
  // The same holds for every other key: the modifier is passed over,
  // the shortcut that follows is the user acting again.
  RestoreTwoWindows();
  QuitChord(200);
  const size_t writes = source_.record_writes.size();
  BareModifierFromPage(200, kVkControl);
  Key(200, kVkDigit1 + 2);
  EXPECT_GT(source_.record_writes.size(), writes);
}

TEST_F(SessionRestoreTest, ABareModifierDuringAQuitSaysSoOnce) {
  // The log line (no key code in it), one per key.
  RestoreTwoWindows();
  QuitChord(200);
  testing::internal::CaptureStderr();
  BareModifierFromPage(200, kVkShift);
  const std::string log = testing::internal::GetCapturedStderr();
  const std::string line =
      "[PhiClient] session restore: a modifier key alone keeps the quit "
      "(frozen)\n";
  const size_t at = log.find(line);
  EXPECT_NE(at, std::string::npos) << log;
  EXPECT_EQ(log.find(line, at + 1), std::string::npos) << log;
  EXPECT_EQ(log.find("thaws"), std::string::npos) << log;
}

TEST_F(SessionRestoreTest, WithNoQuitABareModifierChangesAndSaysNothing) {
  // Guard: outside a quit a modifier is a key that is no shortcut, as before.
  RestoreTwoWindows();
  const size_t writes = source_.record_writes.size();
  testing::internal::CaptureStderr();
  BareModifierFromPage(200, kVkControl);
  const std::string log = testing::internal::GetCapturedStderr();
  EXPECT_EQ(log.find("session restore"), std::string::npos) << log;
  EXPECT_EQ(source_.record_writes.size(), writes);
  Key(200, kVkDigit1 + 2);  // The record is not frozen: a switch writes.
  EXPECT_GT(source_.record_writes.size(), writes);
}

// The strip's hover card comes up 0.3 s after the pointer came to a Space's
// item, with no press: in the middle of a quit it wrote half a record.
constexpr char kSpaceCard[] =
    R"({"v":1,"type":"space_card","name":"Gamma","profile":"","index":2,)"
    R"("accent":"#3aa4d5","dark":false,"x":70,"y":50})";

TEST_F(SessionRestoreTest, AHoverCardDuringAQuitKeepsTheRecordFrozen) {
  RestoreTwoWindows();
  QuitChord(200);
  ASSERT_EQ(host_.quit_requests, 1);
  const RestoreRecord whole = source_.record;
  const size_t writes = source_.record_writes.size();
  Page(first_, kSpaceCard);
  controller_.OnBrowserWindowClosing(100);
  controller_.OnBrowserWindowClosing(300);
  EXPECT_EQ(source_.record_writes.size(), writes);
  EXPECT_EQ(source_.record, whole);
  EXPECT_TRUE(controller_.quitting());
}

TEST_F(SessionRestoreTest, AHoverCardKeepsOneWindowsThreeSpacesInOneEntry) {
  source_.record = {Entry({{7, "s2"}, {8, "default-space"}, {9, "s3"}},
                          "default-space", /*landing=*/true)};
  first_ = Open();
  framework_.SessionRestoredBrowser(200, 7);
  framework_.SessionRestoredBrowser(300, 8);
  framework_.SessionRestoredBrowser(400, 9);
  host_.RunTasks();
  QuitChord(300);
  ASSERT_EQ(host_.quit_requests, 1);
  const RestoreRecord whole = source_.record;
  const size_t writes = source_.record_writes.size();
  Page(first_, kSpaceCard);
  controller_.OnBrowserWindowClosing(200);
  controller_.OnBrowserWindowClosing(400);
  controller_.OnBrowserWindowClosing(300);
  EXPECT_EQ(source_.record_writes.size(), writes);
  EXPECT_EQ(source_.record, whole);
}

// The other messages the page sends by itself, or may.
class PagesOwnMessageTest : public SessionRestoreTest,
                            public testing::WithParamInterface<const char*> {};

TEST_P(PagesOwnMessageTest, KeepsTheRecordFrozen) {
  RestoreTwoWindows();
  QuitChord(200);
  const RestoreRecord whole = source_.record;
  const size_t writes = source_.record_writes.size();
  Page(first_, GetParam());
  controller_.OnBrowserWindowClosing(100);
  EXPECT_EQ(source_.record_writes.size(), writes);
  EXPECT_EQ(source_.record, whole);
  EXPECT_TRUE(controller_.quitting());
}

INSTANTIATE_TEST_SUITE_P(
    HoverCard,
    PagesOwnMessageTest,
    testing::Values(R"({"v":1,"type":"space_card_hide"})"));
// Answers to the client's own question.
INSTANTIATE_TEST_SUITE_P(
    Answers,
    PagesOwnMessageTest,
    testing::Values(
        R"({"v":1,"type":"downloads","footer":true,"x":16,"y":660,"width":24,)"
        R"("height":24,"view_width":1000,"view_height":700})",
        R"({"v":1,"type":"icon_picker","space_id":"s2","x":159,"y":40,)"
        R"("width":24,"height":24,"view_width":1000,"view_height":700})",
        R"({"v":1,"type":"theme_picker","space_id":"s2","x":159,"y":40,)"
        R"("width":24,"height":24,"view_width":1000,"view_height":700})",
        R"({"v":1,"type":"pin_icon_picker","guid":"P-1","x":12,"y":70,)"
        R"("width":36,"height":36,"view_width":1000,"view_height":700})"));
// Also sent at a blur, which a window that goes brings about.
INSTANTIATE_TEST_SUITE_P(
    FieldEnd,
    PagesOwnMessageTest,
    testing::Values(
        R"({"v":1,"type":"bm_rename","guid":"F-1","text":"Reading list"})",
        R"({"v":1,"type":"bm_edit_end"})"));
INSTANTIATE_TEST_SUITE_P(
    BoxAndFocus,
    PagesOwnMessageTest,
    testing::Values(
        R"({"v":1,"type":"extensions_button","x":228,"y":52,"width":24,)"
        R"("height":24})",
        R"({"v":1,"type":"focus_content"})"));

// The user's press or drop: a page took the quit back, the record is live.
class UsersMessageTest : public SessionRestoreTest,
                         public testing::WithParamInterface<const char*> {};

TEST_P(UsersMessageTest, EndsTheQuit) {
  RestoreTwoWindows();
  QuitChord(200);
  ASSERT_TRUE(controller_.quitting());
  Page(first_, GetParam());
  EXPECT_FALSE(controller_.quitting());
  const size_t writes = source_.record_writes.size();
  controller_.OnBrowserWindowClosing(300);
  EXPECT_GT(source_.record_writes.size(), writes);
}

INSTANTIATE_TEST_SUITE_P(
    PressAndDrop,
    UsersMessageTest,
    testing::Values(
        R"({"v":1,"type":"tab_select","id":1})",
        R"({"v":1,"type":"space_move","space_id":"s3","before_space_id":"s2"})"));

TEST_F(SessionRestoreTest, AHoverCardDuringAQuitSaysSoOnce) {
  RestoreTwoWindows();
  QuitChord(200);
  testing::internal::CaptureStderr();
  Page(first_, kSpaceCard);
  const std::string log = testing::internal::GetCapturedStderr();
  const std::string line =
      "[PhiClient] session restore: a message the page sent by itself keeps "
      "the quit (frozen)\n";
  const size_t at = log.find(line);
  EXPECT_NE(at, std::string::npos) << log;
  EXPECT_EQ(log.find(line, at + 1), std::string::npos) << log;
  EXPECT_EQ(log.find("thaws"), std::string::npos) << log;
}

TEST_F(SessionRestoreTest, WithNoQuitAHoverCardSaysNothingOfOne) {
  RestoreTwoWindows();
  testing::internal::CaptureStderr();
  Page(first_, kSpaceCard);
  const std::string log = testing::internal::GetCapturedStderr();
  EXPECT_EQ(log.find("session restore"), std::string::npos) << log;
}

TEST_F(SessionRestoreTest, AWriteTheDiskRefusedLandsWhenTheQuitStarts) {
  // A refused write stays pending (Mac SM:5600-5614) and the start of a
  // quit flushes it before the freeze (SM:4712).
  RestoreTwoWindows();
  source_.record_write_fails = true;
  Key(200, kVkDigit1);
  EXPECT_GT(source_.refused_record_writes, 0);
  EXPECT_EQ(source_.record[0].active_space, "s2");
  source_.record_write_fails = false;
  QuitChord(300);
  EXPECT_EQ(source_.record[0].active_space, "default-space");
}

TEST_F(SessionRestoreTest, AWriteTheDiskRefusedLandsWhenTheLastWindowCloses) {
  // Closing the last Phi window is the start of a quit: the pending
  // write lands before the freeze and before the window is torn down (Mac
  // flushes before the cascade, SM:11386, and at markTerminating, SM:4712).
  RestoreTwoWindows();
  controller_.OnShellCloseRequested(second_);
  controller_.OnBrowserWindowClosing(100);
  host_.Destroy(second_);
  controller_.OnShellClosed(second_);
  source_.record_write_fails = true;
  Key(200, kVkDigit1);
  ASSERT_GT(source_.refused_record_writes, 0);
  source_.record_write_fails = false;
  controller_.OnShellCloseRequested(first_);
  ASSERT_EQ(source_.record.size(), 1u);
  EXPECT_EQ(source_.record[0].active_space, "default-space");
}

TEST_F(SessionRestoreTest, ACancelledCloseOfTheLastWindowLiftsTheFreeze) {
  // Mac clearTerminating (SM:4727-4730): a page answered "stay".
  RestoreTwoWindows();
  controller_.OnShellCloseRequested(second_);
  host_.Destroy(second_);
  controller_.OnBrowserWindowClosing(100);
  controller_.OnShellClosed(second_);
  controller_.OnShellCloseRequested(first_);
  controller_.OnShellCloseCancelled(first_);
  const size_t writes = source_.record_writes.size();
  framework_.ChromiumBrowser(800);  // A write that is no key press.
  EXPECT_GT(source_.record_writes.size(), writes);
}

// --- "Restore last session" off (Mac SessionRestorePreference, claims
// by profile need the switch, SM:2833-2841; the cold launch's plain window is
// not matched against the old snapshot, SM:2825-2833) ---

TEST_F(SessionRestoreTest, WithTheSwitchOnTheStartStaysAsItWas) {
  // Guard (never red: the default is on): SetRestoreLastSession(true) is the
  // behaviour every test above runs with.
  controller_.SetRestoreLastSession(true);
  TwoWindowRecord();
  const ShellId first = Open();
  EXPECT_EQ(CurrentPostedTo(first), "s2");
}

TEST_F(SessionRestoreTest, WithTheSwitchOffTheStartupWindowIgnoresTheRecord) {
  // One new window on the Space last switched to (s3), not the landing
  // entry's (s2).
  controller_.SetRestoreLastSession(false);
  TwoWindowRecord();
  const ShellId first = Open();
  EXPECT_EQ(CurrentPostedTo(first), "s3");
  EXPECT_EQ(framework_.ChromiumBrowser(100), first);
  EXPECT_EQ(host_.create_calls, 1);
  EXPECT_EQ(BoundSpace(100), "s3");
}

TEST_F(SessionRestoreTest, WithTheSwitchOffNothingOfTheRecordIsReattached) {
  // A Browser carrying an id of the previous run is not put back into a
  // window of the record: there is none loaded.
  controller_.SetRestoreLastSession(false);
  TwoWindowRecord();
  const ShellId first = Open();
  const ShellId stray = framework_.SessionRestoredBrowser(200, 7);
  EXPECT_EQ(stray, first);  // As an unrecorded start: the startup window.
  EXPECT_EQ(BoundSpace(200), "s3");  // Not the record's s2.
  EXPECT_EQ(host_.create_calls, 1);
}

TEST_F(SessionRestoreTest, WithTheSwitchOffTheRecordIsStillWritten) {
  // The session is written as with the switch on, replacing
  // the previous run's record.
  controller_.SetRestoreLastSession(false);
  TwoWindowRecord();
  Open();
  framework_.ChromiumBrowser(100);
  ASSERT_FALSE(source_.record_writes.empty());
  ASSERT_EQ(source_.record.size(), 1u);
  EXPECT_EQ(source_.record[0].window_map.count(100), 1u);
  EXPECT_EQ(source_.record[0].window_map.count(7), 0u);
}

TEST_F(SessionRestoreTest, WithTheSwitchOffNoColdStartPlanIsArmed) {
  controller_.SetRestoreLastSession(false);
  TwoWindowRecord();
  Open();
  EXPECT_FALSE(controller_.ColdStartPlan().has_value());
}

// --- The window's own state (Mac isFullScreen SM:5213-5215, 5678,
// SM:3005-3007, 12905-12937; Linux's own isMaximized) ---

constexpr int32_t kMaximize = phi_framework::kShellWindowMaximize;
constexpr int32_t kEnterFullscreen = phi_framework::kShellWindowEnterFullscreen;
constexpr int32_t kExitFullscreen = phi_framework::kShellWindowExitFullscreen;
constexpr uint32_t kMax = phi_framework::kShellFrameMaximized;
constexpr uint32_t kFull = phi_framework::kShellFrameFullscreen;
constexpr uint32_t kContent = phi_framework::kShellFrameContentFullscreen;

class WindowStateTest : public SessionRestoreTest {
 protected:
  void Frame(ShellId shell, uint32_t state) {
    controller_.OnShellFrame(shell, state, ":");
    host_.RunTasks();
  }
  std::vector<int32_t> ActionsOf(ShellId shell) {
    std::vector<int32_t> actions;
    for (const auto& [target, action] : host_.window_actions) {
      if (target == shell) {
        actions.push_back(action);
      }
    }
    return actions;
  }
  // TwoWindowRecord with the markers given to entry 0 (W1, landing: the
  // startup window) and entry 1 (W2: a window of its own).
  void StatedRecord(bool max0, bool full0, bool max1, bool full1) {
    TwoWindowRecord();
    source_.record[0].maximized = max0;
    source_.record[0].fullscreen = full0;
    source_.record[1].maximized = max1;
    source_.record[1].fullscreen = full1;
  }
  void RestoreStated(bool max0, bool full0, bool max1, bool full1) {
    StatedRecord(max0, full0, max1, full1);
    first_ = Open();
    second_ = framework_.SessionRestoredBrowser(100, 9);
    framework_.SessionRestoredBrowser(200, 7);
    framework_.SessionRestoredBrowser(300, 8);
    host_.RunTasks();
  }
  // The user presses F11 in `window`'s page.
  void F11(int64_t window) {
    bool handled = false;
    controller_.OnPageKey(window, kVkF11, /*ctrl=*/false, /*shift=*/false,
                          /*alt=*/false, &handled);
    EXPECT_TRUE(handled);
    host_.RunTasks();
  }
};

TEST_F(WindowStateTest, AMaximizedWindowIsWrittenMaximized) {
  RestoreTwoWindows();
  Frame(first_, kMax);
  ASSERT_EQ(source_.record.size(), 2u);
  EXPECT_TRUE(source_.record[0].maximized);
  EXPECT_FALSE(source_.record[0].fullscreen);
  EXPECT_FALSE(source_.record[1].maximized);
}

TEST_F(WindowStateTest, AFullscreenWindowIsWrittenFullscreenOnItsOwnEntry) {
  RestoreTwoWindows();
  Frame(second_, kFull);
  ASSERT_EQ(source_.record.size(), 2u);
  EXPECT_FALSE(source_.record[0].fullscreen);
  EXPECT_TRUE(source_.record[1].fullscreen);
  EXPECT_FALSE(source_.record[1].maximized);
}

TEST_F(WindowStateTest, ALeftStateIsWrittenAsNeitherAgain) {
  RestoreTwoWindows();
  Frame(first_, kMax);
  Frame(first_, 0);
  EXPECT_FALSE(source_.record[0].maximized);
}

TEST_F(WindowStateTest, EachChangeIsAWriteAndAnUnchangedReportIsNot) {
  RestoreTwoWindows();
  const size_t writes = source_.record_writes.size();
  Frame(first_, kMax);
  EXPECT_EQ(source_.record_writes.size(), writes + 1);
  // The active bit and a repeat of the same state change nothing recorded.
  Frame(first_, kMax | phi_framework::kShellFrameActive);
  Frame(first_, kMax);
  EXPECT_EQ(source_.record_writes.size(), writes + 1);
  Frame(first_, kFull);
  EXPECT_EQ(source_.record_writes.size(), writes + 2);
}

TEST_F(WindowStateTest, APagesContentFullscreenAloneSetsNeitherMarker) {
  // Mac snapshotIsFullScreen (SM:13783-13788): a page's fullscreen is not a
  // layout to reopen.
  RestoreTwoWindows();
  Frame(first_, kFull | kContent);
  EXPECT_FALSE(source_.record[0].fullscreen);
  EXPECT_FALSE(source_.record[0].maximized);
  // The page ends and the window is left as it was: nothing to write twice.
  Frame(first_, 0);
  EXPECT_FALSE(source_.record[0].fullscreen);
}

TEST_F(WindowStateTest, ContentFullscreenOnAMaximizedWindowKeepsItMaximized) {
  // A Linux choice: maximized is the window's own state, the page's
  // fullscreen does not take it away; fullscreen is not set.
  RestoreTwoWindows();
  Frame(first_, kMax);
  Frame(first_, kMax | kFull | kContent);
  EXPECT_TRUE(source_.record[0].maximized);
  EXPECT_FALSE(source_.record[0].fullscreen);
}

TEST_F(WindowStateTest, TheStateReportedDuringAQuitDoesNotOverwriteTheMarkers) {
  RestoreTwoWindows();
  Frame(first_, kMax);
  Frame(second_, kFull);
  QuitChord(200);
  ASSERT_EQ(host_.quit_requests, 1);
  const size_t writes = source_.record_writes.size();
  Frame(first_, 0);  // The windows report normal on their way out.
  Frame(second_, 0);
  EXPECT_EQ(source_.record_writes.size(), writes);
  EXPECT_TRUE(source_.record[0].maximized);
  EXPECT_TRUE(source_.record[1].fullscreen);
}

TEST_F(WindowStateTest, ARestoredMaximizedWindowIsMaximized) {
  RestoreStated(true, false, false, false);
  EXPECT_EQ(ActionsOf(first_), std::vector<int32_t>{kMaximize});
  EXPECT_TRUE(ActionsOf(second_).empty());
}

TEST_F(WindowStateTest, ARestoredFullscreenWindowEntersFullscreen) {
  RestoreStated(false, false, false, true);
  EXPECT_TRUE(ActionsOf(first_).empty());
  EXPECT_EQ(ActionsOf(second_), std::vector<int32_t>{kEnterFullscreen});
}

TEST_F(WindowStateTest, EachWindowComesBackInItsOwnState) {
  RestoreStated(true, false, false, true);
  EXPECT_EQ(ActionsOf(first_), std::vector<int32_t>{kMaximize});
  EXPECT_EQ(ActionsOf(second_), std::vector<int32_t>{kEnterFullscreen});
}

TEST_F(WindowStateTest, AnEntryWithBothMarkersIsMaximizedThenFullscreen) {
  // Fullscreen entered from maximized: leaving it gives maximized again, as
  // the user left it.
  RestoreStated(false, false, true, true);
  EXPECT_EQ(ActionsOf(second_),
            (std::vector<int32_t>{kMaximize, kEnterFullscreen}));
}

TEST_F(WindowStateTest, AnEntryOfNeitherStateAsksNothing) {
  RestoreStated(false, false, false, false);
  EXPECT_TRUE(host_.window_actions.empty());
}

TEST_F(WindowStateTest, AWindowTheUserOpensGetsNoState) {
  RestoreStated(true, false, false, true);
  host_.window_actions.clear();
  const ShellId fresh = framework_.ChromiumBrowser(600);
  ASSERT_NE(fresh, 0);
  EXPECT_TRUE(ActionsOf(fresh).empty());
}

TEST_F(WindowStateTest, WithTheSwitchOffTheNewWindowGetsNoState) {
  // Mac claims by profile only with the switch on (SM:2833-2841), and only a
  // claimed entry's slot is marked (SM:3005-3007).
  controller_.SetRestoreLastSession(false);
  StatedRecord(true, false, false, true);
  const ShellId first = Open();
  framework_.ChromiumBrowser(100);
  EXPECT_TRUE(ActionsOf(first).empty());
  EXPECT_TRUE(host_.window_actions.empty());
}

// --- Maximized underneath fullscreen. On Wayland the window
// has one state and fullscreen comes first
// (wayland_toplevel_window.cc:601-607), so a fullscreen frame carries no
// maximized bit; on X11 the bit stays (x11_window.cc:2100). Maximized is
// Linux's own key. ---

TEST_F(WindowStateTest, FullscreenWithoutTheBitOverMaximizedKeepsBoth) {
  RestoreTwoWindows();
  Frame(first_, kMax);
  Frame(first_, kFull);
  EXPECT_TRUE(source_.record[0].maximized);
  EXPECT_TRUE(source_.record[0].fullscreen);
}

TEST_F(WindowStateTest, FullscreenWithTheBitOverMaximizedKeepsBoth) {
  RestoreTwoWindows();
  Frame(first_, kMax);
  Frame(first_, kMax | kFull);
  EXPECT_TRUE(source_.record[0].maximized);
  EXPECT_TRUE(source_.record[0].fullscreen);
}

TEST_F(WindowStateTest, FullscreenOverANormalWindowIsFullscreenOnly) {
  RestoreTwoWindows();
  Frame(first_, 0);
  Frame(first_, kFull);
  EXPECT_FALSE(source_.record[0].maximized);
  EXPECT_TRUE(source_.record[0].fullscreen);
}

TEST_F(WindowStateTest, APagesFullscreenWithoutTheBitKeepsMaximizedOnly) {
  RestoreTwoWindows();
  Frame(first_, kMax);
  Frame(first_, kFull | kContent);
  EXPECT_TRUE(source_.record[0].maximized);
  EXPECT_FALSE(source_.record[0].fullscreen);
}

TEST_F(WindowStateTest, ARestoredMaximizedFullscreenWindowStaysBoth) {
  // The first frame after the start may already be fullscreen alone: the
  // record's value is what the window was before, across any restarts.
  RestoreStated(false, false, true, true);
  Frame(second_, kFull);
  EXPECT_TRUE(source_.record[1].maximized);
  EXPECT_TRUE(source_.record[1].fullscreen);
}

TEST_F(WindowStateTest, LeavingFullscreenToNormalClearsMaximized) {
  RestoreStated(false, false, true, true);
  Frame(second_, kFull);
  Frame(second_, 0);
  EXPECT_FALSE(source_.record[1].maximized);
  EXPECT_FALSE(source_.record[1].fullscreen);
  // Fullscreen again from normal: fullscreen only.
  Frame(second_, kFull);
  EXPECT_FALSE(source_.record[1].maximized);
  EXPECT_TRUE(source_.record[1].fullscreen);
}

// --- Leaving a fullscreen that came back over a maximized window. A
// window manager may take the start's two requests as one (GNOME's mutter):
// the window then enters fullscreen from normal, and Chromium's own way back
// (wayland_toplevel_window.cc SetFullscreen, previously_maximized_) leads to
// normal. The client asks for maximized again. ---

TEST_F(WindowStateTest, LeavingARestoredFullscreenToNormalMaximizesAgain) {
  RestoreStated(false, false, true, true);
  Frame(second_, kFull);
  host_.window_actions.clear();
  F11(100);
  EXPECT_EQ(ActionsOf(second_), std::vector<int32_t>{kExitFullscreen});
  Frame(second_, 0);
  EXPECT_EQ(ActionsOf(second_),
            (std::vector<int32_t>{kExitFullscreen, kMaximize}));
}

TEST_F(WindowStateTest, LeavingARestoredFullscreenToMaximizedAsksNothingMore) {
  // Chromium's way back was maximized (weston; X11 keeps the bit).
  RestoreStated(false, false, true, true);
  Frame(second_, kFull);
  host_.window_actions.clear();
  F11(100);
  Frame(second_, kMax);
  EXPECT_EQ(ActionsOf(second_), std::vector<int32_t>{kExitFullscreen});
}

TEST_F(WindowStateTest, LeavingAFullscreenOverANormalWindowAsksNothingMore) {
  RestoreStated(false, false, false, true);
  Frame(second_, kFull);
  host_.window_actions.clear();
  F11(100);
  Frame(second_, 0);
  EXPECT_EQ(ActionsOf(second_), std::vector<int32_t>{kExitFullscreen});
}

TEST_F(WindowStateTest, AMaximizedBitDroppedInFullscreenIsNotAskedForAgain) {
  // X11 keeps the bit in fullscreen: a fullscreen frame that loses it is the
  // window manager's unmaximize, and leaving fullscreen gives normal.
  RestoreTwoWindows();
  Frame(second_, kMax);
  Frame(second_, kMax | kFull);
  Frame(second_, kFull);
  EXPECT_FALSE(source_.record[1].maximized);
  host_.window_actions.clear();
  F11(100);
  Frame(second_, 0);
  EXPECT_EQ(ActionsOf(second_), std::vector<int32_t>{kExitFullscreen});
}

TEST_F(WindowStateTest, ANormalFrameTheClientDidNotAskForAsksNothing) {
  // A window manager's minimize of the fullscreen window on X11 reports
  // neither bit; so do the windows of a quit.
  RestoreStated(false, false, true, true);
  Frame(second_, kFull);
  host_.window_actions.clear();
  Frame(second_, 0);
  EXPECT_TRUE(ActionsOf(second_).empty());
}

TEST_F(WindowStateTest, AFullscreenAskedForBeforeTheMaximizeRunsKeepsIt) {
  // A page asks for fullscreen before the posted maximize runs, which then
  // asks nothing.
  RestoreStated(false, false, true, true);
  Frame(second_, kFull);
  host_.window_actions.clear();
  F11(100);
  controller_.OnShellFrame(second_, 0, ":");
  bool handled = false;
  controller_.OnHostedWindowFullscreen(100, true, &handled);
  host_.RunTasks();
  EXPECT_EQ(ActionsOf(second_),
            (std::vector<int32_t>{kExitFullscreen, kEnterFullscreen}));
}

// --- The window's windowed rectangle (shell interface rule 54; Mac
// frame SM:5216-5218, 5679-5681, windowed frame kept SM:13798-13805) ---

using session_restore::WindowRect;

class WindowRectTest : public WindowStateTest {
 protected:
  void Rect(ShellId shell, int x, int y, int w, int h, bool has_position) {
    controller_.OnShellWindowRect(shell, x, y, w, h, has_position);
    host_.RunTasks();
  }
  // TwoWindowRecord with a rectangle on entry 0 (position) and entry 1
  // (size only).
  void RectedRecord() {
    TwoWindowRecord();
    source_.record[0].rect = WindowRect{1000, 700, true, 50, 60};
    source_.record[1].rect = WindowRect{800, 600, false, 0, 0};
  }
  void RestoreRected() {
    RectedRecord();
    first_ = Open();
    second_ = framework_.SessionRestoredBrowser(100, 9);
    framework_.SessionRestoredBrowser(200, 7);
    framework_.SessionRestoredBrowser(300, 8);
    host_.RunTasks();
  }
};

TEST_F(WindowRectTest, AReportUpdatesTheMemoryAndWritesNothing) {
  RestoreTwoWindows();
  const size_t writes = source_.record_writes.size();
  Rect(first_, 10, 20, 900, 500, true);
  EXPECT_EQ(source_.record_writes.size(), writes);
  EXPECT_FALSE(source_.record[0].rect.has_value());
}

TEST_F(WindowRectTest, TheNextWriteCarriesTheRectOfEachWindow) {
  RestoreTwoWindows();
  Rect(first_, 10, 20, 900, 500, true);
  Rect(second_, 0, 0, 640, 480, false);
  Frame(first_, kMax);  // Any other cause of a write.
  ASSERT_EQ(source_.record.size(), 2u);
  EXPECT_EQ(source_.record[0].rect, (WindowRect{900, 500, true, 10, 20}));
  EXPECT_EQ(source_.record[1].rect, (WindowRect{640, 480, false, 0, 0}));
}

TEST_F(WindowRectTest, ALaterReportReplacesTheEarlierOne) {
  RestoreTwoWindows();
  Rect(first_, 10, 20, 900, 500, true);
  Rect(first_, 30, 40, 910, 510, true);
  Frame(first_, kMax);
  EXPECT_EQ(source_.record[0].rect, (WindowRect{910, 510, true, 30, 40}));
}

TEST_F(WindowRectTest, AQuitWritesWhatIsInMemoryBeforeItFreezes) {
  RestoreTwoWindows();
  Rect(first_, 10, 20, 900, 500, true);
  Rect(second_, 5, 6, 700, 400, true);
  QuitChord(200);
  ASSERT_EQ(host_.quit_requests, 1);
  EXPECT_EQ(source_.record[0].rect, (WindowRect{900, 500, true, 10, 20}));
  EXPECT_EQ(source_.record[1].rect, (WindowRect{700, 400, true, 5, 6}));
}

TEST_F(WindowRectTest, AQuitWithNothingNewWritesNothingMore) {
  RestoreTwoWindows();
  Rect(first_, 10, 20, 900, 500, true);
  Frame(first_, kMax);  // Written with the rectangle.
  const size_t writes = source_.record_writes.size();
  QuitChord(200);
  EXPECT_EQ(source_.record_writes.size(), writes);
}

TEST_F(WindowRectTest, TheCloseOfAWindowWritesItsRectIntoTheRecord) {
  RestoreTwoWindows();
  Rect(first_, 10, 20, 900, 500, true);
  Rect(second_, 70, 80, 700, 400, true);
  controller_.OnShellClosed(second_);
  host_.RunTasks();
  ASSERT_GE(source_.record.size(), 1u);
  EXPECT_EQ(source_.record[0].rect, (WindowRect{900, 500, true, 10, 20}));
}

TEST_F(WindowRectTest, AMaximizedWindowKeepsItsWindowedRect) {
  // Rule 54: no report while maximized; the last one stays the windowed one.
  RestoreTwoWindows();
  Rect(first_, 10, 20, 900, 500, true);
  Frame(first_, kMax);
  Frame(first_, kMax | phi_framework::kShellFrameActive);
  EXPECT_TRUE(source_.record[0].maximized);
  EXPECT_EQ(source_.record[0].rect, (WindowRect{900, 500, true, 10, 20}));
}

TEST_F(WindowRectTest, AWindowThatNeverReportedKeepsItsSavedRect) {
  // Before the first report (one second after a start, a known gap)
  // a write must not erase the rectangle the record already holds.
  RestoreRected();
  Frame(first_, kMax);
  EXPECT_EQ(source_.record[0].rect, (WindowRect{1000, 700, true, 50, 60}));
  EXPECT_EQ(source_.record[1].rect, (WindowRect{800, 600, false, 0, 0}));
}

TEST_F(WindowRectTest, TheStartupWindowIsCreatedAtTheLandingEntrysRect) {
  RectedRecord();
  Open();
  ASSERT_EQ(host_.creates.size(), 1u);
  EXPECT_TRUE(host_.creates[0].placed);
  EXPECT_EQ(host_.creates[0].x, 50);
  EXPECT_EQ(host_.creates[0].y, 60);
  EXPECT_EQ(host_.creates[0].width, 1000);
  EXPECT_EQ(host_.creates[0].height, 700);
}

TEST_F(WindowRectTest, AnEntryWithASizeOnlyIsCreatedWithThatSizeUnplaced) {
  RectedRecord();
  source_.record[0].rect = WindowRect{1000, 700, false, 0, 0};
  Open();
  ASSERT_EQ(host_.creates.size(), 1u);
  EXPECT_FALSE(host_.creates[0].placed);
  EXPECT_EQ(host_.creates[0].width, 1000);
  EXPECT_EQ(host_.creates[0].height, 700);
}

TEST_F(WindowRectTest, AnEntryWithoutARectGetsTheUsualWindow) {
  TwoWindowRecord();
  Open();
  ASSERT_EQ(host_.creates.size(), 1u);
  EXPECT_FALSE(host_.creates[0].placed);
  EXPECT_EQ(host_.creates[0].width, 1280);
  EXPECT_EQ(host_.creates[0].height, 860);
}

TEST_F(WindowRectTest, ALaterRestoredWindowIsCreatedAtItsOwnEntrysRect) {
  RestoreRected();
  ASSERT_EQ(host_.creates.size(), 2u);
  // The second window is W2's: its size, no place (the entry has none).
  EXPECT_FALSE(host_.creates[1].placed);
  EXPECT_EQ(host_.creates[1].width, 800);
  EXPECT_EQ(host_.creates[1].height, 600);
}

TEST_F(WindowRectTest, ALaterRestoredWindowWithAPositionIsPlaced) {
  RectedRecord();
  source_.record[1].rect = WindowRect{800, 600, true, 300, 200};
  first_ = Open();
  framework_.SessionRestoredBrowser(100, 9);
  host_.RunTasks();
  ASSERT_EQ(host_.creates.size(), 2u);
  EXPECT_TRUE(host_.creates[1].placed);
  EXPECT_EQ(host_.creates[1].x, 300);
  EXPECT_EQ(host_.creates[1].y, 200);
}

TEST_F(WindowRectTest, AWindowTheUserOpensGetsTheUsualPlacement) {
  RestoreRected();
  const size_t before = host_.creates.size();
  framework_.ChromiumBrowser(600);
  ASSERT_EQ(host_.creates.size(), before + 1);
  EXPECT_FALSE(host_.creates.back().placed);
  EXPECT_EQ(host_.creates.back().width, 1280);
}

TEST_F(WindowRectTest, AMaximizedEntryIsCreatedAtItsRectThenMaximized) {
  RectedRecord();
  source_.record[1].maximized = true;
  first_ = Open();
  second_ = framework_.SessionRestoredBrowser(100, 9);
  host_.RunTasks();
  ASSERT_EQ(host_.creates.size(), 2u);
  EXPECT_EQ(host_.creates[1].width, 800);
  EXPECT_EQ(ActionsOf(second_), std::vector<int32_t>{kMaximize});
}

TEST_F(WindowRectTest, WithTheSwitchOffNoWindowIsCreatedAtASavedRect) {
  controller_.SetRestoreLastSession(false);
  RectedRecord();
  Open();
  framework_.ChromiumBrowser(100);
  ASSERT_GE(host_.creates.size(), 1u);
  for (const FakeShellHost::Creation& made : host_.creates) {
    EXPECT_FALSE(made.placed);
    EXPECT_EQ(made.width, 1280);
    EXPECT_EQ(made.height, 860);
  }
}

}  // namespace
}  // namespace phi_client
