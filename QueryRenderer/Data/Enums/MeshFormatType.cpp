#include "QueryRenderer/Data/Enums/MeshFormatType.h"

#include "Logger/Logger.h"

namespace QueryRenderer {

std::string to_string(const MeshFormatType mesh_format_type) {
  switch (mesh_format_type) {
    case MeshFormatType::kRasterMesh2d:
      return "raster_mesh2d";
    case MeshFormatType::kCrossSection2d:
      return "cross_section2d";
    case MeshFormatType::kUnknown:
      return "unknown";
  }
  UNREACHABLE();
  return "";
}

MeshFormatType get_mesh_format_from_string(const std::string& format_string) {
  for (auto i = 0u; i < static_cast<uint32_t>(MeshFormatType::kUnknown); ++i) {
    auto const curr_mesh_format = static_cast<MeshFormatType>(i);
    if (to_string(curr_mesh_format) == format_string) {
      return curr_mesh_format;
    }
  }
  return MeshFormatType::kUnknown;
}

}  // namespace QueryRenderer
