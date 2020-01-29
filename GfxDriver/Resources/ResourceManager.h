#pragma once

#include <string>
#include <vector>

#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "GfxDriver/ShaderCompiler/Types.h"
#include "GfxDriver/Types.h"

// retain these includes for member classes or enums
// @TODO(se/scb) remove the need for this
#include "GfxDriver/Resources/Framebuffer.h"
#include "GfxDriver/Resources/IndexBuffer.h"

namespace GfxDriver {

class ResourceManager {
 public:
  explicit ResourceManager(const DeviceContext& device_ctx,
                           const ShaderManager& shader_mgr)
      : device_ctx_(device_ctx), shader_mgr_(shader_mgr) {}
  virtual ~ResourceManager() = default;

  ResourceManager() = delete;

  const ShaderManager& getShaderManager() const { return shader_mgr_; }

  //
  // shaders
  //

  virtual Shader* createShader(const std::string& resource_tracking_string,
                               ShaderManager::BuilderShPtrVector& builders) = 0;

  virtual Shader* cloneShaderFrom(const Shader* src_shader) = 0;

  virtual void destroyShader(Shader* shader) = 0;

  //
  // textures
  //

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

  virtual void destroyTexture2d(Texture2d* tex) = 0;
  virtual void destroyTexture2dArray(Texture2dArray* tex_array) = 0;

  //
  // framebuffer
  //

  virtual Framebuffer* createFramebuffer(const std::string& resource_tracking_string,
                                         AttachmentManager& attachment_mgr) = 0;

  virtual void destroyFramebuffer(Framebuffer* framebuffer) = 0;

  //
  // buffers
  //

  BufferWrapper* createBuffer(
      BufferType buffer_type,
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic);

  BufferWrapper* createBuffer(
      BufferType buffer_type,
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic);

  IndexBuffer* createIndexBuffer(
      const std::string& resource_tracking_string,
      IndexBufferDataType data_type = IndexBufferDataType::kUnsignedInt,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic);

  IndexBuffer* createIndexBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      IndexBufferDataType data_type = IndexBufferDataType::kUnsignedInt,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic);

  IndexBuffer* createIndexBuffer(
      const std::string& resource_tracking_string,
      const std::vector<uint16_t>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic);

  IndexBuffer* createIndexBuffer(
      const std::string& resource_tracking_string,
      const std::vector<uint32_t>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic);

  IndirectDrawVertexBuffer* createIndirectDrawVertexBuffer(
      const std::string& resource_tracking_string,
      const std::vector<IndirectDrawVertexData>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic);

  IndirectDrawIndexBuffer* createIndirectDrawIndexBuffer(
      const std::string& resource_tracking_string,
      const std::vector<IndirectDrawIndexData>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic);

  BufferWrapper* createPixelBuffer(
      const std::string& resource_tracking_string,
      uint32_t width,
      uint32_t height,
      PixelFormat pixel_format,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic);

  BufferWrapper* createPixelBuffer(
      const std::string& resource_tracking_string,
      uint32_t width,
      uint32_t height,
      PixelFormat pixel_format,
      void* pixel_data,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic);

  void destroyBuffer(BufferWrapper* buffer_wrapper);

  //
  // primitive assemblies
  //

  virtual PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      const std::string& resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
      IndexBuffer* ibo = nullptr) const = 0;

  virtual PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      const std::string& resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
      const VboLayoutAttrToShaderAttrMap& instances_attr_map,
      const uint32_t num_instances_per_attr = 1,
      IndexBuffer* instanced_ibo = nullptr) const = 0;

  //
  // material
  //

  virtual MaterialUqPtr createMaterial(
      const std::string& resource_tracking_string,
      ShaderManager::BuilderShPtrVector& builders) const = 0;

  virtual MaterialUqPtr cloneMaterial(const Material& material_to_clone) const = 0;

  //
  // stats
  //

  struct Stats {
    uint32_t num_shaders = 0U;
    uint32_t num_framebuffers = 0U;
    uint32_t num_primitive_assemblies = 0U;
    uint32_t num_textures = 0U;
    uint32_t num_texture_arrays = 0U;
    uint32_t num_buffers[static_cast<uint32_t>(BufferType::kCOUNT)] = {};
    uint64_t bytes_used_textures = 0ULL;
    uint64_t bytes_used_buffers[static_cast<uint32_t>(BufferType::kCOUNT)] = {};

    bool operator==(const Stats& rhs) const {
      return memcmp(this, &rhs, sizeof(Stats)) == 0;
    }
  };

  virtual const Stats getStats() const = 0;

 protected:
  //
  // base buffer
  //

  virtual Buffer* createBaseBuffer(
      const std::string& resource_tracking_string,
      BufferType buffer_type,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) = 0;

  virtual Buffer* createBaseBuffer(
      const std::string& resource_tracking_string,
      BufferType buffer_type,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) = 0;

  virtual void destroyBaseBuffer(Buffer* buffer) = 0;

  const DeviceContext& device_ctx_;
  const ShaderManager& shader_mgr_;
};

}  // namespace GfxDriver
