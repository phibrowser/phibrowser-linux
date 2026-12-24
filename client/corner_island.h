// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

#ifndef CLIENT_CORNER_ISLAND_H_
#define CLIENT_CORNER_ISLAND_H_

#include <cstdint>

namespace phi_client {

// The height of the framework's corner island, the window buttons of the
// right side over the content area's top right (kIslandCell,
// chrome/browser/phinomenon/linux_shell/corner_island_state.h; shell header
// rule 36). What lies at that corner and must stay usable starts below it.
inline constexpr int32_t kCornerIslandHeight = 36;

}  // namespace phi_client

#endif  // CLIENT_CORNER_ISLAND_H_
