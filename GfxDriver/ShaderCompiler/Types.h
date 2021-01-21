#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace gfx {

using StrVector = std::vector<std::string>;
using spirv_t = std::vector<uint32_t>;

enum class ShaderStage : uint8_t {
  kVertex,
  kFragment,
  kGeometry,
  kTessControl,
  kTessEval,
  kCompute,
  kMeshNV,
  kTaskNV
};

// must be kept in sync with enum
static constexpr int kShaderStageCount = 8;

enum ShaderArtifactTypeBits {
  kNone = 0x00,
  kBuilder = 0x01,     // builder serialization
  kGlsl = 0x02,        // input glsl from builder
  kSpvBin = 0x04,      // spirv binary blob
  kSpvDis = 0x08,      // spirv disassembly
  kSpvGlsl = 0x10,     // glsl output from spirv-cross
  kSpvReflect = 0x20,  // reflection information from spir-cross
  kAll = 0xFFFF
};

// <key, <target, is_required>>
using SubroutineMap = std::unordered_map<std::string, std::pair<std::string, bool>>;

class Library;
using LibraryUqPtr = std::unique_ptr<Library>;

class ShaderManager;
using ShaderManagerUqPtr = std::unique_ptr<ShaderManager>;

class GlslangWrapper;
using GlslangWrapperUqPtr = std::unique_ptr<GlslangWrapper>;

class ShaderReflection;
using ShaderReflectionUqPtr = std::unique_ptr<ShaderReflection>;

class ShaderCache;
using ShaderCacheShPtr = std::shared_ptr<ShaderCache>;
using ShaderCacheShPtrVector = std::vector<std::shared_ptr<ShaderCache>>;

// conversions to string
std::string to_string(const ShaderStage id);

}  // namespace gfx

// streaming
std::ostream& operator<<(std::ostream& os, const gfx::ShaderStage value);
