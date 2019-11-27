#pragma once

#include "GfxDriver/Resources/ResourceManager.h"

#include "GfxDriver/Pipeline/Material.h"

namespace GfxDriver {

class VulkanResourceManager : public ResourceManager {
 public:
  explicit VulkanResourceManager(const DeviceContext& device_ctx,
                                 const ShaderManager& shader_mgr);
  VulkanResourceManager() = delete;
  ~VulkanResourceManager() = default;

  Shader* createShader(const std::string& resource_tracking_string,
                       ShaderManager::BuilderShPtrVector& builders) final {
    return nullptr;
  }

  Shader* cloneShaderFrom(const Shader* src_shader) final { return nullptr; }

  Texture2d* createTexture2d(const std::string& resource_tracking_string,
                             uint32_t width,
                             uint32_t height,
                             PixelFormat pixel_format,
                             uint32_t num_samples = 1,
                             TextureSamplerState sampler_state = TextureSamplerState(),
                             const void* pixel_data = nullptr) final {
    return nullptr;
  }

  Texture2dArray* createTexture2dArray(
      const std::string& resource_tracking_string,
      uint32_t width,
      uint32_t height,
      uint32_t depth,
      PixelFormat pixel_format,
      uint32_t num_samples = 1,
      TextureSamplerState sampler_state = TextureSamplerState()) final {
    return nullptr;
  }

  Framebuffer* createFramebuffer(const std::string& resource_tracking_string,
                                 AttachmentManager& attachment_mgr) final {
    return nullptr;
  }

  Buffer* createIndexBuffer(
      const std::string& resource_tracking_string,
      GL::GLIndexBuffer::IndexType index_type =
          GL::GLIndexBuffer::IndexType::kUnsignedInt,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createIndexBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      GL::GLIndexBuffer::IndexType index_type =
          GL::GLIndexBuffer::IndexType::kUnsignedInt,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createIndexBuffer(
      const std::string& resource_tracking_string,
      const std::vector<uint16_t>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createIndexBuffer(
      const std::string& resource_tracking_string,
      const std::vector<uint32_t>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createIndirectDrawVertexBuffer(
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createIndirectDrawVertexBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createIndirectDrawVertexBuffer(
      const std::string& resource_tracking_string,
      const std::vector<GL::IndirectDrawVertexData>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createIndirectDrawIndexBuffer(
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createIndirectDrawIndexBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createIndirectDrawIndexBuffer(
      const std::string& resource_tracking_string,
      const std::vector<GL::IndirectDrawIndexData>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createVertexBuffer(
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createVertexBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final {
    return nullptr;
  }

  Buffer* createPixelBuffer(
      const std::string& resource_tracking_string,
      uint32_t width,
      uint32_t height,
      PixelFormat pixel_format,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) final {
    return nullptr;
  }

  Buffer* createPixelBuffer(
      const std::string& resource_tracking_string,
      uint32_t width,
      uint32_t height,
      PixelFormat pixel_format,
      void* pixel_data,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) final {
    return nullptr;
  }

  Buffer* createUniformBuffer(
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) final {
    return nullptr;
  }

  Buffer* createUniformBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) final {
    return nullptr;
  }

  Buffer* createShaderStorageBuffer(
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) final {
    return nullptr;
  }

  Buffer* createShaderStorageBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) final {
    return nullptr;
  }

  void destroyShader(Shader* shader) final {}
  void destroyTexture2d(Texture2d* tex) final {}
  void destroyTexture2dArray(Texture2dArray* tex_array) final {}
  void destroyFramebuffer(Framebuffer* framebuffer) final {}
  void destroyUniformBuffer(Buffer* buffer) final {}
  void destroyShaderStorageBuffer(Buffer* buffer) final {}
  void destroyVertexBuffer(Buffer* buffer) final {}
  void destroyIndexBuffer(Buffer* buffer) final {}
  void destroyIndirectDrawVertexBuffer(Buffer* buffer) final {}
  void destroyIndirectDrawIndexBuffer(Buffer* buffer) final {}
  void destroyPixelBuffer(Buffer* buffer) final {}

  PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      const std::string& resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
      Buffer* ibo = nullptr) const final {
    return nullptr;
  }
  PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      const std::string& resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
      const VboLayoutAttrToShaderAttrMap& instances_attr_map,
      const uint32_t num_instances_per_attr = 1,
      Buffer* instanced_ibo = nullptr) const final {
    return nullptr;
  }

  MaterialUqPtr createMaterial(const std::string& resource_tracking_string,
                               ShaderManager::BuilderShPtrVector& builders) const {
    return nullptr;
  }
  MaterialUqPtr cloneMaterial(const Material& material_to_clone) const final {
    return nullptr;
  };
};

}  // namespace GfxDriver
