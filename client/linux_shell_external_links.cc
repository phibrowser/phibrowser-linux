// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// Links other programs hand to the running Phi while "Open external links in
// Kiosk" is on (Mac AppController.swift:1383-1500 dispatches them,
// KioskBrowserState.swift:15-55 decides), and the Kiosks that open without a
// source Browser: one of a profile that has a Browser comes at once, one of a
// profile that has none is asked for (shell rule 71), one request at a time
// for each profile, the next when the last one has finished.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/json/json_reader.h"
#include "base/values.h"
#include "chrome/browser/phinomenon/phi_framework/phi_linux_shell_api.h"
#include "client/linux_shell_controller.h"
#include "client/space_host.h"
#include "client/space_model.h"
#include "client/url_routing_table.h"
#include "client/url_rule_editing.h"

namespace phi_client {

namespace {

// What the URL rules say of one link.
struct LinkRoute {
  enum class Kind { kNone, kAsk, kKiosk, kIncognito, kSpace };
  Kind kind = Kind::kNone;
  // The rule's target for kAsk and kSpace.
  std::string target;
};

// `json` is InstanceHost::ResolveSpaceRouteJson's. A file and every other
// scheme but http and https match no rule, as on Mac (URLRouter.matchingRule).
LinkRoute RouteOf(const std::string& json) {
  const std::optional<base::DictValue> answer =
      base::JSONReader::ReadDict(json, base::JSON_PARSE_RFC);
  if (!answer) {
    return {};
  }
  const std::string* kind = answer->FindString("kind");
  if (!kind) {
    return {};
  }
  if (*kind == "kiosk") {
    return {LinkRoute::Kind::kKiosk, {}};
  }
  // The client's table lists a window for the generic Incognito target only.
  if (*kind == "window") {
    return {LinkRoute::Kind::kIncognito, {}};
  }
  const std::string* target = answer->FindString("spaceId");
  if (!target) {
    return {};
  }
  if (*kind == "ask") {
    return {LinkRoute::Kind::kAsk, *target};
  }
  if (*kind == "space") {
    return IsIncognitoSpaceId(*target)
               ? LinkRoute{LinkRoute::Kind::kIncognito, {}}
               : LinkRoute{LinkRoute::Kind::kSpace, *target};
  }
  return {};
}

}  // namespace

bool LinuxShellController::TakeExternalLinks(std::vector<std::string> urls,
                                             bool cold_start) {
  if (urls.empty() || !external_links_in_kiosk_ || cold_start ||
      !SpacesEnabled() || DefaultSpaceId().empty() || !CanOpenKiosk()) {
    return false;
  }
  PostClosure(0, [this, urls = std::move(urls)] { OpenExternalLinks(urls); });
  return true;
}

void LinuxShellController::OpenExternalLinks(
    const std::vector<std::string>& urls) {
  // Everything is looked up now: the setting, the gate, the account, its rules
  // and its windows may be others than when the links were taken.
  if (!SpacesEnabled() || !MayOpenPages()) {
    std::fprintf(stderr,
                 "[PhiClient] external links: %zu links are dropped: Phi is "
                 "closing or nobody is signed in\n",
                 urls.size());
    return;
  }
  const std::string shown = SpaceForNewKiosk();
  std::vector<std::string> incognito;
  std::vector<KioskPage> pages;
  for (const std::string& url : urls) {
    LinkRoute route = RouteOf(instances_host_->ResolveSpaceRouteJson(url));
    KioskPage page{url, shown, shown, /*prefers_space=*/false};
    if (route.kind == LinkRoute::Kind::kAsk) {
      if (ShowChooserFor(url, route.target)) {
        continue;
      }
      // No window can show the chooser: the rule's target takes it, a Space
      // with a tab (Mac AppController.swift:1753-1785).
      if (route.target != kKioskRuleTarget &&
          !IsIncognitoSpaceId(route.target)) {
        OpenPageAsTab({url, route.target, route.target, false});
        continue;
      }
      route.kind = IsIncognitoSpaceId(route.target)
                       ? LinkRoute::Kind::kIncognito
                       : LinkRoute::Kind::kKiosk;
    }
    if (route.kind == LinkRoute::Kind::kIncognito) {
      incognito.push_back(url);
      continue;
    }
    if (route.kind == LinkRoute::Kind::kSpace) {
      page = {url, route.target, route.target, /*prefers_space=*/true};
    }
    if (external_links_in_kiosk_ || route.kind == LinkRoute::Kind::kKiosk) {
      pages.push_back(std::move(page));
    } else {
      OpenPageAsTab(page);
    }
  }
  // Mac's order (:1429-1500): the choosers while the window still shows its
  // Space, then the Incognito Space, which may switch it. The Kiosks come
  // last, so that the last one ends up in front with the keyboard.
  for (const std::string& url : incognito) {
    OpenInIncognitoSpace(url);
  }
  for (KioskPage& page : pages) {
    OpenKioskPage(std::move(page));
  }
}

bool LinuxShellController::ShowChooserFor(const std::string& url,
                                          const std::string& target) {
  // The normal window used last that shows a Browser: an incognito one has no
  // Spaces to choose from, and one that waits for its Browser cannot ask.
  const auto shell =
      std::ranges::find_if(focus_order_, [this](phi_framework::ShellId id) {
        const Window* window = FindWindow(id);
        return window && !IsIncognito(*window) && window->presented != 0;
      });
  if (shell == focus_order_.end()) {
    return false;
  }
  // A copy: showing the window moves it in the order.
  const phi_framework::ShellId chosen = *shell;
  AskNow({url, target, FindWindow(chosen)->presented, /*new_tab=*/false});
  host_->ShowShell(chosen, /*activate=*/true);
  return true;
}

void LinuxShellController::OpenInIncognitoSpace(const std::string& url) {
  // A window that shows one already, as Mac's openExternalURLs prefers it;
  // else the normal window used last goes to one; with only incognito Phi
  // windows open, the one used last takes the page.
  phi_framework::ShellId shell = 0;
  for (const phi_framework::ShellId id : focus_order_) {
    const Window* window = FindWindow(id);
    if (window && window->presented != 0 &&
        IsIncognitoSpaceId(window->current_space)) {
      shell = id;
      break;
    }
  }
  if (shell == 0 && FocusedNormalShell() != 0) {
    RouteUrlNow(kIncognitoRuleTarget, url, /*source_window=*/0);
    host_->ShowShell(FocusedNormalShell(), /*activate=*/true);
    return;
  }
  if (shell == 0 && !focus_order_.empty()) {
    shell = focus_order_.front();
  }
  const Window* window = FindWindow(shell);
  if (!window || window->presented == 0) {
    std::fprintf(stderr,
                 "[PhiClient] external links: a page for Incognito is dropped: "
                 "no Phi window can take it\n");
    return;
  }
  OpenPage(window->presented, {url, /*bypass_routing=*/true});
  host_->ShowShell(shell, /*activate=*/true);
}

bool LinuxShellController::MayOpenPages() const {
  return AnotherWindowStays(0) && !host_->IsQuitInProgress() &&
         (!gate_ || gate_->CanOpenPhiWindow());
}

std::string LinuxShellController::SpaceForNewKiosk() const {
  const auto used = windows_.find(FocusedNormalShell());
  if (used != windows_.end()) {
    // Stored Spaces only: never an Incognito Space's or an agent's.
    if (space_model_.FindStored(used->second->current_space)) {
      return used->second->current_space;
    }
    for (const std::string& left : used->second->left_spaces) {
      if (space_model_.FindStored(left)) {
        return left;
      }
    }
  }
  return DefaultSpaceId();
}

int64_t LinuxShellController::BrowserOfProfile(
    const std::string& profile) const {
  const auto usable = [&](int64_t browser) {
    const auto found = browser_profiles_.find(browser);
    return found != browser_profiles_.end() && found->second.id == profile &&
           !found->second.off_the_record && instance_shell_.contains(browser) &&
           !agent_instances_.contains(browser);
  };
  for (const phi_framework::ShellId shell : focus_order_) {
    const auto window = windows_.find(shell);
    if (window != windows_.end() && usable(window->second->presented)) {
      return window->second->presented;
    }
  }
  for (const auto& [browser, shell] : instance_shell_) {
    if (usable(browser)) {
      return browser;
    }
  }
  return 0;
}

void LinuxShellController::OpenKioskPage(KioskPage page) {
  // A stored Space only: the framework cannot tell an agent's profile.
  const SpaceInfo* space = space_model_.FindStored(page.space);
  if (!space || !ListsProfile(space->profile_id)) {
    OpenPageAsTab(page);
    return;
  }
  const std::string profile = space->profile_id;
  const auto [queue, idle] = kiosk_queues_.try_emplace(profile);
  queue->second.waiting.push_back(std::move(page));
  if (idle) {
    RunKioskQueue(profile);
  }
}

void LinuxShellController::RunKioskQueue(const std::string& profile) {
  for (;;) {
    // Looked up each time: every call below may re-enter.
    auto queue = kiosk_queues_.find(profile);
    if (queue == kiosk_queues_.end() || queue->second.request != 0) {
      return;
    }
    if (queue->second.waiting.empty()) {
      kiosk_queues_.erase(queue);
      return;
    }
    KioskPage page = std::move(queue->second.waiting.front());
    queue->second.waiting.pop_front();
    if (ProfileOfSpace(page.space) != profile) {
      // The Space went, or has another profile now.
      OpenKioskPage(std::move(page));
      continue;
    }
    if (!CanOpenKiosk()) {
      OpenPageAsTab(page);
      continue;
    }
    const uint64_t last_birth = last_kiosk_birth_;
    const uint64_t store = store_generation_;
    if (const int64_t source = BrowserOfProfile(profile)) {
      if (!OpenKioskFrom(source, page.url)) {
        OpenPageAsTab(page);
        continue;
      }
      // Made inside the call.
      for (const auto& [browser, kiosk] : kiosks_) {
        if (Kiosk* made = ClaimKiosk(browser, last_birth, profile)) {
          PreferSpaceOf(*made, page);
          break;
        }
      }
      continue;
    }
    const int64_t request = host_->RequestKioskForProfile(
        /*source=*/0, profile.c_str(), page.url.c_str());
    if (request <= 0) {
      OpenPageAsTab(page);
      continue;
    }
    queue = kiosk_queues_.find(profile);
    queue->second.request = request;
    queue->second.store = store;
    queue->second.last_birth = last_birth;
    queue->second.opening = std::move(page);
  }
}

LinuxShellController::Kiosk* LinuxShellController::ClaimKiosk(
    int64_t browser,
    uint64_t last_birth,
    std::string_view profile) {
  const auto found = kiosks_.find(browser);
  if (found == kiosks_.end()) {
    return nullptr;
  }
  Kiosk& kiosk = found->second;
  if (kiosk.birth <= last_birth || kiosk.claimed || kiosk.off_the_record ||
      kiosk.closing || kiosk.profile != profile ||
      (kiosk.phase != Kiosk::Phase::kPresented &&
       kiosk.phase != Kiosk::Phase::kShown)) {
    return nullptr;
  }
  kiosk.claimed = true;
  return &kiosk;
}

void LinuxShellController::PreferSpaceOf(Kiosk& kiosk, const KioskPage& page) {
  if (page.prefers_space) {
    kiosk.preferred_space_id = page.space;
    RefreshKioskActions();
  }
}

bool LinuxShellController::QueuedKioskIsWanted(const std::string& profile,
                                               const KioskQueue& queue) const {
  return queue.opening.has_value() && queue.store == store_generation_ &&
         SpacesEnabled() && ListsProfile(profile) && CanOpenKiosk();
}

bool LinuxShellController::FinishQueuedKiosk(int64_t request_id,
                                             int64_t browser) {
  const auto found = QueueOfRequest(request_id);
  if (found == kiosk_queues_.end()) {
    return false;
  }
  const std::string profile = found->first;
  KioskQueue& queue = found->second;
  Kiosk* made = ClaimKiosk(browser, queue.last_birth, profile);
  if (made && QueuedKioskIsWanted(profile, queue)) {
    if (const auto page = std::exchange(queue.opening, std::nullopt)) {
      PreferSpaceOf(*made, *page);
    }
  } else if (made && !host_->IsQuitInProgress()) {
    // The request may synchronously destroy the shell.
    made->closing = true;
    host_->RequestCloseShell(made->shell);
  }
  // The same account's store was opened again meanwhile: nothing failed, the
  // page has its turn again.
  if (queue.store != store_generation_) {
    if (auto page = std::exchange(queue.opening, std::nullopt)) {
      queue.waiting.push_front(*std::move(page));
    }
  }
  // From a task: the framework is still inside the request. Its number stays
  // until then, so that what comes meanwhile waits behind what is here.
  PostClosure(0, [this, profile] {
    const auto ended = kiosk_queues_.find(profile);
    if (ended == kiosk_queues_.end()) {
      return;
    }
    ended->second.request = 0;
    if (const auto failed =
            std::exchange(ended->second.opening, std::nullopt)) {
      // No second try: what waits for the profile opens as tabs, in order.
      const std::deque<KioskPage> waiting =
          std::exchange(ended->second.waiting, {});
      OpenPageAsTab(*failed);
      for (const KioskPage& page : waiting) {
        OpenPageAsTab(page);
      }
    }
    RunKioskQueue(profile);
  });
  return true;
}

LinuxShellController::KioskQueues::iterator
LinuxShellController::QueueOfRequest(int64_t request_id) {
  return std::ranges::find_if(kiosk_queues_, [request_id](const auto& entry) {
    return request_id > 0 && entry.second.request == request_id;
  });
}

void LinuxShellController::EmptyKioskQueues() {
  // A request under way stays noted: the framework refuses a second one for
  // its profile until it has finished.
  for (auto& [profile, queue] : kiosk_queues_) {
    queue.opening.reset();
    queue.waiting.clear();
  }
}

void LinuxShellController::OpenPageAsTab(const KioskPage& page) {
  // Never the URL in the log.
  if (!MayOpenPages() || !space_model_.FindStored(page.tab_space)) {
    std::fprintf(stderr,
                 "[PhiClient] a page for a Kiosk is dropped: Phi is closing, "
                 "nobody is signed in or its Space is gone\n");
    return;
  }
  if (FocusedNormalShell() == 0 && AnyPhiWindowOpen()) {
    // Only incognito windows are open: a new normal window takes it, as a
    // link from another program.
    if (OpenNormalWindowWithPages(
            page.tab_space, {WaitingPage{page.url, /*bypass_routing=*/true}},
            /*activate=*/true) == 0) {
      std::fprintf(stderr,
                   "[PhiClient] a page for a Kiosk is dropped: no normal Phi "
                   "window could be opened\n");
    }
    return;
  }
  // No source Browser: with one, a page that finds no way would open there,
  // in another Space's identity.
  RouteUrlNow(page.tab_space, page.url, /*source_window=*/0);
  if (const phi_framework::ShellId shell = FocusedNormalShell()) {
    host_->ShowShell(shell, /*activate=*/true);
  }
}

}  // namespace phi_client
