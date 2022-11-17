#pragma once

#include <array>
#include <string>

namespace QueryRenderer {

struct RasterMeshMetadata {
  std::string x_coord_name = "";
  std::string y_coord_name = "";

  uint32_t width = 0;
  uint32_t height = 0;
};

struct CrossSectionMetadata : public RasterMeshMetadata {
  std::string z_coord_name = "";
  std::string cross_section_dimension = "";

  uint32_t depth = 0;

  double origin_x = 0;
  double origin_y = 0;

  double spacing_x = 0;
  double spacing_y = 0;

  std::array<std::array<double, 2>, 2> linestring;
};

}  // namespace QueryRenderer
