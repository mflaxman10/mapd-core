#pragma once

#include <string>
#include <vector>

#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "GfxDriver/ShaderCompiler/Types.h"
#include "GfxDriver/Types.h"

// retain these includes for member classes or enums
// @TODO(se/scb) remove the need for this
#include "GfxDriver/Drivers/GL/Resources/GLIndexBuffer.h"
#include "GfxDriver/Resources/Framebuffer.h"

namespace GfxDriver {

class ResourceManager {
 public:
  explicit ResourceManager(const DeviceContext& device_ctx,
                           const ShaderManager& shader_mgr)
      : device_ctx_(device_ctx), shader_mgr_(shader_mgr) {}
  virtual ~ResourceManager() = default;

  ResourceManager() = delete;

  const ShaderManager& getShaderManager() const { return shader_mgr_; }

  virtual Shader* createShader(const std::string& resource_tracking_string,
                               ShaderManager::BuilderShPtrVector& builders) = 0;

  virtual Shader* cloneShaderFrom(const Shader* src_shader) = 0;

  virtual Texture2d* createTexture2d(
      const std::string& resource_tracking_string,
      uint32_t width,
      uint32_t height,
      PixelFormat pixel_format,
      uint32_t num_samples = 1,
      TextureSamplerState sampler_state = TextureSamplerState(),
      const void* pixel_data = nullptr) = 0;

  virtual Texture2dArray* createTexture2dArray(
      const std::string& resource_tracking_string,
      uint32_t width,
      uint32_t height,
      uint32_t depth,
      PixelFormat pixel_format,
      uint32_t num_samples = 1,
      TextureSamplerState sampler_state = TextureSamplerState()) = 0;

  virtual Framebuffer* createFramebuffer(const std::string& resource_tracking_string,
                                         AttachmentManager& attachment_mgr) = 0;

  virtual Buffer* createIndexBuffer(
      const std::string& resource_tracking_string,
      GL::GLIndexBuffer::IndexType index_type =
          GL::GLIndexBuffer::IndexType::kUnsignedInt,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) = 0;

  virtual Buffer* createIndexBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      GL::GLIndexBuffer::IndexType index_type =
          GL::GLIndexBuffer::IndexType::kUnsignedInt,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) = 0;

  virtual Buffer* createIndexBuffer(
      const std::string& resource_tracking_string,
      const std::vector<uint16_t>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) = 0;

  virtual Buffer* createIndexBuffer(
      const std::string& resource_tracking_string,
      const std::vector<uint32_t>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) = 0;

  virtual Buffer* createIndirectDrawVertexBuffer(
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) = 0;

  virtual Buffer* createIndirectDrawVertexBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) = 0;

  virtual Buffer* createIndirectDrawVertexBuffer(
      const std::string& resource_tracking_string,
      const std::vector<GL::IndirectDrawVertexData>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) = 0;

  virtual Buffer* createIndirectDrawIndexBuffer(
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) = 0;

  virtual Buffer* createIndirectDrawIndexBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) = 0;

  virtual Buffer* createIndirectDrawIndexBuffer(
      const std::string& resource_tracking_string,
      const std::vector<GL::IndirectDrawIndexData>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) = 0;

  virtual Buffer* createVertexBuffer(
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) = 0;

  virtual Buffer* createVertexBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) = 0;

  virtual Buffer* createPixelBuffer(
      const std::string& resource_tracking_string,
      uint32_t width,
      uint32_t height,
      PixelFormat pixel_format,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) = 0;

  virtual Buffer* createPixelBuffer(
      const std::string& resource_tracking_string,
      uint32_t width,
      uint32_t height,
      PixelFormat pixel_format,
      void* pixel_data,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) = 0;

  virtual Buffer* createUniformBuffer(
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) = 0;

  virtual Buffer* createUniformBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) = 0;

  virtual Buffer* createShaderStorageBuffer(
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) = 0;

  virtual Buffer* createShaderStorageBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) = 0;

  virtual void destroyShader(Shader* shader) = 0;
  virtual void destroyTexture2d(Texture2d* tex) = 0;
  virtual void destroyTexture2dArray(Texture2dArray* tex_array) = 0;
  virtual void destroyFramebuffer(Framebuffer* framebuffer) = 0;
  virtual void destroyUniformBuffer(Buffer* buffer) = 0;
  virtual void destroyShaderStorageBuffer(Buffer* buffer) = 0;
  virtual void destroyVertexBuffer(Buffer* buffer) = 0;
  virtual void destroyIndexBuffer(Buffer* buffer) = 0;
  virtual void destroyIndirectDrawVertexBuffer(Buffer* buffer) = 0;
  virtual void destroyIndirectDrawIndexBuffer(Buffer* buffer) = 0;
  virtual void destroyPixelBuffer(Buffer* buffer) = 0;

  // resource owner factories
  virtual PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      const std::string& resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
      Buffer* ibo = nullptr) const = 0;
  virtual PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      const std::string& resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
      const VboLayoutAttrToShaderAttrMap& instances_attr_map,
      const uint32_t num_instances_per_attr = 1,
      Buffer* instanced_ibo = nullptr) const = 0;
  virtual MaterialUqPtr createMaterial(
      const std::string& resource_tracking_string,
      ShaderManager::BuilderShPtrVector& builders) const = 0;
  virtual MaterialUqPtr cloneMaterial(const Material& material_to_clone) const = 0;

 protected:
  const DeviceContext& device_ctx_;
  const ShaderManager& shader_mgr_;
};

}  // namespace GfxDriver
