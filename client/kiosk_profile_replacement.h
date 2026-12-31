// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#ifndef CLIENT_KIOSK_PROFILE_REPLACEMENT_H_
#define CLIENT_KIOSK_PROFILE_REPLACEMENT_H_

#include <memory>
#include <span>
#include <string>
#include <string_view>

#include "client/profile_list.h"

namespace phi_client {

// One per regular Kiosk source. The caller verifies window ownership and
// performs each returned action on the windows bound to that attempt.
class KioskProfileReplacement {
 public:
  KioskProfileReplacement() = default;
  KioskProfileReplacement(const KioskProfileReplacement&) = delete;
  KioskProfileReplacement& operator=(const KioskProfileReplacement&) = delete;

  // Current facts at each call. An empty source id means the original
  // window is gone. The list excludes profiles reserved for agents.
  struct Context {
    std::string_view source_profile_id;
    bool fullscreen = false;
    std::span<const ProfileInfo> assignable_profiles;
  };

  struct Request {
    std::string profile_id;
    std::string url;
    std::string preferred_space_id;
  };
  // Keep this snapshot in the callbacks. Its identity distinguishes even
  // two requests with identical fields, without retaining either window.
  using Attempt = std::shared_ptr<const Request>;

  enum class Preparation {
    kFailed,          // No confirmed replacement to withdraw.
    kOwnedButFailed,  // This attempt owns a window but cannot use it.
    kReady,           // Its replacement is confirmed and usable.
  };
  enum class SourceClose { kCancelled, kClosed };
  enum class Action {
    kNone,
    kRequestSourceClose,
    kWithdrawReplacement,
    kComplete
  };

  // Null if the selection cannot start a new attempt.
  Attempt Begin(Context context, Request request);

  // Report only the outcome of this attempt. An unrelated window appearing
  // or a profile finishing loading does not establish readiness.
  Action OnPrepared(const Attempt& attempt,
                    Preparation result,
                    Context context);

  // Only the final answer to kRequestSourceClose belongs here. The caller
  // may report it synchronously. Until then both windows stay in place.
  Action OnSourceClose(const Attempt& attempt, SourceClose result);

  // From Begin until the attempt failed or the source answered its close.
  bool pending() const { return pending_ != nullptr; }

 private:
  enum class SourceState { kOpen, kClosing, kClosed };
  SourceState source_ = SourceState::kOpen;
  Attempt pending_;
};

}  // namespace phi_client

#endif  // CLIENT_KIOSK_PROFILE_REPLACEMENT_H_
