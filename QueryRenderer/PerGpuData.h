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
#include "QueryRenderer/Interop/QueryBuffer.h"
#include "QueryRenderer/Interop/Types.h"
#include "QueryRenderer/Rendering/QueryAccumTxPool.h"
#include "QueryRenderer/Rendering/QueryBufferPool.h"
#include "QueryRenderer/Rendering/QueryIdMapPboPool.h"
#include "QueryRenderer/Rendering/Types.h"
#include "QueryRenderer/Types.h"

namespace QueryRenderer {

struct PolyBufferPtrs {
  QueryVertexBufferShPtr verts;
  QueryIndirectVboShPtr line_draw_struct;
  QueryIndirectVboShPtr poly_draw_struct;
  QueryIndirectVboShPtr bounds_draw_struct;
  QueryShaderStorageBufferShPtr per_row_data;
};

struct LineBufferPtrs {
  QueryVertexBufferShPtr verts;
  QueryIndexBufferShPtr indices;
  QueryShaderStorageBufferShPtr per_row_data;
  QueryIndirectVboShPtr indirectVertexStruct;
  QueryIndirectIboShPtr indirectIndexStruct;
};

struct TmpPolyBufferWkPtrs {
  std::weak_ptr<QueryVertexBuffer> verts;
  std::weak_ptr<QueryIndirectVbo> line_draw_struct;
  std::weak_ptr<QueryIndirectVbo> poly_draw_struct;
  std::weak_ptr<QueryIndirectVbo> bounds_draw_struct;
  std::weak_ptr<QueryShaderStorageBuffer> per_row_data;
};

struct TmpLineBufferWkPtrs {
  std::weak_ptr<QueryVertexBuffer> verts;
  std::weak_ptr<QueryIndexBuffer> indices;
  std::weak_ptr<QueryShaderStorageBuffer> per_row_data;
  std::weak_ptr<QueryIndirectVbo> indirectVertexStruct;
  std::weak_ptr<QueryIndirectIbo> indirectIndexStruct;
};

using TmpPolyBufferWkPtrMap = std::unordered_map<std::string, TmpPolyBufferWkPtrs>;
using TmpLineBufferWkPtrMap = std::unordered_map<std::string, TmpLineBufferWkPtrs>;
using TmpRowsAndPolysPerRenderGroupMap =
    std::unordered_map<std::string, RowsAndPolysPerRenderGroupUqPtr>;

struct AccumExtentsPipelines {
  enum Index { kSingle, kArray, kCount };
  gfx::MaterialUqPtr extentsMaterials[kCount];
  gfx::MaterialUqPtr stdDevMaterials[kCount];

  gfx::PipelineDescriptorUqPtr extentsPipelineDesc;
  gfx::PipelineDescriptorUqPtr stdDevPipelineDesc;

  gfx::resource_ptr<gfx::Pipeline> extentsPipelines[kCount];
  gfx::resource_ptr<gfx::Pipeline> stdDevPipelines[kCount];

  void destroyPipelines(gfx::ResourceManager& resource_manager);
};

// CommonRenderPassType
// Single subpass except kDepthStencilThenColor which is 2 subpasses:
//  subpass 0 = DepthStencil only
//  subpass 1 = All attachments (Vulkan TODO: special treatment of depth/stencil?)
enum class CommonRenderPassType {
  kAllAttachments,
  kColorOnly,
  kDepthStencilThenAll,
  kCount
};

class RootPerGpuData : private boost::noncopyable {
 public:
  RootPerGpuData(gfx::DeviceContextUqPtr&& deviceContext);
  ~RootPerGpuData();

  GpuId getGpuId() const;
  const gfx::DeviceContext& getDeviceContext() const;
  gfx::ResourceManager& getResourceManager() const;
  gfx::CommandList& getCommandList() const;

  void prepareRenderTargets(uint32_t width, uint32_t height);

  QueryVertexBuffer* getQueryResultBuffer() { return queryResultBufferPtr.get(); }
  QueryVertexBufferShPtr getQueryResultBufferShPtr() { return queryResultBufferPtr; }
  QueryFramebuffer* getRenderFramebuffer() { return msFramebufferPtr.get(); }
  QueryFramebuffer* getAntiAliasingFramebuffer() { return aaFramebufferPtr.get(); }

  gfx::RenderPass& getCommonRenderPass(CommonRenderPassType type) const;

  QueryIdMapPboPoolUInt* getRowIdMapPboPool() { return pboPoolUIntPtr.get(); }
  QueryIdMapPixelBufferUIntWkPtr getInactiveRowIdMapPbo(uint32_t width, uint32_t height);
  void setRowIdMapPboInactive(QueryIdMapPixelBufferUIntWkPtr& pbo);

  QueryIdMapPboPoolInt* getTableIdMapPboPool() { return pboPoolIntPtr.get(); }
  QueryIdMapPixelBufferIntWkPtr getInactiveTableIdMapPbo(uint32_t width, uint32_t height);
  void setTableIdMapPboInactive(QueryIdMapPixelBufferIntWkPtr& pbo);

  bool hasAccumTxPool() const { return accumTxPoolPtr != nullptr; }
  QueryAccumTxPool& getAccumTxPool();

  QueryBufferPool<QueryVertexBuffer>& getVboBufferPool() {
    CHECK(vboBufferPoolPtr);
    return *vboBufferPoolPtr;
  }
  QueryBufferPool<QueryIndexBuffer>& getIboBufferPool() {
    CHECK(iboBufferPoolPtr);
    return *iboBufferPoolPtr;
  }
  QueryBufferPool<QueryShaderStorageBuffer>& getSsboBufferPool() {
    CHECK(ssboBufferPoolPtr);
    return *ssboBufferPoolPtr;
  }
  QueryBufferPool<QueryIndirectVbo>& getIndVboBufferPool() {
    CHECK(indvboBufferPoolPtr);
    return *indvboBufferPoolPtr;
  }
  QueryBufferPool<QueryIndirectIbo>& getIndIboBufferPool() {
    CHECK(indiboBufferPoolPtr);
    return *indiboBufferPoolPtr;
  }

  const AccumExtentsPipelines& getAccumExtentsPipelines() const {
    CHECK(accumExtentsPipelinesPtr);
    return *accumExtentsPipelinesPtr;
  }

  TmpLineBufferWkPtrs* getTmpLineBuffersForDataTable(const std::string& data_table_name);
  TmpLineBufferWkPtrs& createTmpLineBuffersForDataTable(
      const std::string& data_table_name);

  TmpPolyBufferWkPtrs* getTmpPolyBuffersForDataTable(const std::string& data_table_name);
  TmpPolyBufferWkPtrs& createTmpPolyBuffersForDataTable(
      const std::string& data_table_name);
  void createRowsAndPolysPerRenderGroupForDataTable(
      const std::string& data_table_name,
      RowsAndPolysPerRenderGroupUqPtr&& rowsAndPolysPerRenderGroup);

  bool hasRowsAndPolysPerRenderGroupForDataTable(const std::string& data_table_name);
  RowsAndPolysPerRenderGroupUqPtr extractRowsAndPolysPerRenderGroupForDataTable(
      const std::string& data_table_name);
  void releaseLineAndPolyBuffers();

 private:
  gfx::DeviceContextUqPtr deviceContextPtr;
  QueryVertexBufferShPtr queryResultBufferPtr;

  // TODO(croot): make a pool of framebuffers?
  // This would be necessary if we ever support asynchronous
  // queries, even partially (i.e. the cuda part of the query
  // may be serialized, but the render part could run asynchronously.)
  QueryFramebufferUqPtr msFramebufferPtr;
  QueryFramebufferUqPtr aaFramebufferPtr;
  QueryIdMapPboPoolUIntUqPtr pboPoolUIntPtr;
  QueryIdMapPboPoolIntUqPtr pboPoolIntPtr;
  QueryAccumTxPoolUqPtr accumTxPoolPtr;

  std::array<gfx::resource_ptr<gfx::RenderPass>,
             static_cast<int>(CommonRenderPassType::kCount)>
      commonRenderPasses;

  std::unique_ptr<QueryBufferPool<QueryVertexBuffer>> vboBufferPoolPtr;
  std::unique_ptr<QueryBufferPool<QueryIndexBuffer>> iboBufferPoolPtr;
  std::unique_ptr<QueryBufferPool<QueryShaderStorageBuffer>> ssboBufferPoolPtr;
  std::unique_ptr<QueryBufferPool<QueryIndirectVbo>> indvboBufferPoolPtr;
  std::unique_ptr<QueryBufferPool<QueryIndirectIbo>> indiboBufferPoolPtr;

  std::unique_ptr<AccumExtentsPipelines> accumExtentsPipelinesPtr;

  // Support multi-layer rendering using buffer pool allocations by mapping the
  // data table name to the temporary buffer pointers and other data
  TmpPolyBufferWkPtrMap _tmpPolyBufferWkPtrMap;
  TmpLineBufferWkPtrMap _tmpLineBufferWkPtrMap;
  TmpRowsAndPolysPerRenderGroupMap _tmpRowsAndPolysPerRenderGroupMap;

  void _clearResources();
  friend class GlobalRenderContext;
};

struct inorder {};
struct RootPerGpuDataId {
  using result_type = GpuId;
  result_type operator()(const RootPerGpuDataUqPtr& perGpuData) const {
    return perGpuData->getGpuId();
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
  explicit BasePerGpuData(RootPerGpuData& rootPerGpuData)
      : rootPerGpuData(rootPerGpuData) {}
  virtual ~BasePerGpuData() {
    // need to make active to properly destroy gpu resources
    // TODO(croot): uncomment this if we have GL resources at
    // this level (i.e. a framebuffer or a compositor per gpu)
    // TODO(croot): reset to previously active renderer?
    // makeActiveOnCurrentThread();
  }

  GpuId getGpuId() const;
  const RootPerGpuData& getRootPerGpuData() const { return rootPerGpuData; }
  RootPerGpuData& getRootPerGpuData() { return rootPerGpuData; }
  const gfx::DeviceContext& getDeviceContext() const;
  gfx::ResourceManager& getResourceManager() const;

  QueryIdMapPixelBufferUIntWkPtr getInactiveRowIdMapPbo(uint32_t width, uint32_t height);
  void setRowIdMapPboInactive(QueryIdMapPixelBufferUIntWkPtr& pbo);

  QueryIdMapPixelBufferIntWkPtr getInactiveTableIdMapPbo(uint32_t width, uint32_t height);
  void setTableIdMapPboInactive(QueryIdMapPixelBufferIntWkPtr& pbo);

  bool hasAccumTxPool() const;
  QueryAccumTxPool& getAccumTxPool();

 private:
  RootPerGpuData& rootPerGpuData;
};

}  // namespace QueryRenderer
