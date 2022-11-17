#pragma once

#include <string>

namespace QueryRenderer {

enum class MeshFormatType { kRasterMesh2d, kCrossSection2d, kUnknown };

std::string to_string(const MeshFormatType mesh_format_type);
MeshFormatType get_mesh_format_from_string(const std::string& format_string);

}  // namespace QueryRenderer
