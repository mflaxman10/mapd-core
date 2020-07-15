#include "GfxDriver/Drivers/GL/Pipeline/GLMaterial.h"

#include <glbinding/gl/functions.h>

#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/Buffer.h"
#include "GfxDriver/Resources/UniformBuffer.h"

namespace gfx {
namespace GL {

GLMaterial::GLMaterial(const DeviceContext& device_ctx,
                       std::string_view resource_tracking_string,
                       ShaderCacheShPtrVector& shader_caches)
    : Material(device_ctx, resource_tracking_string, shader_caches) {
  createShaderProgram();
}

GLMaterial::GLMaterial(const DeviceContext& device_ctx, const Material& material_to_clone)
    : Material(device_ctx, material_to_clone) {
  createShaderProgram();
}

GLMaterial::~GLMaterial() {
  destroyShaderProgram();
}

void GLMaterial::createShaderProgram() {
  auto& gl_rsrc_mgr =
      static_cast<GL::GLResourceManager&>(device_ctx_.getResourceManager());
  shader_program_ =
      gl_rsrc_mgr.createShaderProgram(resource_tracking_string_, shader_caches_);
}

void GLMaterial::destroyShaderProgram() {
  auto& gl_rsrc_mgr =
      static_cast<GL::GLResourceManager&>(device_ctx_.getResourceManager());
  gl_rsrc_mgr.destroyShaderProgram(std::move(shader_program_));
}

void GLMaterial::setSamplerAttribute(std::string_view attr_name,
                                     const Texture2d& texture) {
  RENDER_LOG_SCOPE() << "Texture2d";
  int texture_unit, array_size;
  std::tie(texture_unit, array_size) = getSamplerBindingAndArraySize(attr_name);
  CHECK_EQ(array_size, 1);
  const gl::GLuint id = texture.getResourceHandle();
  CHECK_GL_ERROR(gl::glBindTextures(texture_unit, 1, &id));
}

void GLMaterial::setSamplerAttribute(std::string_view attr_name,
                                     const Texture2dArray& texture_array) {
  RENDER_LOG_SCOPE() << "Texture2dArray";
  int first_texture_unit, array_size;
  std::tie(first_texture_unit, array_size) = getSamplerBindingAndArraySize(attr_name);
  CHECK_EQ(array_size, 1);
  const gl::GLuint id = texture_array.getResourceHandle();
  CHECK_GL_ERROR(gl::glBindTextures(first_texture_unit, 1, &id));
}

void GLMaterial::setSamplerArrayAttribute(
    std::string_view attr_name,
    const std::vector<resource_ptr<Texture2dArray>>& texture_arrays) {
  RENDER_LOG_SCOPE();
  int first_texture_unit, array_size;
  std::tie(first_texture_unit, array_size) = getSamplerBindingAndArraySize(attr_name);
  CHECK_EQ(array_size, static_cast<int>(texture_arrays.size()));
  std::vector<gl::GLuint> ids;
  for (auto const& texture_array : texture_arrays) {
    ids.push_back(texture_array->getResourceHandle());
  }
  CHECK_GL_ERROR(gl::glBindTextures(first_texture_unit, ids.size(), &ids[0]));
}

void GLMaterial::setImageLoadStoreAttribute(std::string_view attr_name,
                                            const Texture2d& texture) {
  RENDER_LOG_SCOPE() << "Texture2d singleton";
  int image_unit, array_size;
  std::tie(image_unit, array_size) = getStorageImageBindingAndArraySize(attr_name);
  CHECK_EQ(array_size, 1);
  const gl::GLuint id = texture.getResourceHandle();
  CHECK_GL_ERROR(gl::glBindImageTextures(image_unit, 1, &id));
}

void GLMaterial::setImageLoadStoreAttribute(std::string_view attr_name,
                                            const Texture2dArray& texture_array) {
  RENDER_LOG_SCOPE() << "Texture2dArray singleton";
  int first_image_unit, array_size;
  std::tie(first_image_unit, array_size) = getStorageImageBindingAndArraySize(attr_name);
  CHECK_EQ(array_size, 1);
  const gl::GLuint id = texture_array.getResourceHandle();
  CHECK_GL_ERROR(gl::glBindImageTextures(first_image_unit, 1, &id));
}

void GLMaterial::setImageLoadStoreAttribute(std::string_view attr_name,
                                            const std::vector<Texture2d*>& textures) {
  RENDER_LOG_SCOPE() << "Texture2d vector";
  int first_image_unit, array_size;
  std::tie(first_image_unit, array_size) = getStorageImageBindingAndArraySize(attr_name);
  CHECK_EQ(array_size, static_cast<int>(textures.size()));
  std::vector<gl::GLuint> ids;
  for (auto const& texture : textures) {
    ids.push_back(texture->getResourceHandle());
  }
  CHECK_GL_ERROR(gl::glBindImageTextures(first_image_unit, ids.size(), &ids[0]));
}

void GLMaterial::bindShaderStorageBufferToBlock(std::string_view block_name,
                                                const ShaderStorageBuffer* ssbo) {
  RENDER_LOG_SCOPE();
  for (auto const& cache : shader_caches_) {
    auto const& reflection = cache->getReflection();
    auto buffer_binding = reflection.getShaderStorageBufferBinding(block_name);
    if (buffer_binding >= 0) {
      auto gl_context = OpenGLContext::getGLFromDevice(getDeviceContext());
      gl_context->bindShaderStorageBuffer(buffer_binding, ssbo);
      return;
    }
  }
  THROW_RUNTIME_EX("Shader Storage Block '" + std::string(block_name) +
                   "' does not exist in shader. Cannot get binding.");
}

void GLMaterial::bindLocalUniformBuffers() const {
  RENDER_LOG_SCOPE() << " material: " << shader_program_->getTrackingData().origin
                     << "  id: " << shader_program_->getResourceHandle();
  auto gl_context = OpenGLContext::getGLFromDevice(device_ctx_);
  for (auto const& binding_and_ubo : local_uniform_buffers_) {
    gl_context->bindUniformBuffer(
        binding_and_ubo.first,
        dynamic_cast<UniformBuffer*>(binding_and_ubo.second.get()));
  }
}

void GLMaterial::unbindLocalUniformBuffers() const {
  RENDER_LOG_SCOPE() << " material: " << shader_program_->getTrackingData().origin
                     << "  id: " << shader_program_->getResourceHandle();
  auto gl_context = OpenGLContext::getGLFromDevice(device_ctx_);
  for (auto const& binding_and_ubo : local_uniform_buffers_) {
    gl_context->bindUniformBuffer(binding_and_ubo.first, nullptr);
  }
}

}  // namespace GL
}  // namespace gfx
