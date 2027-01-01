// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#ifndef CLIENT_KIOSK_ARCHIVE_POLICY_H_
#define CLIENT_KIOSK_ARCHIVE_POLICY_H_

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "client/auto_archive.h"
#include "client/space_model.h"
#include "client/store/tab_archive_store.h"
#include "client/tab_archive_state.h"

namespace phi_client {

// The choices but Off, in minutes (Mac TabArchiveRecord.swift:136-146).
bool IsKioskArchiveInterval(int minutes);

// The app-wide Kiosk setting after a change at Unix time now_ms.
// Mac: PhiPreferences.swift:312-333 and TabArchiveRecord.swift:136-166.
TabArchivePreference ChangeKioskArchiveInterval(TabArchivePreference previous,
                                                int idle_minutes,
                                                int64_t now_ms);

// Supply only when all protection facts are known for this window and tab.
// The elapsed time alone can be unknown (negative).
struct KioskArchiveProtection {
  int32_t tab_id = 0;
  TabArchiveTabState state;
  bool key_window = false;
  bool app_active = false;
  bool paired_chat_generating = false;
  bool agent_active = false;
};

// A single window observation. Keep the last use on that instance,
// recording the wall time when it loses focus, never on a shared URL.
// Mac: TabArchiveCoordinator.swift:81-87,124-129,365-380.
struct KioskArchiveWindow {
  bool live_in_current_store = false;
  std::string_view profile_id;
  std::string_view preferred_space_id;
  std::string_view initial_space_id;
  std::vector<AutoArchiveTab> tabs;
  std::optional<KioskArchiveProtection> protection;
  std::optional<int64_t> last_used_ms;
  bool incognito = false;
  bool replacing_profile = false;
  bool closing = false;
};

struct KioskArchiveDecision {
  std::optional<int64_t> last_used_ms;
  std::optional<SpaceInfo> source;  // Present only for a due candidate.
};

// Times are positive Unix milliseconds. Pass the current store's real
// rows in store order, or an empty span until loaded. Never substitute
// a display placeholder.
KioskArchiveDecision EvaluateKioskArchive(const KioskArchiveWindow& window,
                                          TabArchivePreference preference,
                                          std::span<const SpaceInfo> spaces,
                                          int64_t now_ms);

}  // namespace phi_client

#endif  // CLIENT_KIOSK_ARCHIVE_POLICY_H_
