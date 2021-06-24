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
                       const bool use_spirv_to_glsl_compile_path,
                       std::string library_item_filename,
                       std::set<std::string_view>&& external_uniform_buffer_names);

  const spirv_t& getSpirv() const;
  const std::string& getGlsl() const;
  const std::string& getEntryPoint() const;
  ShaderReflection& getReflection();
  const ShaderStage getShaderStage() const;
  const bool getUseSpirvToGlslCompilePath() const;
  const std::string& getLibraryItemFilename() const;
  const std::set<std::string_view>& getExternalUniformBufferNames() const;

 private:
  spirv_t spirv_;
  const std::string glsl_;
  ShaderReflection reflection_;
  const ShaderStage stage_;
  const std::string entry_point_;
  const bool use_spirv_to_glsl_compile_path_;
  // Used for debugging (when writing out artifacts). Should be derived from library name.
  const std::string library_item_filename_;
  const std::set<std::string_view> external_uniform_buffer_names_;
};
}  // namespace gfx
