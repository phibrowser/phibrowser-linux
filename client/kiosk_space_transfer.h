// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#ifndef CLIENT_KIOSK_SPACE_TRANSFER_H_
#define CLIENT_KIOSK_SPACE_TRANSFER_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "client/space_model.h"

namespace phi_client {

// Snapshot for the menu and main button, including agents in other windows.
std::vector<SpaceInfo> KioskSpaceTargets(const SpaceModel& model,
                                         bool source_incognito,
                                         bool spaces_enabled);

// The main button's target, or an empty id if no Space is available.
std::string KioskPrimarySpaceId(const std::vector<SpaceInfo>& targets,
                                std::string_view preferred_id,
                                std::string_view active_id,
                                std::string_view default_id);

// The source and targets carry their effective profile ids. Incognito
// Spaces already have their own identity in SpaceModel.
struct KioskPage {
  std::string profile_id;
  bool has_contents = false;
  bool has_url = false;  // The source URL is nonempty.
};

enum class KioskSpaceTransfer { kMoveLivePage, kReopenUrl, kCopyToProfile };

// Use the current targets and the active id before activation. A missing
// active id is empty. A selected id never falls back to another Space.
std::optional<KioskSpaceTransfer> PlanKioskSpaceTransfer(
    const std::vector<SpaceInfo>& targets,
    std::string_view selected_id,
    std::string_view active_id,
    const KioskPage& page);

}  // namespace phi_client

#endif  // CLIENT_KIOSK_SPACE_TRANSFER_H_
