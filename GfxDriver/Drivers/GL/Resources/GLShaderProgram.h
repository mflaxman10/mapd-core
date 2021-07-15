#pragma once

#include <array>

#include <glbinding/gl/types.h>

#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/Resources/Resource.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"

namespace gfx {
namespace GL {

class GLShaderProgram : public Resource {
 public:
  explicit GLShaderProgram(const DeviceContext& device_ctx,
                           std::string_view resource_tracking_string);
  ~GLShaderProgram() override;

  ResourceHandle getResourceHandle() const final { return ResourceHandle(program_id_); }

 private:
  using CompileResult = std::pair<gl::GLint, std::string>;

  std::array<gl::GLuint, kShaderStageCount> shader_ids_;
  gl::GLuint program_id_;

  ShaderCacheShPtrVector caches_;

  CompileResult compileShader(ShaderCache& cache, bool use_spirv_to_glsl_compile_path);
  CompileResult linkProgram();
  void initResource(const ShaderCacheShPtrVector& caches);
  void cloneTo(GLShaderProgram& dest) const;
  void cleanupResourceBase() final;
  void makeEmpty() final;

  friend class ::gfx::GL::GLResourceManager;
};

}  // namespace GL
}  // namespace gfx
