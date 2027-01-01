// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// The custom shortcuts follow the data account (ClientDelegate::
// OpenDataAccount): the file of the account that opens moves the keys the
// shell declares as reserved, and a file that cannot be used hands over
// nothing.

#include <unistd.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "chrome/browser/phinomenon/phi_framework/phi_framework_api.h"
#include "chrome/browser/phinomenon/phi_framework/phi_linux_shell_api.h"
#include "client/access_controller.h"
#include "client/access_state.h"
#include "client/auth_json.h"
#include "client/auth_session.h"
#include "client/client_delegate.h"
#include "client/key_commands.h"
#include "client/linux_shell_controller.h"
#include "client/secret_store.h"
#include "client/settings_window.h"
#include "client/shortcut_table.h"
#include "client/space_host.h"
#include "client/space_model.h"
#include "client/store/global_preferences_file.h"
#include "client/test/data_core_test_dir.h"
#include "client/test/fake_auth.h"
#include "client/test/fake_content_blocking_backend.h"
#include "client/test/fake_shell_host.h"
#include "client/test/fake_space_host.h"
#include "client/test/framework_driver.h"
#include "client/test/json_equal.h"
#include "client/test/json_member.h"
#include "gtest/gtest.h"

namespace phi_client {
namespace {

namespace fs = std::filesystem;
using phi_framework::kShellKeyCtrl;

phi_framework::PhiFramework* FakeFramework() {
  static int storage = 0;
  return reinterpret_cast<phi_framework::PhiFramework*>(&storage);
}

class SilentPort : public FrameworkPort {
 public:
  void SetPeekPreferences(bool, bool) override {}
  void SetAutoPeekSameSiteLinks(bool) override {}
  void SetKioskPreferences(bool) override {}
  void MarkSignOutSessionDiscard() override {}
  void ConsumeSignOutSessionDiscard() override {}
  void SetMetricsReportingEnabled(bool) override {}
  void SetNewTabOpensOmnibox(bool) override {}
  void SetAppearance(int) override {}
  void SetRestoreOnStartup(const std::string&, bool) override {}
  bool FetchFeedbackSystemLogs(int64_t, int) override { return false; }
  std::string ListSearchEnginesJson(const std::string&) override { return ""; }
  bool SetDefaultSearchEngine(const std::string&, const std::string&) override {
    return false;
  }
  std::string DownloadDirectory(const std::string&) override { return ""; }
  bool SetDownloadDirectory(const std::string&, const std::string&) override {
    return false;
  }
  std::string ListProfilesJson() override { return "[]"; }
  void CreateProfile(const std::string&) override {}
  void RenameProfile(const std::string&, const std::string&) override {}
  void DeleteProfile(const std::string&) override {}
  void CloseBrowserWindow(int64_t) override {}
  uint64_t RequestIncognitoSpaceBrowser() override { return 0; }
};

std::unique_ptr<SpaceSource> NewSource(const std::string&) {
  auto made = std::make_unique<FakeSpaceSource>();
  SpaceInfo space;
  space.id = "default-space";
  space.profile_id = "Default";
  made->spaces = {space};
  return made;
}

// F9 and F10: free in the defaults, so a reserved key that appears is one a
// file moved a command to.
constexpr int32_t kVkF9 = 0x78;
// New Tab's record, as the file holds it.
constexpr char kNewTabOnF9[] =
    R"([{"commandId":34014,"key":{"vk":120,"ctrl":true,"shift":false,)"
    R"("alt":false}}])";

class ClientDelegateShortcutsTest : public testing::Test {
 protected:
  void SetUp() override {
    root_ = fs::temp_directory_path() /
            ("phi_delegate_shortcuts_" + std::to_string(::getpid()) + "_" +
             testing::UnitTest::GetInstance()->current_test_info()->name());
    fs::remove_all(root_);
    fs::create_directories(root_);
  }
  void TearDown() override { fs::remove_all(root_); }

  void WriteFile(const std::string& relative, const std::string& text) {
    const fs::path file = root_ / relative;
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
  }

  bool Reserved(const FakeShellHost& host, int32_t vk) const {
    for (const auto& chord : host.reserved) {
      if (chord.vk == vk && chord.modifiers == kShellKeyCtrl) {
        return true;
      }
    }
    return false;
  }

  fs::path root_;
};

TEST_F(ClientDelegateShortcutsTest, AGuestFileMovesNewTab) {
  WriteFile("Phi/CustomShortcuts.json", kNewTabOnF9);
  FakeShellHost host;
  LinuxShellController shell(&host, &NoResource, 10, 1);
  ClientDelegate delegate;
  SilentPort port;
  delegate.SetFrameworkPortForTest(&port);
  delegate.SetSpaceSourceOpenerForTest(&NewSource);
  FakeInstanceHost instances;
  delegate.SetInstanceHostForTest(&instances);
  delegate.EnableSpaces();
  delegate.SetShell(&shell);
  delegate.OnFrameworkReady(FakeFramework(), root_.c_str());
  delegate.OnProfileLoaded("Default");
  EXPECT_TRUE(Reserved(host, kVkF9));
  EXPECT_FALSE(Reserved(host, kVkT));  // New Tab's old key is let go.
  delegate.SetShell(nullptr);
}

TEST_F(ClientDelegateShortcutsTest, NoFileKeepsTheDefaults) {
  FakeShellHost host;
  LinuxShellController shell(&host, &NoResource, 10, 1);
  ClientDelegate delegate;
  SilentPort port;
  delegate.SetFrameworkPortForTest(&port);
  delegate.SetSpaceSourceOpenerForTest(&NewSource);
  FakeInstanceHost instances;
  delegate.SetInstanceHostForTest(&instances);
  delegate.EnableSpaces();
  delegate.SetShell(&shell);
  delegate.OnFrameworkReady(FakeFramework(), root_.c_str());
  delegate.OnProfileLoaded("Default");
  EXPECT_TRUE(Reserved(host, kVkT));
  EXPECT_FALSE(Reserved(host, kVkF9));
  EXPECT_FALSE(fs::exists(root_ / "Phi" / "CustomShortcuts.json"));
  delegate.SetShell(nullptr);
}

TEST_F(ClientDelegateShortcutsTest, ABadFileGivesTheDefaultsAndIsLeftAlone) {
  const std::string bad =
      R"([{"commandId":34014,"key":null},{"commandId":34014,"key":null}])";
  WriteFile("Phi/CustomShortcuts.json", bad);
  FakeShellHost host;
  LinuxShellController shell(&host, &NoResource, 10, 1);
  ClientDelegate delegate;
  SilentPort port;
  delegate.SetFrameworkPortForTest(&port);
  delegate.SetSpaceSourceOpenerForTest(&NewSource);
  FakeInstanceHost instances;
  delegate.SetInstanceHostForTest(&instances);
  delegate.EnableSpaces();
  delegate.SetShell(&shell);
  testing::internal::CaptureStderr();
  delegate.OnFrameworkReady(FakeFramework(), root_.c_str());
  const std::string log = testing::internal::GetCapturedStderr();
  delegate.OnProfileLoaded("Default");
  EXPECT_TRUE(Reserved(host, kVkT));
  EXPECT_NE(std::string::npos, log.find("[PhiClient] custom shortcuts")) << log;
  EXPECT_EQ(std::string::npos, log.find("34014")) << "no file contents";
  std::ifstream in(root_ / "Phi" / "CustomShortcuts.json");
  const std::string kept((std::istreambuf_iterator<char>(in)),
                         std::istreambuf_iterator<char>());
  EXPECT_EQ(bad, kept);
  delegate.SetShell(nullptr);
}

// The Shortcuts pane's writes, from the page's message to the file and the
// reserved keys the host gets.
class ClientDelegateShortcutWriteTest : public ClientDelegateShortcutsTest {
 protected:
  void SetUp() override {
    ClientDelegateShortcutsTest::SetUp();
    shell_ = std::make_unique<LinuxShellController>(&host_, &NoResource, 10, 1);
    settings_ = std::make_unique<SettingsWindow>(&host_);
    delegate_.SetFrameworkPortForTest(&port_);
    delegate_.SetSpaceSourceOpenerForTest(&NewSource);
    delegate_.SetInstanceHostForTest(&instances_);
    delegate_.SetContentBlockingBackendForTest(&content_blocking_);
    delegate_.EnableSpaces();
    delegate_.SetShell(shell_.get());
    shell_->SetSettings(settings_.get());
    delegate_.SetSettingsWindow(settings_.get());
    // The page's calls are the access side's: a guest's start.
    OpenGlobalPreferences(root_.string())->SetGuestModeEnabled(true);
    delegate_.SetAuthSession(&auth_);
    delegate_.EnableAccess({"chrome"});
    delegate_.OnFrameworkReady(FakeFramework(), root_.c_str());
    delegate_.OnProfileLoaded("Default");
    settings_->Open();
    settings_->OnPageReady(settings_->shell());
  }
  void TearDown() override {
    delegate_.SetShell(nullptr);
    host_.RunTasks();
    // The delegate still holds its account's mount here.
    RemoveDirOnceDataCoreMountsEnded(root_);
  }
  void Send(const std::string& message) {
    settings_->OnPageMessage(settings_->shell(), message.c_str());
    host_.RunTasks();
  }
  // `modifiers`: any of the letters c, s and a.
  void Record(int id, int vk, const std::string& modifiers) {
    const auto flag = [&modifiers](char c) {
      return modifiers.find(c) == std::string::npos ? "false" : "true";
    };
    Send(R"({"v":1,"type":"set_shortcut","command_id":)" + std::to_string(id) +
         R"(,"key":{"vk":)" + std::to_string(vk) + R"(,"ctrl":)" + flag('c') +
         R"(,"shift":)" + flag('s') + R"(,"alt":)" + flag('a') + "}}");
  }
  void Clear(int id) {
    Send(R"({"v":1,"type":"set_shortcut","command_id":)" + std::to_string(id) +
         R"(,"key":null})");
  }
  void Reset(int id) {
    Send(R"({"v":1,"type":"set_shortcut_reset","command_id":)" +
         std::to_string(id) + "}");
  }
  fs::path File() const { return root_ / "Phi" / "CustomShortcuts.json"; }
  std::string Saved() const {
    std::ifstream in(File(), std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
  }

  FakeSecrets secrets_;
  FakeHttp http_;
  AuthSession auth_{ProductionAuthConfig(), &http_, &secrets_,
                    TokenStorage::kCryptohome,
                    [](size_t n) { return std::string(n, 'x'); }};
  FakeShellHost host_;
  SilentPort port_;
  FakeContentBlockingBackend content_blocking_;
  FakeInstanceHost instances_;
  std::unique_ptr<LinuxShellController> shell_;
  std::unique_ptr<SettingsWindow> settings_;
  ClientDelegate delegate_;
};

TEST_F(ClientDelegateShortcutWriteTest, ARecordedKeyIsSavedAndReserved) {
  Record(kCommandIdNewTab, kVkF9, "c");
  EXPECT_TRUE(JsonEq(kNewTabOnF9, Saved()));
  EXPECT_TRUE(Reserved(host_, kVkF9));
  EXPECT_FALSE(Reserved(host_, kVkT));
  // The page got the new list.
  EXPECT_NE(host_.posts.back().json.find("\"vk\":120"), std::string::npos);
}

// Mac PhiBrowserTests.swift:202-244,281-312. Linux keeps Ctrl+T reserved
// for New Tab in ordinary windows while the Kiosk uses it too.
TEST_F(ClientDelegateShortcutWriteTest, KioskRowsAcceptConflictsClearAndReset) {
  Record(90025, kVkT, "c");
  Clear(90026);
  EXPECT_TRUE(
      JsonEq(R"([{"commandId":90025,"key":{"vk":84,"ctrl":true,"shift":false,)"
             R"("alt":false}},{"commandId":90026,"key":null}])",
             Saved()));
  EXPECT_TRUE(shell_->shortcut_table().KeysOf(90026).empty());
  EXPECT_TRUE(Reserved(host_, kVkT));
  Reset(90025);
  Reset(90026);
  EXPECT_TRUE(JsonEq("[]", Saved()));
  EXPECT_FALSE(shell_->shortcut_table().KeysOf(90026).empty());
}

TEST_F(ClientDelegateShortcutWriteTest, TheDefaultKeyIsNoOverride) {
  Record(kCommandIdNewTab, kVkF9, "c");
  Record(kCommandIdNewTab, kVkT, "c");
  EXPECT_TRUE(JsonEq("[]", Saved()));
  EXPECT_TRUE(Reserved(host_, kVkT));
  EXPECT_FALSE(Reserved(host_, kVkF9));
}

TEST_F(ClientDelegateShortcutWriteTest, ClearingDisablesAndResetRestores) {
  Clear(kCommandIdNewTab);
  EXPECT_TRUE(JsonEq(R"([{"commandId":34014,"key":null}])", Saved()));
  EXPECT_TRUE(shell_->shortcut_table().KeysOf(kCommandIdNewTab).empty());
  Reset(kCommandIdNewTab);
  EXPECT_TRUE(JsonEq("[]", Saved()));
  EXPECT_FALSE(shell_->shortcut_table().KeysOf(kCommandIdNewTab).empty());
}

TEST_F(ClientDelegateShortcutWriteTest, WhatNoRecorderSendsIsRefused) {
  const struct {
    int id;
    int vk;
    const char* modifiers;
  } kRefused[] = {
      {kCommandIdQuit, kVkF9, "c"},            // Fixed.
      {kCommandIdToggleDevTools, kVkF9, "c"},  // Fixed.
      {34018, kVkF9, "c"},                     // Select tab 1: no row.
      {kCommandIdSelectSpace0 + 5, kVkF9, "c"},
      {kCommandIdNewTab, 'A', ""},
      {kCommandIdNewTab, 0x25, ""},  // Left alone.
      {kCommandIdNewTab, 0x84, ""},  // F21 alone.
      {kCommandIdNewTab, 'A', "s"},
      {kCommandIdNewTab, 0x20, "s"},  // Space.
      {kCommandIdNewTab, 0x60, "s"},  // Numpad 0.
      {kCommandIdNewTab, 0xBA, "s"},
      {kCommandIdNewTab, 0xDE, "s"},
      {kCommandIdNewTab, 0xE2, "s"},
      {kCommandIdNewTab, 0x1B, "s"},  // Escape.
      {kCommandIdNewTab, 0x1B, "a"},
      {kCommandIdNewTab, 0, "c"},
      {kCommandIdNewTab, 255, "c"},
      {kCommandIdNewTab, 300, "c"},
      {kCommandIdNewTab, 0x11, "c"},  // Ctrl itself.
      {kCommandIdNewTab, 0x5B, "c"},  // The Windows key.
      {kCommandIdNewTab, 0xA0, "c"},  // Left Shift.
  };
  for (const auto& refused : kRefused) {
    const size_t posts = host_.posts.size();
    testing::internal::CaptureStderr();
    Record(refused.id, refused.vk, refused.modifiers);
    const std::string log = testing::internal::GetCapturedStderr();
    EXPECT_NE(std::string::npos, log.find("[PhiClient]")) << refused.vk;
    EXPECT_EQ(host_.posts.size(), posts) << refused.vk;
    EXPECT_FALSE(fs::exists(File()))
        << refused.id << " " << refused.vk << refused.modifiers;
  }
  testing::internal::CaptureStderr();
  Clear(kCommandIdQuit);
  Reset(kCommandIdQuit);
  testing::internal::GetCapturedStderr();
  EXPECT_FALSE(fs::exists(File()));
}

TEST_F(ClientDelegateShortcutWriteTest, WhatTheRecorderTakesIsSaved) {
  const struct {
    int vk;
    const char* modifiers;
  } kTaken[] = {{0x70, ""},  {0x83, ""},  {0x84, "c"},  {0x74, "s"},
                {0x25, "s"}, {0x1B, "c"}, {0x1B, "cs"}, {'1', "a"},
                {0x08, "c"}, {0x2E, "s"}, {'A', "cs"}};
  for (const auto& taken : kTaken) {
    Reset(kCommandIdNewTab);
    ASSERT_TRUE(JsonEq("[]", Saved()));
    Record(kCommandIdNewTab, taken.vk, taken.modifiers);
    EXPECT_NE(Saved().find("34014"), std::string::npos)
        << taken.vk << taken.modifiers;
  }
}

TEST_F(ClientDelegateShortcutWriteTest, AFailedWriteIsToldAndChangesNothing) {
  // The file's place is taken by a directory: the write fails.
  fs::create_directories(File() / "in-the-way");
  Record(kCommandIdNewTab, kVkF9, "c");
  EXPECT_TRUE(
      JsonEq("true", Member(host_.posts.back().json, "shortcut_save_failed")));
  EXPECT_TRUE(Reserved(host_, kVkT));
  EXPECT_FALSE(Reserved(host_, kVkF9));
}

// A list that names one command twice: the file cannot be read.
constexpr char kTwiceNamed[] =
    R"([{"commandId":34014,"key":null},{"commandId":34014,"key":null}])";

// Reset All to Defaults and Retry, and what the pane shows while the file
// cannot be read.
class ClientDelegateShortcutRecoveryTest
    : public ClientDelegateShortcutWriteTest {
 protected:
  void ResetAll() { Send(R"({"v":1,"type":"set_shortcuts_reset_all"})"); }
  void Retry() { Send(R"({"v":1,"type":"set_shortcuts_retry"})"); }
  void Put(const std::string& text) {
    fs::create_directories(File().parent_path());
    std::ofstream(File(), std::ios::binary | std::ios::trunc) << text;
  }
  std::string LoadFailed() const {
    return Member(host_.posts.back().json, "shortcuts_load_failed");
  }
  std::vector<fs::path> Recoveries() const {
    std::vector<fs::path> found;
    for (const auto& entry : fs::directory_iterator(File().parent_path())) {
      if (entry.path().filename().string().rfind("CustomShortcuts.recovery-",
                                                 0) == 0) {
        found.push_back(entry.path());
      }
    }
    return found;
  }
  static std::string Read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
  }
};

TEST_F(ClientDelegateShortcutRecoveryTest,
       ResetAllOnAGoodFileWritesAnEmptyList) {
  Record(kCommandIdNewTab, kVkF9, "c");
  ASSERT_TRUE(Reserved(host_, kVkF9));
  const size_t posts = host_.posts.size();
  ResetAll();
  EXPECT_TRUE(JsonEq("[]", Saved()));
  EXPECT_TRUE(Recoveries().empty());
  EXPECT_TRUE(Reserved(host_, kVkT));
  EXPECT_FALSE(Reserved(host_, kVkF9));
  EXPECT_EQ(host_.posts.size(), posts + 1);
  EXPECT_EQ(LoadFailed(), "(absent)");
}

TEST_F(ClientDelegateShortcutRecoveryTest,
       ARetryOfAStillBrokenFileKeepsTheLine) {
  Put(kTwiceNamed);
  testing::internal::CaptureStderr();
  const size_t posts = host_.posts.size();
  Retry();
  const std::string log = testing::internal::GetCapturedStderr();
  EXPECT_NE(std::string::npos, log.find("[PhiClient] custom shortcuts")) << log;
  EXPECT_EQ(std::string::npos, log.find("34014")) << "no file contents";
  EXPECT_EQ(host_.posts.size(), posts + 1);
  EXPECT_EQ(LoadFailed(), "true");
  EXPECT_TRUE(Reserved(host_, kVkT));
  testing::internal::CaptureStderr();
  Retry();
  testing::internal::GetCapturedStderr();
  EXPECT_EQ(host_.posts.size(), posts + 2);
  EXPECT_EQ(LoadFailed(), "true");
  EXPECT_EQ(Saved(), kTwiceNamed);
}

TEST_F(ClientDelegateShortcutRecoveryTest, ARetryOfAFixedFileTakesItsKeys) {
  Put(kTwiceNamed);
  testing::internal::CaptureStderr();
  Retry();
  testing::internal::GetCapturedStderr();
  ASSERT_EQ(LoadFailed(), "true");
  Put(kNewTabOnF9);
  Retry();
  EXPECT_EQ(LoadFailed(), "(absent)");
  EXPECT_TRUE(Reserved(host_, kVkF9));
  EXPECT_FALSE(Reserved(host_, kVkT));
}

TEST_F(ClientDelegateShortcutRecoveryTest,
       ResetAllKeepsACopyOfAFileThatFailed) {
  Put(kTwiceNamed);
  testing::internal::CaptureStderr();
  Retry();
  testing::internal::GetCapturedStderr();
  ASSERT_EQ(LoadFailed(), "true");
  ResetAll();
  EXPECT_TRUE(JsonEq("[]", Saved()));
  const std::vector<fs::path> copies = Recoveries();
  ASSERT_EQ(copies.size(), 1u);
  EXPECT_EQ(Read(copies[0]), kTwiceNamed);
  EXPECT_EQ(LoadFailed(), "(absent)");
  EXPECT_EQ(Member(host_.posts.back().json, "shortcut_save_failed"),
            "(absent)");
  EXPECT_TRUE(Reserved(host_, kVkT));
}

TEST_F(ClientDelegateShortcutRecoveryTest, WithoutTheCopyNothingIsWritten) {
  Put(kTwiceNamed);
  testing::internal::CaptureStderr();
  Retry();
  testing::internal::GetCapturedStderr();
  // No new file can be made beside it.
  fs::permissions(File().parent_path(),
                  fs::perms::owner_read | fs::perms::owner_exec);
  ResetAll();
  fs::permissions(File().parent_path(), fs::perms::owner_all);
  EXPECT_EQ(Saved(), kTwiceNamed);
  EXPECT_TRUE(Recoveries().empty());
  EXPECT_EQ(LoadFailed(), "true");
  EXPECT_EQ(Member(host_.posts.back().json, "shortcut_save_failed"),
            "(absent)");
}

TEST_F(ClientDelegateShortcutRecoveryTest,
       AFailedResetOfAGoodFileIsToldAndKeepsTheKeys) {
  Record(kCommandIdNewTab, kVkF9, "c");
  fs::remove(File());
  fs::create_directories(File() / "in-the-way");
  ResetAll();
  EXPECT_TRUE(
      JsonEq("true", Member(host_.posts.back().json, "shortcut_save_failed")));
  EXPECT_EQ(LoadFailed(), "(absent)");
  EXPECT_TRUE(Reserved(host_, kVkF9));
  EXPECT_FALSE(Reserved(host_, kVkT));
}

// A single Reset while the file cannot be read shows the load line, not the
// save line (the write is refused for the file's sake).
TEST_F(ClientDelegateShortcutRecoveryTest,
       ARefusedWriteOfAnUnreadableFileIsNoSaveFailure) {
  Put(kTwiceNamed);
  testing::internal::CaptureStderr();
  Retry();
  testing::internal::GetCapturedStderr();
  Reset(kCommandIdNewTab);
  EXPECT_EQ(Member(host_.posts.back().json, "shortcut_save_failed"),
            "(absent)");
  EXPECT_EQ(LoadFailed(), "true");
  EXPECT_EQ(Saved(), kTwiceNamed);
}

// Needs sign-in, which a build without it (PHI_OSS_BUILD) does not have.
#if !defined(PHI_OSS_BUILD)
// The account's key and record: only these tests use them, and a build
// without them would stop on an unused constant.
constexpr int32_t kVkF10 = 0x79;
constexpr char kNewTabOnF10[] =
    R"([{"commandId":34014,"key":{"vk":121,"ctrl":true,"shift":false,)"
    R"("alt":false}}])";

// Each account has its own file: signing in brings the account's keys and
// signing out the guest's again.
TEST_F(ClientDelegateShortcutsTest, AccountsHaveTheirOwnFiles) {
  WriteFile("Phi/CustomShortcuts.json", kNewTabOnF9);
  WriteFile("Phi/users/auth0_abc/CustomShortcuts.json", kNewTabOnF10);
  FakeSecrets secrets;
  StoredSession session;
  session.refresh_token = "RT";
  session.user.sub = "auth0|abc";
  secrets.values["PhiAuth"] = EncodeStoredSession(session);
  OpenGlobalPreferences(root_.string())
      ->SetLoginPhase("auth0|abc", kLoginPhaseDone);
  FakeHttp http;
  AuthSession auth(ProductionAuthConfig(), &http, &secrets,
                   TokenStorage::kCryptohome,
                   [](size_t n) { return std::string(n, 'x'); });
  http.Answer(FakeHttp::Ok(R"({"access_token":"AT"})"));

  FakeShellHost host;
  LinuxShellController shell(&host, &NoResource, 10, 1);
  ClientDelegate delegate;
  SilentPort port;
  delegate.SetFrameworkPortForTest(&port);
  delegate.SetSpaceSourceOpenerForTest(&NewSource);
  FakeInstanceHost instances;
  delegate.SetInstanceHostForTest(&instances);
  delegate.EnableSpaces();
  delegate.SetShell(&shell);
  delegate.SetAuthSession(&auth);
  delegate.EnableAccess({"chrome"});
  delegate.OnFrameworkReady(FakeFramework(), root_.c_str());
  delegate.OnProfileLoaded("Default");
  ASSERT_EQ(Access::kSignedIn, delegate.access()->access());
  EXPECT_TRUE(Reserved(host, kVkF10));
  EXPECT_FALSE(Reserved(host, kVkF9));
  delegate.access()->SignOut();
  EXPECT_TRUE(Reserved(host, kVkF9));
  EXPECT_FALSE(Reserved(host, kVkF10));
  delegate.SetShell(nullptr);
  host.RunTasks();
}
// Reset All and Retry act on the open account's file, not the guest's.
TEST_F(ClientDelegateShortcutsTest, ResetAllAndRetryActOnTheOpenAccountsFile) {
  WriteFile("Phi/CustomShortcuts.json", kNewTabOnF9);
  WriteFile("Phi/users/auth0_abc/CustomShortcuts.json", kTwiceNamed);
  FakeSecrets secrets;
  StoredSession session;
  session.refresh_token = "RT";
  session.user.sub = "auth0|abc";
  secrets.values["PhiAuth"] = EncodeStoredSession(session);
  OpenGlobalPreferences(root_.string())
      ->SetLoginPhase("auth0|abc", kLoginPhaseDone);
  FakeHttp http;
  AuthSession auth(ProductionAuthConfig(), &http, &secrets,
                   TokenStorage::kCryptohome,
                   [](size_t n) { return std::string(n, 'x'); });
  http.Answer(FakeHttp::Ok(R"({"access_token":"AT"})"));
  FakeShellHost host;
  LinuxShellController shell(&host, &NoResource, 10, 1);
  SettingsWindow settings(&host);
  ClientDelegate delegate;
  SilentPort port;
  FakeContentBlockingBackend content_blocking;
  delegate.SetContentBlockingBackendForTest(&content_blocking);
  delegate.SetFrameworkPortForTest(&port);
  delegate.SetSpaceSourceOpenerForTest(&NewSource);
  FakeInstanceHost instances;
  delegate.SetInstanceHostForTest(&instances);
  delegate.EnableSpaces();
  delegate.SetShell(&shell);
  shell.SetSettings(&settings);
  delegate.SetSettingsWindow(&settings);
  delegate.SetAuthSession(&auth);
  delegate.EnableAccess({"chrome"});
  delegate.OnFrameworkReady(FakeFramework(), root_.c_str());
  delegate.OnProfileLoaded("Default");
  ASSERT_EQ(Access::kSignedIn, delegate.access()->access());
  settings.Open();
  settings.OnPageReady(settings.shell());
  const auto send = [&](const char* message) {
    settings.OnPageMessage(settings.shell(), message);
    host.RunTasks();
  };
  // The account's file cannot be read; the guest's is good.
  EXPECT_TRUE(
      JsonEq("true", Member(host.posts.back().json, "shortcuts_load_failed")));
  send(R"({"v":1,"type":"set_shortcuts_reset_all"})");
  EXPECT_EQ(Member(host.posts.back().json, "shortcuts_load_failed"),
            "(absent)");
  const auto read = [&](const std::string& relative) {
    std::ifstream in(root_ / relative, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
  };
  EXPECT_TRUE(JsonEq("[]", read("Phi/users/auth0_abc/CustomShortcuts.json")));
  EXPECT_EQ(read("Phi/CustomShortcuts.json"), kNewTabOnF9);
  // Retry reads the account's file again, not the guest's.
  WriteFile("Phi/users/auth0_abc/CustomShortcuts.json", kNewTabOnF10);
  send(R"({"v":1,"type":"set_shortcuts_retry"})");
  EXPECT_TRUE(Reserved(host, kVkF10));
  EXPECT_FALSE(Reserved(host, kVkF9));
  delegate.SetShell(nullptr);
  host.RunTasks();
}
// A bad file of the account that signs in gives the default keys, not the
// guest's.
TEST_F(ClientDelegateShortcutsTest, ABadAccountFileGivesTheDefaults) {
  WriteFile("Phi/CustomShortcuts.json", kNewTabOnF9);
  WriteFile("Phi/users/auth0_abc/CustomShortcuts.json", "broken");
  FakeSecrets secrets;
  StoredSession session;
  session.refresh_token = "RT";
  session.user.sub = "auth0|abc";
  secrets.values["PhiAuth"] = EncodeStoredSession(session);
  OpenGlobalPreferences(root_.string())
      ->SetLoginPhase("auth0|abc", kLoginPhaseDone);
  FakeHttp http;
  AuthSession auth(ProductionAuthConfig(), &http, &secrets,
                   TokenStorage::kCryptohome,
                   [](size_t n) { return std::string(n, 'x'); });
  http.Answer(FakeHttp::Ok(R"({"access_token":"AT"})"));
  FakeShellHost host;
  LinuxShellController shell(&host, &NoResource, 10, 1);
  ClientDelegate delegate;
  SilentPort port;
  delegate.SetFrameworkPortForTest(&port);
  delegate.SetSpaceSourceOpenerForTest(&NewSource);
  FakeInstanceHost instances;
  delegate.SetInstanceHostForTest(&instances);
  delegate.EnableSpaces();
  delegate.SetShell(&shell);
  delegate.SetAuthSession(&auth);
  delegate.EnableAccess({"chrome"});
  delegate.OnFrameworkReady(FakeFramework(), root_.c_str());
  delegate.OnProfileLoaded("Default");
  ASSERT_EQ(Access::kSignedIn, delegate.access()->access());
  EXPECT_TRUE(Reserved(host, kVkT));
  EXPECT_FALSE(Reserved(host, kVkF9));
  delegate.SetShell(nullptr);
  host.RunTasks();
}

#endif  // !defined(PHI_OSS_BUILD)

}  // namespace
}  // namespace phi_client
