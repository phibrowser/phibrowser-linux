// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// The About window: a shell
// of kind about, one for the application, raised when opened again; what it
// shows of the client and the links its page may ask for.

#include "client/about_window.h"

#include <unistd.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "chrome/browser/phinomenon/phi_framework/phi_linux_shell_api.h"
#include "client/phi_version.h"
#include "client/test/fake_shell_host.h"
#include "client/test/json_equal.h"
#include "client/test/json_member.h"
#include "gtest/gtest.h"

namespace phi_client {
namespace {

using phi_framework::ShellId;

class FakeAboutActions final : public AboutActions {
 public:
  void OpenLink(const std::string& url) override { calls.push_back(url); }
  std::vector<std::string> calls;
};

class AboutWindowTest : public testing::Test {
 protected:
  AboutWindowTest() : window_(&host_) { window_.SetActions(&actions_); }

  ShellId Up() {
    window_.Open();
    window_.OnPageReady(window_.shell());
    return window_.shell();
  }
  std::string LastPost() const {
    return host_.posts.empty() ? "" : host_.posts.back().json;
  }

  FakeShellHost host_;
  FakeAboutActions actions_;
  AboutWindow window_;
};

TEST_F(AboutWindowTest, OpenMakesAnAboutShellOfMacsContentSize) {
  window_.Open();
  const ShellId shell = window_.shell();
  ASSERT_NE(shell, 0);
  EXPECT_EQ(host_.kinds[shell], phi_framework::kShellKindAbout);
  // Mac AboutView.swift:11.
  EXPECT_EQ(host_.last_width, 290);
  EXPECT_EQ(host_.last_height, 392);
  EXPECT_EQ(host_.shows, std::vector<ShellId>{shell});
  EXPECT_TRUE(host_.last_activate);
}

TEST_F(AboutWindowTest, OpeningAgainRaisesTheOneWindow) {
  window_.Open();
  const ShellId shell = window_.shell();
  window_.Open();
  EXPECT_EQ(host_.create_calls, 1);
  EXPECT_EQ(window_.shell(), shell);
  EXPECT_EQ(host_.shows, (std::vector<ShellId>{shell, shell}));
}

TEST_F(AboutWindowTest, ThePageGetsTheKeyboardWhenReadyAndWhenRaised) {
  auto focuses = [this] {
    return std::count(host_.focus_log.begin(), host_.focus_log.end(),
                      std::string("shell-page"));
  };
  window_.Open();
  EXPECT_EQ(focuses(), 0);
  window_.OnPageReady(window_.shell());
  EXPECT_EQ(focuses(), 1);
  window_.Open();
  EXPECT_EQ(focuses(), 2);
}

TEST_F(AboutWindowTest, TheReadyPageGetsTheNameAndTheVersionFromTheHeader) {
  Up();
  const std::string post = LastPost();
  EXPECT_TRUE(JsonEq(R"("about_state")", Member(post, "type")));
  EXPECT_TRUE(JsonEq(R"("Phi")", Member(post, "name")));
  EXPECT_TRUE(
      JsonEq(std::string("\"") + kPhiVersion + "\"", Member(post, "version")));
  EXPECT_TRUE(
      JsonEq(std::string("\"") + kPhiBuild + "\"", Member(post, "build")));
  // 0.1.6 build 0.
  EXPECT_STREQ(kPhiVersion, "0.1.6");
  EXPECT_STREQ(kPhiBuild, "0");
}

TEST_F(AboutWindowTest, NothingIsPostedBeforeThePageIsReady) {
  window_.Open();
  EXPECT_TRUE(host_.posts.empty());
}

TEST_F(AboutWindowTest, EachOfTheThreeLinksOpensItsAddress) {
  window_.SetCreditsPathForTesting("");
  const ShellId shell = Up();
  for (const char* link : {"chromium", "source", "credits"}) {
    window_.OnPageMessage(
        shell,
        (std::string(R"({"v":1,"type":"about_open","text":")") + link + "\"}")
            .c_str());
  }
  host_.RunTasks();
  // Mac AboutView.swift:20-35 (the credits page falls back to the web one
  // when the package's file is missing).
  EXPECT_EQ(actions_.calls,
            (std::vector<std::string>{
                "https://www.chromium.org/Home/", "chrome://credits",
                "https://www.chromium.org/developers/credits/"}));
  EXPECT_NE(window_.shell(), 0) << "the About window stays";
}

// A directory of its own, removed with the test; |name| is the one level
// under the temporary directory (so a blank or a non-ASCII character can be
// in the path).
class CreditsDirectory {
 public:
  explicit CreditsDirectory(const std::string& name) {
    root_ = std::filesystem::path(testing::TempDir()) / "about_credits";
    root_ += "." + std::to_string(getpid()) + "." + name;
    dir_ = root_.string();
    std::filesystem::create_directories(root_);
  }
  ~CreditsDirectory() { std::filesystem::remove_all(root_); }
  std::string Write(const std::string& file) {
    const std::string path = dir_ + "/" + file;
    FILE* f = fopen(path.c_str(), "w");
    EXPECT_NE(f, nullptr);
    if (f) {
      fputs("<html></html>", f);
      fclose(f);
    }
    return path;
  }
  const std::string& dir() const { return dir_; }

 private:
  std::filesystem::path root_;
  std::string dir_;
};

TEST(AboutLinkUrlTest, TheCreditsLinkIsTheFileAddressWhenTheFileExists) {
  CreditsDirectory dir("package");
  const std::string path = dir.Write("credits.html");
  EXPECT_EQ(AboutLinkUrl("credits", path), "file://" + path);
}

TEST(AboutLinkUrlTest, ABlankAndANonAsciiCharacterAreEscapedInTheAddress) {
  CreditsDirectory dir("Phi Br\xc3\xb6wser 100%");
  const std::string path = dir.Write("credits.html");
  const std::string url = AboutLinkUrl("credits", path);
  const std::string tail = "Phi%20Br%C3%B6wser%20100%25/credits.html";
  ASSERT_GT(url.size(), tail.size());
  EXPECT_EQ(url.compare(0, 7, "file://"), 0);
  EXPECT_EQ(url.compare(url.size() - tail.size(), tail.size(), tail), 0);
  EXPECT_EQ(url.find(' '), std::string::npos);
}

TEST(AboutLinkUrlTest, WithoutTheFileTheCreditsLinkIsTheWebPage) {
  CreditsDirectory dir("package");
  EXPECT_EQ(AboutLinkUrl("credits", dir.dir() + "/credits.html"),
            "https://www.chromium.org/developers/credits/");
  EXPECT_EQ(AboutLinkUrl("credits", ""),
            "https://www.chromium.org/developers/credits/");
}

TEST(AboutLinkUrlTest, TheOtherLinksDoNotLookAtTheFile) {
  CreditsDirectory dir("package");
  const std::string path = dir.Write("credits.html");
  EXPECT_EQ(AboutLinkUrl("chromium", path), "https://www.chromium.org/Home/");
  EXPECT_EQ(AboutLinkUrl("source", path), "chrome://credits");
  EXPECT_EQ(AboutLinkUrl("settings", path), "");
  EXPECT_EQ(AboutLinkUrl("", path), "");
}

TEST_F(AboutWindowTest, TheCreditsLinkOpensThePackagesNoticeWhenItIsThere) {
  CreditsDirectory dir("package");
  window_.SetCreditsPathForTesting(dir.Write("credits.html"));
  const ShellId shell = Up();
  window_.OnPageMessage(shell,
                        R"({"v":1,"type":"about_open","text":"credits"})");
  host_.RunTasks();
  EXPECT_EQ(actions_.calls,
            std::vector<std::string>{"file://" + dir.dir() + "/credits.html"});
}

TEST_F(AboutWindowTest, AnyOtherLinkIsDropped) {
  const ShellId shell = Up();
  for (const char* link : {"", "https://evil.example/", "settings"}) {
    window_.OnPageMessage(
        shell,
        (std::string(R"({"v":1,"type":"about_open","text":")") + link + "\"}")
            .c_str());
  }
  host_.RunTasks();
  EXPECT_TRUE(actions_.calls.empty());
}

TEST_F(AboutWindowTest, ThePagesCloseClosesTheWindowFromALaterTask) {
  const ShellId shell = Up();
  window_.OnPageMessage(shell, R"({"v":1,"type":"about_close"})");
  EXPECT_EQ(window_.shell(), shell);
  host_.RunTasks();
  EXPECT_EQ(host_.closes, std::vector<ShellId>{shell});
  EXPECT_EQ(window_.shell(), 0);
}

TEST_F(AboutWindowTest, TheTitleBarsCloseClosesTheWindow) {
  const ShellId shell = Up();
  window_.OnCloseRequested(shell);
  EXPECT_EQ(host_.closes, std::vector<ShellId>{shell});
  EXPECT_EQ(window_.shell(), 0);
}

TEST_F(AboutWindowTest, NothingOpensWhenTheHostCannotMakeAShell) {
  host_.create_succeeds = false;
  testing::internal::CaptureStderr();
  window_.Open();
  const std::string log = testing::internal::GetCapturedStderr();
  EXPECT_EQ(window_.shell(), 0);
  EXPECT_TRUE(host_.shows.empty());
  EXPECT_NE(log.find("[PhiClient]"), std::string::npos) << log;
}

TEST_F(AboutWindowTest, AfterAClosedWindowOpenMakesANewOne) {
  const ShellId first = Up();
  window_.Close();
  window_.Open();
  EXPECT_NE(window_.shell(), 0);
  EXPECT_NE(window_.shell(), first);
}

TEST_F(AboutWindowTest, AnotherShellsEventsAreNotItsOwn) {
  const ShellId shell = Up();
  const size_t posts = host_.posts.size();
  window_.OnPageMessage(shell + 100, R"({"v":1,"type":"about_close"})");
  window_.OnPageReady(shell + 100);
  window_.OnCloseRequested(shell + 100);
  host_.RunTasks();
  EXPECT_EQ(host_.posts.size(), posts);
  EXPECT_TRUE(host_.closes.empty());
  EXPECT_EQ(window_.shell(), shell);
}

TEST_F(AboutWindowTest, AMessageOfTheSettingsPageIsDropped) {
  const ShellId shell = Up();
  window_.OnPageMessage(shell, R"({"v":1,"type":"set_sign_out"})");
  window_.OnPageMessage(shell, nullptr);
  window_.OnPageMessage(shell, "{");
  host_.RunTasks();
  EXPECT_TRUE(host_.closes.empty());
  EXPECT_TRUE(actions_.calls.empty());
}

TEST_F(AboutWindowTest, ALinkOfAWindowClosedBeforeTheTaskRanIsDropped) {
  const ShellId shell = Up();
  window_.OnPageMessage(shell,
                        R"({"v":1,"type":"about_open","text":"chromium"})");
  window_.Close();
  host_.RunTasks();
  EXPECT_TRUE(actions_.calls.empty());
}

}  // namespace
}  // namespace phi_client
