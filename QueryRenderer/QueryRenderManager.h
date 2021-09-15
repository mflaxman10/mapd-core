#pragma once

#include <mutex>

#include "GfxDriver/GfxContext.h"
#include "GfxInterop/InteropMappedBufferDescriptor.h"
#include "QueryRenderer/Cache/HitTestCacheResults.h"
#include "QueryRenderer/Enums.h"
#include "QueryRenderer/Interface/AggDataTypes.h"
#include "QueryRenderer/Interface/DataMgr_ForwardDeclarations.h"
#include "QueryRenderer/Interface/RenderQueryRunnerInterface.h"
#include "QueryRenderer/Interface/RenderRequestInfo.h"
#include "QueryRenderer/Interface/RenderSession.h"
#include "QueryRenderer/Interface/ResultCacheTypes.h"
#include "QueryRenderer/Interop/Types.h"
#include "QueryRenderer/PngData.h"
#include "QueryRenderer/Types.h"

class LeafAggregator;

namespace QueryRenderer {

class RenderCmdQueue;
class RenderSessionMgr;
class PolyMgr;
class LineMgr;
class GlobalRenderContext;

class QueryRenderManager {
 public:
  using QueryRenderCB =
      std::function<RenderRequestInfo::RenderOutput(QueryRendererContext&)>;

  // NOTE: kAggregatorNodeIndex = 2^12 - 2. This is the max number for 12 bits that we
  // reserve for the node ids when rendering, but we need to support -1 (see
  // kNonDistributedNodeIndex below and we +1 the id in the shaders), so we support
  // [-1,4094], or [-1, 2^12-2])
  static constexpr int16_t kAggregatorNodeIndex = 4094;
  static constexpr int64_t kNonDistributedNodeIndex = -1;

  QueryRenderManager(Data_Namespace::DataMgr* data_mgr,
                     const bool renderer_use_vulkan_driver,
                     const ServerRole server_role,
                     const size_t render_mem_bytes = 500000,
                     const size_t render_cache_limit = 500,
                     const bool compositor_use_last_gpu = false,
                     const size_t num_samples = 1);

  ~QueryRenderManager();

  Data_Namespace::DataMgr* getDataMgr();
  const CudaMgr_Namespace::CudaMgr* getCudaMgr() const;
  const Renderer& getRenderer() const;

  //
  // RenderSession API
  //
  // Removes all widgets/sessions for a particular session id.
  void removeSessionId(const SessionId& session_id);

  // get/create render session (will create if doesn't exist)
  std::shared_ptr<const RenderSession> getOrCreateRenderSession(
      std::shared_ptr<Catalog_Namespace::SessionInfo> session_info,
      const int widget_id,
      const bool do_hit_test,
      const bool do_depth_test);

  // get render session (will return null if doesn't exist)
  std::shared_ptr<const RenderSession> getRenderSession(
      std::shared_ptr<Catalog_Namespace::SessionInfo> session_info,
      const int widget_id);

  //
  // GPU list
  //
  // stay
  size_t getNumGpus() const;
  std::vector<GpuId> getAllGpuIds() const;
  GpuId getStartGpuId() const;

  //
  // QueryEngine interop
  //
  // stay
  gfx::InteropMappedBufferDescriptor getQueryOutputBufferDescriptor(size_t gpu_index);
  void releaseQueryOutputBufferDescriptor(size_t gpu_index,
                                          size_t num_used_bytes,
                                          const QueryDataLayoutShPtr& vert_layout);

  //
  // Cuda-disabled Rendering
  //
  // stay
  size_t getRenderMemorySizeInBytes() const;
  void bufferVboData(int8_t* data,
                     const size_t num_data_bytes,
                     const size_t vbo_buffer_offset,
                     const size_t gpu_index);

  void setRenderBufferDataLayout(const size_t gpu_index,
                                 const size_t offset_bytes,
                                 const size_t num_used_bytes,
                                 const QueryDataLayoutShPtr& vert_layout);

  //
  // Polys
  //
  // stay
  PolyMgr& getPolyMgr() const;

  //
  // Lines
  //
  // stay
  LineMgr& getLineMgr() const;

  //
  // Render API
  //
  // move
  RenderRequestInfo runRenderRequest(
      const std::string& json_str,
      const std::shared_ptr<const RenderSession> render_session,
      RenderQueryRunnerUqPtr render_query_runner,
      int compression_level = -1);

  // move
  std::string serializeToVega(const RenderSession& render_session) const;

  // get the id at a specific pixel
  // move
  std::tuple<int32_t, int64_t, std::string, int16_t> getIdAt(
      const RenderSession& render_session,
      size_t x,
      size_t y,
      size_t pixelRadius = 0);

  // remove
  bool isPolyQueryCache(const RenderSession& render_session,
                        const ResultCacheId cache_id) const;

  // NOTE(scb): removed GeoReturnType since we are always passed WktString and it was
  // forcing inclusion of the massive ResultSet.h just to get the enum declaration! In the
  // future if we need this enum it needs to be handled differently.
  // stay
  HitTestCacheResults getQueryCacheResults(
      const Catalog_Namespace::Catalog& cat,
      const ResultCacheId cache_id,
      const int64_t rowid_to_unpack/*,
      const ResultSet::GeoReturnType geo_return_type*/) const;

  //
  // Clear gpu/cpu memory
  //
  // stay
  void clearGpuMemory();
  void clearCpuMemory();

  // stay
  std::string getRendererStatusJSON() const;
  bool validateRendererStatusJSON(const std::string& other_renderer_status_json) const;

 private:
  std::unique_ptr<RenderCmdQueue> command_queue_;
  std::unique_ptr<gfx::GfxContext> gfx_context_;

  std::unique_ptr<GlobalRenderContext> global_context_;
  std::unique_ptr<RenderSessionMgr> render_session_mgr_;
  std::unique_ptr<PolyMgr> poly_cache_mgr_;
  std::unique_ptr<LineMgr> line_cache_mgr_;

  mutable std::mutex render_mutex_, buffer_mutex_;

  void setCudaContext(const size_t gpu_index) const;

  void configureRenderInternal(const std::string& json_document_str,
                               const RenderSession& render_session);
  void executeVegaParse(const std::string& json_str,
                        const RenderSession& render_session,
                        std::shared_ptr<RenderQueryExecuteTimer>& render_timer);

  RenderRequestInfo executeRender(
      const RenderSession& render_session,
      const std::shared_ptr<RenderQueryExecuteTimer>& render_timer,
      QueryRenderCB query_render_func);

  void cleanupDistributedRender(const RenderSession& render_session);
  void setDistributedExecutionParamsInternal(
      const std::shared_ptr<const RenderSession> render_session,
      RenderQueryRunnerUqPtr render_query_runner,
      std::shared_ptr<RenderQueryExecuteTimer>& render_timer,
      const int16_t node_index);
  void executeDistributedParseInternal(
      const RenderSession& render_session,
      const std::string& json_str,
      std::shared_ptr<RenderQueryExecuteTimer>& render_timer);
  AggDataMap getDistributedMergeData(const RenderSession& render_session) const;
  void setDistributedMergeData(const RenderSession& render_session,
                               const AggDataMap& merged_data);
  RenderRequestInfo executeDistributedRenderInternal(
      const RenderSession& render_session,
      const std::shared_ptr<RenderQueryExecuteTimer>& render_timer);
  RenderRequestInfo executeCustomDistributedRenderInternal(
      const RenderSession& render_session,
      QueryRenderCB query_render_func,
      const std::shared_ptr<RenderQueryExecuteTimer>& render_timer);
  PngData executeDistributedCompositeRenderInternal(
      const RenderSession& render_session,
      const std::string& json_str,
      const std::vector<RawRenderData>& buffers,
      const int compression_level = -1);
  std::string getDistributedVegaSerialization(const RenderSession& render_session) const;

  void clearGpuMemoryInternal();
  void validateRenderTargetSize();

  static void atExitHandler();

  std::shared_ptr<const RenderSession> getRenderSessionNoLock(
      std::shared_ptr<Catalog_Namespace::SessionInfo>&& session_info,
      const int widget_id);

  struct RendererStatusJSONWriter;

  friend class PendingRenderClosure;
  friend class ::LeafAggregator;
};

}  // namespace QueryRenderer
