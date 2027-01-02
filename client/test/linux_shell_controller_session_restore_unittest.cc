// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// Session restore: every Phi window on screen at quit comes back showing its
// Space, from
// the record the client keeps (Mac slotsRestoreSnapshot). The plan is not
// armed: every Browser of the last session arrives, with its previous id as
// `restored_from` (as measured).

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/json/json_reader.h"
#include "base/values.h"
#include "chrome/browser/phinomenon/phi_framework/phi_framework_api.h"
#include "chrome/browser/phinomenon/phi_framework/phi_linux_shell_api.h"
#include "client/auto_archive.h"
#include "client/json_write.h"
#include "client/key_commands.h"
#include "client/linux_shell_controller.h"
#include "client/overlay_port.h"
#include "client/session_restore/restore_record.h"
#include "client/settings_window.h"
#include "client/shortcut_table.h"
#include "client/space_host.h"
#include "client/space_model.h"
#include "client/tab_state.h"
#include "client/test/fake_command_host.h"
#include "client/test/fake_shell_host.h"
#include "client/test/fake_space_host.h"
#include "client/test/fake_tab_backend.h"
#include "client/test/framework_driver.h"
#include "client/test/overlay_message.h"
#include "client/test/state_message.h"
#include "gtest/gtest.h"

namespace phi_client {

class KioskSpaceTransferPeer {
 public:
  static void Transfer(LinuxShellController& controller,
                       phi_framework::ShellId source,
                       const std::optional<std::string>& target) {
    if (target) {
      controller.TransferKioskPage(source, *target);
      return;
    }
    // The main button, as a page that was just told would press it.
    controller.RefreshKioskActions();
    controller.OpenOfferedSpace(source,
                                controller.KioskOfShell(source)->offer.number);
  }

  // What a rule or a link will give a Kiosk when it opens one for a Space.
  static void Prefer(LinuxShellController& controller,
                     int64_t browser,
                     const std::string& space) {
    controller.kiosks_.at(browser).preferred_space_id = space;
  }

  // Whatever still holds a transfer, a task that has not run for one.
  static std::shared_ptr<void> Hold(LinuxShellController& controller,
                                    int64_t browser) {
    return controller.kiosks_.at(browser).transfer.lock();
  }

  // Supply a task's existing browser without starting a task or a new
  // browser. The controller must still select and present it in its host.
  static void SetAgent(LinuxShellController& controller,
                       const SpaceModel::AgentSpace& agent) {
    controller.space_model_.SetAgentSpaces({agent});
  }
};

namespace {

using phi_framework::ShellId;

// A window's frame report and the actions asked of it (rule 37).
using Actions = std::vector<std::pair<ShellId, int32_t>>;
constexpr int32_t kMaximize = phi_framework::kShellWindowMaximize;
constexpr int32_t kEnterFullscreen = phi_framework::kShellWindowEnterFullscreen;
constexpr int32_t kExitFullscreen = phi_framework::kShellWindowExitFullscreen;
constexpr uint32_t kMax = phi_framework::kShellFrameMaximized;
constexpr uint32_t kFull = phi_framework::kShellFrameFullscreen;
constexpr uint32_t kContent = phi_framework::kShellFrameContentFullscreen;

// What the controller tells the archive, as text.
class KioskArchiveLog final
    : public LinuxShellController::KioskArchiveListener {
 public:
  explicit KioskArchiveLog(LinuxShellController* controller)
      : controller_(controller) {
    controller_->SetKioskArchiveListener(this);
  }
  KioskArchiveLog(const KioskArchiveLog&) = delete;
  KioskArchiveLog& operator=(const KioskArchiveLog&) = delete;
  ~KioskArchiveLog() override { controller_->SetKioskArchiveListener(nullptr); }
  void OnKioskFocus(int64_t browser) override {
    log_ += "focus " + std::to_string(browser) + ";";
  }
  void OnKioskArchiveAnswer(int64_t browser, bool closed) override {
    log_ += (closed ? "closed " : "stays ") + std::to_string(browser) + ";";
  }
  std::string Take() { return std::exchange(log_, {}); }

 private:
  LinuxShellController* const controller_;
  std::string log_;
};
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
    host_.delays_count = true;
    controller_.SetSpaces(&source_, &instances_);
    controller_.SetCommandHost(&commands_);
  }
  // Far enough for every delayed task: none is left, and none does harm late.
  void TearDown() override { host_.RunFor(60'000); }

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

  // Check every delivered nav slice in this step, including the recipient.
  // Other slices may be sent separately or together with nav.
  void ExpectNavOnlyAt(ShellId shell, std::string_view expected) {
    host_.RunTasks();
    bool received = false;
    for (const auto& post : host_.posts) {
      const std::string nav = SliceOf(post.json, "nav");
      if (nav.empty()) {
        continue;
      }
      received = true;
      EXPECT_EQ(post.shell, shell);
      EXPECT_TRUE(HasMembers(nav, expected));
    }
    EXPECT_TRUE(received) << "Missing navigation for shell " << shell;
    host_.posts.clear();
  }

  void ExpectNoNav() {
    host_.RunTasks();
    for (const auto& post : host_.posts) {
      EXPECT_FALSE(HasStateSlice(post.json, "nav")) << post.shell;
    }
    host_.posts.clear();
  }

  // Mac: KioskBrowserContentViewController.swift:184-215. Two windows may
  // have the same address; it is not their identity.
  void KioskSnapshot(int64_t window, int32_t tab_id, uint64_t version = 1) {
    phi_framework::TabSnapshotView tab;
    tab.id = phi_framework::TabId{tab_id};
    tab.active = true;
    tab.url = "http://127.0.0.1/committed";
    tab.visible_url = "http://127.0.0.1/same";
    phi_framework::WindowSnapshotView view;
    view.window = phi_framework::WindowId{window};
    view.profile_id = "Default";
    view.version = version;
    view.tabs = &tab;
    view.tab_count = 1;
    view.nav.url = tab.visible_url;
    view.nav.can_go_back = true;
    view.nav.can_go_forward = true;
    view.nav.loading = true;
    controller_.OnWindowChanged(view, phi_framework::WindowChangeReason::kTabs);
  }

  ShellId InputKiosk(int64_t browser) {
    const auto shell = ShowKiosk(browser);
    KioskSnapshot(browser, static_cast<int32_t>(browser + 300));
    controller_.OnOverlayReady(shell);
    controller_.OnShellPageMessage(
        shell,
        R"({"v":1,"type":"content_rect","x":0,"y":38,"width":560,"height":612})");
    return shell;
  }

  std::string LastOverlay(ShellId shell, std::string_view expected) {
    const auto prefix = "post:" + std::to_string(shell) + ":";
    for (const auto& post : std::views::reverse(host_.overlay_log)) {
      if (post.starts_with(prefix) &&
          OverlayHas(post.substr(prefix.size()), expected)) {
        return post.substr(prefix.size());
      }
    }
    return {};
  }

  uint32_t Address(ShellId shell) {
    controller_.OnShellPageMessage(
        shell,
        R"({"v":1,"type":"address_panel","text":"http://127.0.0.1/same",)"
        R"("x":0,"y":0,"width":0})");
    return OverlayId(LastOverlay(shell, R"({"kind":"input"})"));
  }

  void OverlaySend(ShellId shell, uint32_t id, const std::string& fields) {
    controller_.OnOverlayMessage(
        shell,
        (R"({"v":1,"id":)" + std::to_string(id) + "," + fields + "}").c_str());
  }

  void SubmitAt(ShellId shell, uint32_t id, const std::string& fields) {
    OverlaySend(shell, id, R"("type":"button","button":"submit",)" + fields);
    host_.RunTasks();
  }

  static TabItem TransferTab(int32_t id, const std::string& url) {
    TabItem item;
    item.id = id;
    item.active = true;
    item.title = "Page";
    item.url = url;
    item.visible_url = url;
    return item;
  }

  ShellId TransferSource(const std::string& url,
                         int32_t id = 400,
                         const char* profile = "Default") {
    controller_.SetTabBackend(&backend_);
    const ShellId shell = ShowKiosk(id, profile);
    KioskSnapshot(id, id + 300);
    backend_.windows[id].items = {TransferTab(id + 300, url)};
    backend_.calls.clear();
    return shell;
  }

  void RestoreWithParkedTarget() {
    TwoWindowRecord();
    first_ = Open();
    controller_.OnColdStartParkedWindows(
        R"([{"profile":"Default","windowIds":[8]}])");
    second_ = framework_.SessionRestoredBrowser(100, 9);
    framework_.SessionRestoredBrowser(200, 7);
    host_.RunTasks();
    controller_.OnShellActivated(first_);
  }

  // The last "kiosk" slice posted to `shell`, "" for none.
  std::string KioskSlice(ShellId shell) {
    for (const auto& post : std::views::reverse(host_.posts)) {
      if (post.shell == shell && HasStateSlice(post.json, "kiosk")) {
        return SliceOf(post.json, "kiosk");
      }
    }
    return {};
  }

  // The Space the main button of `shell` was last told to show.
  base::DictValue MainTarget(ShellId shell) {
    const auto slice =
        base::JSONReader::ReadDict(KioskSlice(shell), base::JSON_PARSE_RFC);
    const base::DictValue* target =
        slice ? slice->FindDict("primary_space") : nullptr;
    EXPECT_NE(target, nullptr) << shell;
    return target ? target->Clone() : base::DictValue();
  }

  // What the page of `shell` sends for a click on the main button as it was
  // last told of it.
  std::string MainButton(ShellId shell) {
    base::DictValue message;
    message.Set("v", 1);
    message.Set("type", "kiosk_open_in_space");
    message.Set("offer", MainTarget(shell).FindInt("offer").value_or(0));
    return WriteJson(message);
  }

  // Runs `act` against a main button that shows default-space, with one
  // thing it rests on changed in between, then with nothing changed.
  void ExpectOnlyWhatWasShown(
      const std::function<void(ShellId, const std::function<void()>&)>& act) {
    RestoreForKioskActions();
    const auto shell = TransferSource("https://example.test/");
    controller_.OnOverlayReady(shell);
    Prefer(400, "default-space");
    controller_.OnShellPageReady(shell);
    const auto token = instances_.next_token;
    const auto refuses = [&](const char* what,
                             const std::function<void()>& change) {
      SCOPED_TRACE(what);
      int64_t shown = 0;
      size_t presents = 0;
      act(shell, [&] {
        change();
        shown = PresentedIn(first_);
        presents = host_.presents.size();
      });
      host_.RunTasks();
      // The main window is not taken to another Space either.
      EXPECT_EQ(PresentedIn(first_), shown);
      EXPECT_EQ(host_.presents.size(), presents);
      EXPECT_EQ(instances_.next_token, token);
      EXPECT_EQ(backend_.CountCalls("open_bypass "), 0);
      EXPECT_EQ(backend_.CountCalls("move "), 0);
      EXPECT_TRUE(host_.close_requests.empty());
      EXPECT_FALSE(KioskBusy(shell));
    };
    const auto before = source_.spaces;
    StoreChange spaces;
    spaces.spaces = true;
    refuses("the Space has another profile", [&] {
      source_.spaces[0].profile_id = "Work";
      source_.observer->OnStoreChanged(spaces);
    });
    source_.spaces = before;
    source_.observer->OnStoreChanged(spaces);
    refuses("the same account's store opened again",
            [&] { controller_.ReplaceStore(&source_); });
    // With no preferred Space the target follows the main window.
    Prefer(400, "");
    controller_.OnShellPageReady(shell);
    const auto select = [&](const char* space) {
      controller_.OnShellPageMessage(
          first_, (R"({"v":1,"type":"space_select","space_id":")" +
                   std::string(space) + R"("})")
                      .c_str());
    };
    refuses("the main window shows another Space",
            [&] { select("default-space"); });
    EXPECT_TRUE(
        HasMembers(WriteJson(MainTarget(shell)), R"({"id":"default-space"})"));
    select("s2");
    Prefer(400, "default-space");
    controller_.OnShellPageReady(shell);
    // Nothing told the toolbar of this one: the refusal does.
    refuses("another preferred Space", [&] { Prefer(400, "s2"); });
    EXPECT_TRUE(HasMembers(WriteJson(MainTarget(shell)), R"({"id":"s2"})"));
    Prefer(400, "default-space");
    controller_.OnShellPageReady(shell);
    const auto items = backend_.windows[400].items;
    refuses("another tab", [&] {
      backend_.windows[400].items = {
          TransferTab(999, "https://other.example.test/")};
      KioskSnapshot(400, 999);
    });
    backend_.windows[400].items = items;
    KioskSnapshot(400, 700);
    host_.RunTasks();
    act(shell, [] {});
    host_.RunTasks();
    EXPECT_EQ(backend_.CountCalls("open_bypass 300 https://example.test/"), 1);
    EXPECT_EQ(host_.close_requests, std::vector<ShellId>{shell});
  }

  // Whether the toolbar of `shell` was last told that it waits.
  bool KioskBusy(ShellId shell) {
    host_.RunTasks();
    const std::string slice = KioskSlice(shell);
    EXPECT_FALSE(slice.empty()) << shell;
    return HasMembers(slice, R"({"busy":true})");
  }

  void Transfer(ShellId shell, const std::optional<std::string>& target) {
    KioskSpaceTransferPeer::Transfer(controller_, shell, target);
  }

  // Both pages wait for s3's browser, `second` for half of its time when
  // that of `ended` is up.
  void EndFirstOfTwoWaits(ShellId ended, ShellId second) {
    Transfer(ended, "s3");
    host_.RunFor(10'000);
    Transfer(second, "s3");
    host_.RunFor(10'000);
  }

  void Prefer(int64_t browser, const std::string& space) {
    KioskSpaceTransferPeer::Prefer(controller_, browser, space);
  }

  void FinishClosing(int64_t browser, ShellId shell) {
    host_.KillWindow(browser);
    controller_.OnBrowserWindowClosing(browser);
    host_.Destroy(shell);
    controller_.OnShellClosed(shell);
  }

  void RestoreForKioskActions() {
    RestoreTwoWindows();
    controller_.OnShellActivated(first_);
    controller_.SetProfiles(
        {{"Default", "Personal", true}, {"Work", "Work", true}});
    backend_.windows[300] = ThreeTabs();
    backend_.windows[301] = ThreeTabs();
  }

  // Record the recipient as well as the shared host's focus sequence.
  struct FocusHost : FakeShellHost {
    void FocusPresentedInstance(ShellId shell) override {
      focused.push_back(shell);
      FakeShellHost::FocusPresentedInstance(shell);
    }
    int64_t RequestKioskForProfile(int64_t source,
                                   const char* profile,
                                   const char* url) override {
      if (on_kiosk_request) {
        on_kiosk_request();
      }
      return FakeShellHost::RequestKioskForProfile(source, profile, url);
    }
    std::vector<ShellId> focused;
    std::function<void()> on_kiosk_request;
  };
  FocusHost host_;
  FakeSpaceSource source_;
  FakeInstanceHost instances_;
  FakeCommandHost commands_;
  FakeTabBackend backend_;
  LinuxShellController controller_;
  FrameworkDriver framework_{&controller_, &host_};
  ShellId first_ = 0;
  ShellId second_ = 0;
};

// The fake host's own clock, which the tests of a wait's end rest on.
TEST_F(SessionRestoreTest, TheHostsClockRunsWhatIsDue) {
  std::vector<int> ran;
  const auto post = [&](int32_t delay_ms, std::function<void()> task) {
    host_.PostTask(
        [](void* context) {
          const std::unique_ptr<std::function<void()>> owned(
              static_cast<std::function<void()>*>(context));
          (*owned)();
        },
        new std::function<void()>(std::move(task)), delay_ms);
  };
  post(200, [&] { ran.push_back(200); });
  post(100, [&] {
    ran.push_back(100);
    post(50, [&] { ran.push_back(150); });
    post(500, [&] { ran.push_back(600); });
  });
  post(0, [&] { ran.push_back(0); });
  host_.RunTasks();
  EXPECT_EQ(ran, std::vector<int>{0});
  host_.RunFor(99);
  EXPECT_EQ(ran, std::vector<int>{0});
  host_.RunFor(1);
  EXPECT_EQ(ran, (std::vector<int>{0, 100}));
  host_.RunFor(100);
  EXPECT_EQ(ran, (std::vector<int>{0, 100, 150, 200}));
  host_.RunTasks();
  EXPECT_EQ(ran.size(), 4u);
  host_.RunFor(400);
  EXPECT_EQ(ran.back(), 600);
}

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

// Mac: KioskBrowserWindowController.swift:377-438,576-630,735-766.
// Linux shell rules 17-19,71: correlate the reply, then wait for the
// source's answer. A veto may arrive inside the request in this test.
TEST_F(SessionRestoreTest, KioskSwitchStayThenLeave) {
  RestoreTwoWindows();
  controller_.SetProfiles({{"Work", "Work", false}});
  const auto source = InputKiosk(400);
  InputKiosk(401);
  const auto first = controller_.SwitchKioskProfile(400, "Work");
  ASSERT_GT(first, 0);
  ASSERT_EQ(host_.kiosk_requests.size(), 1u);
  EXPECT_EQ(host_.kiosk_requests.front().source, 400);
  EXPECT_EQ(host_.kiosk_requests.front().profile, "Work");
  EXPECT_EQ(host_.kiosk_requests.front().url, "http://127.0.0.1/same");
  const auto target = ShowKiosk(410, "Work");
  EXPECT_TRUE(host_.close_requests.empty());
  host_.on_request_close = [&](ShellId shell) {
    if (shell == source) {
      controller_.OnShellCloseCancelled(source);
    }
  };
  controller_.OnKioskRequestFinished(first, 410);
  host_.on_request_close = nullptr;
  EXPECT_EQ(host_.close_requests, (std::vector<ShellId>{source, target}));

  const auto retry = controller_.SwitchKioskProfile(400, "Work");
  ASSERT_GT(retry, first);
  ShowKiosk(411, "Work");
  controller_.OnKioskRequestFinished(first, 411);
  controller_.OnShellCloseCancelled(source);
  EXPECT_TRUE(controller_.CanContinueKioskRequest(retry));
  EXPECT_EQ(controller_.SwitchKioskProfile(400, "Work"), 0);
  controller_.OnKioskRequestFinished(retry, 411);
  controller_.OnKioskRequestFinished(retry, 410);
  EXPECT_EQ(controller_.SwitchKioskProfile(400, "Work"), 0);
  controller_.OnBrowserWindowClosing(400);
  controller_.OnShellClosed(source);
  controller_.OnShellCloseCancelled(source);
  EXPECT_EQ(host_.close_requests,
            (std::vector<ShellId>{source, target, source}));
  EXPECT_EQ(host_.kiosk_requests.size(), 2u);
  EXPECT_TRUE(host_.closes.empty());
}

// Mac: KioskBrowserWindowController.swift:523-525,622,660-691. Neither
// side starts another handoff while the decision belongs to the source.
TEST_F(SessionRestoreTest, KioskSwitchWaitsOnBothSides) {
  RestoreTwoWindows();
  controller_.SetProfiles(
      {{"Default", "Personal", true}, {"Work", "Work", true}});
  const auto source = ShowKiosk(400);
  const auto id = controller_.SwitchKioskProfile(400, "Work");
  ASSERT_GT(id, 0);
  ShowKiosk(410, "Work");
  controller_.OnKioskRequestFinished(id, 410);
  host_.RunTasks();
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{source});
  EXPECT_EQ(controller_.SwitchKioskProfile(400, "Work"), 0);
  EXPECT_EQ(controller_.SwitchKioskProfile(410, "Default"), 0);
  host_.KillWindow(400);
  controller_.OnBrowserWindowClosing(400);
  EXPECT_EQ(controller_.SwitchKioskProfile(410, "Default"), 0);
  host_.Destroy(source);
  controller_.OnShellClosed(source);
  const auto next = controller_.SwitchKioskProfile(410, "Default");
  EXPECT_GT(next, id);
  controller_.OnKioskRequestFinished(next, 0);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{source});
  EXPECT_TRUE(host_.closes.empty());
  EXPECT_EQ(host_.dead_id_calls, 0);
}

// Mac: KioskBrowserWindowController.swift:524,691. Linux shell rule 71
// permits Show before the reply. Recheck a selection made in that gap.
TEST_F(SessionRestoreTest, KioskSwitchRechecksAnEarlySelection) {
  RestoreTwoWindows();
  controller_.SetProfiles(
      {{"Default", "Personal", true}, {"Work", "Work", true}});
  const auto source = ShowKiosk(400);
  const auto id = controller_.SwitchKioskProfile(400, "Work");
  ASSERT_GT(id, 0);
  ShowKiosk(410, "Work");
  const auto early = controller_.SwitchKioskProfile(410, "Default");
  ASSERT_GT(early, id);
  controller_.OnKioskRequestFinished(id, 410);
  EXPECT_FALSE(controller_.CanContinueKioskRequest(early));
  controller_.OnKioskRequestFinished(early, 0);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{source});
}

// Mac: KioskBrowserWindowController.swift:458-475,622-630,735-769.
// Rule 71: identical pages can finish in reverse order. Withdrawing one
// may re-enter, destroy that target and immediately retry on the source.
TEST_F(SessionRestoreTest, KioskSwitchReverseAndNestedRetry) {
  RestoreTwoWindows();
  controller_.SetProfiles({{"Work", "Work", true}});
  const auto a = InputKiosk(400);
  const auto b = InputKiosk(401);
  const auto first = controller_.SwitchKioskProfile(400, "Work");
  const auto second = controller_.SwitchKioskProfile(401, "Work");
  ASSERT_GT(first, 0);
  ASSERT_GT(second, first);
  ShowKiosk(410, "Work");
  const auto withdrawn = ShowKiosk(411, "Work");
  controller_.OnKioskRequestFinished(second, 411);
  controller_.OnKioskRequestFinished(first, 410);
  EXPECT_EQ(host_.close_requests, (std::vector<ShellId>{b, a}));
  int64_t retry = 0;
  host_.on_request_close = [&](ShellId shell) {
    ASSERT_EQ(shell, withdrawn);
    host_.KillWindow(411);
    controller_.OnBrowserWindowClosing(411);
    host_.Destroy(shell);
    controller_.OnShellClosed(shell);
    retry = controller_.SwitchKioskProfile(401, "Work");
  };
  controller_.OnShellCloseCancelled(b);
  host_.on_request_close = nullptr;
  ASSERT_GT(retry, second);
  controller_.OnKioskRequestFinished(second, 410);
  controller_.OnShellCloseCancelled(b);
  EXPECT_TRUE(controller_.CanContinueKioskRequest(retry));
  EXPECT_EQ(controller_.SwitchKioskProfile(400, "Work"), 0);
  controller_.OnKioskRequestFinished(retry, 0);
  host_.KillWindow(400);
  controller_.OnBrowserWindowClosing(400);
  host_.Destroy(a);
  controller_.OnShellClosed(a);
  EXPECT_EQ(host_.close_requests, (std::vector<ShellId>{b, a, withdrawn}));
  EXPECT_EQ(host_.dead_id_calls, 0);
  EXPECT_TRUE(host_.closes.empty());
  EXPECT_TRUE(host_.forced_closes.empty());
}

// Choice: stress the instance check by recycling a shell number even
// though rule 6 guarantees that a real shell id is never reused.
TEST_F(SessionRestoreTest, KioskSwitchLosesEitherInstance) {
  RestoreTwoWindows();
  controller_.SetProfiles({{"Work", "Work", true}});
  const auto source = ShowKiosk(400);
  const auto lost = controller_.SwitchKioskProfile(400, "Work");
  ASSERT_GT(lost, 0);
  const auto orphan = ShowKiosk(410, "Work");
  host_.KillWindow(400);
  controller_.OnBrowserWindowClosing(400);
  controller_.OnShellClosed(source);
  host_.next_id = source;
  ASSERT_EQ(ShowKiosk(401), source);
  host_.next_id = orphan + 1;
  const auto next = controller_.SwitchKioskProfile(401, "Work");
  ASSERT_GT(next, lost);
  controller_.OnKioskRequestFinished(lost, 410);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{orphan});
  EXPECT_TRUE(controller_.CanContinueKioskRequest(next));
  const auto target = ShowKiosk(411, "Work");
  controller_.OnKioskRequestFinished(next, 411);
  host_.KillWindow(411);
  controller_.OnBrowserWindowClosing(411);
  controller_.OnShellClosed(target);
  host_.next_id = target;
  ASSERT_EQ(ShowKiosk(412, "Work"), target);
  controller_.OnShellCloseCancelled(source);
  EXPECT_EQ(host_.close_requests, (std::vector<ShellId>{orphan, source}));
  EXPECT_EQ(PresentedIn(target), 412);
  EXPECT_TRUE(host_.closes.empty());
  EXPECT_TRUE(host_.forced_closes.empty());
}

// Mac: KioskBrowserWindowController.swift:377-438,458-497. Rule 71
// reports load, creation and first navigation failures alike as zero.
TEST_F(SessionRestoreTest, KioskSwitchFailureLeavesTheSourceAvailable) {
  RestoreTwoWindows();
  controller_.SetProfiles(
      {{"Default", "Personal", true}, {"Work", "Work", false}});
  const auto source = ShowKiosk(400);
  EXPECT_EQ(controller_.SwitchKioskProfile(200, "Work"), 0);
  EXPECT_EQ(controller_.SwitchKioskProfile(400, "Default"), 0);
  EXPECT_EQ(controller_.SwitchKioskProfile(400, "Missing"), 0);
  controller_.OnShellFrame(source, phi_framework::kShellFrameFullscreen, "");
  EXPECT_EQ(controller_.SwitchKioskProfile(400, "Work"), 0);
  controller_.OnShellFrame(source, 0, "");
  EXPECT_TRUE(host_.kiosk_requests.empty());
  host_.next_kiosk_request = 0;
  EXPECT_EQ(controller_.SwitchKioskProfile(400, "Work"), 0);
  host_.next_kiosk_request = 1;
  const auto failed = controller_.SwitchKioskProfile(400, "Work");
  ASSERT_GT(failed, 0);
  controller_.OnKioskRequestFinished(failed, 0);
  EXPECT_TRUE(host_.close_requests.empty());
  const auto retry = controller_.SwitchKioskProfile(400, "Work");
  ASSERT_GT(retry, failed);
  ASSERT_EQ(host_.kiosk_requests.size(), 3u);
  EXPECT_EQ(host_.kiosk_requests.back().url, "about:blank");
  const auto target = ShowKiosk(410, "Work");
  controller_.ReplaceStore(&source_);
  controller_.OnKioskRequestFinished(retry, 410);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{target});
  EXPECT_EQ(PresentedIn(source), 400);
  EXPECT_TRUE(host_.closes.empty());
  EXPECT_TRUE(host_.forced_closes.empty());
}

// Linux-differs: shell rules 17-20 and 40. A second page veto cannot
// be overridden by a forced close. Global quit owns its own close path.
TEST_F(SessionRestoreTest, KioskSwitchRespectsVetoAndQuit) {
  RestoreTwoWindows();
  controller_.SetProfiles({{"Work", "Work", true}});
  const auto source = ShowKiosk(400);
  const auto first = controller_.SwitchKioskProfile(400, "Work");
  ASSERT_GT(first, 0);
  const auto target = ShowKiosk(410, "Work");
  controller_.OnKioskRequestFinished(first, 410);
  controller_.OnShellCloseCancelled(source);
  controller_.OnShellCloseCancelled(target);
  host_.RunTasks();
  EXPECT_EQ(host_.close_requests, (std::vector<ShellId>{source, target}));
  EXPECT_EQ(PresentedIn(source), 400);
  EXPECT_EQ(PresentedIn(target), 410);

  const auto second = controller_.SwitchKioskProfile(400, "Work");
  ASSERT_GT(second, first);
  ShowKiosk(411, "Work");
  controller_.OnKioskRequestFinished(second, 411);
  host_.quit_in_progress = true;
  controller_.OnShellCloseCancelled(source);
  host_.RunTasks();
  EXPECT_EQ(host_.close_requests,
            (std::vector<ShellId>{source, target, source}));
  EXPECT_TRUE(host_.closes.empty());
  EXPECT_TRUE(host_.forced_closes.empty());
  host_.quit_in_progress = false;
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

// Mac: KioskBrowserContentViewController.swift:184-215. The toolbar
// follows the current tab. Linux shell rules 9 and 70: showing the first
// tab and delivering its state to the shell page can happen in either order.
TEST_F(SessionRestoreTest, KioskReadyReplaysTheLatestNavigation) {
  RestoreTwoWindows();
  host_.posts.clear();
  host_.shows.clear();
  host_.page_ready = false;
  const ShellId kiosk = framework_.Create(
      {.window = 400, .kind = phi_framework::WindowKind::kKiosk});
  ASSERT_NE(kiosk, 0);

  phi_framework::TabSnapshotView tab;
  tab.id = phi_framework::TabId{701};
  tab.index = 0;
  tab.active = true;
  tab.url = "http://127.0.0.1/first";
  tab.visible_url = tab.url;
  phi_framework::WindowSnapshotView view;
  view.window = phi_framework::WindowId{400};
  view.version = 1;
  view.profile_id = "Default";
  view.tabs = &tab;
  view.tab_count = 1;
  view.nav.url = tab.visible_url;
  controller_.OnWindowChanged(view, phi_framework::WindowChangeReason::kTabs);
  ExpectNoNav();
  EXPECT_EQ(host_.shows, std::vector<ShellId>{kiosk});

  std::string visible = "http://127.0.0.1/pending";
  std::string committed = "http://127.0.0.1/second";
  tab.visible_url = visible.c_str();
  tab.url = committed.c_str();
  tab.loading = true;
  view.version = 2;
  view.nav.url = tab.visible_url;
  view.nav.can_go_back = true;
  view.nav.loading = true;
  controller_.OnWindowChanged(view,
                              phi_framework::WindowChangeReason::kNavigation);

  // Snapshot views are borrowed for the call. Change the bytes in place
  // while both buffers and the views remain alive through ready.
  visible.back() = 'x';
  committed.back() = 'y';
  view.nav.can_go_back = false;
  ExpectNoNav();

  host_.page_ready = true;
  controller_.OnShellPageReady(kiosk);
  ExpectNavOnlyAt(kiosk, R"({"url":"http://127.0.0.1/pending",
                             "copy_url":"http://127.0.0.1/second",
                             "can_go_back":true,"loading":true})");
  EXPECT_EQ(host_.shows, std::vector<ShellId>{kiosk});
}

// Mac: KioskBrowserContentViewController.swift:184-215. Two windows can
// show the same pending address with different committed pages and history.
TEST_F(SessionRestoreTest, KioskReadyFirstKeepsSameUrlWindowsSeparate) {
  RestoreTwoWindows();
  controller_.OnShellPageReady(first_);
  controller_.OnShellPageReady(second_);
  host_.RunTasks();
  host_.posts.clear();
  host_.shows.clear();
  const ShellId left = framework_.Create(
      {.window = 400, .kind = phi_framework::WindowKind::kKiosk});
  const ShellId right = framework_.Create(
      {.window = 401, .kind = phi_framework::WindowKind::kKiosk});
  ASSERT_NE(left, 0);
  ASSERT_NE(right, 0);
  ASSERT_NE(left, right);
  ASSERT_NE(left, first_);
  ASSERT_NE(left, second_);
  ASSERT_NE(right, first_);
  ASSERT_NE(right, second_);
  controller_.OnShellPageReady(left);
  controller_.OnShellPageReady(right);
  host_.RunTasks();
  EXPECT_TRUE(host_.shows.empty());
  host_.posts.clear();

  phi_framework::TabSnapshotView tab;
  tab.id = phi_framework::TabId{702};
  tab.index = 0;
  tab.active = true;
  tab.loading = true;
  tab.visible_url = "http://127.0.0.1/same";
  tab.url = "http://127.0.0.1/left";
  phi_framework::WindowSnapshotView view;
  view.window = phi_framework::WindowId{400};
  view.version = 1;
  view.profile_id = "Default";
  view.tabs = &tab;
  view.tab_count = 1;
  view.nav.url = tab.visible_url;
  view.nav.loading = true;
  view.nav.can_go_back = true;
  constexpr std::string_view kLeft = R"({"url":"http://127.0.0.1/same",
                                        "copy_url":"http://127.0.0.1/left",
                                        "can_go_back":true})";
  controller_.OnWindowChanged(view, phi_framework::WindowChangeReason::kTabs);
  ExpectNavOnlyAt(left, kLeft);
  EXPECT_EQ(host_.shows, std::vector<ShellId>{left});

  auto other_tab = tab;
  other_tab.id = phi_framework::TabId{703};
  other_tab.url = "http://127.0.0.1/right";
  auto other = view;
  other.window = phi_framework::WindowId{401};
  other.tabs = &other_tab;
  other.nav.can_go_back = false;
  constexpr std::string_view kRight = R"({"url":"http://127.0.0.1/same",
                                         "copy_url":"http://127.0.0.1/right",
                                         "can_go_back":false})";
  controller_.OnWindowChanged(other, phi_framework::WindowChangeReason::kTabs);
  ExpectNavOnlyAt(right, kRight);
  EXPECT_EQ(host_.shows, (std::vector<ShellId>{left, right}));

  // A reload of the first shell page must not replay the last window's nav.
  controller_.OnShellPageReady(left);
  ExpectNavOnlyAt(left, kLeft);

  host_.KillWindow(400);
  controller_.OnBrowserWindowClosing(400);
  view.version = 2;
  tab.url = "http://127.0.0.1/late";
  controller_.OnWindowChanged(view, phi_framework::WindowChangeReason::kBulk);
  controller_.OnShellPageReady(left);
  ExpectNoNav();
  host_.Destroy(left);
  controller_.OnShellClosed(left);
  view.version = 3;
  controller_.OnWindowChanged(view, phi_framework::WindowChangeReason::kBulk);
  controller_.OnShellPageReady(left);
  ExpectNoNav();
  EXPECT_EQ(host_.dead_id_calls, 0);

  controller_.OnShellPageReady(right);
  ExpectNavOnlyAt(right, kRight);
  EXPECT_EQ(host_.shows, (std::vector<ShellId>{left, right}));
}

// Choice: the page measures the client area. Only web content
// fullscreen, not a fullscreen window, takes the toolbar's space.
TEST_F(SessionRestoreTest, KioskContentAreaFollowsTheShell) {
  RestoreTwoWindows();
  const auto left = ShowKiosk(400);
  const auto right = ShowKiosk(401);
  host_.posts.clear();
  host_.rects.clear();
  constexpr char kArea[] =
      R"({"v":1,"type":"content_rect","x":0,"y":38,"width":560,"height":612})";
  controller_.OnShellPageMessage(left, kArea);
  controller_.OnShellPageMessage(
      right,
      R"({"v":1,"type":"content_rect","x":0,"y":1,"width":0,"height":2})");
  ASSERT_EQ(host_.rects.size(), 1u);
  const auto rect = host_.rects.front();
  EXPECT_EQ(rect.shell, left);
  EXPECT_EQ(rect.x, 0);
  EXPECT_EQ(rect.y, 38);
  EXPECT_EQ(rect.width, 560);
  EXPECT_EQ(rect.height, 612);

  EXPECT_EQ(controller_.overlay().ContentArea(left),
            (OverlayRect{0, 38, 560, 612}));
  controller_.OnShellCloseRequested(left);
  controller_.OnShellPageMessage(left, kArea);
  EXPECT_EQ(host_.rects.size(), 1u);
}

TEST_F(SessionRestoreTest, KioskContentFullscreenFollowsTheShell) {
  RestoreTwoWindows();
  ShowKiosk(400);
  const auto right = ShowKiosk(401);
  host_.posts.clear();
  const auto expect_fullscreen = [&](bool active) {
    bool found = false;
    for (const auto& post : host_.posts) {
      EXPECT_EQ(post.shell, right);
      EXPECT_FALSE(HasStateSlice(post.json, "sidebar"));
      const auto slice = SliceOf(post.json, "content_fullscreen");
      if (!slice.empty()) {
        found = true;
        EXPECT_TRUE(HasMembers(
            slice, active ? R"({"active":true})" : R"({"active":false})"));
      }
    }
    EXPECT_TRUE(found);
    host_.posts.clear();
  };
  controller_.OnShellFrame(right, phi_framework::kShellFrameContentFullscreen,
                           "");
  expect_fullscreen(true);
  controller_.OnShellPageReady(right);
  expect_fullscreen(true);
  controller_.OnShellFrame(right, phi_framework::kShellFrameFullscreen, "");
  expect_fullscreen(false);
}

// Linux-differs: a Kiosk is a small window, so a page's fullscreen (a video)
// would be of no use inside it: the window fills the screen for the page. By
// its code Mac keeps the window's size
// (KioskBrowserWindowController.swift:840-844).
TEST_F(SessionRestoreTest, KioskPageFullscreenFillsTheScreenAndGivesItBack) {
  RestoreTwoWindows();
  ShowKiosk(400);
  const auto right = ShowKiosk(401);
  controller_.OnShellFrame(right, kMax, "");
  host_.window_actions.clear();
  // The page's request comes before the window has changed, and the window
  // manager's reports repeat what is known.
  controller_.OnShellFrame(right, kMax | kContent, "");
  EXPECT_EQ(host_.window_actions, (Actions{{right, kEnterFullscreen}}));
  controller_.OnShellFrame(right, kContent, "");
  controller_.OnShellFrame(right, kFull | kContent, "");
  controller_.OnShellFrame(right, kFull | kContent, "");
  EXPECT_EQ(host_.window_actions.size(), 1u);
  host_.window_actions.clear();
  // The page is out; the window follows. Its earlier size, and whether it
  // was maximized, is the window manager's: nothing else is asked.
  controller_.OnShellFrame(right, kFull, "");
  controller_.OnShellFrame(right, kFull, "");
  controller_.OnShellFrame(right, 0, "");
  controller_.OnShellFrame(right, kMax, "");
  EXPECT_EQ(host_.window_actions, (Actions{{right, kExitFullscreen}}));
}

// Mac: KioskBrowserWindowController.swift:834-843, a Kiosk has no fullscreen
// of its own. Chromium's command (F11) changes only the Browser's state.
TEST_F(SessionRestoreTest, KioskHasNoFullscreenWithoutThePage) {
  RestoreTwoWindows();
  const auto shell = ShowKiosk(400);
  host_.window_actions.clear();
  controller_.OnHostedWindowFullscreen(400, true, nullptr);
  controller_.OnShellFrame(shell, 0, "");
  host_.RunTasks();
  EXPECT_TRUE(host_.window_actions.empty());
  // Chromium reports no change when a page asks now, and the page still
  // gets the screen.
  controller_.OnShellFrame(shell, kContent, "");
  EXPECT_EQ(host_.window_actions, (Actions{{shell, kEnterFullscreen}}));
}

// Linux-differs: as above. The window's own reports decide nothing: one that
// lost the screen for a moment and has it again still leaves it with the page.
TEST_F(SessionRestoreTest, KioskPageTakesTheWindowAlongWhateverItReported) {
  RestoreTwoWindows();
  const auto shell = ShowKiosk(400);
  controller_.OnShellFrame(shell, kContent, "");
  controller_.OnShellFrame(shell, kFull | kContent, "");
  controller_.OnShellFrame(shell, kContent, "");
  controller_.OnShellFrame(shell, kFull | kContent, "");
  host_.window_actions.clear();
  controller_.OnShellFrame(shell, kFull, "");
  EXPECT_EQ(host_.window_actions, (Actions{{shell, kExitFullscreen}}));
}

// Choice: the page's latest word counts while the window is on its way.
TEST_F(SessionRestoreTest, KioskPageFullscreenAgainWhileTheWindowLeaves) {
  RestoreTwoWindows();
  const auto shell = ShowKiosk(400);
  controller_.OnShellFrame(shell, kContent, "");
  controller_.OnShellFrame(shell, kFull | kContent, "");
  controller_.OnShellFrame(shell, kFull, "");
  host_.window_actions.clear();
  controller_.OnShellFrame(shell, kFull | kContent, "");
  controller_.OnShellFrame(shell, kContent, "");
  controller_.OnShellFrame(shell, kFull | kContent, "");
  controller_.OnShellFrame(shell, kFull, "");
  EXPECT_EQ(host_.window_actions,
            (Actions{{shell, kEnterFullscreen}, {shell, kExitFullscreen}}));
}

// Linux-differs: as above. A question before the page is left ends its
// fullscreen (Chromium). The window that stays must not keep the screen.
TEST_F(SessionRestoreTest, KioskRefusedCloseGivesTheScreenBack) {
  RestoreTwoWindows();
  const auto shell = ShowKiosk(400);
  controller_.OnShellFrame(shell, kContent, "");
  controller_.OnShellFrame(shell, kFull | kContent, "");
  host_.window_actions.clear();
  controller_.OnShellCloseRequested(shell);
  controller_.OnShellFrame(shell, kFull, "");
  controller_.OnShellCloseCancelled(shell);
  controller_.OnShellFrame(shell, 0, "");
  EXPECT_EQ(host_.window_actions, (Actions{{shell, kExitFullscreen}}));
}

// Mac: KioskBrowserWindowController.swift:926-934.
TEST_F(SessionRestoreTest, KioskBesideAFullscreenOneHasItsOrdinarySize) {
  RestoreTwoWindows();
  const auto first = ShowKiosk(400);
  controller_.OnShellFrame(first, kContent, "");
  controller_.OnShellFrame(first, kFull | kContent, "");
  host_.window_actions.clear();
  const auto second = ShowKiosk(401);
  EXPECT_NE(second, first);
  EXPECT_EQ(host_.last_width, 560);
  EXPECT_EQ(host_.last_height, 650);
  controller_.OnShellFrame(second, 0, "");
  EXPECT_TRUE(host_.window_actions.empty());
}

// Choice: a host callback can replace the geometry or destroy the window.
TEST_F(SessionRestoreTest, KioskContentAreaRechecksAfterHostCallback) {
  RestoreTwoWindows();
  const auto shell = ShowKiosk(400);
  constexpr char kArea[] =
      R"({"v":1,"type":"content_rect","x":0,"y":38,"width":560,"height":612})";
  bool moved = false;
  host_.on_rect = [&](ShellId target) {
    EXPECT_EQ(shell, target);
    if (!moved) {
      moved = true;
      controller_.OnShellPageMessage(
          shell, R"({"v":1,"type":"content_rect","x":0,"y":0,"width":600,)"
                 R"("height":650})");
    }
  };
  controller_.OnShellPageMessage(shell, kArea);
  EXPECT_TRUE(moved);
  EXPECT_EQ(controller_.overlay().ContentArea(shell),
            (OverlayRect{0, 0, 600, 650}));
  host_.on_rect = [&](ShellId target) {
    host_.Destroy(target);
    controller_.OnShellClosed(target);
  };
  controller_.OnShellPageMessage(shell, kArea);
  EXPECT_EQ(controller_.overlay().ContentArea(shell), OverlayRect{});
  EXPECT_EQ(host_.dead_id_calls, 0);
}

// Mac: KioskBrowserWindowController.swift:326-346. No ordinary-window
// fallback, even before presentation or when a different window is active.
TEST_F(SessionRestoreTest, KioskNavigationOnlyForItsOwnBrowser) {
  controller_.SetTabBackend(&backend_);
  RestoreTwoWindows();
  const auto left = framework_.Create(
      {.window = 400, .kind = phi_framework::WindowKind::kKiosk});
  const auto right = ShowKiosk(401);
  KioskSnapshot(401, 702);
  backend_.calls.clear();
  auto send = [&](ShellId shell, const char* json) {
    controller_.OnShellPageMessage(shell, json);
    host_.RunTasks();
  };
  constexpr char kBack[] = R"({"v":1,"type":"nav_back"})";
  send(left, kBack);
  EXPECT_TRUE(backend_.calls.empty());
  KioskSnapshot(400, 701);
  controller_.OnShellActivated(first_);
  send(left, kBack);
  send(right, R"({"v":1,"type":"nav_forward"})");
  send(left, R"({"v":1,"type":"nav_reload"})");
  send(right, R"({"v":1,"type":"nav_stop"})");
  send(right, R"({"v":1,"type":"navigate","text":"about:blank"})");
  send(right, R"({"v":1,"type":"tab_close","tab":702})");
  EXPECT_EQ(backend_.calls,
            (std::vector<std::string>{"back 400", "forward 401", "reload 400",
                                      "stop 401"}));
  backend_.calls.clear();
  controller_.OnShellCloseRequested(left);
  send(left, kBack);
  EXPECT_TRUE(backend_.calls.empty());
  controller_.OnShellCloseCancelled(left);
  send(left, kBack);
  EXPECT_EQ(backend_.calls, std::vector<std::string>{"back 400"});
}

// Choice: a stale button cannot act without history or an active page.
TEST_F(SessionRestoreTest, KioskNavigationRequiresTheActivePageAndHistory) {
  controller_.SetTabBackend(&backend_);
  RestoreTwoWindows();
  const auto shell = ShowKiosk(400);
  KioskSnapshot(400, 701);
  phi_framework::TabSnapshotView tab;
  tab.id = phi_framework::TabId{701};
  tab.active = true;
  phi_framework::WindowSnapshotView view;
  view.window = phi_framework::WindowId{400};
  view.tabs = &tab;
  view.tab_count = 1;
  view.version = 2;
  controller_.OnWindowChanged(view, phi_framework::WindowChangeReason::kTabs);
  backend_.calls.clear();
  controller_.OnShellPageMessage(shell, R"({"v":1,"type":"nav_back"})");
  controller_.OnShellPageMessage(shell, R"({"v":1,"type":"nav_forward"})");
  controller_.OnShellPageMessage(shell, R"({"v":1,"type":"nav_stop"})");
  controller_.OnShellPageMessage(shell, R"({"v":1,"type":"nav_reload"})");
  host_.RunTasks();
  EXPECT_EQ(backend_.calls, std::vector<std::string>{"reload 400"});

  backend_.calls.clear();
  view.version = 3;
  view.tab_count = 0;
  controller_.OnWindowChanged(view, phi_framework::WindowChangeReason::kTabs);
  controller_.OnShellPageMessage(shell, R"({"v":1,"type":"nav_reload"})");
  host_.RunTasks();
  EXPECT_TRUE(backend_.calls.empty());
}

// Mac: KioskBrowserWindowController.swift:326-364. The presented Browser
// and shell must agree; a shortcut is dispatched after the callback.
TEST_F(SessionRestoreTest, KioskKeysUseTheMappedCommandOfTheSourceWindow) {
  host_.chromium_accelerators =
      R"([{"command":33002,"vk":82,"ctrl":true,"shift":false,"alt":false,)"
      R"("reserved":false}])";
  controller_.SetTabBackend(&backend_);
  RestoreTwoWindows();
  const auto left = ShowKiosk(400);
  const auto right = ShowKiosk(401);
  KioskSnapshot(400, 701);
  KioskSnapshot(401, 702);
  backend_.calls.clear();
  commands_.calls.clear();
  bool handled = false;
  controller_.OnShellKey(left, 401, kVkLeft, phi_framework::kShellKeyAlt,
                         &handled);
  EXPECT_FALSE(handled);
  controller_.OnShellKey(left, 400, kVkLeft, phi_framework::kShellKeyAlt,
                         &handled);
  EXPECT_TRUE(handled);
  handled = false;
  controller_.OnPageKey(401, kVkRight, false, false, true, &handled);
  EXPECT_TRUE(handled);
  EXPECT_TRUE(backend_.calls.empty());
  host_.RunTasks();
  EXPECT_EQ(backend_.calls,
            (std::vector<std::string>{"back 400", "forward 401"}));
  backend_.calls.clear();

  const auto custom = [](int vk) {
    return ShortcutOverride{ShortcutOverride::Kind::kCustom,
                            {vk, phi_framework::kShellKeyCtrl}};
  };
  controller_.SetShortcutOverrides({{kCommandIdReload, custom('E')},
                                    {kCommandIdForceReload, custom('I')},
                                    {kCommandIdStop, custom('Y')},
                                    {kCommandIdCopyUrl, custom('B')}});
  Key(400, 'R');
  EXPECT_TRUE(backend_.calls.empty());
  Key(400, 'E');
  Key(401, 'Y');
  EXPECT_EQ(backend_.calls,
            (std::vector<std::string>{"reload 400", "stop 401"}));
  Key(401, 'I');
  EXPECT_EQ(commands_.calls, std::vector<std::string>{"reload 401 bypass"});
  host_.posts.clear();
  Key(401, 'B');
  ASSERT_EQ(host_.posts.size(), 1u);
  EXPECT_EQ(host_.posts[0].shell, right);
  EXPECT_TRUE(HasMembers(host_.posts[0].json,
                         R"({"type":"copy_url",)"
                         R"("text":"http://127.0.0.1/committed"})"));
}

// Mac: PhiChromiumCoordinator.swift:1995-2003 and PhiAlert.swift:1049-1064.
// The key browser hosts the question. A second quit chord confirms it.
TEST_F(SessionRestoreTest, KioskQuitAsksOnTheKioskAndConfirmsOnce) {
  RestoreForKioskActions();
  const auto shell = InputKiosk(400);
  bool handled = false;
  controller_.OnShellKey(shell, 400, kVkQ, phi_framework::kShellKeyCtrl,
                         &handled);
  EXPECT_TRUE(handled);
  EXPECT_FALSE(controller_.overlay().DialogOpen(shell));
  host_.RunTasks();
  EXPECT_TRUE(controller_.overlay().DialogOpen(shell));
  EXPECT_FALSE(controller_.overlay().DialogOpen(first_));
  EXPECT_EQ(host_.quit_requests, 0);
  Key(400, kVkQ);
  EXPECT_FALSE(controller_.overlay().DialogOpen(shell));
  EXPECT_EQ(host_.quit_requests, 1);
  EXPECT_TRUE(host_.close_requests.empty());
}

// Mac: phi_app_controller_mac.mm:1500-1514. A Kiosk counts as a visible
// browser even if the last main window went away and the Kiosk stayed.
TEST_F(SessionRestoreTest, KioskQuitStillAsksAfterTheLastMainWindowIsGone) {
  const auto main = Open();
  framework_.ChromiumBrowser(100);
  const auto shell = InputKiosk(400);
  FinishClosing(100, main);
  ASSERT_EQ(host_.close_requests, std::vector<ShellId>{shell});
  Key(400, kVkQ);  // The page is being asked to leave.
  EXPECT_FALSE(controller_.overlay().DialogOpen(shell));
  EXPECT_EQ(host_.quit_requests, 0);
  controller_.OnShellCloseCancelled(shell);
  Key(400, kVkQ);
  EXPECT_TRUE(controller_.overlay().DialogOpen(shell));
  EXPECT_EQ(host_.quit_requests, 0);
  Key(400, kVkQ);
  EXPECT_EQ(host_.quit_requests, 1);
}

// Mac: main_menu_builder.mm:98-101, AppController+Menu.swift:3787-3789.
// The application opens Settings on the current key, not an old one.
TEST_F(SessionRestoreTest, KioskSettingsFollowsTheUsersShortcut) {
  RestoreForKioskActions();
  const auto shell = InputKiosk(400);
  SettingsWindow settings(&host_);
  controller_.SetSettings(&settings);
  const auto press = [&](int vk) {
    bool handled = false;
    controller_.OnShellKey(shell, 400, vk, phi_framework::kShellKeyCtrl,
                           &handled);
    host_.RunTasks();
    return handled;
  };
  controller_.SetShortcutOverrides({{kCommandIdOpenSettings, {}}});
  press(kVkOemComma);
  EXPECT_EQ(settings.shell(), 0);
  controller_.SetShortcutOverrides({{kCommandIdOpenSettings,
                                     {ShortcutOverride::Kind::kCustom,
                                      {'I', phi_framework::kShellKeyCtrl}}}});
  press(kVkOemComma);
  EXPECT_EQ(settings.shell(), 0);
  Key(400, 'I');
  EXPECT_NE(settings.shell(), 0);
  settings.Close();
  controller_.SetShortcutOverrides({});
  EXPECT_TRUE(press(kVkOemComma));
  EXPECT_NE(settings.shell(), 0);
  settings.Close();
  controller_.SetSettings(nullptr);
}

// Mac: browser_commands.cc:1458-1513. Both window commands start at
// the Kiosk's browser, even with a main window on another profile.
TEST_F(SessionRestoreTest, KioskNewWindowsUseTheSourceBrowser) {
  RestoreForKioskActions();
  const auto shell = TransferSource("http://127.0.0.1/new", 400, "Work");
  commands_.calls.clear();
  bool handled = false;
  controller_.OnShellKey(shell, 400, 'N', phi_framework::kShellKeyCtrl,
                         &handled);
  EXPECT_TRUE(handled);
  EXPECT_TRUE(commands_.calls.empty());
  host_.RunTasks();
  EXPECT_EQ(commands_.calls, std::vector<std::string>{"exec 400 34000"});
  commands_.calls.clear();
  handled = false;
  controller_.OnShellKey(
      shell, 400, 'N',
      phi_framework::kShellKeyCtrl | phi_framework::kShellKeyShift, &handled);
  EXPECT_TRUE(handled);
  EXPECT_TRUE(commands_.calls.empty());
  host_.RunTasks();
  EXPECT_EQ(commands_.calls, std::vector<std::string>{"exec 400 34001"});
  EXPECT_TRUE(backend_.calls.empty());
}

// Mac: PhiAlert.swift:1049-1064. The shortcut answers the application's
// existing quit question even from a different window.
TEST_F(SessionRestoreTest, KioskQuitConfirmsTheMainWindowsQuestion) {
  RestoreForKioskActions();
  const auto shell = InputKiosk(400);
  Key(200, kVkQ);
  ASSERT_TRUE(controller_.overlay().DialogOpen(first_));
  Key(400, kVkQ);
  EXPECT_FALSE(controller_.overlay().DialogOpen(first_));
  EXPECT_FALSE(controller_.overlay().DialogOpen(shell));
  EXPECT_EQ(host_.quit_requests, 1);
}

// Choice: keep the Kiosk's menu modal, but dismiss its input panel for
// application shortcuts. As for navigation, a stale press cannot act.
TEST_F(SessionRestoreTest, KioskApplicationKeysRespectTheMenuAndInputPanel) {
  RestoreForKioskActions();
  controller_.SetTabBackend(&backend_);
  const auto shell = InputKiosk(400);
  controller_.OnShellPageReady(shell);
  Page(shell, R"({"v":1,"type":"kiosk_space_menu","x":500,"y":7,)"
              R"("width":20,"height":24})");
  ASSERT_TRUE(controller_.overlay().MenuOpen(shell));
  commands_.calls.clear();
  Key(400, 'N');
  Key(400, kVkQ);
  EXPECT_TRUE(controller_.overlay().MenuOpen(shell));
  EXPECT_TRUE(commands_.calls.empty());
  EXPECT_EQ(host_.quit_requests, 0);
  controller_.OnShellDeactivated(shell);
  controller_.OnShellActivated(shell);
  ASSERT_NE(Address(shell), 0u);
  Key(400, 'N');
  EXPECT_FALSE(controller_.overlay().InputPanelOpen(shell));
  EXPECT_EQ(commands_.calls, std::vector<std::string>{"exec 400 34000"});

  bool handled = false;
  controller_.OnShellKey(shell, 400, kVkQ, phi_framework::kShellKeyCtrl,
                         &handled);
  EXPECT_TRUE(handled);
  controller_.OnShellDeactivated(shell);
  host_.RunTasks();
  EXPECT_FALSE(controller_.overlay().DialogOpen(shell));
  EXPECT_EQ(host_.quit_requests, 0);
}

// Mac: browser_command_controller.cc:1341-1344,1704,1831-1839. The
// browser that owns the page runs the user's replacement shortcuts.
TEST_F(SessionRestoreTest, KioskPageCommandsTargetOnlyTheirOwnBrowser) {
  RestoreForKioskActions();
  InputKiosk(400);
  for (int id : {kCommandIdFind, kCommandIdPrint, kCommandIdZoomPlus,
                 kCommandIdZoomMinus, kCommandIdZoomNormal}) {
    SCOPED_TRACE(id);
    controller_.SetShortcutOverrides({{id,
                                       {ShortcutOverride::Kind::kCustom,
                                        {'I', phi_framework::kShellKeyCtrl}}}});
    commands_.calls.clear();
    Key(400, 'I');
    EXPECT_EQ(commands_.calls,
              std::vector<std::string>{"exec 400 " + std::to_string(id)});
    EXPECT_TRUE(backend_.calls.empty());
  }
}

// Mac: main_menu_builder.mm:207-208,237-259,384-389 and
// browser_command_controller.cc:1831-1839. Keep native page bindings
// and the responder chain until the user moves a shortcut.
TEST_F(SessionRestoreTest, KioskPageCommandsLeaveDefaultKeysToChromium) {
  host_.chromium_accelerators =
      R"([{"command":37000,"vk":70,"ctrl":true,"shift":false,"alt":false,)"
      R"("reserved":false}])";
  RestoreForKioskActions();
  InputKiosk(400);
  commands_.calls.clear();
  constexpr std::array<int32_t, 8> kKeys{'F', 'G', 'P', '0',
                                         'A', 'C', 'V', 'X'};
  for (int32_t vk : kKeys) {
    SCOPED_TRACE(vk);
    bool handled = false;
    controller_.OnPageKey(400, vk, true, false, false, &handled);
    EXPECT_FALSE(handled);
  }
  host_.RunTasks();
  EXPECT_TRUE(commands_.calls.empty());
  EXPECT_TRUE(backend_.calls.empty());
  controller_.SetShortcutOverrides({{kCommandIdFind,
                                     {ShortcutOverride::Kind::kCustom,
                                      {'I', phi_framework::kShellKeyCtrl}}}});
  Key(400, 'F');
  EXPECT_TRUE(commands_.calls.empty());
  Key(400, 'I');
  EXPECT_EQ(commands_.calls, std::vector<std::string>{"exec 400 37000"});
}

// Mac: CommandDispatcher.swift:24,133,463-464. Consume History without
// navigating the page or opening a tab in the last main window.
TEST_F(SessionRestoreTest, KioskHistoryConsumesDefaultAndMovedKeys) {
  host_.chromium_accelerators =
      R"([{"command":40010,"vk":72,"ctrl":true,"shift":false,"alt":false,)"
      R"("reserved":false}])";
  RestoreForKioskActions();
  InputKiosk(400);
  commands_.calls.clear();
  host_.posts.clear();
  Key(400, 'H');
  controller_.SetShortcutOverrides({{kCommandIdShowHistory,
                                     {ShortcutOverride::Kind::kCustom,
                                      {'I', phi_framework::kShellKeyCtrl}}}});
  Key(400, 'H');
  Key(400, 'I');
  EXPECT_TRUE(commands_.calls.empty());
  EXPECT_TRUE(backend_.calls.empty());
  EXPECT_TRUE(host_.posts.empty());
}

// Choice: as on a main window, the first new window after Stay belongs
// to the live session (Mac SpaceManager.swift:5481-5510). A global quit
// has no shell cancellation callback.
TEST_F(SessionRestoreTest, KioskNewWindowsAfterStayJoinTheNextSession) {
  RestoreForKioskActions();
  InputKiosk(400);
  QuitChord(400);
  ASSERT_TRUE(host_.quit_in_progress);
  ASSERT_TRUE(controller_.quitting());
  commands_.calls.clear();
  Key(400, 'N');
  EXPECT_TRUE(commands_.calls.empty());
  EXPECT_TRUE(controller_.quitting());
  host_.quit_in_progress = false;
  Key(400, 'N');
  ASSERT_EQ(commands_.calls, std::vector<std::string>{"exec 400 34000"});
  EXPECT_FALSE(controller_.quitting());
  ASSERT_NE(framework_.ChromiumBrowser(600), 0);
  ASSERT_EQ(source_.record.size(), 3u);
  EXPECT_EQ(source_.record[2].window_map.count(600), 1u);
}

// Mac: PhiAlert.swift:1049-1064. A chord following the Quit button
// must not ask again while that button's task is still queued.
TEST_F(SessionRestoreTest, KioskQuitButtonAndChordOnlyQuitOnce) {
  RestoreForKioskActions();
  const auto shell = InputKiosk(400);
  Key(400, kVkQ);
  const auto id = OverlayId(LastOverlay(shell, R"({"kind":"dialog"})"));
  ASSERT_NE(id, 0u);
  OverlaySend(shell, id, R"("type":"button","button":"quit")");
  ASSERT_EQ(host_.quit_requests, 0);
  Key(400, kVkQ);
  EXPECT_EQ(host_.quit_requests, 1);
  EXPECT_FALSE(controller_.overlay().DialogOpen(shell));
  Key(400, kVkQ);  // Still waiting for the pages to agree.
  EXPECT_EQ(host_.quit_requests, 1);
  EXPECT_FALSE(controller_.overlay().DialogOpen(shell));
}

// Linux-differs: the fixed Chromium toggle (accelerator_table.cc:165)
// would dock tools in a Kiosk. Consume it there like Open DevTools,
// including a second binding Chromium could export for that command.
TEST_F(SessionRestoreTest, KioskConsumesDevToolsToggleAndItsNativeAliases) {
  host_.chromium_accelerators =
      R"([{"command":40237,"vk":123,"ctrl":false,"shift":false,"alt":false,)"
      R"("reserved":false},{"command":40237,"vk":73,"ctrl":true,)"
      R"("shift":false,"alt":false,"reserved":false}])";
  RestoreForKioskActions();
  InputKiosk(400);
  commands_.calls.clear();
  constexpr int kF12 = 0x7B;
  const auto press = [&](int64_t browser) {
    bool handled = false;
    controller_.OnPageKey(browser, kF12, false, false, false, &handled);
    EXPECT_TRUE(handled);
    host_.RunTasks();
  };
  press(400);
  Key(400, 'I');
  EXPECT_TRUE(commands_.calls.empty());
  press(200);
  EXPECT_EQ(commands_.calls, std::vector<std::string>{"exec 200 40237"});
}

// Mac: KioskBrowserWindowController.swift:326-364. Both close commands
// ask their respective shell and allow the page to veto the close.
TEST_F(SessionRestoreTest, KioskCloseKeysWaitForThisWindowsDecision) {
  RestoreTwoWindows();
  const auto left = ShowKiosk(400);
  const auto right = ShowKiosk(401);
  KioskSnapshot(400, 701);
  KioskSnapshot(401, 702);
  bool handled = false;
  controller_.OnPageKey(400, 'W', true, false, false, &handled);
  EXPECT_TRUE(handled);
  EXPECT_TRUE(host_.close_requests.empty());
  host_.RunTasks();
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{left});
  controller_.OnShellCloseRequested(left);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{left});
  host_.posts.clear();
  controller_.OnShellPageReady(left);
  ExpectNoNav();
  controller_.OnShellCloseCancelled(left);
  ExpectNavOnlyAt(left, R"({"url":"http://127.0.0.1/same"})");
  handled = false;
  controller_.OnShellKey(
      right, 401, 'W',
      phi_framework::kShellKeyCtrl | phi_framework::kShellKeyShift, &handled);
  EXPECT_TRUE(handled);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{left});
  host_.RunTasks();
  EXPECT_EQ(host_.close_requests, (std::vector<ShellId>{left, right}));
  EXPECT_TRUE(host_.closes.empty());
  EXPECT_TRUE(commands_.calls.empty());
}

// Choice: the deferred key belongs to the original activation and tab,
// even if a replacement has the very same address.
TEST_F(SessionRestoreTest, KioskKeysExpireOnReplacementBlurAndClose) {
  controller_.SetTabBackend(&backend_);
  RestoreTwoWindows();
  const auto shell = ShowKiosk(400);
  KioskSnapshot(400, 701);
  backend_.calls.clear();
  auto back = [&] {
    bool handled = false;
    controller_.OnPageKey(400, kVkLeft, false, false, true, &handled);
    EXPECT_TRUE(handled);
  };
  back();
  KioskSnapshot(400, 703, 2);
  back();
  controller_.OnShellDeactivated(shell);
  controller_.OnShellActivated(shell);
  back();
  controller_.OnShellCloseRequested(shell);
  controller_.OnShellCloseCancelled(shell);
  host_.RunTasks();
  EXPECT_TRUE(backend_.calls.empty());

  back();
  host_.KillWindow(400);
  controller_.OnBrowserWindowClosing(400);
  controller_.OnShellCloseCancelled(shell);
  host_.Destroy(shell);
  controller_.OnShellClosed(shell);
  host_.RunTasks();
  EXPECT_TRUE(backend_.calls.empty());
  EXPECT_EQ(host_.dead_id_calls, 0);
}

// Choice: a refused close must restore the current page, including a
// navigation which completed while the decision was pending.
TEST_F(SessionRestoreTest, KioskStayReplaysChangesDuringClose) {
  controller_.SetTabBackend(&backend_);
  RestoreTwoWindows();
  const auto shell = ShowKiosk(400);
  KioskSnapshot(400, 701);
  host_.posts.clear();
  backend_.calls.clear();
  controller_.OnShellCloseRequested(shell);
  phi_framework::TabSnapshotView tab;
  tab.id = phi_framework::TabId{701};
  tab.active = true;
  tab.url = "http://127.0.0.1/done";
  phi_framework::WindowSnapshotView view;
  view.window = phi_framework::WindowId{400};
  view.version = 2;
  view.tabs = &tab;
  view.tab_count = 1;
  view.nav.url = tab.url;
  controller_.OnWindowChanged(view,
                              phi_framework::WindowChangeReason::kNavigation);
  controller_.OnShellPageReady(shell);
  ExpectNoNav();
  controller_.OnShellCloseCancelled(shell);
  ExpectNavOnlyAt(shell, R"({"url":"http://127.0.0.1/done",
                             "can_go_back":false,"loading":false})");
  controller_.OnShellPageMessage(shell, R"({"v":1,"type":"nav_back"})");
  controller_.OnShellPageMessage(shell, R"({"v":1,"type":"nav_stop"})");
  EXPECT_TRUE(backend_.calls.empty());
}

// Choice: the shell can disappear inside either callback. No second
// message to a dead recipient, and no fallback to a regular window.
TEST_F(SessionRestoreTest, KioskReadyRechecksAfterShowingOrPosting) {
  RestoreTwoWindows();
  const auto left = framework_.Create(
      {.window = 400, .kind = phi_framework::WindowKind::kKiosk});
  const auto right = ShowKiosk(401);
  KioskSnapshot(401, 702);
  host_.posts.clear();
  host_.on_show = [&](ShellId shell) {
    EXPECT_EQ(shell, left);
    host_.Destroy(shell);
    controller_.OnShellClosed(shell);
  };
  KioskSnapshot(400, 701);
  ExpectNoNav();
  host_.on_post = [&](ShellId shell) {
    EXPECT_EQ(shell, right);
    host_.Destroy(shell);
    controller_.OnShellClosed(shell);
  };
  controller_.OnShellPageReady(right);
  EXPECT_EQ(host_.dead_id_calls, 0);
  host_.on_post = nullptr;
  host_.on_show = nullptr;
}

// Choice: unsupported commands stay outside this handler. Ordinary
// browsers still use the existing command host, even with a Kiosk up.
TEST_F(SessionRestoreTest, KioskKeysKeepOrdinaryWindowsSeparate) {
  controller_.SetTabBackend(&backend_);
  RestoreTwoWindows();
  const auto shell = ShowKiosk(400);
  KioskSnapshot(400, 701);
  commands_.calls.clear();
  backend_.calls.clear();
  bool handled = false;
  controller_.OnPageKey(400, 'L', true, false, false, &handled);
  EXPECT_FALSE(handled);
  controller_.OnShellKey(shell, 400, 'T', phi_framework::kShellKeyCtrl,
                         &handled);
  EXPECT_FALSE(handled);
  controller_.OnPageKey(400, 'R', true, false, false, &handled);
  EXPECT_TRUE(handled);
  controller_.OnShellPageReady(shell);
  host_.RunTasks();
  EXPECT_TRUE(backend_.calls.empty());
  EXPECT_TRUE(commands_.calls.empty());
  Key(100, 'R');
  EXPECT_EQ(commands_.calls, std::vector<std::string>{"reload 100"});
  EXPECT_TRUE(backend_.calls.empty());
}

// Choice: conflicting active rows cannot identify a navigation target.
TEST_F(SessionRestoreTest, KioskNavigationRejectsAmbiguousActiveTabs) {
  controller_.SetTabBackend(&backend_);
  RestoreTwoWindows();
  const auto shell = ShowKiosk(400);
  KioskSnapshot(400, 701);
  std::vector<phi_framework::TabSnapshotView> tabs(2);
  tabs[0].id = phi_framework::TabId{701};
  tabs[1].id = phi_framework::TabId{702};
  tabs[0].active = true;
  tabs[1].active = true;
  phi_framework::WindowSnapshotView view;
  view.window = phi_framework::WindowId{400};
  view.version = 2;
  view.tabs = tabs.data();
  view.tab_count = tabs.size();
  view.nav.can_go_back = true;
  backend_.calls.clear();
  controller_.OnWindowChanged(view, phi_framework::WindowChangeReason::kTabs);
  controller_.OnShellPageMessage(shell, R"({"v":1,"type":"nav_back"})");
  host_.RunTasks();
  EXPECT_TRUE(backend_.calls.empty());
}

// Choice: even a first tab received during close must wait for Stay.
TEST_F(SessionRestoreTest, KioskStayPresentsAPendingFirstTabOnce) {
  RestoreTwoWindows();
  const auto shell = framework_.Create(
      {.window = 400, .kind = phi_framework::WindowKind::kKiosk});
  host_.shows.clear();
  host_.posts.clear();
  controller_.OnShellCloseRequested(shell);
  KioskSnapshot(400, 701);
  ExpectNoNav();
  EXPECT_TRUE(host_.shows.empty());
  controller_.OnShellCloseCancelled(shell);
  controller_.OnShellCloseCancelled(shell);
  EXPECT_EQ(host_.shows, std::vector<ShellId>{shell});
  ExpectNavOnlyAt(shell, R"({"url":"http://127.0.0.1/same"})");
  controller_.OnShellCloseRequested(shell);
  bool handled = false;
  controller_.OnHostedWindowShow(400, true, &handled);
  EXPECT_TRUE(handled);
  EXPECT_EQ(host_.shows, std::vector<ShellId>{shell});
}

// Mac: KioskBrowserWindowController.swift:344-356,1171-1185.
// On Linux even an empty starting value targets the current tab.
TEST_F(SessionRestoreTest, KioskInputTargetsTheSourcePage) {
  controller_.SetTabBackend(&backend_);
  RestoreTwoWindows();
  auto first = InputKiosk(400);
  auto other = InputKiosk(401);
  backend_.calls.clear();
  auto id = Address(first);
  ASSERT_NE(id, 0u);
  EXPECT_TRUE(OverlayHas(
      LastOverlay(first, R"({"kind":"input"})"),
      R"({"text":"http://127.0.0.1/same","x":16,"y":202,"width":528})"));
  SubmitAt(other, id, R"("text":"wrong")");
  EXPECT_TRUE(backend_.calls.empty());
  SubmitAt(first, id, R"("text":"phi://version")");
  EXPECT_EQ(backend_.calls,
            std::vector<std::string>{"navigate 400 chrome://version"});
  backend_.calls.clear();
  Key(401, 'L');
  auto page = LastOverlay(other, R"({"kind":"input"})");
  ASSERT_TRUE(OverlayHas(page, R"({"text":"http://127.0.0.1/same"})"));
  Key(401, 'L');
  EXPECT_FALSE(controller_.overlay().InputPanelOpen(other));
  Key(401, 'T');
  auto blank = LastOverlay(other, R"({"kind":"input"})");
  ASSERT_TRUE(OverlayHas(blank, R"({"text":""})"));
  SubmitAt(other, OverlayId(page), R"("text":"old")");
  SubmitAt(other, OverlayId(blank), R"("text":"new search")");
  EXPECT_EQ(backend_.calls,
            std::vector<std::string>{"navigate 401 new search"});
}

// Choice: only a delivered and still mapped Chromium search chord.
TEST_F(SessionRestoreTest, KioskInputRemappedAndSearchCommands) {
  host_.chromium_accelerators =
      R"([{"command":39002,"vk":69,"ctrl":true,"shift":false,"alt":false,)"
      R"("reserved":false}])";
  controller_.SetTabBackend(&backend_);
  RestoreTwoWindows();
  const auto shell = InputKiosk(400);
  controller_.SetShortcutOverrides({{kCommandIdFocusAddressBar,
                                     {ShortcutOverride::Kind::kCustom,
                                      {'U', phi_framework::kShellKeyCtrl}}}});
  Key(400, 'E');
  EXPECT_TRUE(
      OverlayHas(LastOverlay(shell, R"({"kind":"input"})"), R"({"text":""})"));
  controller_.OnOverlayOutsidePress(shell, 0, 0);
  Key(400, 'U');
  EXPECT_TRUE(OverlayHas(LastOverlay(shell, R"({"kind":"input"})"),
                         R"({"text":"http://127.0.0.1/same"})"));
}

// Linux uses one current-page navigation, even when resolving an engine
// calls the controller back. Empty or unavailable engines do nothing.
TEST_F(SessionRestoreTest, KioskInputEngineRechecksAfterLookup) {
  controller_.SetTabBackend(&backend_);
  RestoreTwoWindows();
  const auto shell = InputKiosk(400);
  backend_.keyword_urls["e|term"] = "https://engine.test/find?q=term";
  backend_.calls.clear();
  constexpr char kTerm[] = R"("text":" term ","keyword":"e")";
  SubmitAt(shell, Address(shell), R"("text":" ","keyword":"e")");
  SubmitAt(shell, Address(shell), R"("text":"word","keyword":"absent")");
  SubmitAt(shell, Address(shell), kTerm);
  EXPECT_EQ(backend_.calls,
            (std::vector<std::string>{
                "keyword_url 400 absent 'word'", "keyword_url 400 e 'term'",
                "navigate 400 https://engine.test/find?q=term"}));
  backend_.calls.clear();
  backend_.on_call = [&](const std::string& call) {
    if (call.starts_with("keyword_url")) {
      KioskSnapshot(400, 706, 2);
    }
  };
  SubmitAt(shell, Address(shell), kTerm);
  EXPECT_EQ(backend_.calls,
            std::vector<std::string>{"keyword_url 400 e 'term'"});
  backend_.on_call = nullptr;
}

// Choice: losing the source ends the panel, including a close later vetoed.
TEST_F(SessionRestoreTest, KioskInputDropsLateSubmits) {
  controller_.SetTabBackend(&backend_);
  RestoreTwoWindows();
  const auto shell = InputKiosk(400);
  backend_.calls.clear();
  auto id = Address(shell);
  ASSERT_NE(id, 0u);
  controller_.OnShellDeactivated(shell);
  SubmitAt(shell, id, R"("text":"stale")");
  controller_.OnShellActivated(shell);
  id = Address(shell);
  controller_.OnShellCloseRequested(shell);
  controller_.OnShellCloseCancelled(shell);
  SubmitAt(shell, id, R"("text":"stale")");
  id = Address(shell);
  KioskSnapshot(400, 708, 2);
  SubmitAt(shell, id, R"("text":"stale")");
  EXPECT_TRUE(backend_.calls.empty());
  EXPECT_FALSE(controller_.overlay().ModalOpen(shell));
}

// The same text and original line can be published twice.
TEST_F(SessionRestoreTest, KioskInputBatchesAreLocalToThePanel) {
  controller_.SetTabBackend(&backend_);
  RestoreTwoWindows();
  const auto shell = InputKiosk(400);
  auto id = Address(shell);
  ASSERT_NE(id, 0u);
  constexpr char kQuery[] =
      R"("type":"omnibox_query","text":"same","prevent_inline":false)";
  constexpr char kFirst[] =
      R"({"input":"same","matches":[{"line":7,"url":"https://first.test/",)"
      R"("hasTabMatch":true,"deletable":true},{"line":9,"type":"search-other-engine",)"
      R"("engine":"First","keyword":"e","url":""}]})";
  constexpr char kNext[] =
      R"({"input":"same","matches":[{"line":7,"url":"https://other.test/"},)"
      R"({"line":9,"type":"search-other-engine","engine":"Next","keyword":"n","url":""}]})";
  const auto results = [&] {
    return LastOverlay(shell, R"({"type":"omnibox_results"})");
  };
  backend_.calls.clear();
  backend_.on_call = [&](const std::string& call) {
    if (call.starts_with("omnibox_start")) {
      controller_.OnOmniboxResults(400, kFirst);
    }
  };
  OverlaySend(shell, id, kQuery);
  EXPECT_EQ(backend_.calls,
            std::vector<std::string>{"omnibox_start 400 'same' 0"});
  backend_.on_call = nullptr;
  ASSERT_FALSE(results().empty());
  const auto first = OverlayMessage(results()).FindInt("batch");
  if (!first.has_value()) {
    FAIL() << "Missing batch for the first result set";
  }
  EXPECT_NE(results().find("first.test"), std::string::npos);
  EXPECT_NE(results().find("First"), std::string::npos);
  controller_.OnOmniboxResults(401, kNext);
  EXPECT_EQ(OverlayMessage(results()).FindInt("batch"), first);
  controller_.OnOmniboxResults(400, kNext);
  EXPECT_NE(OverlayMessage(results()).FindInt("batch"), first);
  backend_.calls.clear();
  OverlaySend(
      shell, id,
      R"("type":"omnibox_delete","line":7,"batch":)" + std::to_string(*first));
  SubmitAt(shell, id,
           R"("text":"same","line":7,"switch_tab":true,"batch":)" +
               std::to_string(*first));
  EXPECT_TRUE(backend_.calls.empty());
  EXPECT_TRUE(controller_.overlay().InputPanelOpen(shell));
  controller_.OnOverlayOutsidePress(shell, 0, 0);
  controller_.OnOmniboxResults(400, kFirst);
  EXPECT_NE(OverlayMessage(results()).FindInt("batch"), first);

  id = Address(shell);
  OverlaySend(shell, id, kQuery);
  controller_.OnOmniboxResults(400, kNext);
  const auto latest = OverlayMessage(results()).FindInt("batch");
  if (!latest.has_value()) {
    FAIL() << "Missing batch for the reopened result set";
  }
  backend_.keyword_urls["n|same"] = "https://new.test/query";
  backend_.calls.clear();
  SubmitAt(shell, id,
           R"("text":"same","keyword":"n","site":true,"batch":)" +
               std::to_string(*latest));
  EXPECT_EQ(backend_.calls,
            (std::vector<std::string>{"keyword_url 400 n 'same'",
                                      "navigate 400 https://new.test/",
                                      "omnibox_stop 400"}));
}

// Choice: replacing the panel inside a framework call cannot let the old
// stop clear a fresh query. A lost source cannot receive results.
TEST_F(SessionRestoreTest, KioskInputNestedQueryAndLateAnswer) {
  controller_.SetTabBackend(&backend_);
  RestoreTwoWindows();
  const auto shell = InputKiosk(400);
  const auto id = Address(shell);
  constexpr char kQuery[] =
      R"("type":"omnibox_query","text":"same","prevent_inline":false)";
  OverlaySend(shell, id, kQuery);
  backend_.calls.clear();
  backend_.on_call = [&](const std::string& call) {
    if (call.starts_with("navigate")) {
      Address(shell);
      EXPECT_TRUE(controller_.overlay().InputPanelOpen(shell));
    }
  };
  SubmitAt(shell, id, R"("text":"typed")");
  backend_.on_call = nullptr;
  // OverlayManager publishes the new id after the outer callback.
  const auto replacement = OverlayId(LastOverlay(shell, R"({"kind":"input"})"));
  ASSERT_NE(replacement, id);
  OverlaySend(shell, replacement, kQuery);
  ASSERT_FALSE(backend_.calls.empty());
  EXPECT_EQ(backend_.calls.back(), "omnibox_start 400 'same' 0");
  controller_.OnShellDeactivated(shell);
  EXPECT_EQ(backend_.calls.back(), "omnibox_stop 400");
  controller_.OnOmniboxResults(400, R"({"input":"same","matches":[]})");
  EXPECT_TRUE(LastOverlay(shell, R"({"type":"omnibox_results"})").empty());
}

// Filtering can move a browser line to a different display index. A tab
// match, even with Ctrl, is a single current-page open. Never retry.
TEST_F(SessionRestoreTest, KioskInputCurrentLineAndDeletableOnly) {
  controller_.SetTabBackend(&backend_);
  RestoreTwoWindows();
  const auto shell = InputKiosk(400);
  const auto id = Address(shell);
  ASSERT_NE(id, 0u);
  constexpr char kQuery[] =
      R"("type":"omnibox_query","text":"same","prevent_inline":true)";
  OverlaySend(shell, id, kQuery);
  const auto publish = [&](const char* json) {
    controller_.OnOmniboxResults(400, json);
    auto post = LastOverlay(shell, R"({"type":"omnibox_results"})");
    EXPECT_EQ(post.find(R"(hasTabMatch\":true)"), std::string::npos);
    return OverlayMessage(post).FindInt("batch").value_or(0);
  };
  const int old = publish(
      R"({"input":"same","matches":[{"line":9,"url":"https://a.test/","deletable":true}]})");
  ASSERT_GT(old, 0);
  constexpr char kNext[] =
      R"({"input":"same","matches":[{"line":4,"url":"https://a.test/"},)"
      R"({"line":9,"url":"https://b.test/","deletable":true,"hasTabMatch":true}]})";
  const int batch = publish(kNext);
  ASSERT_GT(batch, old);
  backend_.calls.clear();
  const auto remove = [&](int line, int version) {
    OverlaySend(shell, id,
                R"("type":"omnibox_delete","line":)" + std::to_string(line) +
                    R"(,"batch":)" + std::to_string(version));
  };
  remove(9, old);
  remove(4, batch);
  remove(7, batch);
  EXPECT_TRUE(backend_.calls.empty());
  remove(9, batch);
  remove(9, batch);
  EXPECT_EQ(backend_.calls, std::vector<std::string>{"omnibox_delete 400 9"});
  OverlaySend(shell, id, kQuery);
  const int last = publish(kNext);
  EXPECT_GT(last, batch);
  backend_.calls.clear();
  backend_.actions_succeed = false;
  SubmitAt(shell, id,
           R"("text":"same","line":9,"switch_tab":true,"batch":)" +
               std::to_string(last));
  EXPECT_EQ(backend_.calls,
            (std::vector<std::string>{"omnibox_open 400 9 current",
                                      "omnibox_stop 400"}));
}

// Choice: a previous panel id, an unknown row and a stopped query cannot
// turn into typed navigation or mutate another window.
TEST_F(SessionRestoreTest, KioskInputStoppedAndReopened) {
  controller_.SetTabBackend(&backend_);
  RestoreTwoWindows();
  const auto shell = InputKiosk(400);
  const auto other = InputKiosk(401);
  const auto id = Address(shell);
  const auto peer = Address(other);
  constexpr char kQuery[] =
      R"("type":"omnibox_query","text":"same","prevent_inline":false)";
  constexpr char kJSON[] =
      R"({"input":"same","matches":[{"line":8,"url":"https://a.test/"}]})";
  OverlaySend(shell, id, kQuery);
  OverlaySend(other, peer, kQuery);
  controller_.OnOmniboxResults(400, kJSON);
  controller_.OnOmniboxResults(401, kJSON);
  const auto result = LastOverlay(shell, R"({"type":"omnibox_results"})");
  const auto version = OverlayMessage(result).FindInt("batch");
  if (!version.has_value()) {
    FAIL() << "Missing batch for the active result set";
  }
  const auto old =
      R"("text":"same","line":8,"batch":)" + std::to_string(*version);
  OverlaySend(shell, id, R"("type":"omnibox_stop")");
  backend_.calls.clear();
  SubmitAt(shell, id, old);
  controller_.OnOverlayOutsidePress(shell, 0, 0);
  const auto fresh = Address(shell);
  ASSERT_NE(id, fresh);
  SubmitAt(shell, id, old);
  SubmitAt(other, id, old);
  EXPECT_TRUE(controller_.overlay().InputPanelOpen(shell));
  EXPECT_TRUE(controller_.overlay().InputPanelOpen(other));
  EXPECT_TRUE(backend_.calls.empty());
  OverlaySend(shell, fresh, kQuery);
  controller_.OnOmniboxResults(400, kJSON);
  backend_.calls.clear();
  SubmitAt(shell, fresh, R"("text":"same","line":11,"batch":1)");
  EXPECT_TRUE(backend_.calls.empty());
}

// The Browser owns its live matches. Two panels can show the same line
// while one receives a replacement and the other keeps its first answer.
TEST_F(SessionRestoreTest, KioskInputSharesBatchesButNotNavigationPolicy) {
  controller_.SetTabBackend(&backend_);
  RestoreTwoWindows();
  ASSERT_EQ(PresentedIn(first_), 200);
  controller_.OnOverlayReady(first_);
  const auto shell = InputKiosk(400);
  const auto regular = Address(first_);
  const auto current = Address(shell);
  ASSERT_NE(regular, 0u);
  ASSERT_NE(current, 0u);
  EXPECT_TRUE(OverlayHas(LastOverlay(shell, R"({"kind":"input"})"),
                         R"({"current_tab_only":true})"));
  EXPECT_FALSE(OverlayMessage(LastOverlay(first_, R"({"kind":"input"})"))
                   .contains("current_tab_only"));
  constexpr char kOld[] =
      R"({"input":"one","matches":[{"line":7,"url":"https://a.test/","deletable":true}]})";
  constexpr char kNew[] =
      R"({"input":"one","matches":[{"line":7,"url":"https://b.test/","hasTabMatch":true}]})";
  const auto batch = [&](ShellId source) {
    return OverlayMessage(LastOverlay(source, R"({"type":"omnibox_results"})"))
        .FindInt("batch")
        .value_or(0);
  };
  backend_.on_call = [&](const std::string& call) {
    if (call.starts_with("omnibox_start 200")) {
      controller_.OnOmniboxResults(200, kOld);
    }
  };
  OverlaySend(first_, regular,
              R"("type":"omnibox_query","text":"one","prevent_inline":false)");
  backend_.on_call = nullptr;
  const auto old = batch(first_);
  ASSERT_GT(old, 0);
  OverlaySend(shell, current,
              R"("type":"omnibox_query","text":"two","prevent_inline":false)");
  controller_.OnOmniboxResults(
      400,
      R"({"input":"two","matches":[{"line":7,"url":"https://c.test/","hasTabMatch":true}]})");
  const auto peer = batch(shell);
  ASSERT_GT(peer, 0);
  controller_.OnOmniboxResults(200, kNew);
  const auto latest = batch(first_);
  ASSERT_GT(latest, old);
  EXPECT_EQ(batch(shell), peer);
  backend_.calls.clear();
  const auto pick = [](int version) {
    return R"("line":7,"text":"typed","switch_tab":true,"batch":)" +
           std::to_string(version);
  };
  OverlaySend(
      first_, regular,
      R"("type":"omnibox_delete","line":7,"batch":)" + std::to_string(old));
  SubmitAt(first_, regular, pick(old));
  EXPECT_TRUE(backend_.calls.empty());
  EXPECT_TRUE(controller_.overlay().InputPanelOpen(first_));
  SubmitAt(first_, regular, pick(latest));
  controller_.OnOmniboxResults(200, kOld);
  EXPECT_EQ(batch(first_), latest);
  SubmitAt(shell, current, pick(peer));
  EXPECT_EQ(backend_.calls,
            (std::vector<std::string>{
                "omnibox_open 200 7 switch", "omnibox_stop 200",
                "omnibox_open 400 7 current", "omnibox_stop 400"}));
}

// Mac: KioskBrowserToolbar.swift:636-641 uses the same extensions button.
// The page hands the keyboard back before opening the popup (shell rule 31).
TEST_F(SessionRestoreTest, KioskFocusBeforeExtensionsPopupStaysLocal) {
  controller_.SetTabBackend(&backend_);
  RestoreTwoWindows();
  const auto left = InputKiosk(400);
  const auto right = InputKiosk(401);
  constexpr char kFocus[] = R"({"v":1,"type":"focus_content"})";
  constexpr char kPress[] = R"({"v":1,"type":"extensions_press","left":true})";
  constexpr char kMenu[] =
      R"({"v":1,"type":"extensions_menu","x":228,"y":5,"width":24,)"
      R"("height":24,"view_width":560,"view_height":650})";
  Page(left, R"({"v":1,"type":"extensions_button","x":228,"y":5,)"
             R"("width":24,"height":24})");
  host_.focused.clear();
  Page(left, kFocus);
  EXPECT_EQ(host_.focused, std::vector<ShellId>{left});
  Page(left, kPress);
  Page(left, kMenu);
  ASSERT_TRUE(controller_.overlay().ExtensionsOpen(left));
  host_.focused.clear();
  Page(left, kFocus);
  EXPECT_TRUE(host_.focused.empty());
  Page(right, kFocus);
  EXPECT_EQ(host_.focused, std::vector<ShellId>{right});

  host_.focused.clear();
  controller_.OnOverlayOutsidePress(left, 240, 12);
  host_.RunTasks();
  ASSERT_FALSE(controller_.overlay().ExtensionsOpen(left));
  EXPECT_TRUE(host_.focused.empty());
  Page(left, kFocus);
  Page(left, kPress);
  Page(left, kMenu);
  EXPECT_FALSE(controller_.overlay().ExtensionsOpen(left));
  EXPECT_EQ(host_.focused, std::vector<ShellId>{left});
}

// Choice: late toolbar messages cannot take focus from another surface.
TEST_F(SessionRestoreTest, KioskFocusRequiresALivePageAndVisibleToolbar) {
  controller_.SetTabBackend(&backend_);
  RestoreTwoWindows();
  const auto input = InputKiosk(400);
  const auto fullscreen = InputKiosk(401);
  const auto empty = ShowKiosk(402);
  const auto closing = InputKiosk(403);
  ASSERT_NE(Address(input), 0u);
  controller_.OnShellFrame(fullscreen,
                           phi_framework::kShellFrameContentFullscreen, "");
  controller_.OnShellCloseRequested(closing);
  host_.RunTasks();
  host_.focused.clear();
  constexpr char kFocus[] = R"({"v":1,"type":"focus_content"})";
  for (const auto shell : {input, fullscreen, empty, closing}) {
    Page(shell, kFocus);
  }
  EXPECT_TRUE(host_.focused.empty());
  host_.KillWindow(403);
  controller_.OnBrowserWindowClosing(403);
  host_.Destroy(closing);
  controller_.OnShellClosed(closing);
  Page(closing, kFocus);
  EXPECT_TRUE(host_.focused.empty());
  EXPECT_EQ(host_.dead_id_calls, 0);
}

// Mac: SpaceManager.swift:6369-6385,6553-6591. A web address is handed
// over once the one-shot open is sent. It returns no tab id, so the
// source closes alike whether a tab with this address appeared or not.
TEST_F(SessionRestoreTest, KioskTransferWebClosesTheSourceOnceSent) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  const std::string url = "https://example.test/same";
  const ShellId left = TransferSource(url);
  const ShellId right = TransferSource(url, 401);
  backend_.windows[300].items = {TransferTab(40, url)};
  backend_.on_call = [&](const std::string& call) {
    if (call == "open_bypass 300 " + url) {
      EXPECT_TRUE(host_.close_requests.empty());
      backend_.windows[300].items.front().active = false;
      backend_.windows[300].items.push_back(TransferTab(41, url));
    }
  };
  Transfer(left, "default-space");
  EXPECT_EQ(backend_.CountCalls("open_bypass 300 " + url), 1);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{left});
  EXPECT_EQ(host_.shows.back(), first_);
  // Switch back before the next request. This time no new tab appears.
  Page(first_, R"({"v":1,"type":"space_select","space_id":"s2"})");
  backend_.on_call = nullptr;
  Transfer(right, "default-space");
  EXPECT_EQ(backend_.CountCalls("open_bypass 300 " + url), 2);
  EXPECT_EQ(backend_.windows[300].items.size(), 2u);
  EXPECT_EQ(host_.close_requests, (std::vector<ShellId>{left, right}));
  EXPECT_EQ(backend_.CountCalls("open "), 0);
  EXPECT_EQ(backend_.CountCalls("close "), 0);
  EXPECT_EQ(backend_.CountCalls("move "), 0);
  EXPECT_TRUE(host_.closes.empty());
  EXPECT_TRUE(host_.forced_closes.empty());
}

// Mac: SpaceManager.swift:6553-6591. The source page may still refuse.
// Both pages stay, nothing asks again, and the user can choose again.
TEST_F(SessionRestoreTest, KioskTransferWebRespectsAVeto) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  const std::string url = "http://127.0.0.1/form";
  const auto shell = TransferSource(url);
  backend_.windows[300] = ThreeTabs();
  host_.on_request_close = [&](ShellId closing) {
    EXPECT_EQ(closing, shell);
    // A choice made while the page is being asked is not a second handoff.
    Transfer(shell, "default-space");
    controller_.OnShellCloseCancelled(shell);
  };
  Transfer(shell, "default-space");
  host_.on_request_close = nullptr;
  host_.RunTasks();
  EXPECT_EQ(backend_.CountCalls("open_bypass 300 " + url), 1);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{shell});
  EXPECT_EQ(PresentedIn(shell), 400);
  EXPECT_EQ(backend_.windows[400].items.front().id, 700);
  EXPECT_EQ(PresentedIn(first_), 300);
  Page(first_, R"({"v":1,"type":"space_select","space_id":"s2"})");
  Transfer(shell, "default-space");
  EXPECT_EQ(backend_.CountCalls("open_bypass 300 " + url), 2);
  EXPECT_EQ(host_.close_requests, (std::vector<ShellId>{shell, shell}));
  EXPECT_TRUE(host_.closes.empty());
  EXPECT_TRUE(host_.forced_closes.empty());
}

// Mac: SpaceManager.swift:6531-6542. Nothing is sent, and so nothing
// closes, when the destination browser is no longer there.
TEST_F(SessionRestoreTest, KioskTransferWebNeedsALiveTarget) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  const std::string url = "https://example.test/";
  const auto shell = TransferSource(url);
  backend_.windows.erase(300);
  Transfer(shell, "default-space");
  EXPECT_EQ(backend_.CountCalls("open_bypass "), 0);
  EXPECT_TRUE(host_.close_requests.empty());

  const auto token = instances_.next_token;
  Transfer(shell, "s3");
  ASSERT_EQ(framework_.RequestedBrowser(301, token), first_);
  ASSERT_EQ(source_.spaces[2].id, "s3");
  source_.spaces.erase(source_.spaces.begin() + 2);
  source_.FireStoreChanged({.spaces = true});
  host_.RunTasks();
  EXPECT_EQ(backend_.CountCalls("open_bypass "), 0);
  EXPECT_TRUE(host_.close_requests.empty());
}

// Choice: a callback during the open can replace the page or the store.
// What is then in the Kiosk is not the page that was handed over.
TEST_F(SessionRestoreTest, KioskTransferWebRechecksTheSourceAfterSending) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  const std::string url = "https://example.test/";
  const auto replaced = TransferSource(url);
  const auto reopened = TransferSource(url, 401);
  backend_.windows[300] = ThreeTabs();
  backend_.on_call = [&](const std::string& call) {
    if (call.starts_with("open_bypass ")) {
      backend_.windows[400].items = {TransferTab(702, url)};
    }
  };
  Transfer(replaced, "default-space");
  EXPECT_EQ(backend_.CountCalls("open_bypass 300 " + url), 1);
  EXPECT_TRUE(host_.close_requests.empty());
  Page(first_, R"({"v":1,"type":"space_select","space_id":"s2"})");
  backend_.on_call = [&](const std::string& call) {
    if (call.starts_with("open_bypass ")) {
      controller_.ReplaceStore(&source_);
    }
  };
  Transfer(reopened, "default-space");
  EXPECT_EQ(backend_.CountCalls("open_bypass 300 " + url), 2);
  EXPECT_TRUE(host_.close_requests.empty());
}

// Mac: SpaceManager.swift:6563-6586. Once sent, the page counts as
// handed over. Losing the destination afterwards does not take it back.
TEST_F(SessionRestoreTest, KioskTransferWebOutlivesItsTarget) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  const std::string url = "https://example.test/";
  const auto shell = TransferSource(url);
  backend_.windows[300] = ThreeTabs();
  size_t shown = 0;
  backend_.on_call = [&](const std::string& call) {
    if (call.starts_with("open_bypass ")) {
      backend_.windows.erase(300);
      controller_.OnBrowserWindowClosing(300);
      shown = host_.shows.size();
    }
  };
  Transfer(shell, "default-space");
  EXPECT_EQ(backend_.CountCalls("open_bypass 300 " + url), 1);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{shell});
  EXPECT_EQ(host_.shows.size(), shown);
}

// Shell rule 40: a client that quits must not also ask a shell to close.
// Stay sends no callback. The page is then free for another choice.
TEST_F(SessionRestoreTest, KioskTransferWaitingEndsWithAQuit) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  const std::string url = "https://example.test/";
  const auto shell = TransferSource(url);
  backend_.windows[300] = ThreeTabs();
  backend_.windows[301] = ThreeTabs();
  const auto token = instances_.next_token;
  Transfer(shell, "s3");
  ASSERT_EQ(framework_.RequestedBrowser(301, token), first_);
  host_.quit_in_progress = true;
  host_.RunTasks();
  EXPECT_EQ(backend_.CountCalls("open_bypass "), 0);
  EXPECT_TRUE(host_.close_requests.empty());
  host_.quit_in_progress = false;
  Transfer(shell, "default-space");
  EXPECT_EQ(backend_.CountCalls("open_bypass 300 " + url), 1);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{shell});
}

// Mac: SpaceManager.swift:6458-6482,6543-6552. A live move carries the
// page itself, whatever its address has become since the choice.
TEST_F(SessionRestoreTest, KioskTransferMovesAPageThatNavigated) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  const auto shell = TransferSource("https://example.test/first");
  int reads = 0;
  backend_.on_call = [&](const std::string& call) {
    if (call == "snapshot 400" && ++reads == 2) {
      backend_.windows[400].items = {
          TransferTab(700, "https://example.test/second")};
    }
  };
  backend_.on_move = [&] {
    backend_.windows[200].items = std::move(backend_.windows[400].items);
  };
  Transfer(shell, std::nullopt);
  EXPECT_GE(reads, 2);
  EXPECT_EQ(backend_.CountCalls("move 400 700 200"), 1);
  EXPECT_TRUE(host_.close_requests.empty());
}

// Choice: Mac sends the address it read at the choice and closes the page
// (SpaceManager.swift:6553-6586). Keep a page that has moved on instead.
TEST_F(SessionRestoreTest, KioskTransferWebKeepsAPageThatNavigated) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  const auto shell = TransferSource("https://example.test/first");
  backend_.windows[301] = ThreeTabs();
  const auto token = instances_.next_token;
  Transfer(shell, "s3");
  ASSERT_EQ(framework_.RequestedBrowser(301, token), first_);
  backend_.windows[400].items = {
      TransferTab(700, "https://example.test/second")};
  host_.RunTasks();
  EXPECT_EQ(backend_.CountCalls("open_bypass "), 0);
  EXPECT_TRUE(host_.close_requests.empty());
}

// Mac: SpaceManager.swift:6531-6542. The window has gone on to another
// Space by the time the requested browser arrives.
TEST_F(SessionRestoreTest, KioskTransferEndsWhenTheUserSwitchesAway) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  const auto shell = TransferSource("https://example.test/");
  backend_.windows[301] = ThreeTabs();
  const auto token = instances_.next_token;
  Transfer(shell, "s3");
  Page(first_, R"({"v":1,"type":"space_select","space_id":"s2"})");
  ASSERT_EQ(framework_.RequestedBrowser(301, token), first_);
  host_.RunTasks();
  EXPECT_EQ(PresentedIn(first_), 200);
  EXPECT_EQ(backend_.CountCalls("open_bypass "), 0);
  EXPECT_TRUE(host_.close_requests.empty());
}

// Mac: SpaceManager.swift:6502-6512. With no window to show the Space in,
// a new one is made for it. A refused browser leaves only the source.
TEST_F(SessionRestoreTest, KioskTransferMakesAWindowWhenNoneIsLeft) {
  RestoreTwoWindows();
  const std::string url = "https://example.test/";
  const auto shell = TransferSource(url);
  ASSERT_NE(framework_.Create({.window = 600, .standalone_incognito = true}),
            0);
  for (const auto& [browser, main] :
       {std::pair<int64_t, ShellId>{100, second_}, {200, first_}}) {
    FinishClosing(browser, main);
  }
  host_.RunTasks();
  instances_.next_token_fails = true;
  Transfer(shell, "default-space");
  host_.RunTasks();
  EXPECT_EQ(backend_.CountCalls("open_bypass "), 0);
  EXPECT_TRUE(host_.close_requests.empty());
  instances_.next_token_fails = false;
  const auto token = instances_.next_token;
  Transfer(shell, "default-space");
  ASSERT_EQ(instances_.next_token, token + 1);
  backend_.windows[500] = ThreeTabs();
  const auto made = framework_.RequestedBrowser(500, token);
  ASSERT_NE(made, 0);
  EXPECT_NE(made, first_);
  EXPECT_NE(made, second_);
  host_.RunTasks();
  EXPECT_EQ(PresentedIn(made), 500);
  EXPECT_EQ(backend_.CountCalls("open_bypass 500 " + url), 1);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{shell});
  EXPECT_EQ(host_.shows.back(), made);
}

// Mac: SpaceManager.swift:6560,BrowserState.swift:5669-5692. The next
// created tab takes the user's position for new tabs.
TEST_F(SessionRestoreTest, KioskTransferWebTakesTheNewTabPosition) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  controller_.SetNewTabsAtTop(true);
  const std::string url = "https://example.test/top";
  const auto shell = TransferSource(url);
  backend_.windows[300] = ThreeTabs();
  backend_.on_call = [&](const std::string& call) {
    if (call.starts_with("open_bypass ")) {
      for (auto& item : backend_.windows[300].items) {
        item.active = false;
      }
      backend_.windows[300].items.push_back(TransferTab(9000, url));
    }
  };
  Transfer(shell, "default-space");
  EXPECT_EQ(backend_.CountCalls("place 300 9000 1"), 1);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{shell});
}

// Mac: SpaceManager.swift:6458-6482,6543-6552. The moved page keeps its
// id. Emptying a Kiosk closes it without a second close request.
TEST_F(SessionRestoreTest, KioskTransferMovesTheLivePageWithoutAUrl) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  auto shell = TransferSource("");
  backend_.windows[200].items.clear();
  backend_.on_move = [&] {
    backend_.windows[200].items = std::move(backend_.windows[400].items);
    controller_.OnBrowserWindowClosing(400);
  };
  Transfer(shell, std::nullopt);
  host_.RunTasks();
  EXPECT_EQ(backend_.CountCalls("move 400 700 200"), 1);
  ASSERT_EQ(backend_.windows[200].items.size(), 1u);
  EXPECT_EQ(backend_.windows[200].items.front().id, 700);
  EXPECT_EQ(backend_.CountCalls("close "), 0);
  EXPECT_TRUE(host_.close_requests.empty());
  EXPECT_EQ(host_.shows.back(), first_);
}

// Mac: BrowserState.swift:7609-7654. Copy into the active Space in its
// own profile. A veto of the source close keeps both pages.
TEST_F(SessionRestoreTest, KioskTransferCopiesWithAnchorThenClosesOnce) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  controller_.SetNewTabsAtTop(true);
  const std::string url = "https://example.test/copy";
  const auto shell = TransferSource(url, 400, "Profile 1");
  backend_.windows[200] = ThreeTabs();
  backend_.batch_answer = {710};
  backend_.on_call = [&](const std::string& call) {
    auto& tabs = backend_.windows[200].items;
    if (call.starts_with("background_batch ")) {
      Transfer(shell, "s2");
      auto copy = TransferTab(710, url);
      copy.active = false;
      tabs.insert(tabs.begin(), copy);
    } else if (call == "activate 200 710") {
      EXPECT_TRUE(host_.close_requests.empty());
      tabs[1].active = false;
      tabs.front().active = true;
    }
  };
  Transfer(shell, "s2");
  EXPECT_EQ(
      backend_.CountCalls("background_batch 200 " + url + "|Page before 1"), 1);
  EXPECT_EQ(backend_.CountCalls("activate 200 710"), 1);
  EXPECT_EQ(backend_.CountCalls("open_bypass "), 0);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{shell});
  controller_.OnShellCloseCancelled(shell);
  host_.RunTasks();
  EXPECT_EQ(backend_.windows[400].items.front().id, 700);
  EXPECT_EQ(backend_.windows[200].items.front().id, 710);
  EXPECT_EQ(backend_.CountCalls("close "), 0);
  EXPECT_EQ(host_.close_requests.size(), 1u);
}

// Mac: SpaceManager.swift:6458-6478,6553-6589. The explicit non-web
// destination is not the old active Space, even when it has the same profile.
TEST_F(SessionRestoreTest, KioskTransferStrictOpenWaitsForTheRequestedBrowser) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  const std::string url = "file:///tmp/example.html";
  const auto shell = TransferSource(url);
  const auto token = instances_.next_token;
  Prefer(400, "s3");
  Transfer(shell, std::nullopt);
  Transfer(shell, "s2");
  EXPECT_TRUE(host_.close_requests.empty());
  EXPECT_EQ(backend_.CountCalls("open "), 0);
  EXPECT_EQ(backend_.CountCalls("move "), 0);
  ASSERT_EQ(instances_.next_token, token + 1);
  backend_.windows[301] = ThreeTabs();
  backend_.on_call = [&](const std::string& call) {
    if (call == "open 301 " + url) {
      auto pending = TransferTab(9000, url);
      pending.url.clear();
      pending.loading = true;
      backend_.windows[301].items = {pending};
    }
  };
  ASSERT_EQ(framework_.RequestedBrowser(301, token), first_);
  EXPECT_TRUE(host_.close_requests.empty());
  host_.RunTasks();
  EXPECT_EQ(backend_.CountCalls("open 301 " + url), 1);
  EXPECT_EQ(backend_.CountCalls("open_bypass "), 0);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{shell});
  EXPECT_EQ(host_.shows.back(), first_);
  EXPECT_EQ(PresentedIn(first_), 301);
}

// Choice: a call that succeeds with no matching tab in the destination is
// not delivery. Mac trusts the call (SpaceManager.swift:6568-6586,6603).
TEST_F(SessionRestoreTest, KioskTransferRejectsMissingOrWrongReceipts) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  const std::string url = "file:///tmp/missing.html";
  const auto shell = TransferSource(url, 400, "Profile 1");
  backend_.windows[200] = ThreeTabs();
  backend_.batch_answer = {0};
  Transfer(shell, "s2");
  backend_.batch_answer = {702};
  backend_.windows[100].items = {TransferTab(702, url)};
  Transfer(shell, "s2");
  EXPECT_EQ(backend_.CountCalls("background_batch 200 "), 2);
  EXPECT_EQ(backend_.CountCalls("activate "), 0);
  backend_.windows[300].items.clear();
  backend_.on_call = [&](const std::string& call) {
    if (call.starts_with("open ")) {
      backend_.windows[300].items = {TransferTab(9000, "chrome://newtab/")};
    }
  };
  Transfer(shell, "default-space");
  EXPECT_EQ(backend_.CountCalls("open 300 " + url), 1);
  EXPECT_TRUE(host_.close_requests.empty());
}

// Mac: SpaceManager.swift:6489-6503. Choose the agent's actual host even
// while another window is key. Once active it can accept a live page.
TEST_F(SessionRestoreTest, KioskTransferFollowsTheAgentAcrossWindows) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  const auto shell = TransferSource("https://example.test/web");
  SpaceModel::AgentSpace agent;
  agent.info = Space("agentspace-1");
  agent.host = second_;
  agent.window = 900;
  host_.Attach(900, second_);
  controller_.OnBrowserWindowCreated(900, phi_framework::WindowKind::kAgent, 0,
                                     "Default", false);
  KioskSpaceTransferPeer::SetAgent(controller_, agent);
  backend_.windows[900] = ThreeTabs();
  Transfer(shell, "agentspace-1");
  EXPECT_EQ(PresentedIn(first_), 200);
  ASSERT_EQ(PresentedIn(second_), 900);
  EXPECT_EQ(backend_.CountCalls("open_bypass 900 "), 1);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{shell});
  controller_.OnShellCloseCancelled(shell);
  controller_.OnShellActivated(second_);
  backend_.on_move = [&] {
    backend_.windows[900].items = std::move(backend_.windows[400].items);
  };
  Transfer(shell, std::nullopt);
  EXPECT_EQ(backend_.CountCalls("move 400 700 900"), 1);
  EXPECT_EQ(host_.shows.back(), second_);
  EXPECT_EQ(host_.close_requests.size(), 1u);
}

// Mac: KioskBrowserToolbar.swift:764-774, SpaceManager.swift:6453-6468.
// The off-the-record destination has its own effective identity.
TEST_F(SessionRestoreTest, KioskTransferCopiesIntoExistingIncognitoSpace) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  const std::string url = "https://example.test/copy";
  const auto shell = TransferSource(url);
  bool handled = false;
  const auto token = instances_.next_token;
  controller_.OnShellKey(
      first_, 200, 'N',
      phi_framework::kShellKeyCtrl | phi_framework::kShellKeyAlt, &handled);
  ASSERT_TRUE(handled);
  host_.RunTasks();
  ASSERT_EQ(instances_.incognito_requests, 1);
  backend_.windows[500] = ThreeTabs();
  ASSERT_EQ(framework_.Create({.window = 500,
                               .token = token,
                               .kind = phi_framework::WindowKind::kSpace,
                               .off_the_record = true}),
            first_);
  host_.RunTasks();
  ASSERT_EQ(PresentedIn(first_), 500);
  backend_.on_call = [&](const std::string& call) {
    if (call.starts_with("background_batch 500 ")) {
      backend_.windows[500].items = {TransferTab(9000, url)};
    }
  };
  Transfer(shell, std::nullopt);
  EXPECT_EQ(backend_.CountCalls("background_batch 500 "), 1);
  EXPECT_EQ(backend_.CountCalls("activate 500 9000"), 1);
  EXPECT_EQ(backend_.CountCalls("move "), 0);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{shell});
}

// Mac: SpaceManager.swift:6433-6482. Never fall back from an explicit
// selection. A missing URL is fine for a move but cannot make a new tab.
TEST_F(SessionRestoreTest, KioskTransferRejectsUnavailableActions) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  const auto shell = TransferSource("");
  const auto token = instances_.next_token;
  Prefer(400, "s2");
  Transfer(shell, "gone");
  Transfer(shell, "s3");
  Transfer(shell, "default-space");
  EXPECT_EQ(instances_.next_token, token);
  EXPECT_EQ(PresentedIn(first_), 200);
  EXPECT_EQ(backend_.CountCalls("move "), 0);
  EXPECT_EQ(backend_.CountCalls("open"), 0);

  const auto hidden =
      framework_.Create({.window = 401,
                         .kind = phi_framework::WindowKind::kKiosk,
                         .off_the_record = true});
  ASSERT_NE(hidden, 0);
  KioskSnapshot(401, 701);
  backend_.windows[401].items = {TransferTab(701, "about:blank")};
  backend_.calls.clear();
  Transfer(hidden, "s2");
  controller_.SetSpaces(&source_, nullptr);
  Transfer(shell, "s2");
  EXPECT_TRUE(backend_.calls.empty());
  EXPECT_TRUE(host_.close_requests.empty());
}

// Mac: SpaceManager.swift:6517-6541. A refused browser creation must
// leave the source available for another choice. Do not treat a positive
// move answer with no tab in the target as success.
TEST_F(SessionRestoreTest, KioskTransferRefusalKeepsTheSource) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  const auto shell = TransferSource("about:blank");
  instances_.next_token_fails = true;
  const auto shown = host_.shows;
  Transfer(shell, "s3");
  EXPECT_EQ(PresentedIn(first_), 200);
  EXPECT_EQ(backend_.CountCalls("open "), 0);
  backend_.windows[200] = ThreeTabs();
  Transfer(shell, "s2");
  EXPECT_EQ(backend_.CountCalls("move 400 700 200"), 1);
  EXPECT_EQ(backend_.windows[400].items.front().id, 700);
  EXPECT_EQ(host_.shows, shown);
  EXPECT_TRUE(host_.close_requests.empty());
}

// Mac: SpaceManager.swift:6420-6431,6517-6542. Do not open while the
// restored destination is still parked, or in its sibling instead.
TEST_F(SessionRestoreTest, KioskTransferWaitsForTheParkedSpace) {
  controller_.SetProfiles({{"Default", "Person 1", true}});
  RestoreWithParkedTarget();
  const auto shell = TransferSource("about:blank");
  backend_.windows[350] = ThreeTabs();
  instances_.on_materialize = [&](int ghost) {
    EXPECT_EQ(ghost, 8);
    EXPECT_EQ(framework_.SessionRestoredBrowser(350, ghost), first_);
    EXPECT_EQ(backend_.CountCalls("open "), 0);
  };
  backend_.on_call = [&](const std::string& call) {
    if (call == "open 350 about:blank") {
      backend_.windows[350].items = {TransferTab(9000, "about:blank")};
    }
  };
  Transfer(shell, "default-space");
  EXPECT_EQ(backend_.CountCalls("open "), 0);
  EXPECT_TRUE(host_.close_requests.empty());
  host_.RunTasks();
  host_.RunTasks();
  EXPECT_EQ(instances_.materialized.size(), 1u);
  EXPECT_EQ(PresentedIn(first_), 350);
  EXPECT_EQ(backend_.CountCalls("open 350 about:blank"), 1);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{shell});
}

// A rebuild that fails says so, so it has all the time it needs.
TEST_F(SessionRestoreTest, KioskWaitForARebuildHasNoLimit) {
  controller_.SetProfiles({{"Default", "Person 1", true}});
  RestoreWithParkedTarget();
  const auto shell = TransferSource("https://example.test/");
  Transfer(shell, "default-space");
  host_.RunTasks();
  ASSERT_EQ(instances_.materialized.size(), 1u);
  host_.RunFor(60'000);
  EXPECT_TRUE(KioskBusy(shell));
  controller_.OnGhostWindowRebuildFailed(
      "Default", 8, phi_framework::GhostRebuildFailure::kNoSuchGhost);
  EXPECT_FALSE(KioskBusy(shell));
}

// Mac: SpaceManager.swift:6531-6542. A parked window whose profile is no
// longer listed cannot be rebuilt. Do not fall back to the browser which is
// still on screen.
TEST_F(SessionRestoreTest, KioskTransferCannotRebuildWithoutAProfile) {
  RestoreWithParkedTarget();
  const auto shell = TransferSource("about:blank");
  Transfer(shell, "default-space");
  host_.RunTasks();
  host_.RunTasks();
  EXPECT_TRUE(instances_.materialized.empty());
  EXPECT_EQ(PresentedIn(first_), 200);
  EXPECT_EQ(backend_.CountCalls("open "), 0);
  EXPECT_TRUE(host_.close_requests.empty());
}

// Mac: SpaceManager.swift:6449-6452,6531-6542. A selection may vanish
// either before activation or while the requested browser is being shown.
TEST_F(SessionRestoreTest, KioskTransferChecksBothSidesOfActivation) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  const auto shell = TransferSource("file:///tmp/example.html");
  const auto token = instances_.next_token;
  backend_.on_call = [&](const std::string& call) {
    if (call == "snapshot 400" && source_.spaces.back().id == "w1") {
      source_.spaces.pop_back();
      source_.FireStoreChanged({.spaces = true});
    }
  };
  Transfer(shell, "w1");
  EXPECT_EQ(instances_.next_token, token);
  EXPECT_EQ(PresentedIn(first_), 200);
  backend_.on_call = nullptr;
  Transfer(shell, "s3");
  ASSERT_EQ(instances_.next_token, token + 1);
  backend_.windows[320] = ThreeTabs();
  ASSERT_EQ(framework_.RequestedBrowser(320, token), first_);
  ASSERT_EQ(source_.spaces.back().id, "s3");
  source_.spaces.pop_back();
  source_.FireStoreChanged({.spaces = true});
  host_.RunTasks();
  EXPECT_EQ(backend_.CountCalls("open "), 0);
  EXPECT_TRUE(host_.close_requests.empty());
}

// Choice: even the same list and the same Space id in a reopened store
// cannot authorize completion of an earlier handoff.
TEST_F(SessionRestoreTest, KioskTransferCannotCrossAStoreChange) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  const auto shell = TransferSource("about:blank");
  const auto token = instances_.next_token;
  Transfer(shell, "s3");
  ASSERT_EQ(framework_.RequestedBrowser(301, token), first_);
  controller_.ReplaceStore(&source_);
  host_.RunTasks();
  EXPECT_EQ(backend_.CountCalls("open "), 0);
  EXPECT_TRUE(host_.close_requests.empty());
}

// Choice: a callback can close the source before the target is ready.
TEST_F(SessionRestoreTest, KioskTransferLosesTheSourceWhileWaiting) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  const auto shell = TransferSource("https://example.test/");
  const auto token = instances_.next_token;
  Transfer(shell, "s3");
  controller_.OnBrowserWindowClosing(400);
  host_.Destroy(shell);
  controller_.OnShellClosed(shell);
  ASSERT_EQ(framework_.RequestedBrowser(301, token), first_);
  host_.RunTasks();
  EXPECT_EQ(backend_.CountCalls("open_bypass "), 0);
  EXPECT_TRUE(host_.close_requests.empty());
  EXPECT_EQ(host_.dead_id_calls, 0);
}

// Mac: BrowserState.swift:7635-7654. The returned id must be new, and
// activation must succeed with that page still selected in this browser.
TEST_F(SessionRestoreTest, KioskTransferRejectsStaleOrInactiveCopies) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  const std::string url = "https://example.test/copy";
  const auto shell = TransferSource(url, 400, "Profile 1");
  backend_.windows[200].items = {TransferTab(710, url)};
  backend_.batch_answer = {710};
  Transfer(shell, "s2");
  EXPECT_EQ(backend_.CountCalls("activate "), 0);
  backend_.batch_answer = {711};
  backend_.on_call = [&](const std::string& call) {
    if (call.starts_with("background_batch ")) {
      auto copy = TransferTab(backend_.batch_answer.front(), url);
      copy.active = false;
      backend_.windows[200].items.push_back(copy);
    }
  };
  Transfer(shell, "s2");
  EXPECT_EQ(backend_.CountCalls("activate 200 711"), 1);
  backend_.actions_succeed = false;
  backend_.batch_answer = {712};
  Transfer(shell, "s2");
  EXPECT_EQ(backend_.CountCalls("activate 200 712"), 1);
  EXPECT_TRUE(host_.close_requests.empty());
}

// Choice: a page replaced in the original Kiosk during an open is not
// the one the user asked to close, even before a coalesced notification.
TEST_F(SessionRestoreTest, KioskTransferRechecksTheSourceAfterOpen) {
  RestoreTwoWindows();
  controller_.OnShellActivated(first_);
  const std::string url = "about:blank";
  const auto shell = TransferSource(url);
  backend_.windows[300] = ThreeTabs();
  backend_.on_call = [&](const std::string& call) {
    if (call == "open 300 " + url) {
      backend_.windows[300].items = {TransferTab(9000, url)};
      backend_.windows[400].items = {TransferTab(701, url)};
    }
  };
  Transfer(shell, "default-space");
  EXPECT_EQ(backend_.CountCalls("open 300 " + url), 1);
  EXPECT_EQ(backend_.windows[400].items.front().id, 701);
  EXPECT_TRUE(host_.close_requests.empty());
}

// Mac: KioskBrowserWindowController.swift:514-515,1131-1143,1150-1169.
// The replacement's main action goes to the inherited Space. A choice
// from the list wins over it, and a Space that is gone is passed over.
TEST_F(SessionRestoreTest, KioskActionsCarryThePreferredSpace) {
  RestoreForKioskActions();
  const std::string url = "https://example.test/";
  const auto source = TransferSource(url);
  Prefer(400, "s3");
  const auto id = controller_.SwitchKioskProfile(400, "Work");
  ASSERT_GT(id, 0);
  const auto target = TransferSource(url, 410, "Work");
  controller_.OnKioskRequestFinished(id, 410);
  FinishClosing(400, source);
  const auto token = instances_.next_token;
  Transfer(target, std::nullopt);
  ASSERT_EQ(instances_.next_token, token + 1);
  ASSERT_EQ(framework_.RequestedBrowser(301, token), first_);
  host_.RunTasks();
  EXPECT_EQ(BoundSpace(301), "s3");
  EXPECT_EQ(backend_.CountCalls("open_bypass 301 " + url), 1);
  EXPECT_EQ(host_.close_requests, (std::vector<ShellId>{source, target}));

  const auto listed = TransferSource(url, 420);
  Prefer(420, "s2");
  Transfer(listed, "default-space");
  EXPECT_EQ(backend_.CountCalls("open_bypass 300 " + url), 1);
  EXPECT_EQ(PresentedIn(first_), 300);

  const auto gone = TransferSource(url, 430);
  Prefer(430, "gone");
  backend_.on_move = [&] {
    backend_.windows[300].items = std::move(backend_.windows[430].items);
  };
  Transfer(gone, std::nullopt);
  EXPECT_EQ(backend_.CountCalls("move 430 730 300"), 1);
}

// Linux-differs: Mac only stops a second switch
// (KioskBrowserWindowController.swift:377-379). Here one page takes part
// in one action at a time, from the request to the source's answer.
TEST_F(SessionRestoreTest, KioskActionsSwitchHoldsThePage) {
  RestoreForKioskActions();
  const std::string url = "https://example.test/";
  const auto source = TransferSource(url);
  host_.on_kiosk_request = [&] { Transfer(source, "default-space"); };
  const auto failed = controller_.SwitchKioskProfile(400, "Work");
  host_.on_kiosk_request = nullptr;
  ASSERT_GT(failed, 0);
  Transfer(source, "default-space");
  Transfer(source, std::nullopt);
  EXPECT_TRUE(backend_.calls.empty());
  EXPECT_EQ(PresentedIn(first_), 200);
  EXPECT_TRUE(host_.close_requests.empty());

  // A switch that failed gives the page back.
  controller_.OnKioskRequestFinished(failed, 0);
  Transfer(source, "default-space");
  EXPECT_EQ(backend_.CountCalls("open_bypass 300 " + url), 1);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{source});
  controller_.OnShellCloseCancelled(source);

  Page(first_, R"({"v":1,"type":"space_select","space_id":"s2"})");
  const auto id = controller_.SwitchKioskProfile(400, "Work");
  ASSERT_GT(id, failed);
  const auto target = TransferSource(url, 410, "Work");
  controller_.OnKioskRequestFinished(id, 410);
  Transfer(source, "default-space");
  Transfer(target, "default-space");
  EXPECT_TRUE(backend_.calls.empty());
  EXPECT_EQ(PresentedIn(first_), 200);

  // Stay returns the source and withdraws the replacement only.
  controller_.OnShellCloseCancelled(source);
  EXPECT_EQ(host_.close_requests,
            (std::vector<ShellId>{source, source, target}));
  Transfer(target, "default-space");
  EXPECT_TRUE(backend_.calls.empty());
  Transfer(source, "default-space");
  EXPECT_EQ(backend_.CountCalls("open_bypass 300 " + url), 1);
  EXPECT_EQ(host_.close_requests,
            (std::vector<ShellId>{source, source, target, source}));
  EXPECT_TRUE(host_.closes.empty());
  EXPECT_TRUE(host_.forced_closes.empty());
}

// Linux-differs, as above, the other way round: waiting for the Space, the open
// itself and the source's answer all keep a profile change from starting.
TEST_F(SessionRestoreTest, KioskActionsTransferHoldsThePage) {
  RestoreForKioskActions();
  const std::string url = "https://example.test/";
  const auto shell = TransferSource(url);
  const auto token = instances_.next_token;
  Transfer(shell, "s3");
  ASSERT_EQ(instances_.next_token, token + 1);
  EXPECT_EQ(controller_.SwitchKioskProfile(400, "Work"), 0);
  EXPECT_TRUE(host_.kiosk_requests.empty());
  int64_t nested = -1;
  backend_.on_call = [&](const std::string& call) {
    if (call == "open_bypass 301 " + url) {
      nested = controller_.SwitchKioskProfile(400, "Work");
    }
  };
  ASSERT_EQ(framework_.RequestedBrowser(301, token), first_);
  host_.RunTasks();
  backend_.on_call = nullptr;
  EXPECT_EQ(nested, 0);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{shell});
  EXPECT_EQ(controller_.SwitchKioskProfile(400, "Work"), 0);
  EXPECT_TRUE(host_.kiosk_requests.empty());
  // Stay keeps both copies. The page can then change profile.
  controller_.OnShellCloseCancelled(shell);
  const auto id = controller_.SwitchKioskProfile(400, "Work");
  EXPECT_GT(id, 0);
  controller_.OnKioskRequestFinished(id, 0);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{shell});

  // So can a page whose Space went away before it could be sent.
  instances_.next_token_fails = true;
  Page(first_, R"({"v":1,"type":"space_select","space_id":"s2"})");
  Transfer(shell, "w1");
  EXPECT_GT(controller_.SwitchKioskProfile(400, "Work"), id);
}

// What the archive reads of the Kiosk `browser`; a failure when it has none.
AutoArchiveKiosk ArchiveViewOf(LinuxShellController& controller,
                               int64_t browser) {
  const std::optional<AutoArchiveKiosk> kiosk =
      controller.AutoArchiveKioskOf(browser);
  EXPECT_TRUE(kiosk.has_value());
  return kiosk.value_or(AutoArchiveKiosk());
}

// What the archive reads of a Kiosk (Mac TabArchiveCoordinator.swift:81-87,
// 166-194): its page, whether its window has the keyboard, and the two
// Spaces its record may go to. Mac: KioskBrowserWindowController.swift:296,
// the second is the default Space when the window was made.
TEST_F(SessionRestoreTest, KioskArchiveReadsThePageAndTheFocus) {
  KioskArchiveLog log(&controller_);
  RestoreForKioskActions();
  EXPECT_TRUE(controller_.AutoArchiveKiosks().empty());
  const auto shell = TransferSource("https://example.test/");
  const AutoArchiveKiosk kiosk = ArchiveViewOf(controller_, 400);
  EXPECT_EQ(kiosk.profile_id, "Default");
  EXPECT_EQ(kiosk.preferred_space_id, "");
  EXPECT_EQ(kiosk.initial_space_id, "default-space");
  ASSERT_EQ(kiosk.tabs.size(), 1u);
  EXPECT_EQ(kiosk.tabs[0].id, 700);
  EXPECT_EQ(kiosk.tabs[0].url, "https://example.test/");
  EXPECT_EQ(kiosk.tabs[0].title, "Page");
  EXPECT_FALSE(kiosk.key);
  EXPECT_FALSE(kiosk.busy);
  EXPECT_FALSE(kiosk.incognito);
  Prefer(400, "s2");
  EXPECT_EQ(ArchiveViewOf(controller_, 400).preferred_space_id, "s2");

  controller_.OnShellActivated(shell);
  EXPECT_TRUE(ArchiveViewOf(controller_, 400).key);
  EXPECT_EQ(log.Take(), "focus 400;");
  controller_.OnShellDeactivated(shell);
  EXPECT_FALSE(ArchiveViewOf(controller_, 400).key);
  EXPECT_EQ(log.Take(), "focus 400;");
  controller_.OnShellActivated(first_);
  EXPECT_EQ(log.Take(), "");

  // A second one at the same address; each has its own.
  const auto other = TransferSource("https://example.test/", 410);
  EXPECT_EQ(controller_.AutoArchiveKiosks().size(), 2u);
  controller_.OnShellActivated(other);
  controller_.OnShellActivated(shell);  // No deactivation came between.
  EXPECT_FALSE(ArchiveViewOf(controller_, 410).key);
  EXPECT_TRUE(ArchiveViewOf(controller_, 400).key);
  EXPECT_EQ(log.Take(), "focus 410;focus 410;focus 400;");
  EXPECT_FALSE(controller_.AutoArchiveKioskOf(300));
  EXPECT_FALSE(controller_.AutoArchiveKioskOf(999));
}

// The answer belongs to the close the archive asked for, and comes once:
// shell rules 17-19 and 70.
TEST_F(SessionRestoreTest, KioskArchiveIsAnsweredOnce) {
  KioskArchiveLog log(&controller_);
  RestoreForKioskActions();
  const auto shell = TransferSource("https://example.test/");
  EXPECT_FALSE(controller_.ArchiveKiosk(400, 701));  // Another page.
  EXPECT_FALSE(controller_.ArchiveKiosk(300, 700));  // Not a Kiosk.
  EXPECT_TRUE(host_.close_requests.empty());
  ASSERT_TRUE(controller_.ArchiveKiosk(400, 700));
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{shell});
  EXPECT_TRUE(ArchiveViewOf(controller_, 400).busy);
  EXPECT_FALSE(controller_.ArchiveKiosk(400, 700));
  // The user's own close while the page asks is the same close.
  controller_.OnShellCloseRequested(shell);
  EXPECT_EQ(host_.close_requests.size(), 1u);
  EXPECT_EQ(log.Take(), "");
  controller_.OnShellCloseCancelled(shell);
  EXPECT_EQ(log.Take(), "stays 400;");
  controller_.OnShellCloseCancelled(shell);
  EXPECT_FALSE(ArchiveViewOf(controller_, 400).busy);

  // A close the archive did not ask for is no answer to it.
  controller_.OnShellCloseRequested(shell);
  controller_.OnShellCloseCancelled(shell);
  EXPECT_EQ(log.Take(), "");

  ASSERT_TRUE(controller_.ArchiveKiosk(400, 700));
  // An empty strip and the Browser going are not the answer either.
  phi_framework::WindowSnapshotView empty;
  empty.window = phi_framework::WindowId{400};
  controller_.OnWindowChanged(empty, phi_framework::WindowChangeReason::kTabs);
  controller_.OnBrowserWindowClosing(400);
  EXPECT_EQ(log.Take(), "");
  controller_.OnShellClosed(shell);
  EXPECT_EQ(log.Take(), "closed 400;");
  EXPECT_FALSE(controller_.AutoArchiveKioskOf(400));

  const auto second = TransferSource("https://example.test/", 410);
  controller_.OnShellCloseRequested(second);
  controller_.OnBrowserWindowClosing(410);
  controller_.OnShellClosed(second);
  EXPECT_EQ(log.Take(), "");
}

TEST_F(SessionRestoreTest, KioskArchiveWaitsForAPageOnItsWay) {
  KioskArchiveLog log(&controller_);
  RestoreForKioskActions();
  const auto shell = TransferSource("https://example.test/");
  // To a Space that has no window yet.
  Transfer(shell, "s3");
  EXPECT_TRUE(ArchiveViewOf(controller_, 400).busy);
  EXPECT_FALSE(controller_.ArchiveKiosk(400, 700));
  // To another profile.
  TransferSource("https://example.test/", 410);
  const auto id = controller_.SwitchKioskProfile(410, "Work");
  ASSERT_GT(id, 0);
  EXPECT_TRUE(ArchiveViewOf(controller_, 410).busy);
  EXPECT_FALSE(controller_.ArchiveKiosk(410, 710));
  controller_.OnKioskRequestFinished(id, 0);
  EXPECT_FALSE(ArchiveViewOf(controller_, 410).busy);

  // And neither starts once the archive has asked.
  ASSERT_TRUE(controller_.ArchiveKiosk(410, 710));
  const auto asked = instances_.next_token;
  Transfer(host_.close_requests.back(), "w1");
  EXPECT_EQ(instances_.next_token, asked);
  EXPECT_EQ(controller_.SwitchKioskProfile(410, "Work"), 0);
  EXPECT_EQ(log.Take(), "");
}

TEST_F(SessionRestoreTest, KioskArchiveKnowsItsAccountAndTheQuit) {
  KioskArchiveLog log(&controller_);
  RestoreForKioskActions();
  TransferSource("https://example.test/");
  host_.quit_in_progress = true;
  EXPECT_FALSE(controller_.ArchiveKiosk(400, 700));
  host_.quit_in_progress = false;
  // The same account's store opened again keeps the window.
  controller_.ReplaceStore(&source_);
  EXPECT_TRUE(controller_.AutoArchiveKioskOf(400));
  // Another account's Spaces do not take its page.
  FakeSpaceSource other;
  controller_.SetSpaces(&other, &instances_);
  EXPECT_FALSE(controller_.AutoArchiveKioskOf(400));
  EXPECT_TRUE(controller_.AutoArchiveKiosks().empty());
  EXPECT_FALSE(controller_.ArchiveKiosk(400, 700));
  controller_.SetSpaces(&source_, &instances_);
  EXPECT_TRUE(host_.close_requests.empty());
}

// Choice: a replacement is on screen before its reply (shell rule 71). A
// Space chosen in that gap is given up if its browser arrives before the
// source has answered. The user can choose again once it has.
TEST_F(SessionRestoreTest, KioskActionsRecheckAReplacementsEarlyTransfer) {
  RestoreForKioskActions();
  const std::string url = "https://example.test/";
  const auto source = TransferSource(url);
  const auto id = controller_.SwitchKioskProfile(400, "Work");
  ASSERT_GT(id, 0);
  const auto target = TransferSource(url, 410, "Work");
  const auto token = instances_.next_token;
  Transfer(target, "s3");
  ASSERT_EQ(instances_.next_token, token + 1);
  controller_.OnKioskRequestFinished(id, 410);
  ASSERT_EQ(framework_.RequestedBrowser(301, token), first_);
  host_.RunTasks();
  EXPECT_EQ(backend_.CountCalls("open_bypass "), 0);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{source});
  FinishClosing(400, source);
  // The replacement now owns its page, so a new choice goes through.
  Transfer(target, "default-space");
  EXPECT_EQ(backend_.CountCalls("open_bypass 300 " + url), 1);
  EXPECT_EQ(host_.close_requests, (std::vector<ShellId>{source, target}));
}

// Choice: a replacement that gave its page away is no replacement. The
// source stays open and can act again.
TEST_F(SessionRestoreTest, KioskActionsReplacementLeavesBeforeItsReply) {
  RestoreForKioskActions();
  const std::string url = "https://example.test/";
  const auto source = TransferSource(url);
  const auto id = controller_.SwitchKioskProfile(400, "Work");
  ASSERT_GT(id, 0);
  const auto target = TransferSource(url, 410, "Work");
  Transfer(target, "default-space");
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{target});
  controller_.OnKioskRequestFinished(id, 410);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{target});
  FinishClosing(410, target);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{target});
  EXPECT_GT(controller_.SwitchKioskProfile(400, "Work"), id);
  EXPECT_EQ(PresentedIn(source), 400);
}

// Choice: recycle both numbers, which rule 6 rules out for real shells.
// A page still waiting for its Space belongs to the old window only.
TEST_F(SessionRestoreTest, KioskActionsNeverReachAReusedInstance) {
  RestoreForKioskActions();
  const std::string url = "https://example.test/";
  const auto shell = TransferSource(url);
  const auto token = instances_.next_token;
  Transfer(shell, "s3");
  ASSERT_EQ(instances_.next_token, token + 1);
  FinishClosing(400, shell);
  const auto next_id = host_.next_id;
  host_.next_id = shell;
  host_.gone_windows.erase(400);
  host_.dead.erase(shell);
  ASSERT_EQ(TransferSource(url), shell);
  host_.next_id = next_id;
  const auto id = controller_.SwitchKioskProfile(400, "Work");
  EXPECT_GT(id, 0);
  ASSERT_EQ(framework_.RequestedBrowser(301, token), first_);
  host_.RunTasks();
  EXPECT_EQ(backend_.CountCalls("open_bypass "), 0);
  EXPECT_TRUE(host_.close_requests.empty());
  EXPECT_TRUE(controller_.CanContinueKioskRequest(id));
}

// Mac: KioskBrowserToolbar.swift:109-120,764-812. The toolbar shows the
// profile and the Space its main button opens, and follows both.
TEST_F(SessionRestoreTest, KioskToolbarFollowsTheTargetAndTheProfile) {
  RestoreForKioskActions();
  const auto shell = TransferSource("https://example.test/");
  host_.RunTasks();
  EXPECT_TRUE(
      HasMembers(KioskSlice(shell),
                 R"({"incognito":false,"fullscreen":false,"busy":false,)"
                 R"("profile":{"id":"Default","name":"Personal"},)"
                 R"("space_menu":true,"profile_menu":true})"));
  EXPECT_TRUE(HasMembers(WriteJson(MainTarget(shell)),
                         R"({"id":"s2","name":"Name s2","icon":""})"));
  // The Space in front changes the target. Nothing changed: nothing sent.
  Page(first_, R"({"v":1,"type":"space_select","space_id":"default-space"})");
  EXPECT_TRUE(HasMembers(
      WriteJson(MainTarget(shell)),
      R"({"id":"default-space","name":"Name default-space","icon":""})"));
  host_.posts.clear();
  controller_.OnShellActivated(first_);
  host_.RunTasks();
  EXPECT_EQ(KioskSlice(shell), "");
  // A page that loads again is told again.
  controller_.OnShellPageReady(shell);
  EXPECT_NE(KioskSlice(shell), "");

  controller_.OnShellFrame(shell, phi_framework::kShellFrameFullscreen, "");
  EXPECT_TRUE(HasMembers(KioskSlice(shell), R"({"fullscreen":true})"));
  controller_.OnShellFrame(shell, 0, "");
  EXPECT_TRUE(HasMembers(KioskSlice(shell), R"({"fullscreen":false})"));
  controller_.SetProfiles({{"Default", "Home", true}});
  EXPECT_TRUE(HasMembers(KioskSlice(shell),
                         R"({"profile":{"id":"Default","name":"Home"}})"));
}

// Linux-differs: the toolbar waits as long as the host would refuse, from
// the choice to the page's answer. Mac has no such state.
TEST_F(SessionRestoreTest, KioskToolbarWaitsForATransfer) {
  RestoreForKioskActions();
  const auto shell = TransferSource("https://example.test/");
  EXPECT_FALSE(KioskBusy(shell));
  const auto token = instances_.next_token;
  Transfer(shell, "s3");
  EXPECT_TRUE(KioskBusy(shell));
  ASSERT_EQ(framework_.RequestedBrowser(301, token), first_);
  EXPECT_TRUE(KioskBusy(shell));  // The page is being asked to leave.
  ASSERT_EQ(host_.close_requests, std::vector<ShellId>{shell});
  controller_.OnShellCloseCancelled(shell);
  EXPECT_FALSE(KioskBusy(shell));
  // A Space that cannot be opened gives the toolbar back.
  instances_.next_token_fails = true;
  Transfer(shell, "w1");
  EXPECT_FALSE(KioskBusy(shell));
}

// Windows: phi_profile_service.h:213, phi_coordinator.cc:8106-8122. A browser
// that is never announced has no failure notice, so the page waits 20 s for
// it at most. Then the page is as it was, and the toolbar can act again.
TEST_F(SessionRestoreTest, KioskWaitEndsAfterTwentySeconds) {
  RestoreForKioskActions();
  const auto shell = TransferSource("https://example.test/");
  const auto token = instances_.next_token;
  Transfer(shell, "s3");
  ASSERT_EQ(instances_.next_token, token + 1);
  host_.RunFor(19'000);
  EXPECT_TRUE(KioskBusy(shell));
  const auto overlays = host_.overlay_log;
  const auto shows = host_.shows;
  host_.RunFor(1'000);
  EXPECT_FALSE(KioskBusy(shell));
  EXPECT_EQ(PresentedIn(shell), 400);
  EXPECT_EQ(backend_.windows[400].items.front().id, 700);
  EXPECT_EQ(backend_.CountCalls("move "), 0);
  // Nothing is asked for again, shown or closed by itself.
  EXPECT_EQ(instances_.next_token, token + 1);
  EXPECT_EQ(host_.overlay_log, overlays);
  EXPECT_EQ(host_.shows, shows);
  EXPECT_TRUE(host_.close_requests.empty());
  EXPECT_TRUE(host_.closes.empty());
}

// Mac: SpaceManager.swift:11343-11357, a stalled spawn given up for a new
// attempt. The choice after an ended wait asks for a new browser; whatever
// else waited goes with it, and the first request's browser is not wanted.
TEST_F(SessionRestoreTest, KioskRetryAfterItsWaitAsksAgain) {
  RestoreForKioskActions();
  const auto ended = TransferSource("https://example.test/ended");
  const auto second = TransferSource("https://example.test/second", 401);
  const auto third = TransferSource("https://example.test/third", 402);
  const auto token = instances_.next_token;
  Transfer(ended, "s3");
  host_.RunFor(10'000);
  Transfer(second, "s3");
  Transfer(third, "s3");
  ASSERT_EQ(instances_.next_token, token + 1);
  host_.RunFor(10'000);
  // Only the page whose time is up is given up.
  EXPECT_FALSE(KioskBusy(ended));
  EXPECT_TRUE(KioskBusy(second));
  EXPECT_TRUE(KioskBusy(third));

  Transfer(ended, "s3");
  ASSERT_EQ(instances_.next_token, token + 2);
  EXPECT_EQ(instances_.requested_profiles.back(), "Default");
  EXPECT_TRUE(KioskBusy(ended));
  // A choice made while the new request is young joins it.
  const auto fourth = TransferSource("https://example.test/fourth", 403);
  Transfer(fourth, "s3");
  ASSERT_EQ(instances_.next_token, token + 2);
  FinishClosing(403, fourth);
  // The others wait for the new request, as long as for any request.
  host_.RunFor(19'000);
  EXPECT_TRUE(KioskBusy(second));

  // The first request's browser comes after all: hidden, then closed.
  const auto presents = host_.presents.size();
  ASSERT_NE(framework_.RequestedBrowser(301, token), 0);
  host_.RunTasks();
  EXPECT_EQ(host_.presents.size(), presents);
  EXPECT_EQ(host_.forced_closes, std::vector<int64_t>{301});
  EXPECT_EQ(backend_.CountCalls("move "), 0);
  EXPECT_TRUE(KioskBusy(second));

  backend_.windows[302] = ThreeTabs();
  ASSERT_EQ(framework_.RequestedBrowser(302, token + 1), first_);
  host_.RunTasks();
  EXPECT_EQ(PresentedIn(first_), 302);
  // The window shows the Space already, so the live pages move.
  std::vector<std::string> moved;
  for (const auto& call : backend_.calls) {
    if (call.starts_with("move ")) {
      moved.push_back(call);
    }
  }
  EXPECT_EQ(moved,
            (std::vector<std::string>{"move 401 701 302", "move 402 702 302",
                                      "move 400 700 302"}));
}

// A new request that is refused changes nothing: what waits for the first
// one still does, and its browser is still the Space's.
TEST_F(SessionRestoreTest, KioskRetryRefusedKeepsTheFirstRequest) {
  RestoreForKioskActions();
  const auto ended = TransferSource("https://example.test/ended");
  const auto second = TransferSource("https://example.test/second", 401);
  const auto token = instances_.next_token;
  EndFirstOfTwoWaits(ended, second);
  const auto asked = instances_.requested_profiles.size();
  instances_.next_token_fails = true;
  Transfer(ended, "s3");
  EXPECT_EQ(instances_.requested_profiles.size(), asked + 1);
  EXPECT_FALSE(KioskBusy(ended));
  // Each further choice asks again.
  Transfer(ended, "s3");
  EXPECT_EQ(instances_.requested_profiles.size(), asked + 2);
  EXPECT_FALSE(KioskBusy(ended));
  EXPECT_TRUE(KioskBusy(second));
  backend_.windows[301] = ThreeTabs();
  ASSERT_EQ(framework_.RequestedBrowser(301, token), first_);
  host_.RunTasks();
  EXPECT_EQ(PresentedIn(first_), 301);
  EXPECT_EQ(backend_.CountCalls("move "), 1);
  EXPECT_EQ(backend_.CountCalls("move 401 701 301"), 1);
  EXPECT_EQ(backend_.CountCalls("open_bypass "), 0);
  EXPECT_TRUE(host_.close_requests.empty());
  EXPECT_FALSE(KioskBusy(ended));
}

// The profile only needed longer: with no other choice made, the late browser
// is the Space's as any other, for all but the page that was given up.
TEST_F(SessionRestoreTest, KioskWaitEndedThenTheBrowserComesLate) {
  RestoreForKioskActions();
  const auto ended = TransferSource("https://example.test/ended");
  const auto second = TransferSource("https://example.test/second", 401);
  const auto token = instances_.next_token;
  EndFirstOfTwoWaits(ended, second);
  // An ordinary switch away and back, or a page a rule sends there, asks for
  // no other browser.
  Page(first_, R"({"v":1,"type":"space_select","space_id":"s2"})");
  Page(first_, R"({"v":1,"type":"space_select","space_id":"s3"})");
  controller_.RouteUrlToSpace("s3", "https://example.test/routed", 200);
  host_.RunTasks();
  ASSERT_EQ(instances_.next_token, token + 1);
  backend_.windows[301] = ThreeTabs();
  ASSERT_EQ(framework_.RequestedBrowser(301, token), first_);
  host_.RunTasks();
  EXPECT_EQ(PresentedIn(first_), 301);
  EXPECT_EQ(BoundSpace(301), "s3");
  EXPECT_EQ(backend_.CountCalls("open_bypass 301 https://example.test/routed"),
            1);
  EXPECT_TRUE(host_.forced_closes.empty());
  EXPECT_EQ(backend_.CountCalls("move "), 1);
  EXPECT_EQ(backend_.CountCalls("move 401 701 301"), 1);
  EXPECT_TRUE(host_.close_requests.empty());
  EXPECT_FALSE(KioskBusy(ended));
  // The next choice succeeds at once.
  Transfer(ended, "s3");
  EXPECT_EQ(instances_.next_token, token + 1);
  EXPECT_EQ(backend_.CountCalls("move 400 700 301"), 1);
}

// The same limit where the Space got a main window of its own, which the
// next choice uses again.
TEST_F(SessionRestoreTest, KioskWaitEndsInAWindowMadeForIt) {
  RestoreTwoWindows();
  const auto shell = TransferSource("https://example.test/");
  ASSERT_NE(framework_.Create({.window = 600, .standalone_incognito = true}),
            0);
  for (const auto& [browser, main] :
       {std::pair<int64_t, ShellId>{100, second_}, {200, first_}}) {
    FinishClosing(browser, main);
  }
  host_.RunTasks();
  const auto token = instances_.next_token;
  Transfer(shell, "default-space");
  ASSERT_EQ(instances_.next_token, token + 1);
  const auto made = host_.creates.size();
  host_.RunFor(19'000);
  EXPECT_TRUE(KioskBusy(shell));
  host_.RunFor(1'000);
  EXPECT_FALSE(KioskBusy(shell));
  Transfer(shell, "default-space");
  ASSERT_EQ(instances_.next_token, token + 2);
  EXPECT_EQ(host_.creates.size(), made);
  EXPECT_TRUE(KioskBusy(shell));
}

// The new request is of the first one's kind. If the host takes the window
// away inside it, the browser that comes of it has no place.
TEST_F(SessionRestoreTest, KioskRetryAsksForAnIncognitoBrowserAsOne) {
  RestoreForKioskActions();
  const auto shell = TransferSource("https://example.test/");
  bool handled = false;
  controller_.OnShellKey(
      first_, 200, 'N',
      phi_framework::kShellKeyCtrl | phi_framework::kShellKeyAlt, &handled);
  ASSERT_TRUE(handled);
  host_.RunTasks();
  ASSERT_EQ(instances_.incognito_requests, 1);
  const auto asked = instances_.requested_profiles.size();
  Transfer(shell, std::nullopt);  // The Space the window shows.
  ASSERT_TRUE(KioskBusy(shell));
  host_.RunFor(20'000);
  ASSERT_FALSE(KioskBusy(shell));
  Transfer(shell, std::nullopt);
  EXPECT_EQ(instances_.incognito_requests, 2);
  EXPECT_EQ(instances_.requested_profiles.size(), asked);
  EXPECT_TRUE(KioskBusy(shell));
  host_.RunFor(20'000);
  ASSERT_FALSE(KioskBusy(shell));
  // The window goes inside the third request: that browser is not wanted.
  uint64_t third = 0;
  instances_.on_incognito_request = [&](uint64_t token) {
    third = token;
    FinishClosing(200, first_);
  };
  Transfer(shell, std::nullopt);
  instances_.on_incognito_request = nullptr;
  ASSERT_NE(third, 0u);
  EXPECT_FALSE(KioskBusy(shell));
  ASSERT_EQ(framework_.Create({.window = 503,
                               .token = third,
                               .kind = phi_framework::WindowKind::kSpace,
                               .off_the_record = true}),
            second_);
  host_.RunTasks();
  EXPECT_EQ(host_.forced_closes, std::vector<int64_t>{503});
}

// A page that moved to a new request has that request's whole time, no more.
TEST_F(SessionRestoreTest, KioskWaitMovedToANewRequestEndsToo) {
  RestoreForKioskActions();
  const auto ended = TransferSource("https://example.test/ended");
  const auto second = TransferSource("https://example.test/second", 401);
  EndFirstOfTwoWaits(ended, second);
  Transfer(ended, "s3");
  host_.RunFor(19'000);
  EXPECT_TRUE(KioskBusy(ended));
  EXPECT_TRUE(KioskBusy(second));
  host_.RunFor(1'000);
  EXPECT_FALSE(KioskBusy(ended));
  EXPECT_FALSE(KioskBusy(second));
}

// During a quit the end of a wait only lets the page go. A quit that is
// taken back finds the Kiosk as it was.
TEST_F(SessionRestoreTest, KioskWaitEndsDuringAQuit) {
  RestoreForKioskActions();
  const auto shell = TransferSource("https://example.test/");
  Transfer(shell, "s3");
  const auto token = instances_.next_token;
  const auto creates = host_.creates.size();
  host_.quit_in_progress = true;
  host_.RunFor(20'000);
  EXPECT_EQ(instances_.next_token, token);
  EXPECT_EQ(host_.creates.size(), creates);
  EXPECT_TRUE(host_.close_requests.empty());
  EXPECT_TRUE(host_.closes.empty());
  EXPECT_TRUE(host_.forced_closes.empty());
  host_.quit_in_progress = false;
  EXPECT_FALSE(KioskBusy(shell));
}

// The host may run a task after the controller is gone (shell rule 7), even
// while something still holds the transfer.
TEST_F(SessionRestoreTest, KioskWaitOutlivesTheController) {
  std::shared_ptr<void> held;
  {
    LinuxShellController controller(&host_, &NoResource, 10, 7);
    FrameworkDriver framework(&controller, &host_);
    controller.SetSpaces(&source_, &instances_);
    controller.SetTabBackend(&backend_);
    controller.OnProfileLoaded();
    const auto main = framework.ChromiumBrowser(200);
    ASSERT_NE(main, 0);
    host_.RunTasks();
    controller.OnShellActivated(main);
    const auto shell = framework.Create(
        {.window = 400, .kind = phi_framework::WindowKind::kKiosk});
    ASSERT_NE(shell, 0);
    backend_.windows[400].items = {TransferTab(700, "https://example.test/")};
    phi_framework::TabSnapshotView tab;
    tab.id = phi_framework::TabId{700};
    tab.active = true;
    phi_framework::WindowSnapshotView view;
    view.window = phi_framework::WindowId{400};
    view.tabs = &tab;
    view.tab_count = 1;
    controller.OnWindowChanged(view, phi_framework::WindowChangeReason::kTabs);
    KioskSpaceTransferPeer::Transfer(controller, shell, "s2");
    held = KioskSpaceTransferPeer::Hold(controller, 400);
    ASSERT_NE(held, nullptr);
    host_.RunTasks();
  }
  const auto calls = host_.calls.size();
  const auto posts = host_.posts.size();
  host_.RunFor(20'000);
  held.reset();
  host_.RunFor(1'000);
  EXPECT_EQ(host_.calls.size(), calls);
  EXPECT_EQ(host_.posts.size(), posts);
}

// The transfer is void with its store. The end only gives the toolbar back,
// and reads no Space from the store that is open now.
TEST_F(SessionRestoreTest, KioskWaitEndsAfterTheStoreWasOpenedAgain) {
  RestoreForKioskActions();
  const auto shell = TransferSource("https://example.test/");
  Transfer(shell, "s3");
  controller_.ReplaceStore(&source_);
  EXPECT_TRUE(KioskBusy(shell));
  const auto loads = source_.loads;
  const auto token = instances_.next_token;
  host_.RunFor(20'000);
  EXPECT_FALSE(KioskBusy(shell));
  EXPECT_EQ(source_.loads, loads);
  EXPECT_EQ(instances_.next_token, token);
  EXPECT_TRUE(host_.close_requests.empty());
}

TEST_F(SessionRestoreTest, KioskWaitEndsAfterItsKioskClosed) {
  RestoreForKioskActions();
  const auto shell = TransferSource("https://example.test/");
  const auto other = TransferSource("https://example.test/other", 401);
  const auto token = instances_.next_token;
  Transfer(shell, "s3");
  host_.RunFor(10'000);
  Transfer(other, "s3");
  const std::weak_ptr<void> waiting =
      KioskSpaceTransferPeer::Hold(controller_, 400);
  FinishClosing(400, shell);
  host_.RunTasks();
  const auto attempts = host_.post_attempts;
  host_.RunFor(10'000);
  EXPECT_TRUE(waiting.expired());
  EXPECT_EQ(host_.dead_id_calls, 0);
  EXPECT_EQ(host_.post_attempts, attempts);
  EXPECT_TRUE(KioskBusy(other));
  ASSERT_EQ(framework_.RequestedBrowser(301, token), first_);
}

// The page is let go with its target, not at the end of its time.
TEST_F(SessionRestoreTest, KioskWaitEndsWithItsWindowOrSpace) {
  RestoreForKioskActions();
  const auto shell = TransferSource("https://example.test/");
  Transfer(shell, "s3");
  ASSERT_TRUE(KioskBusy(shell));
  controller_.DeleteSpaceForSettings("s3");
  EXPECT_FALSE(KioskBusy(shell));
  Transfer(shell, "w1");
  ASSERT_TRUE(KioskBusy(shell));
  FinishClosing(200, first_);
  EXPECT_FALSE(KioskBusy(shell));
  const auto token = instances_.next_token;
  const auto closes = host_.closes;
  const auto attempts = host_.post_attempts;
  host_.RunFor(20'000);
  EXPECT_EQ(instances_.next_token, token);
  EXPECT_EQ(host_.closes, closes);
  EXPECT_EQ(host_.post_attempts, attempts);
}

// The end of an earlier wait says nothing about the next one of this Kiosk,
// even for the same Space.
TEST_F(SessionRestoreTest, KioskWaitEndsOnlyItsOwnTransfer) {
  RestoreForKioskActions();
  const auto shell = TransferSource("https://example.test/");
  const auto token = instances_.next_token;
  Transfer(shell, "s3");
  host_.RunFor(5'000);
  // Its browser comes, and the page refuses to leave.
  backend_.windows[301] = ThreeTabs();
  ASSERT_EQ(framework_.RequestedBrowser(301, token), first_);
  host_.RunTasks();
  controller_.OnShellCloseCancelled(shell);
  ASSERT_FALSE(KioskBusy(shell));
  host_.RunFor(5'000);
  Transfer(shell, "w1");
  host_.RunFor(10'000);  // The first one's time.
  EXPECT_TRUE(KioskBusy(shell));
  host_.RunFor(9'000);
  EXPECT_TRUE(KioskBusy(shell));
  host_.RunFor(1'000);
  EXPECT_FALSE(KioskBusy(shell));
}

// The browser is there in the last moment: the page is on its way, and the
// limit no longer counts, not for the question whether it may leave either.
TEST_F(SessionRestoreTest, KioskWaitEndsTooLateForAnArrivedBrowser) {
  RestoreForKioskActions();
  const std::string url = "https://example.test/";
  const auto shell = TransferSource(url);
  const auto token = instances_.next_token;
  Transfer(shell, "s3");
  backend_.windows[301] = ThreeTabs();
  // Announced at the very moment, before the page's own task: the end of the
  // wait, posted first, runs in between.
  host_.now_ms += 20'000;
  ASSERT_EQ(framework_.RequestedBrowser(301, token), first_);
  host_.RunFor(0);
  EXPECT_EQ(backend_.CountCalls("open_bypass 301 " + url), 1);
  ASSERT_EQ(host_.close_requests, std::vector<ShellId>{shell});
  host_.RunFor(60'000);
  EXPECT_TRUE(KioskBusy(shell));  // The page is still being asked.
  controller_.OnShellCloseCancelled(shell);
  EXPECT_FALSE(KioskBusy(shell));
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{shell});
}

// The toolbar is told from a later task. A new choice made inside that very
// call is a new transfer on a new request.
TEST_F(SessionRestoreTest, KioskWaitEndCanBeAnsweredWithANewChoice) {
  RestoreForKioskActions();
  const auto shell = TransferSource("https://example.test/");
  const auto token = instances_.next_token;
  Transfer(shell, "s3");
  bool again = false;
  host_.RunFor(19'999);
  host_.on_post = [&](ShellId to) {
    if (to == shell && !again) {
      again = true;
      Transfer(shell, "s3");
    }
  };
  host_.RunFor(1);
  host_.on_post = nullptr;
  ASSERT_TRUE(again);
  EXPECT_EQ(instances_.next_token, token + 2);
  EXPECT_TRUE(KioskBusy(shell));
  host_.RunFor(20'000);
  EXPECT_FALSE(KioskBusy(shell));
}

// A change of the Space's profile knows its request by the number: a page
// that waited for it too long never has it asked for again.
TEST_F(SessionRestoreTest, KioskRetryKeepsAProfileChangesRequest) {
  RestoreForKioskActions();
  const std::string url = "https://example.test/";
  const auto shell = TransferSource(url);
  backend_.windows[200] = ThreeTabs();
  const auto token = instances_.next_token;
  controller_.ChangeSpaceProfileForSettings("s2", "Work");
  ASSERT_EQ(instances_.next_token, token + 1);
  Page(first_, R"({"v":1,"type":"space_select","space_id":"default-space"})");
  host_.KillWindow(200);
  controller_.OnBrowserWindowClosing(200);
  Transfer(shell, "s2");
  ASSERT_TRUE(KioskBusy(shell));
  host_.RunFor(20'000);
  EXPECT_FALSE(KioskBusy(shell));
  Page(first_, R"({"v":1,"type":"space_select","space_id":"default-space"})");
  Transfer(shell, "s2");
  EXPECT_EQ(instances_.next_token, token + 1);
  EXPECT_TRUE(KioskBusy(shell));
  backend_.windows[201] = ThreeTabs();
  ASSERT_EQ(framework_.RequestedBrowser(201, token, "Work"), first_);
  host_.RunTasks();
  EXPECT_EQ(BoundSpace(201), "s2");
  EXPECT_EQ(PresentedIn(first_), 201);
  // Once, for the second choice: the first one's time was up.
  EXPECT_EQ(backend_.CountCalls("open_bypass 201 " + url), 1);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{shell});
}

// The change's old browser is still shown: the page waits for the new one,
// whose profile the Space has now. It is never handed to the old one.
TEST_F(SessionRestoreTest, KioskTransferDuringAProfileChangeWaits) {
  RestoreForKioskActions();
  const std::string url = "https://example.test/";
  const auto shell = TransferSource(url);
  backend_.windows[200] = ThreeTabs();
  const auto token = instances_.next_token;
  controller_.ChangeSpaceProfileForSettings("s2", "Work");
  Transfer(shell, "s2");
  EXPECT_TRUE(KioskBusy(shell));
  EXPECT_TRUE(host_.close_requests.empty());
  // The window shows the Space, and its profile is another: a copy goes there.
  backend_.batch_answer = {710};
  backend_.on_call = [&](const std::string& call) {
    auto& tabs = backend_.windows[201].items;
    if (call.starts_with("background_batch 201 ")) {
      tabs.push_back(TransferTab(710, url));
      tabs.back().active = false;
    } else if (call == "activate 201 710") {
      for (TabItem& tab : tabs) {
        tab.active = tab.id == 710;
      }
    }
  };
  backend_.windows[201] = ThreeTabs();
  ASSERT_EQ(framework_.RequestedBrowser(201, token, "Work"), first_);
  host_.RunTasks();
  EXPECT_EQ(backend_.CountCalls("background_batch "), 1);
  EXPECT_EQ(backend_.CountCalls("background_batch 201 " + url), 1);
  EXPECT_EQ(backend_.CountCalls("open_bypass "), 0);
  EXPECT_EQ(host_.close_requests, std::vector<ShellId>{shell});
}

// The Space is deleted while a page waits for the change: the page stays in
// its Kiosk, which can act again.
TEST_F(SessionRestoreTest, KioskPageOfAProfileChangeStaysWhenTheSpaceGoes) {
  RestoreForKioskActions();
  const auto shell = TransferSource("https://example.test/");
  backend_.windows[200] = ThreeTabs();
  const auto token = instances_.next_token;
  controller_.ChangeSpaceProfileForSettings("s2", "Work");
  Transfer(shell, "s2");
  ASSERT_TRUE(KioskBusy(shell));
  controller_.DeleteSpaceForSettings("s2");
  EXPECT_FALSE(KioskBusy(shell));
  framework_.RequestedBrowser(201, token, "Work");
  host_.RunTasks();
  EXPECT_EQ(backend_.CountCalls("open_bypass "), 0);
  EXPECT_EQ(backend_.CountCalls("background_batch "), 0);
  EXPECT_TRUE(host_.close_requests.empty());
  EXPECT_EQ(PresentedIn(shell), 400);
}

// Three pages wait for the change's browser: one whose Kiosk closes, one
// whose time runs out, one a URL rule sent. Only the last opens, and the
// Kiosk that is left can act again.
TEST_F(SessionRestoreTest, KioskPagesOfAProfileChangeEndOneByOne) {
  RestoreForKioskActions();
  const auto late = TransferSource("https://example.test/late");
  const auto closed = TransferSource("https://example.test/closed", 401);
  backend_.windows[400].items = {TransferTab(700, "https://example.test/late")};
  backend_.windows[200] = ThreeTabs();
  const auto token = instances_.next_token;
  controller_.ChangeSpaceProfileForSettings("s2", "Work");
  Page(first_, R"({"v":1,"type":"space_select","space_id":"default-space"})");
  host_.KillWindow(200);
  controller_.OnBrowserWindowClosing(200);
  Transfer(late, "s2");
  host_.RunFor(10'000);
  Transfer(closed, "s2");
  controller_.RouteUrlToSpace("s2", "https://example.test/rule", 300);
  host_.RunTasks();
  ASSERT_TRUE(KioskBusy(late));
  ASSERT_TRUE(KioskBusy(closed));
  FinishClosing(401, closed);
  host_.RunFor(10'000);
  EXPECT_FALSE(KioskBusy(late));
  backend_.windows[201] = ThreeTabs();
  ASSERT_EQ(framework_.RequestedBrowser(201, token, "Work"), first_);
  host_.RunTasks();
  EXPECT_EQ(backend_.CountCalls("open_bypass "), 1);
  EXPECT_EQ(backend_.CountCalls("open_bypass 201 https://example.test/rule"),
            1);
  EXPECT_TRUE(host_.close_requests.empty());
  EXPECT_FALSE(KioskBusy(late));
}

// Linux-differs, as above, for a profile change: both windows wait.
TEST_F(SessionRestoreTest, KioskToolbarWaitsForAProfileChange) {
  RestoreForKioskActions();
  const std::string url = "https://example.test/";
  const auto source = TransferSource(url);
  const auto failed = controller_.SwitchKioskProfile(400, "Work");
  ASSERT_GT(failed, 0);
  EXPECT_TRUE(KioskBusy(source));
  controller_.OnKioskRequestFinished(failed, 0);
  EXPECT_FALSE(KioskBusy(source));

  auto id = controller_.SwitchKioskProfile(400, "Work");
  const auto target = TransferSource(url, 410, "Work");
  controller_.OnKioskRequestFinished(id, 410);
  EXPECT_TRUE(KioskBusy(source));
  EXPECT_TRUE(KioskBusy(target));
  controller_.OnShellCloseCancelled(source);
  EXPECT_FALSE(KioskBusy(source));
  FinishClosing(410, target);

  id = controller_.SwitchKioskProfile(400, "Work");
  const auto next = TransferSource(url, 420, "Work");
  controller_.OnKioskRequestFinished(id, 420);
  EXPECT_TRUE(KioskBusy(next));
  FinishClosing(400, source);
  EXPECT_FALSE(KioskBusy(next));
}

// Mac: KioskBrowserToolbar.swift:978-1043. The main button names the Space
// it showed; the list opens under its button, the main button's Space ticked.
TEST_F(SessionRestoreTest, KioskToolbarOpensThePageInASpace) {
  RestoreForKioskActions();
  const std::string url = "https://example.test/";
  const auto shell = TransferSource(url);
  controller_.OnOverlayReady(shell);
  Page(shell, R"({"v":1,"type":"kiosk_open_in_space","offer":0})");
  EXPECT_TRUE(host_.close_requests.empty());
  Prefer(400, "default-space");
  controller_.OnShellPageReady(shell);
  Page(shell, MainButton(shell));
  EXPECT_EQ(backend_.CountCalls("open_bypass 300 " + url), 1);
  controller_.OnShellCloseCancelled(shell);
  Page(first_, R"({"v":1,"type":"space_select","space_id":"s2"})");

  constexpr char kMenu[] = R"({"v":1,"type":"kiosk_space_menu","x":500,"y":7,)"
                           R"("width":20,"height":24})";
  Page(shell, kMenu);
  const auto menu = LastOverlay(shell, R"({"kind":"menu","x":500,"y":31})");
  ASSERT_FALSE(menu.empty());
  EXPECT_NE(menu.find("space:w1"), std::string::npos);
  EXPECT_EQ(menu.find("Ctrl"), std::string::npos);
  EXPECT_TRUE(controller_.overlay().MenuOpen(shell));
  // Dismissed: nothing happens.
  OverlaySend(shell, OverlayId(menu), R"("type":"dismiss","reason":"escape")");
  host_.RunTasks();
  EXPECT_EQ(backend_.CountCalls("open_bypass "), 1);

  Page(shell, kMenu);
  const auto again = OverlayId(LastOverlay(shell, R"({"kind":"menu"})"));
  OverlaySend(shell, again, R"("type":"choose","item":"space:default-space")");
  EXPECT_EQ(backend_.CountCalls("open_bypass "), 1);  // From a later task.
  host_.RunTasks();
  EXPECT_EQ(backend_.CountCalls("open_bypass 300 " + url), 2);
  // While the page is being asked, neither menu opens.
  Page(shell, kMenu);
  Page(shell, R"({"v":1,"type":"profile_menu","x":8,"y":7,)"
              R"("width":60,"height":24})");
  EXPECT_FALSE(controller_.overlay().MenuOpen(shell));
}

// Mac: KioskBrowserToolbar.swift:1039-1043. What was offered is checked
// again when it is chosen.
TEST_F(SessionRestoreTest, KioskToolbarChecksAChosenSpaceAgain) {
  RestoreForKioskActions();
  const auto shell = TransferSource("https://example.test/");
  controller_.OnOverlayReady(shell);
  const auto choose = [&](const std::function<void()>& change) {
    Page(shell, R"({"v":1,"type":"kiosk_space_menu","x":500,"y":7,)"
                R"("width":20,"height":24})");
    const auto id = OverlayId(LastOverlay(shell, R"({"kind":"menu"})"));
    OverlaySend(shell, id, R"("type":"choose","item":"space:default-space")");
    change();
    host_.RunTasks();
    EXPECT_EQ(backend_.CountCalls("open_bypass "), 0);
    EXPECT_TRUE(host_.close_requests.empty());
    EXPECT_FALSE(KioskBusy(shell));
  };
  // Another profile holds the Space now.
  const auto before = source_.spaces;
  StoreChange spaces;
  spaces.spaces = true;
  choose([&] {
    source_.spaces[0].profile_id = "Work";
    source_.observer->OnStoreChanged(spaces);
  });
  source_.spaces = before;
  source_.observer->OnStoreChanged(spaces);
  // The same account's store was opened again.
  choose([&] { controller_.ReplaceStore(&source_); });
  // The window shows another tab.
  const auto items = backend_.windows[400].items;
  choose([&] {
    backend_.windows[400].items = {
        TransferTab(999, "https://other.example.test/")};
    KioskSnapshot(400, 999);
  });
  backend_.windows[400].items = items;
  // Nothing changed: the same choice opens the page.
  KioskSnapshot(400, 700);
  Page(shell, R"({"v":1,"type":"kiosk_space_menu","x":500,"y":7,)"
              R"("width":20,"height":24})");
  OverlaySend(shell, OverlayId(LastOverlay(shell, R"({"kind":"menu"})")),
              R"("type":"choose","item":"space:default-space")");
  host_.RunTasks();
  EXPECT_EQ(backend_.CountCalls("open_bypass "), 1);
}

// Mac: KioskBrowserToolbar.swift:978-985, SpaceManager.swift:696-702. A click
// belongs to what the button showed when it was made. Linux-differs: the
// Space's profile counts too, and the click travels as a message, so what
// it was made for can change while it is on its way.
TEST_F(SessionRestoreTest, KioskToolbarRefusesAnOldClick) {
  ExpectOnlyWhatWasShown(
      [&](ShellId shell, const std::function<void()>& change) {
        const std::string click = MainButton(shell);
        change();
        controller_.OnShellPageMessage(shell, click.c_str());
      });
}

// The same for Ctrl+O, from the key to the task that carries it out.
TEST_F(SessionRestoreTest, KioskToolbarRefusesAnOldKey) {
  ExpectOnlyWhatWasShown([&](ShellId, const std::function<void()>& change) {
    bool handled = false;
    controller_.OnPageKey(400, 'O', true, false, false, &handled);
    EXPECT_TRUE(handled);
    change();
  });
}

// Mac: KioskBrowserToolbar.swift:598-625: the current profile is ticked and
// cannot be chosen; the list offers no new profile.
TEST_F(SessionRestoreTest, KioskToolbarChangesTheProfile) {
  RestoreForKioskActions();
  const auto shell = TransferSource("https://example.test/");
  controller_.OnOverlayReady(shell);
  constexpr char kMenu[] = R"({"v":1,"type":"profile_menu","x":8,"y":7,)"
                           R"("width":60,"height":24})";
  controller_.OnShellFrame(shell, phi_framework::kShellFrameFullscreen, "");
  Page(shell, kMenu);
  EXPECT_FALSE(controller_.overlay().MenuOpen(shell));
  controller_.OnShellFrame(shell, 0, "");
  Page(shell, kMenu);
  const auto menu = LastOverlay(shell, R"({"kind":"menu","x":8,"y":31})");
  ASSERT_FALSE(menu.empty());
  EXPECT_EQ(menu.find("new-profile"), std::string::npos);
  OverlaySend(shell, OverlayId(menu),
              R"("type":"choose","item":"profile:Work")");
  host_.RunTasks();
  ASSERT_EQ(host_.kiosk_requests.size(), 1u);
  EXPECT_TRUE(KioskBusy(shell));
}

// Mac: CommandDispatcher.swift:442-451. A Kiosk's own keys come first, and
// are taken even when nothing can be done; no other window has them.
TEST_F(SessionRestoreTest, KioskToolbarKeys) {
  RestoreForKioskActions();
  const std::string url = "https://example.test/";
  const auto shell = TransferSource(url);
  controller_.OnOverlayReady(shell);
  const auto press = [&](int64_t window, bool shift) {
    bool handled = false;
    controller_.OnPageKey(window, 'O', true, shift, false, &handled);
    host_.RunTasks();
    return handled;
  };
  EXPECT_TRUE(press(400, true));
  bool asked = false;
  for (const auto& post : host_.posts) {
    asked |= post.shell == shell &&
             post.json.find("open_kiosk_space_menu") != std::string::npos;
  }
  EXPECT_TRUE(asked);
  Prefer(400, "default-space");
  controller_.OnShellPageReady(shell);
  EXPECT_TRUE(press(400, false));
  EXPECT_EQ(backend_.CountCalls("open_bypass 300 " + url), 1);
  EXPECT_TRUE(press(400, false));  // The page is being asked to leave.
  EXPECT_EQ(backend_.CountCalls("open_bypass "), 1);
  EXPECT_FALSE(press(300, false));
}

// Mac: CommandDispatcher.swift:442-448,505-517. Both keys change in
// running windows. The first wins even on New Tab's reserved key.
TEST_F(SessionRestoreTest, KioskToolbarUsesTheCurrentShortcuts) {
  RestoreForKioskActions();
  const std::string url = "http://127.0.0.1/move";
  const auto shell = TransferSource(url);
  const auto other = TransferSource("http://127.0.0.1/choose", 401);
  controller_.OnOverlayReady(other);
  Prefer(400, "default-space");
  controller_.OnShellPageReady(shell);
  controller_.SetShortcutOverrides(
      {{kCommandIdKioskOpenInSpace,
        {ShortcutOverride::Kind::kCustom, {'T', phi_framework::kShellKeyCtrl}}},
       {kCommandIdKioskChooseSpace,
        {ShortcutOverride::Kind::kCustom,
         {'Y', phi_framework::kShellKeyCtrl}}}});
  host_.posts.clear();
  bool handled = false;
  controller_.OnPageKey(401, 'O', true, true, false, &handled);
  host_.RunTasks();
  EXPECT_TRUE(host_.posts.empty());
  Key(401, 'Y');
  ASSERT_EQ(1u, host_.posts.size());
  EXPECT_EQ(other, host_.posts.front().shell);
  EXPECT_TRUE(HasMembers(host_.posts.front().json,
                         R"({"type":"open_kiosk_space_menu"})"));

  handled = false;
  controller_.OnShellKey(shell, 400, 'T', phi_framework::kShellKeyCtrl,
                         &handled);
  EXPECT_TRUE(handled);
  EXPECT_EQ(0, backend_.CountCalls("open_bypass "));
  host_.RunTasks();
  EXPECT_EQ(1, backend_.CountCalls("open_bypass 300 " + url));
}

// Mac: KioskBrowserWindowController.swift:326-327. Once both Kiosk
// commands are disabled neither of the window's old keys can leak through.
TEST_F(SessionRestoreTest, KioskClearedKeysDoNotReachChromium) {
  host_.chromium_accelerators =
      R"([{"command":40000,"vk":79,"ctrl":true,"shift":false,"alt":false,"reserved":false}])";
  RestoreForKioskActions();
  const auto shell = TransferSource("http://127.0.0.1/cleared");
  controller_.OnShellPageReady(shell);
  controller_.SetShortcutOverrides(
      {{kCommandIdKioskOpenInSpace, {}}, {kCommandIdKioskChooseSpace, {}}});
  host_.posts.clear();
  Key(400, 'O');
  bool handled = false;
  controller_.OnPageKey(400, 'O', true, true, false, &handled);
  EXPECT_TRUE(handled);
  host_.RunTasks();
  EXPECT_TRUE(host_.posts.empty());
  EXPECT_TRUE(backend_.calls.empty());
}

// Mac: KioskBrowserWindowController.swift:326-327. Sharing a key with
// Print or History must not bring back the native Open File command.
TEST_F(SessionRestoreTest, KioskFallbackCannotOpenAFileOnASharedKey) {
  host_.chromium_accelerators =
      R"([{"command":40000,"vk":79,"ctrl":true,"shift":false,"alt":false,)"
      R"("reserved":false}])";
  RestoreForKioskActions();
  const auto shell = TransferSource("http://127.0.0.1/shared");
  controller_.OnShellPageReady(shell);
  const ShortcutOverride shared{ShortcutOverride::Kind::kCustom,
                                {'O', phi_framework::kShellKeyCtrl}};
  for (int id : {kCommandIdPrint, kCommandIdShowHistory}) {
    controller_.SetShortcutOverrides(
        {{kCommandIdKioskOpenInSpace, {}}, {id, shared}});
    host_.posts.clear();
    commands_.calls.clear();
    Key(400, 'O');
    if (id == kCommandIdPrint) {
      EXPECT_EQ(commands_.calls, std::vector<std::string>{"exec 400 35003"});
    } else {
      EXPECT_TRUE(commands_.calls.empty());
    }
    EXPECT_TRUE(host_.posts.empty());
    EXPECT_TRUE(backend_.calls.empty());
  }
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
