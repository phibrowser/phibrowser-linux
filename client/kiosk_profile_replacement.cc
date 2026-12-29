// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#include "client/kiosk_profile_replacement.h"

#include <algorithm>
#include <memory>
#include <string_view>
#include <utility>

#include "client/profile_list.h"

namespace phi_client {
namespace {

// Mac: KioskBrowserWindowController.swift:377-385,406-413. A profile
// may still need loading when the user picks it.
bool CanSwitch(KioskProfileReplacement::Context context, std::string_view id) {
  const auto profiles = context.assignable_profiles;
  return !context.source_profile_id.empty() && !context.fullscreen &&
         !id.empty() && context.source_profile_id != id &&
         std::ranges::find(profiles, id, &ProfileInfo::id) != profiles.end();
}

}  // namespace

KioskProfileReplacement::Attempt KioskProfileReplacement::Begin(
    Context context,
    Request request) {
  if (pending_ || source_ != SourceState::kOpen ||
      !CanSwitch(context, request.profile_id)) {
    return nullptr;
  }
  // Mac: KioskBrowserWindowController.swift:407-411,514-518.
  if (request.url.empty()) {
    request.url = "about:blank";
  }
  pending_ = std::make_shared<const Request>(std::move(request));
  return pending_;
}

KioskProfileReplacement::Action KioskProfileReplacement::OnPrepared(
    const Attempt& attempt,
    Preparation result,
    Context context) {
  if (!pending_ || pending_ != attempt || source_ != SourceState::kOpen) {
    return Action::kNone;
  }
  if (result != Preparation::kReady ||
      !CanSwitch(context, attempt->profile_id)) {
    pending_.reset();
    if (context.source_profile_id.empty()) {
      source_ = SourceState::kClosed;
    }
    return result == Preparation::kFailed ? Action::kNone
                                          : Action::kWithdrawReplacement;
  }
  // Mac: KioskBrowserWindowController.swift:622-630. Enter the wait before
  // requesting closure. Linux uses an explicit answer without polling.
  source_ = SourceState::kClosing;
  return Action::kRequestSourceClose;
}

KioskProfileReplacement::Action KioskProfileReplacement::OnSourceClose(
    const Attempt& attempt,
    SourceClose result) {
  if (source_ != SourceState::kClosing || pending_ != attempt) {
    return Action::kNone;
  }
  pending_.reset();
  if (result == SourceClose::kClosed) {
    source_ = SourceState::kClosed;
    return Action::kComplete;
  }
  source_ = SourceState::kOpen;
  return Action::kWithdrawReplacement;
}

}  // namespace phi_client
