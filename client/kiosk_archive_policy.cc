// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#include "client/kiosk_archive_policy.h"

#include <algorithm>
#include <cstdint>
#include <span>

#include "client/auto_archive.h"
#include "client/space_model.h"
#include "client/store/tab_archive_store.h"

namespace phi_client {
namespace {

// Mac: TabArchiveCoordinator.swift:145-149,173-179. Only the fallback
// considers the kind of Space. Never cross profiles to find a match.
const SpaceInfo* SourceSpace(const KioskArchiveWindow& window,
                             std::span<const SpaceInfo> spaces) {
  const SpaceInfo* initial = nullptr;
  const SpaceInfo* fallback = nullptr;
  for (const auto& space : spaces) {
    if (space.id.empty() || space.profile_id != window.profile_id) {
      continue;
    }
    if (space.id == window.preferred_space_id) {
      return &space;
    }
    if (!initial && space.id == window.initial_space_id) {
      initial = &space;
    }
    if (!fallback && !IsIncognitoSpaceId(space.id) &&
        !IsAgentSpaceId(space.id)) {
      fallback = &space;
    }
  }
  return initial ? initial : fallback;
}

}  // namespace

bool IsKioskArchiveInterval(int minutes) {
  return minutes == 60 || minutes == 360 || minutes == 720;
}

TabArchivePreference ChangeKioskArchiveInterval(TabArchivePreference previous,
                                                int idle_minutes,
                                                int64_t now_ms) {
  if (!IsKioskArchiveInterval(idle_minutes)) {
    return {};
  }
  const int64_t start = IsKioskArchiveInterval(previous.idle_minutes)
                            ? previous.enabled_at_ms
                            : now_ms;
  return {idle_minutes, start};
}

KioskArchiveDecision EvaluateKioskArchive(const KioskArchiveWindow& window,
                                          TabArchivePreference preference,
                                          std::span<const SpaceInfo> spaces,
                                          int64_t now_ms) {
  // Mac: TabArchiveCoordinator.swift:166-170,324-329,365-369. Prune
  // dead windows before checking if a live page can be sampled.
  if (!window.live_in_current_store ||
      !IsKioskArchiveInterval(preference.idle_minutes)) {
    return {};
  }
  if (window.profile_id.empty() || window.incognito ||
      window.replacing_profile || window.closing || window.tabs.size() != 1 ||
      window.tabs.front().id <= 0 ||
      !IsArchivableTabUrl(window.tabs.front().url) || !window.protection ||
      window.protection->tab_id != window.tabs.front().id) {
    return {window.last_used_ms, {}};
  }
  // Mac: TabArchiveCoordinator.swift:186-194,373-375. The only tab
  // stays active even when the user is working in a different window.
  const auto& facts = *window.protection;
  const auto& state = facts.state;
  if ((facts.key_window && facts.app_active) || state.audible ||
      state.capturing || state.sharing || state.fullscreen ||
      facts.paired_chat_generating || facts.agent_active) {
    return {now_ms, {}};
  }
  // Mac: TabArchiveCoordinator.swift:371-379. A missing sample leaves
  // the window's own last use intact. Zero elapsed is a use right now.
  int64_t last = window.last_used_ms.value_or(0);
  if (last <= 0) {
    return {now_ms, {}};
  }
  const int64_t elapsed = state.elapsed_ms;
  // A sample older than the Unix epoch (including INT64_MAX) cannot
  // advance a known positive timestamp.
  if (elapsed >= 0 && elapsed < now_ms) {
    last = std::max(last, now_ms - elapsed);
  }
  KioskArchiveDecision result{std::min(last, now_ms), {}};
  if (!preference.IsDue(*result.last_used_ms, now_ms)) {
    return result;
  }
  if (const auto* source = SourceSpace(window, spaces)) {
    result.source = *source;
  }
  return result;
}

}  // namespace phi_client
