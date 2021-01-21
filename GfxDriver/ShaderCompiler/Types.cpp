#include "GfxDriver/ShaderCompiler/Types.h"

namespace gfx {

std::string to_string(const ShaderStage value) {
  switch (value) {
    case ShaderStage::kVertex:
      return "Vertex";
    case ShaderStage::kFragment:
      return "Fragment";
    case ShaderStage::kGeometry:
      return "Geometry";
    case ShaderStage::kTessControl:
      return "TessControl";
    case ShaderStage::kTessEval:
      return "TessEval";
    case ShaderStage::kCompute:
      return "Compute";
    case ShaderStage::kMeshNV:
      return "Mesh";
    case ShaderStage::kTaskNV:
      return "Task";
  }
  return "";
}

}  // end namespace gfx

std::ostream& operator<<(std::ostream& os, const gfx::ShaderStage value) {
  os << gfx::to_string(value);
  return os;
}
