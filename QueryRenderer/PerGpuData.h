#ifndef QUERYRENDERER_PERGPUDATA_H_
#define QUERYRENDERER_PERGPUDATA_H_

#include "Types.h"
#include "Rendering/Types.h"
#include "Rendering/QueryBufferPool.h"
#include "Interop/Types.h"
#include "Interop/QueryBuffer.h"

#include <Rendering/Types.h>
#include <Rendering/Renderer/GL/Types.h>

#include <boost/multi_index_container.hpp>
#include <boost/multi_index/random_access_index.hpp>
#include <boost/multi_index/ordered_index.hpp>
#include <boost/multi_index/tag.hpp>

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
typedef std::unordered_map<std::string, RowsAndPolysPerRenderGroup> TmpRowsAndPolysPerRenderGroupMap;

struct RootPerGpuData {
  GpuId gpuId;
  Rendering::WindowShPtr windowPtr;
  Rendering::RendererShPtr rendererPtr;
  QueryResultVertexBufferShPtr queryResultBufferPtr;

  // TODO(croot): make a pool of framebuffers?
  // This would be necessary if we ever support asynchronous
  // queries, even partially (i.e. the cuda part of the query
  // may be serialized, but the render part could run asynchronously.)
  QueryFramebufferShPtr msFramebufferPtr;
  QueryFramebufferShPtr aaFramebufferPtr;
  QueryIdMapPboPoolUIntShPtr pboPoolUIntPtr;
  QueryIdMapPboPoolIntShPtr pboPoolIntPtr;
  QueryAccumTxPoolShPtr accumTxPoolPtr;

  std::shared_ptr<QueryBufferPool<QueryResultVertexBuffer>> vboBufferPoolPtr;
  std::shared_ptr<QueryBufferPool<QueryResultIndexBuffer>> iboBufferPoolPtr;
  std::shared_ptr<QueryBufferPool<QueryResultShaderStorageBuffer>> ssboBufferPoolPtr;
  std::shared_ptr<QueryBufferPool<QueryResultIndirectVbo>> indvboBufferPoolPtr;
  std::shared_ptr<QueryBufferPool<QueryResultIndirectIbo>> indiboBufferPoolPtr;

  // Support multi-layer rendering using buffer pool allocations by mapping the
  // data table name to the temporary buffer pointers and other data
  TmpPolyBufferWkPtrMap _tmpPolyBufferWkPtrMap;
  TmpLineBufferWkPtrMap _tmpLineBufferWkPtrMap;
  TmpRowsAndPolysPerRenderGroupMap _tmpRowsAndPolysPerRenderGroupMap;

  QueryRenderSMAAPassShPtr smaaPassPtr;
  QueryRenderUnpremultiplyPassShPtr unpremultPassPtr;

  RootPerGpuData(GpuId gpuId);
  ~RootPerGpuData();

  void makeActiveOnCurrentThread() const;
  void makeInactive() const;

  ::Rendering::Renderer* getRenderer();
  ::Rendering::GL::GLRenderer* getGLRenderer();
  ::Rendering::GL::GLRendererShPtr getGLRendererShPtr();

  void resize(const size_t width,
              const size_t height,
              QueryRenderCompositorShPtr& compositorPtr,
              DistributedRenderBufferCompositorShPtr& distCompPtr);

  QueryFramebufferShPtr getRenderFramebuffer() { return msFramebufferPtr; }
  QueryFramebufferShPtr getAntiAliasingFramebuffer() { return aaFramebufferPtr; }

  QueryIdMapPboPoolUIntShPtr getRowIdMapPboPool() { return pboPoolUIntPtr; }
  QueryIdMapPixelBufferUIntWkPtr getInactiveRowIdMapPbo(size_t width, size_t height);
  void setRowIdMapPboInactive(QueryIdMapPixelBufferUIntWkPtr& pbo);

  QueryIdMapPboPoolIntShPtr getTableIdMapPboPool() { return pboPoolIntPtr; }
  QueryIdMapPixelBufferIntWkPtr getInactiveTableIdMapPbo(size_t width, size_t height);
  void setTableIdMapPboInactive(QueryIdMapPixelBufferIntWkPtr& pbo);

  bool hasAccumTxPool() const { return accumTxPoolPtr != nullptr; }
  QueryAccumTxPoolShPtr getAccumTxPool(QueryRenderCompositorShPtr& compositorPtr);

  QueryRenderSMAAPassShPtr getSMAAPassPtr() const { return smaaPassPtr; }
  QueryRenderUnpremultiplyPassShPtr getUnpremultPassPtr() const { return unpremultPassPtr; }

  void releaseLineAndPolyBuffers();

 private:
  friend struct RootCache;
};

struct inorder {};
struct RootPerGpuDataId {
  typedef GpuId result_type;
  result_type operator()(const RootPerGpuDataShPtr& perGpuData) const { return perGpuData->gpuId; }
};

typedef ::boost::multi_index_container<RootPerGpuDataShPtr,
                                       ::boost::multi_index::indexed_by<
                                           // hashed on gpuId
                                           ::boost::multi_index::ordered_unique<RootPerGpuDataId>,
                                           ::boost::multi_index::random_access<::boost::multi_index::tag<inorder>>>>
    RootPerGpuDataMap;

typedef RootPerGpuDataMap::index<inorder>::type RootPerGpuDataMap_in_order;

struct BasePerGpuData {
  RootPerGpuDataWkPtr rootPerGpuData;

  BasePerGpuData() : rootPerGpuData() {}
  explicit BasePerGpuData(const RootPerGpuDataShPtr& rootPerGpuData) : rootPerGpuData(rootPerGpuData) {}
  explicit BasePerGpuData(const BasePerGpuData& gpuData) : rootPerGpuData(gpuData.rootPerGpuData) {}
  explicit BasePerGpuData(BasePerGpuData&& data) noexcept : rootPerGpuData(std::move(data.rootPerGpuData)) {}
  virtual ~BasePerGpuData() {
    // need to make active to properly destroy gpu resources
    // TODO(croot): uncomment this if we have GL resources at
    // this level (i.e. a framebuffer or a compositor per gpu)
    // TODO(croot): reset to previously active renderer?
    // makeActiveOnCurrentThread();
  }

  GpuId getGpuId() const;
  RootPerGpuDataShPtr getRootPerGpuData() const { return rootPerGpuData.lock(); }

  void makeActiveOnCurrentThread() const;
  void makeInactive() const;

  ::Rendering::Renderer* getRenderer();
  ::Rendering::GL::GLRenderer* getGLRenderer();
  ::Rendering::GL::GLRendererShPtr getGLRendererShPtr();

  virtual void resize(size_t width,
                      size_t height,
                      QueryRenderCompositorShPtr& compositorPtr,
                      DistributedRenderBufferCompositorShPtr& distCompPtr);

  QueryFramebufferShPtr getRenderFramebuffer();
  QueryFramebufferShPtr getAntiAliasingFramebuffer();

  QueryIdMapPixelBufferUIntWkPtr getInactiveRowIdMapPbo(size_t width, size_t height);
  void setRowIdMapPboInactive(QueryIdMapPixelBufferUIntWkPtr& pbo);

  QueryIdMapPixelBufferIntWkPtr getInactiveTableIdMapPbo(size_t width, size_t height);
  void setTableIdMapPboInactive(QueryIdMapPixelBufferIntWkPtr& pbo);

  bool hasAccumTxPool() const;
  QueryAccumTxPoolShPtr getAccumTxPool(QueryRenderCompositorShPtr& compositorPtr);
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_PERGPUDATA_H_
