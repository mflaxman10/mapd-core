#ifndef QUERYRENDERER_QUERYRENDERERCONTEXT_H_
#define QUERYRENDERER_QUERYRENDERERCONTEXT_H_

#include <boost/multi_index/mem_fun.hpp>
#include <boost/multi_index_container.hpp>

#include "CudaMgr/CudaMgr.h"
#include "GfxDriver/Math/Matrix2d.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/Data/Transforms/Enums.h"
#include "QueryRenderer/Data/Types.h"
#include "QueryRenderer/Interface/AggDataTypes.h"
#include "QueryRenderer/Interface/RenderQueryCallbackTypes.h"
#include "QueryRenderer/JSONRefObject.h"
#include "QueryRenderer/Marks/Types.h"
#include "QueryRenderer/Projections/Types.h"
#include "QueryRenderer/Rendering/HitTestBuffers.h"
#include "QueryRenderer/Scales/Types.h"
#include "QueryRenderer/Types.h"
#include "QueryRenderer/Utils/RapidJSONUtils.h"

#include <unordered_map>

namespace QueryRenderer {

using MarkConfigVector = std::vector<BaseMark*>;

struct VegaMetaData {
  // Unique short name use for naming test artifacts
  // Distinct from standard "Title" vega property which has no constraints
  std::string short_name;

  // Debug / Test data
  GfxDriver::ShaderArtifactTypeBits shader_artifacts_to_save =
      GfxDriver::ShaderArtifactTypeBits::kNone;
};

// @TODO(se) here for now
// default to premultiplied so that existing Vega does not change behavior
struct ViewRenderOptions {
  bool premultiplied_alpha = true;
};

//
// QueryRendererContext
//
class QueryRendererContext {
 public:
  // different write-modes for storing distributed aggregation data
  // kPreAggregation refers to the mode where the leaves are generating
  // aggregated data per-leaf, but hasn't been fully merged with the
  // other leaves' data.
  // kPostAggregation refers to leaf-merging has been performed, and
  // the aggregated data has been set by the aggregator.
  enum class DistribDataAggMode { kPreAggregation, kPostAggregation };
  explicit QueryRendererContext(CudaMgr_Namespace::CudaMgr* cudaMgr,
                                const RenderSession* renderSession,
                                GlobalRenderContext& globalContext,
                                GfxDriver::ShaderManager& shaderMgr,
                                bool doHitTest = false,
                                bool doDepthTest = false);

  ~QueryRendererContext();

  // system components
  const CudaMgr_Namespace::CudaMgr* getCudaMgr() const { return cuda_mgr_; }
  GfxDriver::ShaderManager& getShaderManager() const { return shader_mgr_; }

  // Metadata (may be null)
  const VegaMetaData* getMetaData() const;

  // View definition
  uint32_t getWidth() const { return static_cast<uint32_t>(width_); }
  uint32_t getHeight() const { return static_cast<uint32_t>(height_); }

  const GfxDriver::Math::Matrix2d<float>& getViewProjMatrix() const;

  // View Render Options
  const ViewRenderOptions& getViewRenderOptions() const { return view_render_options_; }

  //
  // User Session
  //
  SessionId getUserId() const;
  WidgetId getWidgetId() const;
  const RenderSession& getRenderSession() const;

  //
  // Hit testing
  //
  bool doHitTest() const { return do_hit_test_; }
  bool doDepthTest() const { return do_depth_test_; }
  size_t numSamples() const;

  HitInfo getIdAt(size_t x, size_t y, size_t pixelRadius);
  std::string getVegaTableNameFromIndex(const int8_t dataId) const;
  QueryDataTableBaseType getVegaTableTypeWithTableId(const TableId tableId) const;

  //
  // QueryEngine / Executor
  //
  Executor* getExecutor() const { return executor_; }
  QueryParseCB getQueryParseFunc() const { return parse_func_; }
  QueryExecCB getQueryExecutionFunc() const { return exec_func_; }
  std::shared_ptr<RenderQueryExecuteTimer> getRenderTimer() const {
    return render_timer_;
  }
  int16_t getNodeIdx() const { return node_index_; }

  void setQueryExecutionParams(Executor* executor,
                               QueryParseCB parseFunc,
                               QueryExecCB execFunc,
                               std::shared_ptr<RenderQueryExecuteTimer>& renderTimer,
                               const int16_t node_idx = -1);
  void unsetQueryExecutionParams();

  //
  // JSON parser
  //
  const rapidjson::Value* getJsonCachePtr() const;

  bool isJSONCacheUpToDate(const rapidjson::Pointer& prev_path,
                           const JSONLocation& obj_loc) const;
  JSONLocation getJSONObj(const rapidjson::Pointer& objPath);
  bool jsonNeedsUpdating() const;

  //
  // Global context
  //
  inline GlobalRenderContext& getGlobalContext() { return global_context_; }
  inline const GlobalRenderContext& getGlobalContext() const { return global_context_; }

  //
  // Renderable entities
  //

  // Data table
  bool hasDataTable(const std::string& tableName) const;
  QueryDataTableShPtr getDataTable(const std::string& tableName) const;
  int getDataIndex(const std::string& tableName) const;

  // Projections
  bool hasProjection(const std::string& projectionConfigName) const;
  ProjectionShPtr getProjection(const std::string& projectionConfigName) const;

  // Scales
  bool hasScale(const std::string& scaleConfigName) const;
  ScaleShPtr getScale(const std::string& scaleConfigName) const;

  // Marks
  const MarkConfigVector getMarkConfigsForPassIdx(const uint16_t passIdx) const;
  size_t getNumTotalMarks() const;
  void buildMarkShaders(BaseMark& mark,
                        const MarkGpuResourceSlot slot,
                        const std::string& resourceTrackingString,
                        GfxDriver::ShaderManager::BuilderShPtrVector builders) const;
  void clearMarkShaders(BaseMark& mark) const;
  bool drawMark(BaseMark& mark, const GfxDriver::DeviceContext& deviceContext) const;

  // Entity validation
  bool isReadyForRender(const BaseScale& scale) const;
  bool isReadyForRender(const BaseMark& mark) const;

  //
  // Aggregation
  //
  size_t getNumAggRenderableMarks() const;
  size_t getNumSoloAggRenderableMarks() const;

  std::set<GpuId> getUsedGpus() const;

  void addAccumulatorScale(const std::string& scaleName);
  void removeAccumulatorScale(const std::string& scaleName);

  bool isLeafRender() const;
  bool isAggregatorRender() const;
  void setAggWriteMode(const DistribDataAggMode aggMode) { curr_write_mode_ = aggMode; }

  const AggDataMap& getAggDataMapRef(const DistribDataAggMode aggMode) const;
  AggDataMap getAggDataMapAndClearOpp();

  bool hasAggData(const DistribDataAggMode aggMode) const;
  bool hasAggData(const std::string& evaluatorName,
                  const DistribDataAggMode aggMode) const;
  bool hasAggData(const std::string& evaluatorName,
                  const std::string& tableName,
                  const std::string& attrName,
                  const std::string& opType,
                  const DistribDataAggMode aggMode) const;
  const AggDataList& getAggData(const std::string& evaluatorName,
                                const std::string& tableName,
                                const std::string& attrName,
                                const std::string& opType,
                                const DistribDataAggMode aggMode) const;
  void setAggDataMap(const AggDataMap& aggMap, const DistribDataAggMode aggMode);
  void setAggData(const std::string& evaluatorName,
                  const std::string& tableName,
                  const std::string& attrName,
                  const std::string& opType,
                  const AggDataList& value,
                  const DistribDataAggMode aggMode);

  void clearAggDataForEvaluator(const std::string& evaluatorName);

  //
  // Vega serialization
  //
  std::string serializeToVega() const;

  //
  // Event callbacks
  //
  RefCallbackId subscribeToRefEvent(const RefEventType eventType,
                                    const RefObjShPtr& eventObj,
                                    RefEventCallback cb);
  void unsubscribeFromRefEvent(const RefEventType eventType,
                               const RefObjShPtr& eventObj,
                               const RefCallbackId cbId);
  void fireRefEvent(const RefEventType eventType, const RefObjShPtr& eventObj);
  void fireRefEvent(const RefEventType eventType, const JSONRefObject* eventObj);

  PropUpdateCallbackId subscribeToPropEvent(
      const std::string& propName,
      std::function<void(const size_t, const size_t)> cbFunc);

  PropUpdateCallbackId subscribeToPropEvent(
      const std::string& propName,
      std::function<void(const ::GfxDriver::Math::Matrix2d<float>&,
                         const ::GfxDriver::Math::Matrix2d<float>&)> cbFunc);

  void unsubscribeFromPropEvent(const PropUpdateCallbackId cbId);

  // non-copyable
  QueryRendererContext(const QueryRendererContext&) = delete;
  QueryRendererContext& operator=(const QueryRendererContext&) = delete;

  friend class QueryRenderer;
  friend class VegaParser;

 private:
  //
  // Vega embedded metadata (usermeta)
  //
  using VegaMetaDataUqPtr = std::unique_ptr<VegaMetaData>;

  //
  // Renderable entities
  //
  using MarkUqPtrVector = std::vector<BaseMarkUqPtr>;

  struct ProjectionName {};
  using ProjectionConfigMap = boost::multi_index_container<
      ProjectionShPtr,
      boost::multi_index::indexed_by<
          boost::multi_index::random_access<>,
          // hashed on name
          boost::multi_index::hashed_unique<
              boost::multi_index::tag<ProjectionName>,
              boost::multi_index::
                  const_mem_fun<JSONRefObject, std::string, &JSONRefObject::getName>>>>;
  using ProjectionConfigMap_by_name = ProjectionConfigMap::index<ProjectionName>::type;

  struct ScaleName {};
  using ScaleConfigMap = boost::multi_index_container<
      ScaleShPtr,
      boost::multi_index::indexed_by<
          boost::multi_index::random_access<>,

          // hashed on name
          boost::multi_index::hashed_unique<
              boost::multi_index::tag<ScaleName>,
              boost::multi_index::
                  const_mem_fun<JSONRefObject, std::string, &JSONRefObject::getName>>>>;

  using ScaleConfigMap_by_name = ScaleConfigMap::index<ScaleName>::type;

  // extracts a data table's type as a key
  struct DataTableTypeKey {
    // result_type typedef required by boost
    using result_type = int;
    result_type operator()(
        const QueryDataTableJSONShPtr& table) const;  // operator() must be const
  };

  struct DataTableName {};
  struct DataTableType {};
  using DataTableMap = boost::multi_index_container<
      QueryDataTableJSONShPtr,
      boost::multi_index::indexed_by<
          boost::multi_index::random_access<>,

          // hashed on name
          boost::multi_index::hashed_unique<
              boost::multi_index::tag<DataTableName>,
              boost::multi_index::
                  const_mem_fun<JSONRefObject, std::string, &JSONRefObject::getName>>,

          boost::multi_index::hashed_non_unique<boost::multi_index::tag<DataTableType>,
                                                DataTableTypeKey>>>;

  using DataTableMap_by_name = DataTableMap::index<DataTableName>::type;
  using DataTableMap_by_type = DataTableMap::index<DataTableType>::type;

  VegaMetaDataUqPtr vega_meta_data_;
  DataTableMap data_table_map_;
  ProjectionConfigMap projection_config_map_;
  ScaleConfigMap scale_config_map_;
  MarkUqPtrVector mark_configs_;

  std::unordered_set<std::string> accumulator_scales_;

  //
  // System
  //
  CudaMgr_Namespace::CudaMgr* cuda_mgr_;
  GlobalRenderContext& global_context_;
  GfxDriver::ShaderManager& shader_mgr_;

  //
  // QueryEngine / Executor
  //
  Executor* executor_;
  QueryParseCB parse_func_;
  QueryExecCB exec_func_;
  std::shared_ptr<RenderQueryExecuteTimer> render_timer_;
  int16_t node_index_;

  const RenderSession* render_session_;

  // Hit testing
  bool do_hit_test_;
  bool do_depth_test_;
  HitTestBuffersUqPtr hit_test_buffers_;

  RapidJSONUtils::JsonCacheUqPtr json_cache_;

  DistribDataAggMode curr_write_mode_;
  AggDataMap pre_agg_data_;
  AggDataMap post_agg_data_;

  inline const AggDataMap* const getAggMapFromMode(
      const DistribDataAggMode aggMode) const {
    switch (aggMode) {
      case DistribDataAggMode::kPreAggregation:
        return &pre_agg_data_;
      case DistribDataAggMode::kPostAggregation:
        return &post_agg_data_;
    }
    CHECK(false);
    return &pre_agg_data_;
  }

  inline std::pair<AggDataMap*, AggDataMap*> getAggMapAndOppositeFromMode(
      const DistribDataAggMode aggMode) {
    switch (aggMode) {
      case DistribDataAggMode::kPreAggregation:
        return std::make_pair(&pre_agg_data_, &post_agg_data_);
      case DistribDataAggMode::kPostAggregation:
        return std::make_pair(&post_agg_data_, &pre_agg_data_);
    }
    CHECK(false);
    return std::make_pair(&pre_agg_data_, &post_agg_data_);
  }

  void setWidthHeight(const size_t width, const size_t height);
  void setViewRenderOptions(const ViewRenderOptions& viewRenderOptions);

  void clear();
  void updateConfigGpuResources();
  void postJSONUpdate();

  void updateSceneGraph();
  bool isReadyForRenderInternal(const BaseScale& scale) const;

  void releaseLineOrPolyBuffers();

  //
  // Events
  //
  using EventCallbackMap = std::unordered_map<RefCallbackId, RefEventCallback>;
  using EventCallbacksArray =
      std::array<EventCallbackMap, static_cast<size_t>(RefEventType::ALL)>;

  using EventCallbacksByNameMap = std::unordered_map<std::string, EventCallbacksArray>;
  using EventCallbacksMap = std::unordered_map<int, EventCallbacksByNameMap>;

  RefCallbackId curr_callback_id_;
  EventCallbacksMap event_callbacks_map_;
  PropUpdateCallbackId curr_prop_callback_id_;

  template <typename T>
  class EventedProperty {
    using TParam = typename std::conditional<std::is_fundamental<T>::value, T, T&>::type;
    using CallbackFunc = std::function<void(const TParam, const TParam)>;

   public:
    EventedProperty() : curr_value_() {}
    EventedProperty(const TParam propDefault) : curr_value_(propDefault) {}

    EventedProperty& operator=(const TParam newValue) {
      if (newValue != curr_value_) {
        auto old_value = curr_value_;
        curr_value_ = newValue;
        for (auto& itr : callbacks_) {
          itr.second(curr_value_, old_value);
        }
      }
      return *this;
    }

    const T& getDataRef() const { return curr_value_; }

    operator T() const { return curr_value_; }

    void addCallback(const PropUpdateCallbackId cbId, CallbackFunc callback) {
      CHECK(callbacks_.find(cbId) == callbacks_.end());
      callbacks_.insert({cbId, callback});
    }

    bool removeCallback(const PropUpdateCallbackId cbId) {
      return callbacks_.erase(cbId) > 0;
    }

   private:
    T curr_value_;
    std::unordered_map<PropUpdateCallbackId, CallbackFunc> callbacks_;
  };

  EventedProperty<size_t> width_;
  EventedProperty<size_t> height_;
  EventedProperty<::GfxDriver::Math::Matrix2d<float>> view_proj_matrix_;

  // @TODO(se) should this be an EventedProperty?
  ViewRenderOptions view_render_options_;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYRENDERERCONTEXT_H_
