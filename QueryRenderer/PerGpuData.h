#ifndef QUERYRENDERER_PERGPUDATA_H_
#define QUERYRENDERER_PERGPUDATA_H_

#include "Interop/QueryBuffer.h"
#include "Interop/Types.h"
#include "Rendering/QueryAccumTxPool.h"
#include "Rendering/QueryBufferPool.h"
#include "Rendering/QueryIdMapPboPool.h"
#include "Rendering/QueryRenderSMAAPass.h"
#include "Rendering/Types.h"
#include "Types.h"

#include <GfxDriver/Types.h>

#include <boost/core/noncopyable.hpp>
#include <boost/multi_index/ordered_index.hpp>
#include <boost/multi_index/random_access_index.hpp>
#include <boost/multi_index/tag.hpp>
#include <boost/multi_index_container.hpp>

namespace QueryRenderer {

struct PolyBufferPtrs {
  QueryVertexBufferShPtr verts;
  QueryIndirectVboShPtr lineDrawStruct;
  QueryIndirectVboShPtr polyDrawStruct;
  QueryIndirectVboShPtr boundsDrawStruct;
  QueryShaderStorageBufferShPtr perRowData;
};

struct LineBufferPtrs {
  QueryResultVertexBufferShPtr verts;
  QueryResultIndexBufferShPtr indices;
  QueryResultShaderStorageBufferShPtr perRowData;
  QueryResultIndirectVboShPtr indirectVertexStruct;
  QueryResultIndirectIboShPtr indirectIndexStruct;
};

struct TmpPolyBufferWkPtrs {
  std::weak_ptr<QueryResultVertexBuffer> verts;
  std::weak_ptr<QueryResultIndirectVbo> lineDrawStruct;
  std::weak_ptr<QueryResultIndirectVbo> polyDrawStruct;
  std::weak_ptr<QueryResultIndirectVbo> boundsDrawStruct;
  std::weak_ptr<QueryResultShaderStorageBuffer> perRowData;
};

struct TmpLineBufferWkPtrs {
  std::weak_ptr<QueryResultVertexBuffer> verts;
  std::weak_ptr<QueryResultIndexBuffer> indices;
  std::weak_ptr<QueryResultShaderStorageBuffer> perRowData;
  std::weak_ptr<QueryResultIndirectVbo> indirectVertexStruct;
  std::weak_ptr<QueryResultIndirectIbo> indirectIndexStruct;
};

typedef std::unordered_map<std::string, TmpPolyBufferWkPtrs> TmpPolyBufferWkPtrMap;
typedef std::unordered_map<std::string, TmpLineBufferWkPtrs> TmpLineBufferWkPtrMap;
typedef std::unordered_map<std::string, RowsAndPolysPerRenderGroupUqPtr>
    TmpRowsAndPolysPerRenderGroupMap;

class RootPerGpuData : private boost::noncopyable {
 public:
  RootPerGpuData(::GfxDriver::DeviceContextUqPtr&& deviceContext,
                 ::GfxDriver::ShaderCompiler::ShaderManager& shaderMgr);
  ~RootPerGpuData();

  GpuId getGpuId() const;
  const ::GfxDriver::DeviceContext& getDeviceContext() const;
  ::GfxDriver::GL::GLResourceManager& getResourceManager() const;

  void resize(const uint32_t width,
              const uint32_t height,
              QueryRenderCompositor* compositorPtr,
              DistributedRenderBufferCompositor* distCompPtr);

  QueryResultVertexBuffer* getQueryResultBuffer() { return queryResultBufferPtr.get(); }
  QueryResultVertexBufferShPtr getQueryResultBufferShPtr() {
    return queryResultBufferPtr;
  }
  QueryFramebuffer* getRenderFramebuffer() { return msFramebufferPtr.get(); }
  QueryFramebuffer* getAntiAliasingFramebuffer() { return aaFramebufferPtr.get(); }

  QueryIdMapPboPoolUInt* getRowIdMapPboPool() { return pboPoolUIntPtr.get(); }
  QueryIdMapPixelBufferUIntWkPtr getInactiveRowIdMapPbo(uint32_t width, uint32_t height);
  void setRowIdMapPboInactive(QueryIdMapPixelBufferUIntWkPtr& pbo);

  QueryIdMapPboPoolInt* getTableIdMapPboPool() { return pboPoolIntPtr.get(); }
  QueryIdMapPixelBufferIntWkPtr getInactiveTableIdMapPbo(uint32_t width, uint32_t height);
  void setTableIdMapPboInactive(QueryIdMapPixelBufferIntWkPtr& pbo);

  bool hasAccumTxPool() const { return accumTxPoolPtr != nullptr; }
  QueryAccumTxPool& getAccumTxPool(QueryRenderCompositor* compositorPtr);

  QueryBufferPool<QueryResultVertexBuffer>& getVboBufferPool() {
    CHECK(vboBufferPoolPtr);
    return *vboBufferPoolPtr;
  }
  QueryBufferPool<QueryResultIndexBuffer>& getIboBufferPool() {
    CHECK(iboBufferPoolPtr);
    return *iboBufferPoolPtr;
  }
  QueryBufferPool<QueryResultShaderStorageBuffer>& getSsboBufferPool() {
    CHECK(ssboBufferPoolPtr);
    return *ssboBufferPoolPtr;
  }
  QueryBufferPool<QueryResultIndirectVbo>& getIndVboBufferPool() {
    CHECK(indvboBufferPoolPtr);
    return *indvboBufferPoolPtr;
  }
  QueryBufferPool<QueryResultIndirectIbo>& getIndIboBufferPool() {
    CHECK(indiboBufferPoolPtr);
    return *indiboBufferPoolPtr;
  }

  QueryRenderSMAAPass* getSMAAPassPtr() const { return smaaPassPtr.get(); }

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
  GfxDriver::DeviceContextUqPtr deviceContextPtr;
  GfxDriver::ShaderCompiler::ShaderManager& _shaderMgr;
  QueryResultVertexBufferShPtr queryResultBufferPtr;

  // TODO(croot): make a pool of framebuffers?
  // This would be necessary if we ever support asynchronous
  // queries, even partially (i.e. the cuda part of the query
  // may be serialized, but the render part could run asynchronously.)
  QueryFramebufferUqPtr msFramebufferPtr;
  QueryFramebufferUqPtr aaFramebufferPtr;
  QueryIdMapPboPoolUIntUqPtr pboPoolUIntPtr;
  QueryIdMapPboPoolIntUqPtr pboPoolIntPtr;
  QueryAccumTxPoolUqPtr accumTxPoolPtr;

  std::unique_ptr<QueryBufferPool<QueryResultVertexBuffer>> vboBufferPoolPtr;
  std::unique_ptr<QueryBufferPool<QueryResultIndexBuffer>> iboBufferPoolPtr;
  std::unique_ptr<QueryBufferPool<QueryResultShaderStorageBuffer>> ssboBufferPoolPtr;
  std::unique_ptr<QueryBufferPool<QueryResultIndirectVbo>> indvboBufferPoolPtr;
  std::unique_ptr<QueryBufferPool<QueryResultIndirectIbo>> indiboBufferPoolPtr;

  // Support multi-layer rendering using buffer pool allocations by mapping the
  // data table name to the temporary buffer pointers and other data
  TmpPolyBufferWkPtrMap _tmpPolyBufferWkPtrMap;
  TmpLineBufferWkPtrMap _tmpLineBufferWkPtrMap;
  TmpRowsAndPolysPerRenderGroupMap _tmpRowsAndPolysPerRenderGroupMap;

  QueryRenderSMAAPassUqPtr smaaPassPtr;

  void _clearResources();
  friend class RootCache;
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
  const ::GfxDriver::DeviceContext& getDeviceContext() const;
  ::GfxDriver::GL::GLResourceManager& getResourceManager() const;

  virtual void resize(const uint32_t width,
                      const uint32_t height,
                      QueryRenderCompositor* compositor_ptr,
                      DistributedRenderBufferCompositor* dist_comp_ptr);

  QueryFramebuffer* getRenderFramebuffer() const;
  QueryFramebuffer* getAntiAliasingFramebuffer() const;

  QueryIdMapPixelBufferUIntWkPtr getInactiveRowIdMapPbo(uint32_t width, uint32_t height);
  void setRowIdMapPboInactive(QueryIdMapPixelBufferUIntWkPtr& pbo);

  QueryIdMapPixelBufferIntWkPtr getInactiveTableIdMapPbo(uint32_t width, uint32_t height);
  void setTableIdMapPboInactive(QueryIdMapPixelBufferIntWkPtr& pbo);

  bool hasAccumTxPool() const;
  QueryAccumTxPool& getAccumTxPool(QueryRenderCompositor* compositor_ptr);

 private:
  RootPerGpuData& rootPerGpuData;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_PERGPUDATA_H_
