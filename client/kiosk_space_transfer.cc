// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#include "client/kiosk_space_transfer.h"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "client/space_model.h"

namespace phi_client {

// Mac: KioskBrowserToolbar.swift:764-774 and SpaceManager.swift:9326-9353.
std::vector<SpaceInfo> KioskSpaceTargets(const SpaceModel& model,
                                         bool source_incognito,
                                         bool spaces_enabled) {
  if (source_incognito || !spaces_enabled) {
    return {};
  }
  auto targets = model.listed();
  for (const auto& agent : model.agent_spaces()) {
    targets.push_back(agent.info);
  }
  return targets;
}

// Mac: KioskBrowserToolbar.swift:792-812.
std::string KioskPrimarySpaceId(const std::vector<SpaceInfo>& targets,
                                std::string_view preferred_id,
                                std::string_view active_id,
                                std::string_view default_id) {
  for (auto id : {preferred_id, active_id, default_id}) {
    const auto it = std::ranges::find(targets, id, &SpaceInfo::id);
    if (it != targets.end()) {
      return it->id;
    }
  }
  return IdAtPosition(targets, 0);
}

std::optional<KioskSpaceTransfer> PlanKioskSpaceTransfer(
    const std::vector<SpaceInfo>& targets,
    std::string_view selected_id,
    std::string_view active_id,
    const KioskPage& page) {
  const auto target = std::ranges::find(targets, selected_id, &SpaceInfo::id);
  if (target == targets.end()) {
    return std::nullopt;
  }
  // Mac: SpaceManager.swift:6275-6281,6364-6388,6449-6515. A different
  // Space always takes the URL handoff, even across profiles.
  const bool is_active = selected_id == active_id;
  if (is_active && target->profile_id == page.profile_id) {
    if (!page.has_contents) {
      return std::nullopt;
    }
    return KioskSpaceTransfer::kMoveLivePage;
  }
  if (!page.has_url) {
    return std::nullopt;
  }
  return is_active ? KioskSpaceTransfer::kCopyToProfile
                   : KioskSpaceTransfer::kReopenUrl;
}

}  // namespace phi_client
