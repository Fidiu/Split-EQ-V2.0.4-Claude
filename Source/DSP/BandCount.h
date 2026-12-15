#pragma once
#include <cstddef>

namespace fidiu {
// Single source of truth for the number of EQ bands (reference style: 24).
// Bands 1..8 keep the legacy parameter IDs / defaults; bands 9..24 default to OFF.
inline constexpr int    kNumBands  = 24;
inline constexpr size_t kNumBandsZ = (size_t) kNumBands;
inline constexpr int    kLegacyBands = 8;   // bands present in v2.0.4 and older states
}
