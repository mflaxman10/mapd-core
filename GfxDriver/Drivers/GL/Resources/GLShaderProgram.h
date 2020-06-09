#pragma once

#include <glbinding/gl/types.h>

#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/Resources/Resource.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"

namespace gfx {
namespace GL {

class GLShaderProgram : public Resource {
 public:
  explicit GLShaderProgram(const DeviceContext& device_ctx);
  ~GLShaderProgram() override;

  ResourceHandle getResourceHandle() const final { return ResourceHandle(program_id_); }

 private:
  using CompileResult = std::pair<gl::GLint, std::string>;

  gl::GLuint vert_shader_id_;
  gl::GLuint geom_shader_id_;
  gl::GLuint frag_shader_id_;
  gl::GLuint program_id_;

  ShaderCacheShPtrVector caches_;

  CompileResult compileShader(ShaderCache& cache);
  CompileResult linkProgram();
  void initResource(std::string_view resource_tracking_string,
                    const ShaderCacheShPtrVector& caches);
  void cloneTo(GLShaderProgram& dest) const;
  void cleanupResourceBase() final;
  void makeEmpty() final;

  friend class ::gfx::GL::GLResourceManager;
};

}  // namespace GL
}  // namespace gfx
