#ifndef QUERYRENDERER_QUERYRENDERMANAGER_H_
#define QUERYRENDERER_QUERYRENDERMANAGER_H_

#include "Types.h"
#include "Interop/Types.h"
#include "QueryDataLayout.h"
#include "Interop/QueryBuffer.h"
#include "Rendering/QueryRenderCompositor.h"
#include "Rendering/QueryIdMapPboPool.h"
#include "Rendering/ShaderCompiler/Types.h"
#include "PngData.h"
#include "RootCache.h"
#include <Rendering/Types.h>
#include <CudaMgr/CudaMgr.h>
#include <Catalog/TableDescriptor.h>

#include "rapidjson/document.h"

#include <unordered_map>
#include <map>
#include <utility>  // std::pair
#include <mutex>
#include <chrono>

#include <boost/multi_index/composite_key.hpp>
#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/sequenced_index.hpp>
#include <boost/multi_index/member.hpp>
#include <boost/multi_index/mem_fun.hpp>

class Executor;
class RenderInfo;
class LeafAggregator;

namespace QueryRenderer {

typedef std::pair<const std::string&, int> UserWidgetPair;

class QueryRenderManager {
 public:
  class RenderCmdQueue;
  class RenderCmdExecutor;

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

  bool hasUser(const std::string& userId) const;
  bool hasUserWidget(const std::string& userId, int widgetId) const;
  bool hasUserWidget(const UserWidgetPair& userWidgetPair) const;

  void addUserWidget(const std::string& userId, int widgetId, bool doHitTest = false, bool doDepthTest = false);
  void addUserWidget(const UserWidgetPair& userWidgetPair, bool doHitTest = false, bool doDepthTest = false);

  void removeUserWidget(const std::string& userId, int widgetId);
  void removeUserWidget(const UserWidgetPair& userWidgetPair);

  // Removes all widgets/sessions for a particular user id.
  void removeUser(const std::string& userId);

  void setActiveUserWidget(const std::string& userId, int widgetId);
  void setActiveUserWidget(const UserWidgetPair& userWidgetPair);

  size_t getNumGpus() const;
  std::vector<GpuId> getAllGpuIds() const;
  RootPerGpuDataMap* getPerGpuData() { return _gpuCache->perGpuData.get(); }

  size_t getRenderMemorySizeInBytes() const { return _renderMemBytes; }

  CudaHandle getCudaHandle(size_t gpuIdx);
  void setCudaHandleUsedBytes(size_t gpuIdx, size_t numUsedBytes, const QueryDataLayoutShPtr& vertLayoutPtr);

  // Cuda-disabled Rendering
  void resetQueryResultVertexBuffer(const size_t gpuIdx);
  void bufferVboData(int8_t* data, const size_t numDataBytes, const size_t vboBufferOffset, const size_t gpuIdx);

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
  bool hasPolyTableGpuCache(const std::string& polyTableName, const std::string& sqlStr) const;
  bool hasPolyTableGpuCache(const std::string& polyTableName, const std::string& sqlStr, const size_t gpuIdx) const;
  int getPolyTableCacheGpuIdx(const std::string& polyTableName);
  PolyTableByteData getPolyTableCacheByteInfo(const std::string& polyTableName,
                                              const std::string& queryStr,
                                              const size_t gpuIdx) const;
  PolyTableDataInfo getPolyTableCacheDataInfo(const std::string& polyTableName,
                                              const std::string& queryStr,
                                              const size_t gpuIdx) const;
  PolyTableLayoutInfo getPolyTableCacheLayoutInfo(const std::string& polyTableName, const std::string& queryStr) const;
  void createPolyTableCache(const std::string& polyTableName,
                            const std::string& queryStr,
                            const std::shared_ptr<ResultSet>& queryResults,
                            const std::shared_ptr<RowSetMemoryOwner>& rowSetMemOwner,
                            const size_t gpuIdx,
                            const PolyTableByteData& initTableData,
                            const QueryDataLayoutShPtr& vertLayoutPtr);
  void updatePolyTableCache(const std::string& polyTableName,
                            const std::string& queryStr,
                            const std::shared_ptr<ResultSet>& queryResults,
                            const std::shared_ptr<RowSetMemoryOwner>& rowSetMemOwner,
                            const size_t gpuIdx,
                            const PolyTableByteData& initTableData,
                            const QueryDataLayoutShPtr& vertLayoutPtr);
  void deletePolyTableCache(const std::string& polyTableName, const std::string& queryStr = "");
  void deleteAllPolyTableCaches();

  // data for poly draw that is added to the cache after creation
  void setPolyTableCacheRowsAndPolysPerRenderGroup(const std::string& polyTableName,
                                                   const std::string& queryStr,
                                                   const size_t gpuIdx,
                                                   const RowsAndPolysPerRenderGroup& RowsAndPolysPerRenderGroup);
  void setPolyTableCacheFirstVertPerRow(const std::string& polyTableName,
                                        const size_t gpuIdx,
                                        FirstVertPerRow&& firstVertPerRowMoved);

  // accessor for some of that data (the other is pulled by the mark directly)
  const FirstVertPerRow& getPolyTableCacheFirstVertPerRow(const std::string& polyTableName,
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
  void bufferPolyTableCacheDrawData(const std::string& polyTableName,
                                    const std::string& queryStr,
                                    const size_t gpuIdx,
                                    const std::vector<::Rendering::GL::Resources::IndirectDrawVertexData>& lineDrawData,
                                    const std::vector<::Rendering::GL::Resources::IndirectDrawVertexData>& polyDrawData,
                                    const std::vector<::Rendering::GL::Resources::IndirectDrawVertexData>& boundsDrawData,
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
  PolyCudaHandles getPolyTableInSituBuffersCudaHandles(const PolyBufferPtrs& buffers, const size_t gpuIdx);

  // data for poly draw that is added after buffer creation
  void setPolyTableInSituBuffersRowsAndPolysPerRenderGroup(const std::string& polyTableName,
                                                           const size_t gpuIdx,
                                                           const RowsAndPolysPerRenderGroup& RowsAndPolysPerRenderGroup);

  // release in-situ poly buffers for rendering (INCOMPLETE)
  void releasePolyTableInSituBuffersForRendering(const PolyBufferPtrs& buffers,
                                                 const size_t gpuIdx,
                                                 const QueryDataLayoutShPtr& vertLayoutPtr,
                                                 const QueryDataLayoutShPtr& ssboLayoutPtr);

  //
  // lines
  //

  void bufferLineData(
      const std::string& vega_data_table_name,
      const std::vector<::QueryRenderer::SqlQueryLineJSONParser::LineDrawBufferData>& lineDrawBufferDataVec,
      const ::QueryRenderer::QueryDataLayout::LayoutType& vertex_layout,
      const std::unique_ptr<char[]>& renderQueryResultData,
      const size_t numRenderDataBytes,
      const ::QueryRenderer::LineTableByteData& lineByteData,
      const std::vector<::Rendering::GL::Resources::IndirectDrawVertexData>& indvboData,
      const std::vector<::Rendering::GL::Resources::IndirectDrawIndexData>& indiboData,
      const QueryDataLayoutShPtr& ssboLayoutPtr,
      const QueryDataLayoutShPtr& vertLayoutPtr,
      const bool use_index_buffer,
      const size_t bytesPerRow,
      const size_t gpuIdx);

  /* Deprecated render API */
  void configureRender(const std::shared_ptr<rapidjson::Document>& jsonDocumentPtr, Executor* executor = nullptr);
  void render();
  RawRenderData renderAndGetPixelData();
  PngData renderToPng(const int compressionLevel = -1);

  /* Updated render API */
  RenderRequestInfo runCustomRenderRequest(const std::string& userId,
                                           const int widgetId,
                                           const std::string& jsonStr,
                                           Executor* executor,
                                           RenderInfo* renderInfo,
                                           QueryParseCB queryParseFunc,
                                           QueryExecCB queryExecFunc,
                                           QueryRenderCB queryRenderFunc,
                                           const bool doHitTest = false,
                                           const bool doDepthTest = false,
                                           const int16_t nodeIdx = NON_DISTRIBUTED_NODE_IDX);

  RenderRequestInfo runCustomRenderRequest(const UserWidgetPair& userWidgetPair,
                                           const std::string& jsonStr,
                                           Executor* executor,
                                           RenderInfo* renderInfo,
                                           QueryParseCB queryParseFunc,
                                           QueryExecCB queryExecFunc,
                                           QueryRenderCB queryRenderFunc,
                                           const bool doHitTest = false,
                                           const bool doDepthTest = false,
                                           const int16_t nodeIdx = NON_DISTRIBUTED_NODE_IDX);

  RenderRequestInfo runPixelDataRenderRequest(const std::string& userId,
                                              const int widgetId,
                                              const int16_t nodeIdx,
                                              const std::string& jsonStr,
                                              Executor* executor,
                                              RenderInfo* renderInfo,
                                              QueryParseCB queryParseFunc,
                                              QueryExecCB queryExecFunc,
                                              const bool doHitTest = false,
                                              const bool doDepthTest = false);

  RenderRequestInfo runPixelDataRenderRequest(const UserWidgetPair& userWidgetPair,
                                              const int16_t node_idx,
                                              const std::string& jsonStr,
                                              Executor* executor,
                                              RenderInfo* renderInfo,
                                              QueryParseCB queryParseFunc,
                                              QueryExecCB queryExecFunc,
                                              const bool doHitTest = false,
                                              const bool doDepthTest = false);

  RenderRequestInfo runRenderRequest(const std::string& userId,
                                     const int widgetId,
                                     const std::string& jsonStr,
                                     Executor* executor,
                                     RenderInfo* renderInfo,
                                     QueryParseCB queryParseFunc,
                                     QueryExecCB queryExecFunc,
                                     int compressionLevel = -1,
                                     const bool doHitTest = false,
                                     const bool doDepthTest = false);

  PngData compositeRenderDataToPng(const UserWidgetPair& userWidgetPair,
                                   const std::string& jsonStr,
                                   const std::vector<RawRenderData>& buffers,
                                   const int compressionLevel = -1);
  PngData compositeRenderDataToPng(const std::string& userId,
                                   const int widgetId,
                                   const std::string& jsonStr,
                                   const std::vector<RawRenderData>& buffers,
                                   const int compressionLevel = -1);

  std::string getVegaMetaData(const std::string& userId, const int widgetId) const;

  // get the id at a specific pixel
  std::tuple<int32_t, int64_t, std::string, int16_t> getIdAt(size_t x, size_t y, size_t pixelRadius = 0);

  bool isPolyQueryCache(const TableId tableId) const;
  std::string getQueryForQueryCache(const TableId tableId) const;
  const DBTableInfo& getPrimaryQueryCacheTableInfoRef(const TableId tableId) const;
  std::pair<const ResultSet*, const std::vector<TargetMetaInfo>*> getQueryCacheResults(const TableId tableId) const;

  const std::set<std::string>& getSupportedExtensions() const { CHECK(_gpuCache); return _gpuCache->supportedExtensions; }

 private:
  struct UserId {};
  struct UserWidgetIds {};
  struct LastRenderTime {};

  struct SessionData {
    std::string userId;
    int widgetId;
    QueryRendererUqPtr renderer;
    std::chrono::milliseconds lastRenderTime;

    SessionData(const std::string& userId, int widgetId, QueryRenderer* newRenderer);
  };

  struct ChangeLastRenderTime {
    ChangeLastRenderTime();
    void operator()(SessionData& sd);

   private:
    std::chrono::milliseconds new_time;
  };

  typedef ::boost::multi_index_container<
      SessionData,
      ::boost::multi_index::indexed_by<
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::tag<UserWidgetIds>,
              ::boost::multi_index::composite_key<
                  SessionData,
                  ::boost::multi_index::member<SessionData, std::string, &SessionData::userId>,
                  ::boost::multi_index::member<SessionData, int, &SessionData::widgetId>>>,

          ::boost::multi_index::ordered_non_unique<
              ::boost::multi_index::tag<UserId>,
              ::boost::multi_index::member<SessionData, std::string, &SessionData::userId>>,

          ::boost::multi_index::sequenced<::boost::multi_index::tag<LastRenderTime>>>>
      RendererMap;

  typedef RendererMap::index<UserId>::type RendererMap_by_UserId;
  typedef RendererMap::index<LastRenderTime>::type RendererMap_by_LastRenderTime;

  CudaMgr_Namespace::CudaMgr* _cudaMgr;
  size_t _renderMemBytes;  // For non-CUDA rendering
  std::shared_ptr<RootCache> _gpuCache;
  ::Rendering::ShaderCompiler::LibraryShPtr _shaderLibrary;
  mutable RendererMap _rendererMap;
  mutable RendererMap::iterator _activeItr;
  mutable std::mutex _renderMtx, _bufferMtx, _polyMtx;
  const size_t _renderCacheLimit;
  std::shared_ptr<RenderCmdQueue> _rndrCmdQueue;
  std::shared_ptr<RenderCmdExecutor> _rndrCmdExecutor;

  void _initialize(Rendering::RendererFactory& rendererFactory,
                   int numGpus,
                   int startGpu,
                   const size_t renderMemBytes,
                   const size_t renderPolyCacheBytes,
                   const size_t numSamples);
  void _resetQueryResultBuffers() noexcept;

  void _setCudaContext(const size_t gpuIdx) const;

  void _setActiveUserWidget(const std::string& userId, int widgetId) const;

  static const std::chrono::milliseconds maxWidgetIdleTime;
  void _clearActiveUserWidget();
  void _purgeUnusedWidgetsInternal() const;
  void _updateActiveLastRenderTime() const;

  bool _hasUserInternal(const std::string& userId) const;
  bool _hasUserWidgetInternal(const std::string& userId, int widgetId) const;
  void _addUserWidgetInternal(const std::string& userId,
                              int widgetId,
                              bool doHitTest = false,
                              bool doDepthTest = false);
  void _removeUserWidgetInternal(const std::string& userId, int widgetId);
  void _removeUserInternal(const std::string& userId);
  void _setActiveUserWidgetInternal(const std::string& userId, int widgetId) const;
  void _configureRenderInternal(const std::shared_ptr<rapidjson::Document>& jsonDocumentPtr);
  void _configureRenderInternal(const std::string& jsonDocumentStr);
  void _renderInternal();
  PngData _renderToPngInternal(int compressionLevel = -1);

  void _executeVegaParse(const std::string& userId,
                         const int widgetId,
                         const std::string& jsonStr,
                         RenderInfo* renderInfo,
                         std::shared_ptr<RenderQueryExecuteTimer>& renderTimerPtr);

  void _applyProjectionTransform();

  RenderRequestInfo _executeRender(const std::string& userId,
                                   const int widgetId,
                                   const std::shared_ptr<RenderQueryExecuteTimer>& renderTimerPtr,
                                   QueryRenderCB queryRenderFunc);

  void _cleanupDistributedRender(const std::string& userId, const int widgetId);
  void _setDistributedExecutionParamsInternal(const std::string& userId,
                                              const int widgetId,
                                              Executor* executor,
                                              QueryParseCB queryParseFunc,
                                              QueryExecCB queryExecFunc,
                                              std::shared_ptr<RenderQueryExecuteTimer>& renderTimerPtr,
                                              const int16_t nodeIdx,
                                              const bool doHitTest,
                                              const bool doDepthTest);
  void _executeDistributedParseInternal(const std::string& userId,
                                        const int widgetId,
                                        const std::string& jsonStr,
                                        RenderInfo* renderInfo,
                                        std::shared_ptr<RenderQueryExecuteTimer>& renderTimerPtr);
  AggDataMap _getDistributedMergeData(const std::string& userId, const int widgetId) const;
  void _setDistributedMergeData(const std::string& userId, const int widgetId, const AggDataMap& mergedData);
  RenderRequestInfo _executeDistributedRenderInternal(const std::string& userId,
                                                      const int widgetId,
                                                      const std::shared_ptr<RenderQueryExecuteTimer>& renderTimerPtr);
  RenderRequestInfo _executeCustomDistributedRenderInternal(
      const std::string& userId,
      const int widgetId,
      QueryRenderCB queryRenderFunc,
      const std::shared_ptr<RenderQueryExecuteTimer>& renderTimerPtr);
  PngData _executeDistributedCompositeRenderInternal(const std::string& userId,
                                                     const int widgetId,
                                                     const std::string& jsonStr,
                                                     const std::vector<RawRenderData>& buffers,
                                                     const int compressionLevel = -1);
  std::string _getDistributedVegaMetaData(const std::string& userId, const int widgetId) const;

  friend class PendingRenderClosure;
  friend class ::LeafAggregator;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYRENDERMANAGER_H_
