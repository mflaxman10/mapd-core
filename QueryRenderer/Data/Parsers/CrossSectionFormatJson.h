#pragma once

#include "QueryRenderer/Data/Parsers/RasterMeshFormatJson.h"

namespace QueryRenderer {

struct CrossSectionFormatJson : public RasterMeshFormatJson {
  static constexpr DataFormatType data_format_type = DataFormatType::kCrossSection2d;

  std::string z_coord_name = "";
  std::string cross_section_dimension = "";
  std::array<std::array<double, 2>, 2> linestring;

  static void validate(const JSONLocation& parent_loc);
  static void parse(CrossSectionFormatJson& cross_section_format_json,
                    const JSONLocation& parent_loc);
};

}  // namespace QueryRenderer
