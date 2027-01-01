// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// What Auto Archive (client/auto_archive.h) reads of the
// Phi windows: their live Space Browsers, each tab marked bound when it is
// not an ordinary tab. Linux's rule for that: a tab is bound
// when it carries a tag (a pinned record's or a bookmark's guid, set by
// PinnedActions) or is a pane of a split bound to a split bookmark in its
// Browser (BookmarkActions::SplitsOf), Mac's agentTabInventory kinds
// "pinned" and "bookmark" (BrowserState.swift:1310-1336). The client does
// not use Chromium's own pinning.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "chrome/browser/phinomenon/phi_framework/phi_linux_shell_api.h"
#include "client/auto_archive.h"
#include "client/linux_shell_controller.h"
#include "client/space_model.h"
#include "client/tab_backend.h"
#include "client/tab_state.h"

namespace phi_client {

std::vector<AutoArchiveWindow> LinuxShellController::AutoArchiveWindows() {
  std::vector<AutoArchiveWindow> live;
  for (const auto& [shell, window] : windows_) {
    for (int64_t browser : window->instances) {
      if (std::optional<AutoArchiveWindow> one = AutoArchiveWindowOf(browser)) {
        live.push_back(std::move(*one));
      }
    }
  }
  return live;
}

phi_framework::ShellId LinuxShellController::AutoArchiveShellOf(
    int64_t browser) {
  const Window* shown = WindowOfInstance(browser);
  return shown ? shown->shell : 0;
}

int32_t LinuxShellController::AutoArchiveTabDialog(int64_t browser,
                                                   int32_t tab) {
  return host_->TabDialogState(browser, phi_framework::TabId{tab});
}

int32_t LinuxShellController::ArchiveRestoreNewTabAnchor(int64_t browser) {
  return NewTabAnchor(browser);
}

std::vector<AutoArchiveKiosk> LinuxShellController::AutoArchiveKiosks() {
  std::vector<AutoArchiveKiosk> live;
  for (const auto& [browser, kiosk] : kiosks_) {
    if (std::optional<AutoArchiveKiosk> one = AutoArchiveKioskOf(browser)) {
      live.push_back(std::move(*one));
    }
  }
  return live;
}

std::optional<AutoArchiveKiosk> LinuxShellController::AutoArchiveKioskOf(
    int64_t browser) {
  const auto it = kiosks_.find(browser);
  TabsSnapshot snapshot;
  if (it == kiosks_.end() || it->second.phase == Kiosk::Phase::kGone ||
      it->second.account != account_generation_ || !tab_backend_ ||
      !tab_backend_->Snapshot(browser, &snapshot)) {
    return std::nullopt;
  }
  const Kiosk& kiosk = it->second;
  AutoArchiveKiosk out;
  out.window = browser;
  out.profile_id = kiosk.profile;
  out.preferred_space_id = kiosk.preferred_space_id;
  out.initial_space_id = kiosk.initial_space_id;
  out.key = active_kiosk_ != 0 && active_kiosk_ == kiosk.shell;
  out.incognito = kiosk.off_the_record;
  out.busy = kiosk.phase != Kiosk::Phase::kShown || KioskIsBusy(kiosk);
  out.tabs.reserve(snapshot.items.size());
  for (const TabItem& item : snapshot.items) {
    AutoArchiveTab tab;
    tab.id = item.id;
    tab.url = item.url;
    tab.title = item.title;
    tab.active = item.active;
    out.tabs.push_back(std::move(tab));
  }
  return out;
}

bool LinuxShellController::ArchiveKiosk(int64_t browser, int32_t tab) {
  const auto it = kiosks_.find(browser);
  if (it == kiosks_.end() || it->second.phase != Kiosk::Phase::kShown ||
      it->second.account != account_generation_ || it->second.off_the_record ||
      it->second.active_tab != tab || KioskIsBusy(it->second) ||
      host_->IsQuitInProgress()) {
    return false;
  }
  it->second.archiving = true;
  OnShellCloseRequested(it->second.shell);
  return true;
}

std::optional<AutoArchiveWindow> LinuxShellController::AutoArchiveWindowOf(
    int64_t browser) {
  const std::string space_id = space_model_.SpaceOfWindow(browser);
  const Window* shown = WindowOfInstance(browser);
  TabsSnapshot snapshot;
  if (space_id.empty() || !shown || !tab_backend_ ||
      !tab_backend_->Snapshot(browser, &snapshot)) {
    return std::nullopt;
  }
  // Only a stored Space's: an Incognito window or Space and an agent Space
  // are never stored (Mac eligible, TabArchiveCoordinator.swift:145).
  const SpaceInfo* stored = space_model_.FindStored(space_id);
  AutoArchiveWindow out;
  out.window = browser;
  out.space_id = space_id;
  out.stored_space = stored != nullptr && !IsIncognito(*shown);
  out.profile_id = stored ? stored->profile_id : std::string();
  if (const auto own = browser_profiles_.find(browser);
      own != browser_profiles_.end()) {
    out.browser_profile_id = own->second.id;
  }
  out.space_name = stored ? stored->name : std::string();
  out.presented = shown->presented == browser;
  out.in_front = out.presented && shown->shell == active_shell_;
  const std::set<std::string> bound_splits =
      pinned_bookmarks_.BoundSplitsOf(browser);
  out.tabs.reserve(snapshot.items.size());
  for (const TabItem& item : snapshot.items) {
    AutoArchiveTab tab;
    tab.id = item.id;
    tab.url = item.url;
    tab.title = item.title;
    tab.bound = !item.tag.empty() ||
                (!item.split_id.empty() && bound_splits.count(item.split_id));
    tab.active = item.active;
    out.tabs.push_back(std::move(tab));
  }
  out.splits.reserve(snapshot.splits.size());
  for (size_t i = 0; i < snapshot.splits.size(); ++i) {
    AutoArchiveSplit split;
    split.id = snapshot.splits[i].id;
    split.horizontal = snapshot.splits[i].horizontal;
    split.tabs = snapshot.splits[i].tabs;
    if (i < snapshot.split_fractions.size()) {
      split.fractions = snapshot.split_fractions[i];
    }
    out.splits.push_back(std::move(split));
  }
  return out;
}

}  // namespace phi_client
