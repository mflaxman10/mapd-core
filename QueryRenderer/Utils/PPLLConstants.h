#pragma once

#include <cstdint>

namespace QueryRenderer {

// Number of tiles to use when tiling
const int kNumPPLLTiles = 4;

// Number of tiles stored in the shared tiles uniform buffer
// +1 for full image "tile"
const int kNumPPLLSharedUboTiles = kNumPPLLTiles + 1;

// Maximum ratio of fragments to polygons when determining if tiling should be used
// Computed as fragment count / poly count
const float kMaxPPLLFragmentCountToPolyRatio = 0.5f;  // 1 fragment per 2 polys

// Fragment buffer size threshold that will force tiling on, regardless of poly to
// fragment ratio
const uint32_t kMaxPPLLFullFragmentBufferSize = 50000000;

}  // namespace QueryRenderer
