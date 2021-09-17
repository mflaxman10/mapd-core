#pragma once

#include <unordered_map>

#include <boost/multi_index/mem_fun.hpp>
#include <boost/multi_index_container.hpp>
#include <boost/noncopyable.hpp>

#include "GfxDriver/GfxContext.h"
#include "GfxDriver/Math/Matrix2d.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "QueryRenderer/Data/Transforms/Enums.h"
#include "QueryRenderer/Interface/AggDataTypes.h"
#include "QueryRenderer/Interface/DataMgr_ForwardDeclarations.h"
#include "QueryRenderer/Interface/RenderQueryRunnerInterface.h"
#include "QueryRenderer/Interface/ResultCacheTypes.h"
#include "QueryRenderer/JSONRefObject.h"
#include "QueryRenderer/Marks/Types.h"
#include "QueryRenderer/Projections/Types.h"
#include "QueryRenderer/Rendering/HitTestBuffers.h"
#include "QueryRenderer/Scales/Types.h"
#include "QueryRenderer/Types.h"
#include "QueryRenderer/Utils/RapidJSONUtils.h"

namespace QueryRenderer {

using MarkConfigVector = std::vector<BaseMark*>;

struct VegaMetaData {
  // Unique short name use for naming test artifacts
  // Distinct from standard "Title" vega property which has no constraints
  std::string short_name;

  // Debug / Test data
  gfx::ShaderArtifactTypeBits shader_artifacts_to_save =
      gfx::ShaderArtifactTypeBits::kNone;

  // if true, will attempt to clear caches of a current render session to do a fresh
  // render.
  bool clear_caches = false;
};

// @TODO(se) here for now
// default to premultiplied so that existing Vega does not change behavior
struct ViewRenderOptions {
  bool premultiplied_alpha = true;
};

//
// QueryRendererContext
//
class QueryRendererContext : boost::noncopyable {
 public:
  // different write-modes for storing distributed aggregation data
  // kPreAggregation refers to the mode where the leaves are generating
  // aggregated data per-leaf, but hasn't been fully merged with the
  // other leaves' data.
  // kPostAggregation refers to leaf-merging has been performed, and
  // the aggregated data has been set by the aggregator.
  enum class DistribDataAggMode { kPreAggregation, kPostAggregation };
  explicit QueryRendererContext(const RenderSessionKey& render_session_key,
                                GlobalRenderContext& global_context,
                                bool do_hit_test = false,
                                bool do_depth_test = false);

  ~QueryRendererContext();

  // system components
  Data_Namespace::DataMgr* getDataMgr() const;
  const CudaMgr_Namespace::CudaMgr* getCudaMgr() const;
  const gfx::ShaderManager& getShaderManager() const;

  // Metadata (may be null)
  const VegaMetaData* getMetaData() const;

  // View definition
  uint32_t getWidth() const { return width_; }
  uint32_t getHeight() const { return height_; }
  void setWidthHeight(const uint32_t width, const uint32_t height);

  const gfx::Math::Matrix2d<float>& getViewProjMatrix() const;

  // View Render Options
  const ViewRenderOptions& getViewRenderOptions() const { return view_render_options_; }

  //
  // User Session
  //
  SessionId getUserId() const;
  WidgetId getWidgetId() const;
  const RenderSessionKey& getRenderSessionKey() const;

  //
  // Hit testing
  //
  bool doHitTest() const { return do_hit_test_; }
  bool doDepthTest() const { return do_depth_test_; }

  HitInfo getIdAt(uint32_t x, uint32_t y, uint32_t pixel_radius);
  std::string getVegaDataNameFromIndex(const int8_t data_id) const;
  DataOutputFormat getVegaDataOutputFormatForResultCache(
      const ResultCacheId cache_id) const;

  //
  // QueryEngine / Executor
  //
  RenderQueryRunnerInterface* getRenderQueryRunner() const {
    return render_query_runner_.get();
  }
  std::shared_ptr<RenderQueryExecuteTimer> getRenderTimer() const {
    return render_timer_;
  }
  int16_t getNodeIdx() const { return node_index_; }

  void setQueryExecutionParams(RenderQueryRunnerUqPtr render_query_runner,
                               std::shared_ptr<RenderQueryExecuteTimer>& render_timer,
                               const int16_t node_index = -1);
  void unsetQueryExecutionParams();

  //
  // JSON parser
  //
  const rapidjson::Value* getJsonCachePtr() const;

  bool isJSONCacheUpToDate(const rapidjson::Pointer& prev_path,
                           const JSONLocation& obj_location) const;
  JSONLocation getJSONObj(const rapidjson::Pointer& obj_path);
  bool jsonNeedsUpdating(const JSONLocation& root_json) const;

  //
  // Global context
  //
  inline GlobalRenderContext& getGlobalContext() { return global_context_; }
  inline const GlobalRenderContext& getGlobalContext() const { return global_context_; }

  //
  // Renderable entities
  //

  // Data table
  bool hasDataTable(const std::string& table_name) const;
  QueryDataTableShPtr getDataTable(const std::string& table_name) const;
  int getDataIndex(const std::string& table_name) const;

  // Projections
  bool hasProjection(const std::string& projection_name) const;
  ProjectionShPtr getProjection(const std::string& projection_name) const;

  // Scales
  bool hasScale(const std::string& scale_name) const;
  ScaleShPtr getScale(const std::string& scale_name) const;

  // Marks
  const MarkConfigVector getMarkConfigsForPassIndex(const uint16_t pass_index) const;
  size_t getNumTotalMarks() const;
  void buildMarkShaders(BaseMark& mark,
                        const MarkGpuResourceSlot slot,
                        const std::string& resource_tracking_string,
                        gfx::ShaderManager::BuilderUqPtrVector builders) const;
  void clearMarkShaders(BaseMark& mark) const;
  bool drawMark(const uint32_t mark_config_index,
                const gfx::DeviceContext& device_context,
                gfx::Framebuffer& framebuffer,
                const int accumulator_index) const;

  // Entity validation
  bool isReadyForRender(const BaseScale& scale) const;
  bool isReadyForRender(const BaseMark& mark) const;

  //
  // Aggregation
  //
  size_t getNumAggRenderableMarks() const;
  size_t getNumSoloAggRenderableMarks() const;

  std::set<GpuId> getUsedGpus() const;

  // Get the max used accumulator textures. Used to initialize compositor resources
  uint32_t getNumRequiredAccumulatorTextures() const;

  bool isLeafRender() const;
  bool isAggregatorRender() const;
  void setAggWriteMode(const DistribDataAggMode agg_mode) { curr_write_mode_ = agg_mode; }

  const AggDataMap& getAggDataMapRef(const DistribDataAggMode agg_mode) const;
  AggDataMap getAggDataMapAndClearOpp();

  bool hasAggData(const DistribDataAggMode agg_mode) const;
  bool hasAggData(const std::string& evaluator_name,
                  const DistribDataAggMode agg_mode) const;
  bool hasAggData(const std::string& evaluator_name,
                  const std::string& table_name,
                  const std::string& attr_name,
                  const std::string& op_type,
                  const DistribDataAggMode agg_mode) const;
  const AggDataList& getAggData(const std::string& evaluator_name,
                                const std::string& table_name,
                                const std::string& attr_name,
                                const std::string& op_type,
                                const DistribDataAggMode agg_mode) const;
  void setAggDataMap(const AggDataMap& agg_map, const DistribDataAggMode agg_mode);
  void setAggData(const std::string& evaluator_name,
                  const std::string& table_name,
                  const std::string& attr_name,
                  const std::string& op_type,
                  const AggDataList& value,
                  const DistribDataAggMode agg_mode);

  void clearAggDataForEvaluator(const std::string& evaluator_name);

  //
  // Vega serialization
  //
  std::string serializeToVega() const;

  //
  // Event callbacks
  //
  RefCallbackId subscribeToRefEvent(const RefEventType event_type,
                                    const RefObjShPtr& event_obj,
                                    RefEventCallback cb);
  void unsubscribeFromRefEvent(const RefEventType event_type,
                               const RefObjShPtr& event_obj,
                               const RefCallbackId callback_id);
  void fireRefEvent(const RefEventType event_type, const RefObjShPtr& event_obj);
  void fireRefEvent(const RefEventType event_type, const JSONRefObject* event_obj);

  PropUpdateCallbackId subscribeToPropEvent(
      const std::string& prop_name,
      std::function<void(const uint32_t, const uint32_t)> callback_func);

  PropUpdateCallbackId subscribeToPropEvent(
      const std::string& prop_name,
      std::function<void(const gfx::Math::Matrix2d<float>&,
                         const gfx::Math::Matrix2d<float>&)> callback_func);

  void unsubscribeFromPropEvent(const PropUpdateCallbackId callback_id);

  friend class Renderer;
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

  uint32_t num_required_accumulator_textures_;

  //
  // System
  //
  GlobalRenderContext& global_context_;

  //
  // QueryEngine / Executor
  //
  RenderQueryRunnerUqPtr render_query_runner_;
  std::shared_ptr<RenderQueryExecuteTimer> render_timer_;
  int16_t node_index_;

  const RenderSessionKey& render_session_key_;

  // Hit testing
  bool do_hit_test_;
  bool do_depth_test_;
  HitTestBuffersUqPtr hit_test_buffers_;

  RapidJSONUtils::JsonCacheUqPtr json_cache_;

  DistribDataAggMode curr_write_mode_;
  AggDataMap pre_agg_data_;
  AggDataMap post_agg_data_;

  inline const AggDataMap* const getAggMapFromMode(
      const DistribDataAggMode agg_mode) const {
    switch (agg_mode) {
      case DistribDataAggMode::kPreAggregation:
        return &pre_agg_data_;
      case DistribDataAggMode::kPostAggregation:
        return &post_agg_data_;
    }
    CHECK(false);
    return &pre_agg_data_;
  }

  inline std::pair<AggDataMap*, AggDataMap*> getAggMapAndOppositeFromMode(
      const DistribDataAggMode agg_mode) {
    switch (agg_mode) {
      case DistribDataAggMode::kPreAggregation:
        return std::make_pair(&pre_agg_data_, &post_agg_data_);
      case DistribDataAggMode::kPostAggregation:
        return std::make_pair(&post_agg_data_, &pre_agg_data_);
    }
    CHECK(false);
    return std::make_pair(&pre_agg_data_, &post_agg_data_);
  }

  void setViewRenderOptions(const ViewRenderOptions& view_render_options);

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
      std::array<EventCallbackMap, static_cast<size_t>(RefEventType::kAll)>;

  using EventCallbacksByNameMap = std::unordered_map<std::string, EventCallbacksArray>;
  using EventCallbacksMap = std::unordered_map<int, EventCallbacksByNameMap>;

  RefCallbackId curr_callback_id_;
  EventCallbacksMap event_callbacks_map_;
  PropUpdateCallbackId curr_prop_callback_id_;

  template <typename T>
  class EventedProperty {
    using TParam = typename std::conditional_t<std::is_fundamental_v<T>, T, T&>;
    using CallbackFunc = std::function<void(const TParam, const TParam)>;

   public:
    EventedProperty() : curr_value_() {}
    EventedProperty(const TParam prop_default) : curr_value_{prop_default} {}

    EventedProperty& operator=(const TParam new_value) {
      if (new_value != curr_value_) {
        auto old_value = curr_value_;
        curr_value_ = new_value;
        for (auto& itr : callbacks_) {
          itr.second(curr_value_, old_value);
        }
      }
      return *this;
    }

    const T& getDataRef() const { return curr_value_; }

    operator T() const { return curr_value_; }

    void addCallback(const PropUpdateCallbackId callback_id, CallbackFunc callback_func) {
      CHECK(callbacks_.find(callback_id) == callbacks_.end());
      callbacks_.insert({callback_id, callback_func});
    }

    bool removeCallback(const PropUpdateCallbackId callback_id) {
      return callbacks_.erase(callback_id) > 0;
    }

   private:
    T curr_value_;
    std::unordered_map<PropUpdateCallbackId, CallbackFunc> callbacks_;
  };

  EventedProperty<uint32_t> width_;
  EventedProperty<uint32_t> height_;
  EventedProperty<gfx::Math::Matrix2d<float>> view_proj_matrix_;

  // @TODO(se) should this be an EventedProperty?
  ViewRenderOptions view_render_options_;

  bool force_mark_uniform_update_;
};

}  // namespace QueryRenderer
