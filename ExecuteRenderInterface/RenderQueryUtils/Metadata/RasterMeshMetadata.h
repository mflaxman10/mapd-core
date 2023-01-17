#pragma once

#include <array>
#include <string>

#include "QueryRenderer/Data/Parsers/CrossSectionFormatJson.h"
#include "QueryRenderer/Data/Parsers/RasterMeshFormatJson.h"

namespace QueryRenderer {

struct RasterMeshMetadata : public RasterMeshFormatJson {
  uint32_t width = 0;
  uint32_t height = 0;
};

struct CrossSectionMetadata : public CrossSectionFormatJson {
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t depth = 0;

  double origin_x = 0;
  double origin_y = 0;

  double spacing_x = 0;
  double spacing_y = 0;
};

}  // namespace QueryRenderer
