#pragma once

#include <array>
#include <memory>

struct RenderAccumStats {
  unsigned int min{0};
  unsigned int max{0};
  unsigned int count{0};
  unsigned int numpixels{0};
  unsigned int sqdiffsum{0};
  double avg{0};
  double variance{0};
  double stddev{0};

  RenderAccumStats() = default;
  RenderAccumStats(const std::array<unsigned int, 5>& statsarray)
      : min{statsarray[0]}
      , max{statsarray[1]}
      , count{statsarray[2]}
      , numpixels{statsarray[3]}
      , sqdiffsum{statsarray[4]}
      , avg{numpixels > 0 ? double(count) / double(numpixels) : 0}
      , variance{numpixels > 0 ? double(sqdiffsum) / double(numpixels) : 0}
      , stddev{std::sqrt(variance)} {}
};

using RenderAccumStatsUqPtr = std::unique_ptr<RenderAccumStats>;
