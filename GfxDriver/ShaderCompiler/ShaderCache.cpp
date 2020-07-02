#include "GfxDriver/ShaderCompiler/ShaderCache.h"

namespace gfx {

ShaderCache::ShaderCache(spirv_t&& spirv,
                         const std::string&& glsl,
                         ShaderReflection&& reflection,
                         const ShaderStage shader_stage,
                         std::string&& entry_point)
    : spirv_{std::move(spirv)}
    , glsl_{std::move(glsl)}
    , reflection_{std::move(reflection)}
    , stage_{shader_stage}
    , entry_point_{std::move(entry_point)} {}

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

}  // namespace gfx
