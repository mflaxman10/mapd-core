#ifndef SHADER_COMPILER_TYPES_H
#define SHADER_COMPILER_TYPES_H

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace GfxDriver {

using CStrVector = std::vector<const char*>;
using StrVector = std::vector<std::string>;
using spirv_t = std::vector<uint32_t>;

enum class ShaderStage : uint8_t {
  kVertex,
  kFragment,
  kGeometry,
  kTessControl,
  kTessEval,
  kCompute
};

// <key, <target, is_required>>
using SubroutineMap = std::unordered_map<std::string, std::pair<std::string, bool>>;

class Library;
using LibraryUqPtr = std::unique_ptr<Library>;

class ShaderManager;
using ShaderManagerUqPtr = std::unique_ptr<ShaderManager>;

class GlslangWrapper;
using GlslangWrapperUqPtr = std::unique_ptr<GlslangWrapper>;

}  // namespace GfxDriver

#endif  // SHADER_COMPILER_TYPES_H
