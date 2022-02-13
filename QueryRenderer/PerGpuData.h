#pragma once

#include <boost/core/noncopyable.hpp>
#include <boost/multi_index/ordered_index.hpp>
#include <boost/multi_index/random_access_index.hpp>
#include <boost/multi_index/tag.hpp>
#include <boost/multi_index_container.hpp>

#include "GfxDriver/Commands/CommandList.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/Types.h"
#include "GfxInterop/InteropBufferManager.h"
#include "QueryRenderer/Interop/QueryBuffer.h"
#include "QueryRenderer/Interop/Types.h"
#include "QueryRenderer/Rendering/QueryBufferPool.h"
#include "QueryRenderer/Rendering/QueryIdMapPboPool.h"
#include "QueryRenderer/Rendering/Types.h"
#include "QueryRenderer/Types.h"
#include "Shared/EnumBitmaskOps.h"

namespace QueryRenderer {

struct PolyBufferPtrs {
  QueryVertexBufferShPtr verts;
  QueryIndirectVboShPtr line_draw_struct;
  QueryIndirectVboShPtr poly_draw_struct;
  QueryIndirectVboShPtr bounds_draw_struct;
  QueryShaderStorageBufferShPtr per_row_data;
  QueryShaderStorageBufferShPtr poly_rowids;
};

struct LineBufferPtrs {
  QueryVertexBufferShPtr verts;
  QueryIndexBufferShPtr indices;
  QueryShaderStorageBufferShPtr per_row_data;
  QueryIndirectVboShPtr indirect_vertex_struct;
  QueryIndirectIboShPtr indirect_index_struct;
};

struct TmpPolyBufferWkPtrs {
  std::weak_ptr<QueryVertexBuffer> verts;
  std::weak_ptr<QueryIndirectVbo> line_draw_struct;
  std::weak_ptr<QueryIndirectVbo> poly_draw_struct;
  std::weak_ptr<QueryIndirectVbo> bounds_draw_struct;
  std::weak_ptr<QueryShaderStorageBuffer> per_row_data;
  std::weak_ptr<QueryShaderStorageBuffer> poly_rowids;
};

struct TmpLineBufferWkPtrs {
  std::weak_ptr<QueryVertexBuffer> verts;
  std::weak_ptr<QueryIndexBuffer> indices;
  std::weak_ptr<QueryShaderStorageBuffer> per_row_data;
  std::weak_ptr<QueryIndirectVbo> indirect_vertex_struct;
  std::weak_ptr<QueryIndirectIbo> indirect_index_struct;
};

using TmpPolyBufferWkPtrMap = std::unordered_map<std::string, TmpPolyBufferWkPtrs>;
using TmpLineBufferWkPtrMap = std::unordered_map<std::string, TmpLineBufferWkPtrs>;
using TmpPolyDrawBatchInfoMap = std::unordered_map<std::string, PolyDrawBatchInfoUqPtr>;

struct AccumExtentsPipelines {
  gfx::MaterialUqPtr extents_material;
  gfx::MaterialUqPtr std_dev_material;

  gfx::resource_ptr<gfx::Pipeline> extents_pipeline;
  gfx::resource_ptr<gfx::Pipeline> std_dev_pipeline;

  void destroyPipelines(gfx::ResourceManager& resource_mgr);
};

struct AccumIdPassResources {
  gfx::MaterialUqPtr material;
  gfx::PipelineDescriptorUqPtr pipeline_desc;
  gfx::resource_ptr<gfx::Pipeline> pipeline;
  gfx::resource_ptr<gfx::RenderPass> renderpass;
  gfx::Framebuffer* framebuffer;

  void destroyResources(gfx::ResourceManager& resource_mgr);
};

struct ClearQueryOutputBufferResources {
  gfx::MaterialUqPtr material;
  gfx::resource_ptr<gfx::Pipeline> pipeline;

  void destroyResources(gfx::ResourceManager& resource_mgr);
};

struct PPLLFragmentStats {
  uint64_t num_fragments = 0ull;
  uint64_t num_deep_pixel_fragments = 0ull;
  uint32_t max_fragments_per_pixel = 0u;
  void reset() {
    num_fragments = 0ull;
    num_deep_pixel_fragments = 0ull;
    max_fragments_per_pixel = 0u;
  }
  void print(std::ostream& os, std::string_view prefix = "") const {
    os << prefix << "num fragments: " << num_fragments << "\n";
    os << prefix << "num deep pixel fragments: " << num_deep_pixel_fragments << "\n";
    os << prefix << "max fragments per pixel: " << max_fragments_per_pixel << "\n";
  }
};

struct PPLLResources {
  gfx::MaterialUqPtr fragment_stats_material;
  gfx::resource_ptr<gfx::Pipeline> fragment_stats_pipeline;
  gfx::MaterialUqPtr fragment_tile_stats_material;
  gfx::resource_ptr<gfx::Pipeline> fragment_tile_stats_pipeline;

  gfx::MaterialUqPtr debug_visualizer_material;
  gfx::resource_ptr<gfx::Pipeline> debug_visualizer_pipeline;

  // R32UI view of single-sample color attachment
  gfx::Texture* fragment_counts_texture = nullptr;
  uint32_t fragment_counts_view_id = 0u;

  gfx::BufferWrapperUqPtr tile_uniform_buffer;
  gfx::BufferWrapperUqPtr fragment_stats_buffer;
  gfx::BufferWrapperUqPtr fragment_alloc_buffer;
  gfx::BufferWrapperUqPtr fragment_buffer;

  // Destroy all resources (pipelines, materials, buffers, images)
  void destroyResources(gfx::ResourceManager& resource_mgr);

  // Destroy dynamically sized expensive resources
  // (counts texture and fragment buffer)
  void destroyDynamicBuffersAndImages(gfx::ResourceManager& resource_mgr);
};

// CommonRenderPassType
// Single subpass except kDepthStencilThenColor which is 2 subpasses:
//  subpass 0 = DepthStencil only
//  subpass 1 = All attachments (Vulkan TODO: special treatment of depth/stencil?)
enum class CommonRenderPassType {
  kAllAttachmentsClear,
  kAllAttachments,
  kDepthStencilThenAll,
  kCount
};

enum class CommonRenderPassTypeBits : uint32_t {
  kAllAttachmentsClear = 1 << 0,
  kAllAttachments = 1 << 1,
  kDepthStencilThenAll = 1 << 2
};

class RootPerGpuData : private boost::noncopyable {
 public:
  RootPerGpuData(gfx::DeviceContextUqPtr&& deviceContext);
  ~RootPerGpuData() = default;

  GpuId getGpuId() const;
  const gfx::DeviceContext& getDeviceContext() const;
  gfx::ResourceManager& getResourceManager() const;
  gfx::InteropBufferManager& getInteropBufferMgr() const;
  gfx::CommandList& getCommandList() const;

  void prepareRenderTargets(uint32_t width, uint32_t height);
  void prepareAccumTextureArray(uint32_t width, uint32_t height, uint32_t depth);
  void destroyAccumTextureArray();
  void updateAccumIDPassResources();

  void prepareFragmentBuffer(uint64_t size);

  QueryVertexBuffer* getQueryResultBuffer() { return query_result_buffer_.get(); }
  QueryVertexBufferShPtr getQueryResultBufferShPtr() { return query_result_buffer_; }
  QueryFramebuffer* getRenderFramebuffer() { return ms_framebuffer_.get(); }
  QueryFramebuffer* getAntiAliasingFramebuffer() const { return aa_framebuffer_.get(); }

  gfx::RenderPass& getCommonRenderPass(CommonRenderPassType type,
                                       bool multisampled) const;
  void prepareCommonFramebuffers(CommonRenderPassTypeBits type_bits);
  gfx::Framebuffer& getFramebufferForCommonRenderPass(CommonRenderPassType type,
                                                      bool multisampled) const;

  const gfx::RenderPass& getEmptyRenderPass() const;
  std::pair<gfx::RenderPass&, gfx::Framebuffer&> getEmptyRenderPassAndFramebuffer() const;

  QueryIdMapPboPool* getIdMapPboPool() { return id_pbo_pool_.get(); }
  QueryIdMapPixelBufferWkPtr getInactiveIdMapPbo(uint32_t width, uint32_t height);
  void setIdMapPboInactive(QueryIdMapPixelBufferWkPtr& pbo);

  QueryBufferPool<QueryVertexBuffer>& getVboBufferPool() {
    CHECK(vbo_buffer_pool_);
    return *vbo_buffer_pool_;
  }
  QueryBufferPool<QueryIndexBuffer>& getIboBufferPool() {
    CHECK(ibo_buffer_pool_);
    return *ibo_buffer_pool_;
  }
  QueryBufferPool<QueryShaderStorageBuffer>& getSsboBufferPool() {
    CHECK(ssbo_buffer_pool_);
    return *ssbo_buffer_pool_;
  }
  QueryBufferPool<QueryIndirectVbo>& getIndVboBufferPool() {
    CHECK(indvbo_buffer_pool_);
    return *indvbo_buffer_pool_;
  }
  QueryBufferPool<QueryIndirectIbo>& getIndIboBufferPool() {
    CHECK(indibo_buffer_pool_);
    return *indibo_buffer_pool_;
  }

  gfx::RenderPass& getAccumRenderPass(bool do_clear) const;

  const AccumExtentsPipelines& getAccumExtentsPipelines() const {
    CHECK(accum_extents_pipelines_);
    return *accum_extents_pipelines_;
  }
  gfx::Texture* getAccumTextureArray() const {
    CHECK(accum_tx_array_);
    return accum_tx_array_.get();
  }
  gfx::BufferWrapper* getAccumExtentsBuffer() const {
    CHECK(accum_extents_buffer_);
    return accum_extents_buffer_.get();
  }
  const AccumIdPassResources& getAccumIDPassResources() const {
    CHECK(accum_id_pass_resources_);
    return *accum_id_pass_resources_;
  }

  const PPLLResources& getPPLLResources() const {
    CHECK(ppll_resources_);
    return *ppll_resources_;
  }

  TmpLineBufferWkPtrs* getTmpLineBuffersForDataTable(const std::string& data_table_name);
  TmpLineBufferWkPtrs& createTmpLineBuffersForDataTable(
      const std::string& data_table_name);

  TmpPolyBufferWkPtrs* getTmpPolyBuffersForDataTable(const std::string& data_table_name);
  TmpPolyBufferWkPtrs& createTmpPolyBuffersForDataTable(
      const std::string& data_table_name);
  void createPolyDrawBatchInfoForDataTable(const std::string& data_table_name,
                                           PolyDrawBatchInfoUqPtr&& poly_draw_batch_info);

  bool hasPolyDrawBatchInfoForDataTable(const std::string& data_table_name);
  PolyDrawBatchInfoUqPtr extractPolyDrawBatchInfoForDataTable(
      const std::string& data_table_name);
  void releaseLineAndPolyBuffers();

  void clearQueryOutputBuffer();

 private:
  gfx::DeviceContextUqPtr device_ctx_;
  std::unique_ptr<gfx::InteropBufferManager> interop_buffer_mgr_;

  QueryVertexBufferShPtr query_result_buffer_;

  QueryFramebufferUqPtr ms_framebuffer_;
  QueryFramebufferUqPtr aa_framebuffer_;
  QueryIdMapPboPoolUqPtr id_pbo_pool_;

  std::array<gfx::resource_ptr<gfx::RenderPass>,
             static_cast<int>(CommonRenderPassType::kCount) * 2>
      common_render_passes_;

  gfx::resource_ptr<gfx::RenderPass> empty_renderpass_;
  gfx::resource_ptr<gfx::Framebuffer> empty_framebuffer_;

  std::array<gfx::resource_ptr<gfx::RenderPass>, 2> accum_render_passes_;

  std::unique_ptr<QueryBufferPool<QueryVertexBuffer>> vbo_buffer_pool_;
  std::unique_ptr<QueryBufferPool<QueryIndexBuffer>> ibo_buffer_pool_;
  std::unique_ptr<QueryBufferPool<QueryShaderStorageBuffer>> ssbo_buffer_pool_;
  std::unique_ptr<QueryBufferPool<QueryIndirectVbo>> indvbo_buffer_pool_;
  std::unique_ptr<QueryBufferPool<QueryIndirectIbo>> indibo_buffer_pool_;

  gfx::resource_ptr<gfx::Texture> accum_tx_array_;
  gfx::BufferWrapperUqPtr accum_extents_buffer_;
  std::unique_ptr<AccumExtentsPipelines> accum_extents_pipelines_;
  std::unique_ptr<AccumIdPassResources> accum_id_pass_resources_;

  std::unique_ptr<PPLLResources> ppll_resources_;

  // Support multi-layer rendering using buffer pool allocations by mapping the
  // data table name to the temporary buffer pointers and other data
  TmpPolyBufferWkPtrMap tmp_poly_buffer_wk_ptr_map_;
  TmpLineBufferWkPtrMap tmp_line_buffer_wk_ptr_map_;
  TmpPolyDrawBatchInfoMap tmp_poly_draw_batch_info_map_;

  std::unique_ptr<ClearQueryOutputBufferResources> clear_query_output_buffer_resources_;

  void clearResources();
  friend class GlobalRenderContext;
};

struct inorder {};
struct RootPerGpuDataId {
  using result_type = GpuId;
  result_type operator()(const RootPerGpuDataUqPtr& per_gpu_data) const {
    return per_gpu_data->getGpuId();
  }
};

using RootPerGpuDataMap = ::boost::multi_index_container<
    RootPerGpuDataUqPtr,  // NOTE: using a unique ptr here to avoid some of the const
                          // rules associated with multi-index containers
    ::boost::multi_index::indexed_by<
        // hashed on gpuId
        ::boost::multi_index::ordered_unique<RootPerGpuDataId>,
        ::boost::multi_index::random_access<::boost::multi_index::tag<inorder>>>>;

using RootPerGpuDataMap_in_order = RootPerGpuDataMap::index<inorder>::type;

class BasePerGpuData {
 public:
  explicit BasePerGpuData(RootPerGpuData& root_per_gpu_data)
      : root_per_gpu_data_{root_per_gpu_data} {}
  virtual ~BasePerGpuData() {
    // need to make active to properly destroy gpu resources
    // TODO(croot): uncomment this if we have GL resources at
    // this level (i.e. a framebuffer or a compositor per gpu)
    // TODO(croot): reset to previously active renderer?
    // makeActiveOnCurrentThread();
  }

  GpuId getGpuId() const;
  const RootPerGpuData& getRootPerGpuData() const { return root_per_gpu_data_; }
  RootPerGpuData& getRootPerGpuData() { return root_per_gpu_data_; }
  const gfx::DeviceContext& getDeviceContext() const;
  gfx::ResourceManager& getResourceManager() const;

  QueryIdMapPixelBufferWkPtr getInactiveIdMapPbo(uint32_t width, uint32_t height);
  void setIdMapPboInactive(QueryIdMapPixelBufferWkPtr& pbo);

 private:
  RootPerGpuData& root_per_gpu_data_;
};

}  // namespace QueryRenderer

ENABLE_BITMASK_OPS(::QueryRenderer::CommonRenderPassTypeBits);
