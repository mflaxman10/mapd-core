#include "GfxDriver/Drivers/GL/Pipeline/GLMaterial.h"

#include <map>

#include <glbinding/gl/functions.h>

#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/Buffer.h"
#include "GfxDriver/Resources/UniformBuffer.h"
#include "Shared/misc.h"

namespace gfx {
namespace GL {

#ifdef NDEBUG
#define DEBUG_CHECK(param) \
  if constexpr (true)      \
    ;                      \
  else                     \
    CHECK(param)
#else
#define DEBUG_CHECK(param) CHECK(param)
#endif

struct GLMaterial::BindingCache {
  using TextureMap = std::map<std::string, const Texture*>;
  using TextureVectorMap =
      std::map<std::string, const std::vector<resource_ptr<Texture>>*>;
  using SSBOStorageToBlockBinding = std::pair<uint32_t, const LayoutBuffer*>;
  using UBOStorageToBlockBinding = std::pair<uint32_t, const UniformBuffer*>;

  TextureMap sampler_map;
  TextureVectorMap sampler_vec_map;
  TextureMap load_store_map;

  std::map<std::string, SSBOStorageToBlockBinding> ssbo_storage_map;
  std::map<std::string, UBOStorageToBlockBinding> ubo_storage_map;

  void clear() {
    sampler_map.clear();
    sampler_vec_map.clear();
    load_store_map.clear();
    ssbo_storage_map.clear();
    ubo_storage_map.clear();
  }
};

GLMaterial::GLMaterial(const DeviceContext& device_ctx,
                       std::string_view resource_tracking_string,
                       ShaderCacheShPtrVector& shader_caches)
    : Material(device_ctx, resource_tracking_string, shader_caches)
    , binding_cache_{std::make_unique<GLMaterial::BindingCache>()} {
  createShaderProgram();
}

GLMaterial::GLMaterial(const DeviceContext& device_ctx, const Material& material_to_clone)
    : Material(device_ctx, material_to_clone)
    , binding_cache_{std::make_unique<GLMaterial::BindingCache>()} {
  createShaderProgram();
}

GLMaterial::~GLMaterial() {
  destroyShaderProgram();
}

void GLMaterial::clearResourceBindingCache() {
  binding_cache_->clear();
}

void GLMaterial::bindResources() const {
  // Sampler bindings Texture
  for (auto const& sampler_binding : binding_cache_->sampler_map) {
    int first_texture_unit, array_size;
    std::tie(first_texture_unit, array_size) =
        getSamplerBindingAndArraySize(sampler_binding.first);
    CHECK_EQ(array_size, 1);
    const gl::GLuint id = sampler_binding.second->getResourceHandle();
    CHECK_GL_ERROR(gl::glBindTextures(first_texture_unit, 1, &id));
  }

  // Sampler bindings Texture vector
  for (auto const& sampler_vec : binding_cache_->sampler_vec_map) {
    int first_texture_unit, array_size;
    std::tie(first_texture_unit, array_size) =
        getSamplerBindingAndArraySize(sampler_vec.first);
    CHECK_EQ(array_size, static_cast<int>(sampler_vec.second->size()));
    std::vector<gl::GLuint> ids;
    for (auto const& texture_array : *sampler_vec.second) {
      ids.push_back(texture_array->getResourceHandle());
    }
    CHECK_GL_ERROR(gl::glBindTextures(first_texture_unit, ids.size(), ids.data()));
  }

  // Image load/store bindings Texture
  for (auto const& load_store_binding : binding_cache_->load_store_map) {
    int first_image_unit, array_size;
    std::tie(first_image_unit, array_size) =
        getStorageImageBindingAndArraySize(load_store_binding.first);
    CHECK_EQ(array_size, 1);
    const gl::GLuint id = load_store_binding.second->getResourceHandle();
    CHECK_GL_ERROR(gl::glBindImageTextures(first_image_unit, 1, &id));
  }

  auto* gl_context = OpenGLContext::getGLFromDevice(getDeviceContext());

  // SSBOs
  for (auto const& ssbo_binding_itr : binding_cache_->ssbo_storage_map) {
    auto const& binding = ssbo_binding_itr.second;
    gl_context->bindShaderStorageBuffer(binding.first, binding.second);
  }

  // External UBOs
#ifdef NDEBUG
  for (auto const& ubo_binding_itr : binding_cache_->ubo_storage_map) {
    auto const& binding = ubo_binding_itr.second;
    gl_context->bindUniformBuffer(binding.first, binding.second);
  }
#else
  auto ubos_that_must_be_bound = external_uniform_buffer_names_;
  for (auto const& ubo_binding_itr : binding_cache_->ubo_storage_map) {
    auto const& ubo_name = ubo_binding_itr.first;
    ubos_that_must_be_bound.erase(ubo_name);
    auto const& binding = ubo_binding_itr.second;
    gl_context->bindUniformBuffer(binding.first, binding.second);
  }
  CHECK(ubos_that_must_be_bound.size() == 0u)
      << "Failed to bind external uniform buffers "
      << shared::printContainer(ubos_that_must_be_bound) << " for material '"
      << resource_tracking_string_ << "'";
#endif

  // Local UBOs
  for (auto const& binding_and_ubo : local_uniform_buffers_) {
    gl_context->bindUniformBuffer(
        binding_and_ubo.first,
        dynamic_cast<UniformBuffer*>(binding_and_ubo.second.get()));
  }
}

void GLMaterial::unbindResources() const {
  auto* gl_context = OpenGLContext::getGLFromDevice(getDeviceContext());

  // SSBOs
  for (auto const& ssbo_binding_itr : binding_cache_->ssbo_storage_map) {
    auto const& binding = ssbo_binding_itr.second;
    gl_context->bindShaderStorageBuffer(binding.first, nullptr);
  }

  // External UBOs
  for (auto const& ubo_binding_itr : binding_cache_->ubo_storage_map) {
    auto const& binding = ubo_binding_itr.second;
    gl_context->bindUniformBuffer(binding.first, nullptr);
  }

  // Local UBOs
  for (auto const& binding_and_ubo : local_uniform_buffers_) {
    gl_context->bindUniformBuffer(binding_and_ubo.first, nullptr);
  }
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
                                     const Texture& texture,
                                     const uint32_t) {
  auto [itr, inserted] =
      binding_cache_->sampler_map.try_emplace(std::string(attr_name), &texture);
  if (!inserted) {
    DEBUG_CHECK(inserted) << "Failed to add Texture binding";
    itr->second = &texture;
  }
}

void GLMaterial::setSamplerArrayAttribute(
    std::string_view attr_name,
    const std::vector<resource_ptr<Texture>>& textures) {
  auto [itr, inserted] =
      binding_cache_->sampler_vec_map.try_emplace(std::string(attr_name), &textures);
  if (!inserted) {
    DEBUG_CHECK(inserted) << "Failed to add TextureVector binding";
    itr->second = &textures;
  }
}

void GLMaterial::setImageLoadStoreAttribute(std::string_view attr_name,
                                            const Texture& texture,
                                            const uint32_t) {
  auto [itr, inserted] =
      binding_cache_->load_store_map.try_emplace(std::string(attr_name), &texture);
  if (!inserted) {
    DEBUG_CHECK(inserted) << "Failed to add ImageLoadStore binding";
    itr->second = &texture;
  }
}

void GLMaterial::bindShaderStorageBufferToBlock(std::string_view block_name,
                                                const LayoutBuffer* ssbo) {
  CHECK_NE(ssbo->getType(), BufferType::kUniformBuffer);
  RENDER_LOG_SCOPE();
  for (auto const& shader_cache : shader_caches_) {
    auto const& reflection = shader_cache->getReflection();
    auto buffer_binding = reflection.getShaderStorageBufferBinding(block_name);
    if (buffer_binding >= 0) {
      auto bind_pair = std::make_pair(buffer_binding, ssbo);
      auto [itr, inserted] = binding_cache_->ssbo_storage_map.try_emplace(
          std::string(block_name), bind_pair);
      if (!inserted) {
        DEBUG_CHECK(inserted) << "Failed to add ShaderStorageBuffer binding";
        itr->second = bind_pair;
      }
      return;
    }
  }
  CHECK(false) << "Shader Storage Block '" << block_name << "' does not exist in shader '"
               << resource_tracking_string_ << "'.";
}

void GLMaterial::bindExternalUniformBufferToBlock(std::string_view block_name,
                                                  const UniformBuffer* ubo) {
  RENDER_LOG_SCOPE();
  for (auto const& shader_cache : shader_caches_) {
    auto const& external_uniform_buffer_names =
        shader_cache->getExternalUniformBufferNames();
    if (external_uniform_buffer_names.find(block_name) !=
        external_uniform_buffer_names.end()) {
      auto const& reflection = shader_cache->getReflection();
      auto buffer_binding = reflection.getUniformBufferBinding(block_name);
      if (buffer_binding >= 0) {
        auto bind_pair = std::make_pair(buffer_binding, ubo);
        auto [itr, inserted] = binding_cache_->ubo_storage_map.try_emplace(
            std::string(block_name), bind_pair);
        if (!inserted) {
          DEBUG_CHECK(inserted) << "Failed to add UniformBuffer binding";
          itr->second = bind_pair;
        }
        return;
      }
    }
  }
  CHECK(false) << "Uniform Block '" << block_name << "' does not exist in shader '"
               << resource_tracking_string_ << "' or is not declared as external.";
}

}  // namespace GL
}  // namespace gfx
