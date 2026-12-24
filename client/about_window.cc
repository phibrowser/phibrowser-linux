// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#include "client/about_window.h"

#include <unistd.h>

#include <memory>
#include <string>

#include "chrome/browser/phinomenon/phi_framework/phi_linux_shell_api.h"
#include "client/phi_version.h"
#include "client/shell_json.h"
#include "client/skill_installer.h"

namespace phi_client {

// An intent of the page, run from a later task (shell interface rule 7:
// a callback may not close windows or open tabs). It belongs to the window
// it came from and is dropped once that window is gone.
struct AboutWindow::Posted {
  AboutWindow* window;
  phi_framework::ShellId shell;
  AboutMessage::Type type;
  std::string url;
};

namespace {

// The address of the notice's file for a link: every byte outside RFC 3986's
// unreserved set and "/" is percent-encoded (a blank, "%", a byte of a
// non-ASCII character).
std::string FileUrl(const std::string& path) {
  static const char kHex[] = "0123456789ABCDEF";
  std::string url = "file://";
  for (const char c : path) {
    const unsigned char byte = static_cast<unsigned char>(c);
    if ((byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
        (byte >= '0' && byte <= '9') || byte == '-' || byte == '.' ||
        byte == '_' || byte == '~' || byte == '/') {
      url.push_back(c);
    } else {
      url.push_back('%');
      url.push_back(kHex[byte >> 4]);
      url.push_back(kHex[byte & 15]);
    }
  }
  return url;
}

}  // namespace

// The three links of the acknowledgement sentence by the page's name for
// them, with Mac's addresses (AboutView.swift:20-35). Mac's third is
// credits.html inside the app bundle and falls back to the web page when it
// is missing; here it is the notice the package carries beside the
// executable. "" for any other name: no other may be asked for.
std::string AboutLinkUrl(const std::string& link,
                         const std::string& credits_path) {
  if (link == "chromium") {
    return "https://www.chromium.org/Home/";
  }
  if (link == "source") {
    return "chrome://credits";
  }
  if (link == "credits") {
    if (!credits_path.empty() && access(credits_path.c_str(), R_OK) == 0) {
      return FileUrl(credits_path);
    }
    return "https://www.chromium.org/developers/credits/";
  }
  return std::string();
}

AboutWindow::AboutWindow(phi_framework::PhiLinuxShellHost* host)
    : host_(host),
      credits_path_(BesideExecutable("credits.html")),
      one_(host, phi_framework::kShellKindAbout, kWidth, kHeight) {}

void AboutWindow::OnPageReady(phi_framework::ShellId shell) {
  if (!one_.PageReady(shell)) {
    return;
  }
  AboutView view;
  view.name = kPhiAppName;
  view.version = kPhiVersion;
  view.build = kPhiBuild;
  const std::string json = MakeAboutState(view);
  host_->PostToShellPage(one_.shell(), json.c_str());
}

void AboutWindow::OnPageMessage(phi_framework::ShellId shell,
                                const char* json) {
  AboutMessage message;
  if (!one_.Owns(shell) || !json || !ParseAboutMessage(json, &message)) {
    return;
  }
  std::string url;
  if (message.type == AboutMessage::Type::kOpenLink) {
    url = AboutLinkUrl(message.text, credits_path_);
    if (url.empty()) {
      return;
    }
  }
  host_->PostTask(&AboutWindow::RunPosted,
                  new Posted{this, shell, message.type, url}, 0);
}

void AboutWindow::RunPosted(void* context) {
  std::unique_ptr<Posted> posted(static_cast<Posted*>(context));
  AboutWindow* window = posted->window;
  if (!window->one_.Owns(posted->shell)) {
    return;
  }
  switch (posted->type) {
    case AboutMessage::Type::kClose:
      window->Close();
      break;
    case AboutMessage::Type::kOpenLink:
      if (window->actions_) {
        window->actions_->OpenLink(posted->url);
      }
      break;
  }
}

void AboutWindow::OnCloseRequested(phi_framework::ShellId shell) {
  if (one_.Owns(shell)) {
    Close();
  }
}

}  // namespace phi_client
