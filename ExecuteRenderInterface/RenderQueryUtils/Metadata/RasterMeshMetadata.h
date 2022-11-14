#pragma once

#include <array>
#include <string>

namespace QueryRenderer {

struct RasterMeshMetadata {
  std::string x_coord_name = "";
  std::string y_coord_name = "";
  std::array<uint32_t, 2> dimensions = {0, 0};

  uint32_t getWidth() const { return dimensions[0]; }
  uint32_t getHeight() const { return dimensions[1]; }
};

}  // namespace QueryRenderer
