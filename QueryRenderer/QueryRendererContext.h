#ifndef QUERYRENDERER_QUERYRENDERERCONTEXT_H_
#define QUERYRENDERER_QUERYRENDERERCONTEXT_H_

#include <CudaMgr/CudaMgr.h>
#include <GfxDriver/Math/Matrix2d.h>
#include <GfxDriver/ShaderCompiler/Types.h>
#include "Data/Transforms/Enums.h"
#include "Data/Types.h"
#include "Marks/Types.h"
#include "Projections/Types.h"
#include "QueryRenderer.h"
#include "Scales/Types.h"
#include "Types.h"

#include "JSONRefObject.h"
#include "Utils/RapidJSONUtils.h"

#include <unordered_map>

namespace QueryRenderer {

using MarkConfigVector = std::vector<BaseMark*>;

struct VegaMetaData {
  // Unique short name use for naming test artifacts
  // Distinct from standard "Title" vega property which has no constraints
  std::string shortName;

  // Debug / Test data
  GfxDriver::ShaderArtifactTypeBits shaderArtifactsToSave =
      GfxDriver::ShaderArtifactTypeBits::kNone;
};

//
// QueryRendererContext
//
class QueryRendererContext {
 public:
  // different write-modes for storing distributed aggregation data
  // PRE_AGGREGATION refers to the mode where the leaves are generating
  // aggregated data per-leaf, but hasn't been fully merged with the
  // other leaves' data.
  // POST_AGGREGATION refers to leaf-merging has been performed, and
  // the aggregated data has been set by the aggregator.
  enum class DistribDataAggMode { PRE_AGGREGATION = 0, POST_AGGREGATION };
  explicit QueryRendererContext(CudaMgr_Namespace::CudaMgr* cudaMgr,
                                const RenderSession* render_session,
                                RootCache& qrmGpuCache,
                                GfxDriver::ShaderManager& shaderMgr,
                                bool doHitTest = false,
                                bool doDepthTest = false);

  ~QueryRendererContext();

  // system components
  const CudaMgr_Namespace::CudaMgr* getCudaMgr() const { return cudaMgr_; }
  GfxDriver::ShaderManager& getShaderManager() const { return shaderMgr_; }

  // Metadata (may be null)
  const VegaMetaData* getMetaData() const;

  // View definition
  size_t getWidth() const { return width_; }
  size_t getHeight() const { return height_; }

  const GfxDriver::Math::Matrix2d<float>& getViewProjMatrix() const;

  // User Session
  SessionId getUserId() const;
  WidgetId getWidgetId() const;
  const RenderSession& getRenderSession() const;

  // Hit testing
  bool doHitTest() const { return doHitTest_; }
  bool doDepthTest() const { return doDepthTest_; }
  size_t numSamples() const;

  // QueryEngine / Executor
  Executor* getExecutor() const { return executor_; }
  QueryParseCB getQueryParseFunc() const { return parseFunc_; }
  QueryExecCB getQueryExecutionFunc() const { return execFunc_; }
  std::shared_ptr<RenderQueryExecuteTimer> getRenderTimer() const { return renderTimer_; }
  int16_t getNodeIdx() const { return nodeIdx_; }

  // JSON parser
  const rapidjson::Value* getJsonCachePtr() const;

  bool isJSONCacheUpToDate(const rapidjson::Pointer& prev_path,
                           const JSONLocation& obj_loc) const;
  JSONLocation getJSONObj(const rapidjson::Pointer& objPath);
  bool jsonNeedsUpdating() const;

  // Global context
  inline RootCache& getRootGpuCache() { return qrmGpuCache_; }
  inline const RootCache& getRootGpuCache() const { return qrmGpuCache_; }

  // Compositor
  QueryRenderCompositor* getCompositorPtr();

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
  void setAggWriteMode(const DistribDataAggMode aggMode) { currWriteMode_ = aggMode; }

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

  VegaMetaDataUqPtr vegaMetaData_;
  DataTableMap dataTableMap_;
  ProjectionConfigMap projectionConfigMap_;
  ScaleConfigMap scaleConfigMap_;
  MarkUqPtrVector markConfigs_;

  std::unordered_set<std::string> accumulatorScales_;

  //
  // System
  //
  CudaMgr_Namespace::CudaMgr* cudaMgr_;
  RootCache& qrmGpuCache_;
  GfxDriver::ShaderManager& shaderMgr_;

  //
  // QueryEngine / Executor
  //
  Executor* executor_;
  QueryParseCB parseFunc_;
  QueryExecCB execFunc_;
  std::shared_ptr<RenderQueryExecuteTimer> renderTimer_;
  int16_t nodeIdx_;

  const RenderSession* renderSession_;

  // Hit testing
  bool doHitTest_;
  bool doDepthTest_;

  RapidJSONUtils::JsonCacheUqPtr jsonCache_;

  QueryDataLayoutShPtr queryDataLayoutPtr_;

  DistribDataAggMode currWriteMode_;
  AggDataMap preAggData_;
  AggDataMap postAggData_;

  inline const AggDataMap* const getAggMapFromMode_(
      const DistribDataAggMode aggMode) const {
    switch (aggMode) {
      case DistribDataAggMode::PRE_AGGREGATION:
        return &preAggData_;
      case DistribDataAggMode::POST_AGGREGATION:
        return &postAggData_;
    }
    CHECK(false);
    return &preAggData_;
  }

  inline std::pair<AggDataMap*, AggDataMap*> getAggMapAndOppositeFromMode_(
      const DistribDataAggMode aggMode) {
    switch (aggMode) {
      case DistribDataAggMode::PRE_AGGREGATION:
        return std::make_pair(&preAggData_, &postAggData_);
      case DistribDataAggMode::POST_AGGREGATION:
        return std::make_pair(&postAggData_, &preAggData_);
    }
    CHECK(false);
    return std::make_pair(&preAggData_, &postAggData_);
  }

  void setWidthHeight_(const size_t width, const size_t height);

  void clear_(bool preserveDimensions = false);
  void updateConfigGpuResources_();
  void postJSONUpdate_();

  void update_();
  bool isReadyForRenderInternal_(const BaseScale& scale) const;

  //
  // Events
  //
  using EventCallbackMap = std::unordered_map<RefCallbackId, RefEventCallback>;
  using EventCallbacksArray =
      std::array<EventCallbackMap, static_cast<size_t>(RefEventType::ALL)>;

  using EventCallbacksByNameMap = std::unordered_map<std::string, EventCallbacksArray>;
  using EventCallbacksMap = std::unordered_map<int, EventCallbacksByNameMap>;

  RefCallbackId currCbId_;
  EventCallbacksMap eventCallbacksMap_;
  PropUpdateCallbackId currPropCbId_;

  template <typename T>
  class EventedProperty {
    using TParam = typename std::conditional<std::is_fundamental<T>::value, T, T&>::type;
    using CallbackFunc = std::function<void(const TParam, const TParam)>;

   public:
    EventedProperty() : currval_() {}
    EventedProperty(const TParam propDefault) : currval_(propDefault) {}

    EventedProperty& operator=(const TParam newval) {
      if (newval != currval_) {
        auto oldval = currval_;
        currval_ = newval;
        for (auto& itr : callbacks_) {
          itr.second(currval_, oldval);
        }
      }
      return *this;
    }

    const T& getDataRef() const { return currval_; }

    operator T() const { return currval_; }

    void addCallback(const PropUpdateCallbackId cbId, CallbackFunc callback) {
      CHECK(callbacks_.find(cbId) == callbacks_.end());
      callbacks_.insert({cbId, callback});
    }

    bool removeCallback(const PropUpdateCallbackId cbId) {
      return callbacks_.erase(cbId) > 0;
    }

   private:
    T currval_;
    std::unordered_map<PropUpdateCallbackId, CallbackFunc> callbacks_;
  };

  EventedProperty<size_t> width_;
  EventedProperty<size_t> height_;
  EventedProperty<::GfxDriver::Math::Matrix2d<float>> viewProjMatrix_;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYRENDERERCONTEXT_H_
