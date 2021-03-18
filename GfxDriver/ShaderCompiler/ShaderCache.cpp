#include "GfxDriver/ShaderCompiler/ShaderCache.h"

namespace gfx {

ShaderCache::ShaderCache(spirv_t&& spirv,
                         const std::string&& glsl,
                         ShaderReflection&& reflection,
                         const ShaderStage shader_stage,
                         std::string&& entry_point,
                         const bool use_spirv_to_glsl_compile_path)
    : spirv_{std::move(spirv)}
    , glsl_{std::move(glsl)}
    , reflection_{std::move(reflection)}
    , stage_{shader_stage}
    , entry_point_{std::move(entry_point)}
    , use_spirv_to_glsl_compile_path_{use_spirv_to_glsl_compile_path} {}

spirv_t& ShaderCache::getSpirv() {
  return spirv_;
}

const std::string& ShaderCache::getGlsl() const {
  return glsl_;
}

ShaderReflection& ShaderCache::getReflection() {
  return reflection_;
}

const ShaderStage ShaderCache::getShaderStage() const {
  return stage_;
}

const std::string& ShaderCache::getEntryPoint() const {
  return entry_point_;
}

const bool ShaderCache::getUseSpirvToGlslCompilePath() const {
  return use_spirv_to_glsl_compile_path_;
}

}  // namespace gfx
