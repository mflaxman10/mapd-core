#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "GfxDriver/Pipeline/Types.h"
#include "GfxDriver/Resources/Framebuffer.h"
#include "GfxDriver/Resources/IndexBuffer.h"
#include "GfxDriver/Resources/RenderPass.h"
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

  const DeviceContext& getDeviceContext() const { return device_ctx_; }
  const ShaderManager& getShaderManager() const { return shader_mgr_; }

  //
  // textures (to be renamed images)
  //

  virtual resource_ptr<Texture2d> createTexture2d(
      std::string_view resource_tracking_string,
      uint32_t width,
      uint32_t height,
      PixelFormat pixel_format,
      uint32_t num_samples,
      ImageUsageBits usage_bits,
      TextureSamplerState sampler_state = TextureSamplerState(),
      const void* pixel_data = nullptr) = 0;

  virtual resource_ptr<Texture2dArray> createTexture2dArray(
      std::string_view resource_tracking_string,
      uint32_t width,
      uint32_t height,
      uint32_t depth,
      PixelFormat pixel_format,
      uint32_t num_samples,
      ImageUsageBits usage_bits,
      TextureSamplerState sampler_state = TextureSamplerState()) = 0;

  virtual void destroyTexture2d(resource_ptr<Texture2d> tex);
  virtual void destroyTexture2dArray(resource_ptr<Texture2dArray> tex_array);

  //
  // renderpass
  //

  virtual resource_ptr<RenderPass> createRenderPass(
      std::string_view resource_tracking_string,
      AttachmentManager& attachment_mgr,
      bool do_clear_attachments,
      ImageLayout initial_layout,
      ImageLayout final_layout,
      const std::vector<SubpassDescriptor>& subpass_descriptors) = 0;

  virtual void destroyRenderPass(resource_ptr<RenderPass> render_pass);

  //
  // framebuffer
  //

  virtual resource_ptr<Framebuffer> createFramebuffer(
      std::string_view resource_tracking_string,
      const RenderPass& render_pass,
      AttachmentManager& attachment_mgr,
      uint32_t width,
      uint32_t height,
      uint32_t num_samples) = 0;

  virtual void destroyFramebuffer(resource_ptr<Framebuffer> framebuffer) = 0;

  //
  // buffers
  //
  virtual resource_ptr<Buffer> createBaseBuffer(std::string_view resource_tracking_string,
                                                BufferType buffer_type,
                                                BufferAccessType access_type,
                                                BufferAccessFreq access_freq) = 0;

  virtual resource_ptr<Buffer> createBaseBuffer(std::string_view resource_tracking_string,
                                                BufferType buffer_type,
                                                uint64_t num_bytes,
                                                BufferAccessType access_type,
                                                BufferAccessFreq access_freq) = 0;

  resource_ptr<BufferWrapper> createBuffer(BufferType buffer_type,
                                           std::string_view resource_tracking_string,
                                           BufferAccessType access_type,
                                           BufferAccessFreq access_freq);

  resource_ptr<BufferWrapper> createBuffer(BufferType buffer_type,
                                           std::string_view resource_tracking_string,
                                           uint64_t num_bytes,
                                           BufferAccessType access_type,
                                           BufferAccessFreq access_freq);

  resource_ptr<BufferWrapper> createIndexBuffer(std::string_view resource_tracking_string,
                                                IndexBufferDataType data_type,
                                                BufferAccessType access_type,
                                                BufferAccessFreq access_freq);

  resource_ptr<BufferWrapper> createIndexBuffer(std::string_view resource_tracking_string,
                                                uint64_t num_bytes,
                                                IndexBufferDataType data_type,
                                                BufferAccessType access_type,
                                                BufferAccessFreq access_freq);

  resource_ptr<BufferWrapper> createIndexBuffer(std::string_view resource_tracking_string,
                                                const std::vector<uint16_t>& items,
                                                BufferAccessType access_type,
                                                BufferAccessFreq access_freq);

  resource_ptr<BufferWrapper> createIndexBuffer(std::string_view resource_tracking_string,
                                                const std::vector<uint32_t>& items,
                                                BufferAccessType access_type,
                                                BufferAccessFreq access_freq);

  resource_ptr<BufferWrapper> createIndirectDrawVertexBuffer(
      std::string_view resource_tracking_string,
      const std::vector<IndirectDrawVertexData>& items,
      BufferAccessType access_type,
      BufferAccessFreq access_freq);

  resource_ptr<BufferWrapper> createIndirectDrawIndexBuffer(
      std::string_view resource_tracking_string,
      const std::vector<IndirectDrawIndexData>& items,
      BufferAccessType access_type,
      BufferAccessFreq access_freq);

  resource_ptr<HostVisibleBufferWrapper> createHostVisibleBuffer(
      BufferType buffer_type,
      std::string_view resource_tracking_string,
      uint64_t num_bytes);

  resource_ptr<HostVisibleBufferWrapper> convertToHostVisibleBuffer(
      resource_ptr<BufferWrapper>&& source_buffer);

  resource_ptr<BufferWrapper> createPixelBuffer(std::string_view resource_tracking_string,
                                                uint32_t width,
                                                uint32_t height,
                                                PixelFormat pixel_format);

  resource_ptr<BufferWrapper> createPixelBuffer(std::string_view resource_tracking_string,
                                                uint32_t width,
                                                uint32_t height,
                                                PixelFormat pixel_format,
                                                void* pixel_data);

  virtual void destroyBaseBuffer(resource_ptr<Buffer> buffer);
  void destroyBuffer(resource_ptr<BufferWrapper> buffer_wrapper);
  void releaseSharedBuffer(shared_resource_ptr<BufferWrapper> buffer_wrapper);
  void destroyHostVisibleBuffer(resource_ptr<HostVisibleBufferWrapper> buffer_wrapper);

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
      const PrimitiveTopology topology,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
      const IndexBuffer* ibo = nullptr) const = 0;

  virtual PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      std::string_view resource_tracking_string,
      const PrimitiveTopology topology,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
      const VboLayoutAttrToShaderAttrMap& instances_attr_map,
      const uint32_t num_instances_per_attr = 1,
      const IndexBuffer* instanced_ibo = nullptr) const = 0;

  virtual MaterialUqPtr createMaterial(std::string_view resource_tracking_string,
                                       ShaderCacheShPtrVector& caches) const = 0;

  virtual MaterialUqPtr cloneMaterial(const Material& material_to_clone) const = 0;

  //
  // stats
  //

  struct Stats {
    uint32_t num_shader_programs;
    uint32_t num_shader_modules;
    uint32_t num_framebuffers;
    uint32_t num_primitive_assemblies;
    uint32_t num_textures;
    uint32_t num_texture_arrays;
    uint32_t num_buffers[static_cast<uint32_t>(BufferType::kCOUNT)];
    uint32_t num_pipelines;
    uint32_t num_render_passes;
    uint64_t bytes_used_textures;
    uint64_t bytes_used_buffers[static_cast<uint32_t>(BufferType::kCOUNT)];

    Stats() { std::memset(this, 0, sizeof(Stats)); }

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

 private:
  /**
   * This is called internally after validation of the source_buffer
   */
  virtual resource_ptr<HostVisibleBufferWrapper> convertToHostVisibleBufferImpl(
      resource_ptr<BufferWrapper> source_buffer) = 0;
};

}  // namespace gfx
