#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "GfxDriver/Pipeline/Types.h"
#include "GfxDriver/Resources/Framebuffer.h"
#include "GfxDriver/Resources/IndexBuffer.h"
#include "GfxDriver/Resources/ResourcePtr.h"
#include "GfxDriver/Resources/TextureSamplerState.h"
#include "GfxDriver/Resources/Types.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "GfxDriver/ShaderCompiler/Types.h"

namespace gfx {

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
  virtual resource_ptr<Shader> createShader(std::string_view resource_tracking_string,
                                            ShaderCacheShPtrVector& caches) = 0;

  virtual resource_ptr<Shader> cloneShaderFrom(const Shader* src_shader) = 0;

  virtual void destroyShader(resource_ptr<Shader> shader);

  //
  // textures (to be renamed images)
  //

  virtual resource_ptr<Texture2d> createTexture2d(
      std::string_view resource_tracking_string,
      uint32_t width,
      uint32_t height,
      PixelFormat pixel_format,
      uint32_t num_samples = 1,
      TextureSamplerState sampler_state = TextureSamplerState(),
      const void* pixel_data = nullptr) = 0;

  virtual resource_ptr<Texture2dArray> createTexture2dArray(
      std::string_view resource_tracking_string,
      uint32_t width,
      uint32_t height,
      uint32_t depth,
      PixelFormat pixel_format,
      uint32_t num_samples = 1,
      TextureSamplerState sampler_state = TextureSamplerState()) = 0;

  virtual void destroyTexture2d(resource_ptr<Texture2d> tex);
  virtual void destroyTexture2dArray(resource_ptr<Texture2dArray> tex_array);

  //
  // image views and samplers
  //
  // NOTE! For now, these creators take raw references to the Image
  // or ImageArray resources. Consider using shared_resource_ptr<>?
  // @TODO scb/se
  //

  virtual resource_ptr<ImageView> createImageView(
      std::string_view resource_tracking_string,
      const Texture2d& image,
      ImageAspect image_aspect) = 0;

  virtual resource_ptr<ImageView> createImageView(
      std::string_view resource_tracking_string,
      const Texture2dArray& image_array,
      ImageAspect image_aspect) = 0;

  virtual void destroyImageView(resource_ptr<ImageView> image_view);

  virtual resource_ptr<ImageSampler> createImageSampler(
      std::string_view resource_tracking_string,
      const Texture2d& image) = 0;

  virtual resource_ptr<ImageSampler> createImageSampler(
      std::string_view resource_tracking_string,
      const Texture2dArray& image_array) = 0;

  virtual void destroyImageSampler(resource_ptr<ImageSampler> image_sampler);

  //
  // framebuffer
  //

  virtual resource_ptr<Framebuffer> createFramebuffer(
      std::string_view resource_tracking_string,
      AttachmentManager& attachment_mgr,
      uint32_t width,
      uint32_t height,
      uint32_t num_samples) = 0;

  virtual void destroyFramebuffer(resource_ptr<Framebuffer> framebuffer) = 0;

  //
  // buffers
  //

  resource_ptr<BufferWrapper> createBuffer(
      BufferType buffer_type,
      std::string_view resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic);

  resource_ptr<BufferWrapper> createBuffer(
      BufferType buffer_type,
      std::string_view resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic);

  resource_ptr<BufferWrapper> createIndexBuffer(
      std::string_view resource_tracking_string,
      IndexBufferDataType data_type = IndexBufferDataType::kUnsignedInt,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic);

  resource_ptr<BufferWrapper> createIndexBuffer(
      std::string_view resource_tracking_string,
      uint64_t num_bytes,
      IndexBufferDataType data_type = IndexBufferDataType::kUnsignedInt,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic);

  resource_ptr<BufferWrapper> createIndexBuffer(
      std::string_view resource_tracking_string,
      const std::vector<uint16_t>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic);

  resource_ptr<BufferWrapper> createIndexBuffer(
      std::string_view resource_tracking_string,
      const std::vector<uint32_t>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic);

  resource_ptr<BufferWrapper> createIndirectDrawVertexBuffer(
      std::string_view resource_tracking_string,
      const std::vector<IndirectDrawVertexData>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic);

  resource_ptr<BufferWrapper> createIndirectDrawIndexBuffer(
      std::string_view resource_tracking_string,
      const std::vector<IndirectDrawIndexData>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic);

  resource_ptr<BufferWrapper> createPixelBuffer(
      std::string_view resource_tracking_string,
      uint32_t width,
      uint32_t height,
      PixelFormat pixel_format,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic);

  resource_ptr<BufferWrapper> createPixelBuffer(
      std::string_view resource_tracking_string,
      uint32_t width,
      uint32_t height,
      PixelFormat pixel_format,
      void* pixel_data,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic);

  void destroyBuffer(resource_ptr<BufferWrapper> buffer_wrapper);
  void releaseSharedBuffer(shared_resource_ptr<BufferWrapper> buffer_wrapper);

  //
  // pipelines
  //

  virtual resource_ptr<Pipeline> createPipeline(
      std::string_view resource_tracking_string,
      const PipelineDescriptor* pipeline_descriptor,
      const Material* material,
      const PrimitiveAssembly* primitive_assembly = nullptr,
      const IndirectDrawVertexBuffer* indirect_draw_vertex_buffer = nullptr,
      const IndirectDrawIndexBuffer* indirect_draw_index_buffer = nullptr) = 0;

  virtual void destroyPipeline(resource_ptr<Pipeline> pipeline);

  //
  // pipeline components
  //

  virtual PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      std::string_view resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
      IndexBuffer* ibo = nullptr) const = 0;

  virtual PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      std::string_view resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
      const VboLayoutAttrToShaderAttrMap& instances_attr_map,
      const uint32_t num_instances_per_attr = 1,
      IndexBuffer* instanced_ibo = nullptr) const = 0;

  virtual MaterialUqPtr createMaterial(std::string_view resource_tracking_string,
                                       ShaderCacheShPtrVector& caches) const = 0;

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
    uint32_t num_image_views = 0U;
    uint32_t num_image_samplers = 0U;
    uint32_t num_pipelines = 0U;
    uint64_t bytes_used_textures = 0ULL;
    uint64_t bytes_used_buffers[static_cast<uint32_t>(BufferType::kCOUNT)] = {};

    bool operator==(const Stats& rhs) const {
      return memcmp(this, &rhs, sizeof(Stats)) == 0;
    }
  };

  virtual const Stats getStats() const;

 protected:
  Resource* addResource(ResourceUqPtr&& resource,
                        std::string_view resource_tracking_string);

  void removeResource(Resource* resource, ResourceType resourceType);

  void cleanupResources();

  virtual resource_ptr<Buffer> createBaseBuffer(
      std::string_view resource_tracking_string,
      BufferType buffer_type,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) = 0;

  virtual resource_ptr<Buffer> createBaseBuffer(
      std::string_view resource_tracking_string,
      BufferType buffer_type,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) = 0;

  virtual void destroyBaseBuffer(resource_ptr<Buffer> buffer);

  const DeviceContext& device_ctx_;
  const ShaderManager& shader_mgr_;

  std::vector<ResourceUqPtr> resources_;
  std::vector<ResourceId> free_rsrc_ids_;

  template <typename RESOURCE_TYPE>
  RESOURCE_TYPE* unlockResourcePtr(resource_ptr<RESOURCE_TYPE>& p) {
    auto& deleter = p.get_deleter();
    CHECK(typeid(deleter) == typeid(ResourceDeleter<RESOURCE_TYPE>));
    deleter.allow_delete_ = true;
    return p.get();
  }

  template <typename RESOURCE_TYPE>
  RESOURCE_TYPE* unlockSharedResourcePtr(shared_resource_ptr<RESOURCE_TYPE>& p) {
    auto* deleter = std::get_deleter<ResourceDeleter<RESOURCE_TYPE>>(p);
    CHECK(deleter);
    CHECK(typeid(*deleter) == typeid(ResourceDeleter<RESOURCE_TYPE>));
    deleter->allow_delete_ = true;
    return p.get();
  }
};

}  // namespace gfx
