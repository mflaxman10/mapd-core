#pragma once

#include "CudaMgr/CudaMgr.h"
#include "GfxDriver/ShaderCompiler/Types.h"
#include "GfxDriver/Types.h"
#include "QueryRenderer/Cache/HitTestCacheResults.h"
#include "QueryRenderer/Interface/AggDataTypes.h"
#include "QueryRenderer/Interface/RenderQueryCallbackTypes.h"
#include "QueryRenderer/Interface/RenderRequestInfo.h"
#include "QueryRenderer/Interface/RenderSession.h"
#include "QueryRenderer/Interop/Types.h"
#include "QueryRenderer/PngData.h"
#include "QueryRenderer/Types.h"

class Executor;
class RenderInfo;
class LeafAggregator;
class RowSetMemoryOwner;

namespace QueryRenderer {

class RenderCmdQueue;
class RenderSessionMgr;
class PolyMgr;
class LineMgr;
class GlobalRenderContext;
struct CudaHandle;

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

  QueryRenderManager(CudaMgr_Namespace::CudaMgr* cuda_mgr,
                     const size_t render_mem_bytes = 500000,
                     const size_t render_poly_cache_bytes = 300000,
                     const size_t render_cache_limit = 500,
                     const size_t num_samples = 1);

  ~QueryRenderManager();

  const CudaMgr_Namespace::CudaMgr* getCudaMgr() const { return cuda_mgr_; }
  const QueryRenderer& getRenderer() const { return *renderer_; }

  //
  // RenderSession API
  //
  bool hasSessionId(const SessionId& session_id) const;
  bool hasRenderSession(const RenderSession& render_session) const;
  void setActiveRenderSession(const RenderSession& render_session);

  void removeRenderSession(const RenderSession& render_session);

  // Removes all widgets/sessions for a particular session id.
  void removeSessionId(const SessionId& session_id);

  //
  // GPU list
  //
  size_t getNumGpus() const;
  std::vector<GpuId> getAllGpuIds() const;
  GpuId getStartGpuId() const;

  //
  // Cuda interop
  //
  CudaHandle getCudaHandle(size_t gpu_index);
  void setCudaHandleUsedBytes(size_t gpu_index,
                              size_t num_used_bytes,
                              const QueryDataLayoutShPtr& vert_layout);

  //
  // Cuda-disabled Rendering
  //
  size_t getRenderMemorySizeInBytes() const;
  void resetQueryResultVertexBuffer(const size_t gpu_index);
  void bufferVboData(int8_t* data,
                     const size_t num_data_bytes,
                     const size_t vbo_buffer_offset,
                     const size_t gpu_index);

  void setRenderBufferDataLayout(const size_t gpu_index,
                                 const size_t offset_bytes,
                                 const size_t num_used_bytes,
                                 const QueryDataLayoutShPtr& vert_layout);

  int getUniformBufferAlignmentBytes(const size_t gpu_index) const;
  int getShaderStorageBufferAlignmentBytes(const size_t gpu_index) const;

  //
  // Polys
  //
  PolyMgr& getPolyMgr() const;

  // Facade for MapDRenderHandler to call
  void deletePolyTableCache(const std::string& poly_table_name,
                            const std::string& query_str = "");

  //
  // Lines
  //
  LineMgr& getLineMgr() const;

  //
  // Render API
  //
  RenderRequestInfo runCustomRenderRequest(
      const std::string& json_str,
      Executor* executor,
      RenderInfo* render_info,
      QueryParseCB query_parse_func,
      QueryExecCB query_exec_func,
      QueryRenderCB query_render_func,
      const bool do_hit_test = false,
      const bool do_depth_test = false,
      const int16_t node_index = kNonDistributedNodeIndex);

  RenderRequestInfo runRenderRequest(const std::string& json_str,
                                     Executor* executor,
                                     RenderInfo* render_info,
                                     QueryParseCB query_parse_func,
                                     QueryExecCB query_exec_func,
                                     int compression_level = -1,
                                     const bool do_hit_test = false,
                                     const bool do_depth_test = false);

  PngData compositeRenderDataToPng(
      const std::shared_ptr<const RenderSession> render_session,
      const std::string& json_str,
      const std::vector<RawRenderData>& buffers,
      const int compression_level = -1);
  std::string serializeToVega(const RenderSession& render_session) const;

  // get the id at a specific pixel
  std::tuple<int32_t, int64_t, std::string, int16_t> getIdAt(size_t x,
                                                             size_t y,
                                                             size_t pixelRadius = 0);

  bool isPolyQueryCache(const TableId table_id) const;

  // NOTE(scb): removed GeoReturnType since we are always passed WktString and it was
  // forcing inclusion of the massive ResultSet.h just to get the enum declaration! In the
  // future if we need this enum it needs to be handled differently.
  HitTestCacheResults getQueryCacheResults(
      const Catalog_Namespace::Catalog& cat,
      const TableId table_id,
      const int64_t rowid_to_unpack/*,
      const ResultSet::GeoReturnType geo_return_type*/) const;

  //
  // Clear gpu/cpu memory
  //
  void clearGpuMemory();
  void clearCpuMemory();

 private:
  CudaMgr_Namespace::CudaMgr* cuda_mgr_;
  std::unique_ptr<RenderCmdQueue> command_queue_;
  GfxDriver::DriverInstanceUqPtr gfx_driver_;
  GfxDriver::ShaderManagerUqPtr shader_mgr_;

  std::unique_ptr<GlobalRenderContext> global_context_;
  std::unique_ptr<QueryRenderer> renderer_;
  std::unique_ptr<RenderSessionMgr> render_session_mgr_;
  std::unique_ptr<PolyMgr> poly_cache_mgr_;
  std::unique_ptr<LineMgr> line_cache_mgr_;

  mutable std::mutex render_mutex_, buffer_mutex_;

#ifdef HAVE_VULKAN
  // Temporary dual driver for Vulkan development
  ::GfxDriver::DriverInstanceUqPtr vk_driver_;
  GfxDriver::ShaderManagerUqPtr vk_shader_mgr_;
  void initVulkanDriver();
  void destroyVulkanDriver();
#endif

  void resetQueryResultBuffers() noexcept;

  void setCudaContext(const size_t gpu_index) const;

  void addRenderSessionInternal(std::shared_ptr<const RenderSession> render_session,
                                bool do_hit_test = false,
                                bool do_depth_test = false);

  void configureRenderInternal(const std::string& json_document_str);
  void executeVegaParse(const std::string& json_str,
                        RenderInfo* render_info,
                        std::shared_ptr<RenderQueryExecuteTimer>& render_timer);

  RenderRequestInfo executeRender(
      const RenderSession& render_session,
      const std::shared_ptr<RenderQueryExecuteTimer>& render_timer,
      QueryRenderCB query_render_func);

  void cleanupDistributedRender(const RenderSession& render_session);
  void setDistributedExecutionParamsInternal(
      const std::shared_ptr<const RenderSession> render_session,
      Executor* executor,
      QueryParseCB query_parse_func,
      QueryExecCB query_exec_func,
      std::shared_ptr<RenderQueryExecuteTimer>& render_timer,
      const int16_t node_index,
      const bool do_hit_test,
      const bool do_depth_test);
  void executeDistributedParseInternal(
      const RenderSession& render_session,
      const std::string& json_str,
      RenderInfo* render_info,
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

  friend class PendingRenderClosure;
  friend class ::LeafAggregator;
};

}  // namespace QueryRenderer
