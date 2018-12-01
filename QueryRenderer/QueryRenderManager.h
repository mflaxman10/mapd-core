#ifndef QUERYRENDERER_QUERYRENDERMANAGER_H_
#define QUERYRENDERER_QUERYRENDERMANAGER_H_

#include <CudaMgr/CudaMgr.h>
#include <GfxDriver/ShaderCompiler/Types.h>
#include <GfxDriver/Types.h>

#include "PngData.h"
#include "RenderSession.h"
#include "RootCache.h"
#include "Types.h"

#include <boost/multi_index/composite_key.hpp>

class Executor;
class RenderInfo;
class LeafAggregator;

namespace QueryRenderer {

class RenderCmdQueue;

class QueryRenderManager {
 public:
  static const int16_t AGGREGATOR_NODE_IDX;
  static const int64_t NON_DISTRIBUTED_NODE_IDX;

  QueryRenderManager(CudaMgr_Namespace::CudaMgr* cudaMgr,
                     int numGpus = -1,
                     int startGpu = 0,
                     const size_t renderMemBytes = 500000,
                     const size_t renderPolyCacheBytes = 300000,
                     const size_t renderCacheLimit = 500,
                     const size_t numSamples = 1);

  ~QueryRenderManager();

  GpuId getStartGpuId() const;
  const CudaMgr_Namespace::CudaMgr* getCudaMgr() const { return _cudaMgr; }

  bool hasSessionId(const SessionId& session_id) const;
  bool hasRenderSession(const RenderSession& render_session) const;

  void addRenderSession(const std::shared_ptr<const RenderSession> render_session,
                        bool doHitTest = false,
                        bool doDepthTest = false);

  void removeRenderSession(const RenderSession& render_session);

  // Removes all widgets/sessions for a particular session id.
  void removeSessionId(const SessionId& session_id);

  void setActiveRenderSession(const RenderSession& render_session);

  size_t getNumGpus() const;
  std::vector<GpuId> getAllGpuIds() const;
  RootPerGpuDataMap* getPerGpuData() { return _gpuCache->perGpuData.get(); }

  size_t getRenderMemorySizeInBytes() const {
    CHECK(_gpuCache);
    return _gpuCache->renderMemBytes;
  }

  CudaHandle getCudaHandle(size_t gpuIdx);
  void setCudaHandleUsedBytes(size_t gpuIdx,
                              size_t numUsedBytes,
                              const QueryDataLayoutShPtr& vertLayoutPtr);

  // Cuda-disabled Rendering
  void resetQueryResultVertexBuffer(const size_t gpuIdx);
  void bufferVboData(int8_t* data,
                     const size_t numDataBytes,
                     const size_t vboBufferOffset,
                     const size_t gpuIdx);

  void setRenderBufferDataLayout(const size_t gpuIdx,
                                 const size_t offsetBytes,
                                 const size_t numUsedBytes,
                                 const QueryDataLayoutShPtr& vertLayoutPtr);

  int getUniformBufferAlignmentBytes(const size_t gpuIdx) const;
  int getShaderStorageBufferAlignmentBytes(const size_t gpuIdx) const;

  //
  // cached polys
  //

  bool hasPolyTableGpuCache(const std::string& polyTableName, const size_t gpuIdx) const;
  bool hasPolyTableGpuCache(const std::string& polyTableName,
                            const std::string& sqlStr) const;
  bool hasPolyTableGpuCache(const std::string& polyTableName,
                            const std::string& sqlStr,
                            const size_t gpuIdx) const;
  int getPolyTableCacheGpuIdx(const std::string& polyTableName);
  PolyTableByteData getPolyTableCacheByteInfo(const std::string& polyTableName,
                                              const std::string& queryStr,
                                              const size_t gpuIdx) const;
  PolyTableDataInfo getPolyTableCacheDataInfo(const std::string& polyTableName,
                                              const std::string& queryStr,
                                              const size_t gpuIdx) const;
  PolyTableLayoutInfo getPolyTableCacheLayoutInfo(const std::string& polyTableName,
                                                  const std::string& queryStr) const;
  void createPolyTableCache(const std::string& polyTableName,
                            const std::string& queryStr,
                            const std::shared_ptr<ResultSet>& queryResults,
                            const std::shared_ptr<RowSetMemoryOwner>& rowSetMemOwner,
                            const bool couldRunInSitu,
                            const size_t gpuIdx,
                            const PolyTableByteData& initTableData,
                            const QueryDataLayoutShPtr& vertLayoutPtr);
  void updatePolyTableCache(const std::string& polyTableName,
                            const std::string& queryStr,
                            const std::shared_ptr<ResultSet>& queryResults,
                            const std::shared_ptr<RowSetMemoryOwner>& rowSetMemOwner,
                            const bool couldRunInSitu,
                            const size_t gpuIdx,
                            const PolyTableByteData& initTableData,
                            const QueryDataLayoutShPtr& vertLayoutPtr);
  void deletePolyTableCache(const std::string& polyTableName,
                            const std::string& queryStr = "");
  void deleteAllPolyTableCaches();

  // data for poly draw that is added to the cache after creation
  void setPolyTableCacheRowsAndPolysPerRenderGroup(
      const std::string& polyTableName,
      const std::string& queryStr,
      const size_t gpuIdx,
      const RowsAndPolysPerRenderGroup& RowsAndPolysPerRenderGroup);
  void setPolyTableCacheFirstVertPerRow(const std::string& polyTableName,
                                        const size_t gpuIdx,
                                        FirstVertPerRow&& firstVertPerRowMoved);

  // accessor for some of that data (the other is pulled by the mark directly)
  const FirstVertPerRow& getPolyTableCacheFirstVertPerRow(
      const std::string& polyTableName,
      const size_t gpuIdx) const;

  // switch poly cache to GL mode for rendering
  void releasePolyTableCacheForRendering(const std::string& polyTableName,
                                         const std::string& queryStr,
                                         const size_t gpuIdx,
                                         const QueryDataLayoutShPtr& ssboLayoutPtr);

  // push the cached vertex buffer
  void bufferPolyTableCacheVertexData(const std::string& polyTableName,
                                      const std::string& queryStr,
                                      const size_t gpuIdx,
                                      const std::vector<double>& verts,
                                      const ssize_t numVertexDataBytes);

  // push the cached indirect draw buffers
  void bufferPolyTableCacheDrawData(
      const std::string& polyTableName,
      const std::string& queryStr,
      const size_t gpuIdx,
      const std::vector<::GfxDriver::GL::IndirectDrawVertexData>& lineDrawData,
      const std::vector<::GfxDriver::GL::IndirectDrawVertexData>& polyDrawData,
      const std::vector<::GfxDriver::GL::IndirectDrawVertexData>& boundsDrawData,
      const PolyTableByteData& polyByteData);

  // push the cached SSBO
  void bufferPolyTableCachePerRowData(const std::string& polyTableName,
                                      const std::string& queryStr,
                                      const size_t gpuIdx,
                                      const std::unique_ptr<char[]>& perRowData,
                                      const ssize_t numPerRowDataBytes);

  //
  // in-situ polys
  //

  // create in-situ poly buffers
  // @TODO does this still need the table name for per-table buffer pooling?
  PolyBufferPtrs createPolyTableInSituBuffers(const std::string& polyTableName,
                                              const size_t gpuIdx,
                                              const PolyTableByteData& initTableData);

  // switch buffers to CUDA mode for Thrust population
  PolyCudaHandles getPolyTableInSituBuffersCudaHandles(const PolyBufferPtrs& buffers,
                                                       const size_t gpuIdx);

  // data for poly draw that is added after buffer creation
  void setPolyTableInSituBuffersRowsAndPolysPerRenderGroup(
      const std::string& polyTableName,
      const size_t gpuIdx,
      const RowsAndPolysPerRenderGroup& RowsAndPolysPerRenderGroup);

  // release in-situ poly buffers for rendering (INCOMPLETE)
  void releasePolyTableInSituBuffersForRendering(
      const PolyBufferPtrs& buffers,
      const size_t gpuIdx,
      const QueryDataLayoutShPtr& vertLayoutPtr,
      const QueryDataLayoutShPtr& ssboLayoutPtr);

  //
  // cached lines
  //

  void bufferLineData(
      const std::string& vega_data_table_name,
      const std::vector<::QueryRenderer::SqlQueryLineJSONParser::LineDrawBufferData>&
          lineDrawBufferDataVec,
      const ::QueryRenderer::QueryDataLayout::LayoutType& vertex_layout,
      const std::unique_ptr<char[]>& renderQueryResultData,
      const size_t numRenderDataBytes,
      const ::QueryRenderer::LineTableByteData& lineByteData,
      const std::vector<::GfxDriver::GL::IndirectDrawVertexData>& indvboData,
      const std::vector<::GfxDriver::GL::IndirectDrawIndexData>& indiboData,
      const QueryDataLayoutShPtr& ssboLayoutPtr,
      const QueryDataLayoutShPtr& vertLayoutPtr,
      const bool use_index_buffer,
      const size_t bytesPerRow,
      const size_t gpuIdx);

  //
  // in-situ lines
  //

  // create in-situ poly buffers
  // @TODO does this still need the table name for per-table buffer pooling?
  LineBufferPtrs createLineTableInSituBuffers(const std::string& lineTableName,
                                              const size_t gpuIdx,
                                              const LineTableByteData& initTableData);

  // switch buffers to CUDA mode for Thrust population
  LineCudaHandles getLineTableInSituBuffersCudaHandles(const LineBufferPtrs& buffers,
                                                       const size_t gpuIdx);

  // release in-situ line buffers for rendering (INCOMPLETE)
  void releaseLineTableInSituBuffersForRendering(
      const LineBufferPtrs& buffers,
      const size_t gpuIdx,
      const QueryDataLayoutShPtr& vertLayoutPtr,
      const QueryDataLayoutShPtr& ssboLayoutPtr);

  /* Deprecated render API */
  void configureRender(const std::shared_ptr<rapidjson::Document>& jsonDocumentPtr,
                       Executor* executor = nullptr);
  void render();
  RawRenderData renderAndGetPixelData();
  PngData renderToPng(const int compressionLevel = -1);

  /* Updated render API */
  RenderRequestInfo runCustomRenderRequest(
      const std::string& jsonStr,
      Executor* executor,
      RenderInfo* renderInfo,
      QueryParseCB queryParseFunc,
      QueryExecCB queryExecFunc,
      QueryRenderCB queryRenderFunc,
      const bool doHitTest = false,
      const bool doDepthTest = false,
      const int16_t nodeIdx = NON_DISTRIBUTED_NODE_IDX);

  RenderRequestInfo runPixelDataRenderRequest(const int16_t node_idx,
                                              const std::string& jsonStr,
                                              Executor* executor,
                                              RenderInfo* renderInfo,
                                              QueryParseCB queryParseFunc,
                                              QueryExecCB queryExecFunc,
                                              const bool doHitTest = false,
                                              const bool doDepthTest = false);

  RenderRequestInfo runRenderRequest(const std::string& jsonStr,
                                     Executor* executor,
                                     RenderInfo* renderInfo,
                                     QueryParseCB queryParseFunc,
                                     QueryExecCB queryExecFunc,
                                     int compressionLevel = -1,
                                     const bool doHitTest = false,
                                     const bool doDepthTest = false);

  PngData compositeRenderDataToPng(
      const std::shared_ptr<const RenderSession> render_session,
      const std::string& jsonStr,
      const std::vector<RawRenderData>& buffers,
      const int compressionLevel = -1);
  std::string getVegaMetaData(const RenderSession& render_session) const;

  // get the id at a specific pixel
  std::tuple<int32_t, int64_t, std::string, int16_t> getIdAt(size_t x,
                                                             size_t y,
                                                             size_t pixelRadius = 0);

  bool isPolyQueryCache(const TableId tableId) const;
  std::string getQueryForQueryCache(const TableId tableId) const;
  const DBTableInfo& getPrimaryQueryCacheTableInfoRef(const TableId tableId) const;
  std::tuple<const ResultSet*, const std::vector<TargetMetaInfo>*, bool>
  getQueryCacheResults(const TableId tableId,
                       const ResultSet::GeoReturnType geo_return_type) const;

  bool supportsInt64() { return _gpuCache->useInt64; }

  /**
   * Utility functions to clear gpu/cpu memory as much as possible
   */
  void clearGpuMemory();
  void clearCpuMemory();

 private:
  struct SessionIdTag {};
  struct RenderSessionTag {};
  struct LastRenderTimeTag {};

  struct RenderSessionInfo {
    const std::shared_ptr<const RenderSession> render_session;
    QueryRendererUqPtr renderer;
    std::chrono::milliseconds lastRenderTime;

    const RenderSession& getRenderSession() const { return *render_session; }
    SessionId getSessionId() const { return render_session->getSessionId(); }
    WidgetId getWidgetId() const { return render_session->getWidgetId(); }

    RenderSessionInfo(std::shared_ptr<const RenderSession> in_render_session,
                      QueryRenderer* newRenderer);
  };

  struct ChangeLastRenderTime {
    ChangeLastRenderTime();
    void operator()(RenderSessionInfo& sd);

   private:
    std::chrono::milliseconds new_time;
  };

  typedef ::boost::multi_index_container<
      RenderSessionInfo,
      ::boost::multi_index::indexed_by<
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::tag<RenderSessionTag>,
              ::boost::multi_index::const_mem_fun<RenderSessionInfo,
                                                  const RenderSession&,
                                                  &RenderSessionInfo::getRenderSession>>,

          ::boost::multi_index::ordered_non_unique<
              ::boost::multi_index::tag<SessionIdTag>,
              ::boost::multi_index::const_mem_fun<RenderSessionInfo,
                                                  SessionId,
                                                  &RenderSessionInfo::getSessionId>>,

          ::boost::multi_index::sequenced<::boost::multi_index::tag<LastRenderTimeTag>>>>
      RendererMap;

  typedef RendererMap::index<SessionIdTag>::type RendererMap_by_UserId;
  typedef RendererMap::index<LastRenderTimeTag>::type RendererMap_by_LastRenderTime;

  CudaMgr_Namespace::CudaMgr* _cudaMgr;
  std::unique_ptr<RenderCmdQueue> _rndrCmdQueue;
  ::GfxDriver::DriverInstanceShPtr _gfxDriverPtr;
  ::GfxDriver::ShaderCompiler::BuilderShPtr _shaderBuilderPtr;

  RootCacheShPtr _gpuCache;
  mutable RendererMap _rendererMap;
  mutable RendererMap::iterator _activeItr;
  mutable std::mutex _renderMtx, _bufferMtx, _polyMtx, _lineMtx;
  const size_t _renderCacheLimit;

#ifdef HAVE_VULKAN
  // Temporary dual driver for Vulkan development
  ::GfxDriver::DriverInstanceShPtr _vkDriverPtr;
  ::GfxDriver::ShaderCompiler::BuilderShPtr _vkShaderBuilderPtr;
  void _initVulkanDriver();
  void _destroyVulkanDriver();
#endif

  void _initGpuRsrcMgr();
  void _resetQueryResultBuffers() noexcept;

  void _setCudaContext(const size_t gpuIdx) const;

  static const std::chrono::milliseconds maxWidgetIdleTime;
  void _clearActiveRenderSession();
  void _purgeUnusedRenderSessionsInternal() const;
  void _updateActiveLastRenderTime() const;

  bool _hasSessionIdInternal(const SessionId& session_id) const;
  bool _hasRenderSessionInternal(const RenderSession& render_session) const;
  void _addRenderSessionInternal(std::shared_ptr<const RenderSession> render_session,
                                 bool doHitTest = false,
                                 bool doDepthTest = false);
  void _removeRenderSessionInternal(const RenderSession& render_session);
  void _removeSessionIdInternal(const SessionId& session_id);
  void _setActiveRenderSessionInternal(const RenderSession& render_session) const;
  void _configureRenderInternal(
      const std::shared_ptr<rapidjson::Document>& jsonDocumentPtr);
  void _configureRenderInternal(const std::string& jsonDocumentStr);
  void _renderInternal();
  PngData _renderToPngInternal(int compressionLevel = -1);

  void _executeVegaParse(const std::string& jsonStr,
                         RenderInfo* renderInfo,
                         std::shared_ptr<RenderQueryExecuteTimer>& renderTimerPtr);

  void _applyProjectionTransform();

  RenderRequestInfo _executeRender(
      const RenderSession& render_session,
      const std::shared_ptr<RenderQueryExecuteTimer>& renderTimerPtr,
      QueryRenderCB queryRenderFunc);

  void _cleanupDistributedRender(const RenderSession& render_session);
  void _setDistributedExecutionParamsInternal(
      const std::shared_ptr<const RenderSession> render_session,
      Executor* executor,
      QueryParseCB queryParseFunc,
      QueryExecCB queryExecFunc,
      std::shared_ptr<RenderQueryExecuteTimer>& renderTimerPtr,
      const int16_t nodeIdx,
      const bool doHitTest,
      const bool doDepthTest);
  void _executeDistributedParseInternal(
      const RenderSession& render_session,
      const std::string& jsonStr,
      RenderInfo* renderInfo,
      std::shared_ptr<RenderQueryExecuteTimer>& renderTimerPtr);
  AggDataMap _getDistributedMergeData(const RenderSession& render_session) const;
  void _setDistributedMergeData(const RenderSession& render_session,
                                const AggDataMap& mergedData);
  RenderRequestInfo _executeDistributedRenderInternal(
      const RenderSession& render_session,
      const std::shared_ptr<RenderQueryExecuteTimer>& renderTimerPtr);
  RenderRequestInfo _executeCustomDistributedRenderInternal(
      const RenderSession& render_session,
      QueryRenderCB queryRenderFunc,
      const std::shared_ptr<RenderQueryExecuteTimer>& renderTimerPtr);
  PngData _executeDistributedCompositeRenderInternal(
      const RenderSession& render_session,
      const std::string& jsonStr,
      const std::vector<RawRenderData>& buffers,
      const int compressionLevel = -1);
  std::string _getDistributedVegaMetaData(const RenderSession& render_session) const;

  friend class PendingRenderClosure;
  friend class ::LeafAggregator;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYRENDERMANAGER_H_
