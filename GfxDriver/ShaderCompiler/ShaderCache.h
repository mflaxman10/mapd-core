#pragma once

#include <string>

#include <boost/noncopyable.hpp>

#include "GfxDriver/ShaderCompiler/ShaderReflection.h"
#include "GfxDriver/ShaderCompiler/Types.h"

namespace gfx {
class ShaderCache : boost::noncopyable {
 public:
  explicit ShaderCache(spirv_t&& spirv,
                       const std::string&& glsl,
                       ShaderReflection&& reflection,
                       const ShaderStage shader_stage,
                       std::string&& entry_point,
                       const bool use_spirv_to_glsl_compile_path);

  spirv_t& getSpirv();
  const std::string& getGlsl() const;
  const std::string& getEntryPoint() const;
  ShaderReflection& getReflection();
  const ShaderStage getShaderStage() const;
  const bool getUseSpirvToGlslCompilePath() const;

 private:
  spirv_t spirv_;
  const std::string glsl_;
  ShaderReflection reflection_;
  const ShaderStage stage_;
  const std::string entry_point_;
  const bool use_spirv_to_glsl_compile_path_;
};
}  // namespace gfx
