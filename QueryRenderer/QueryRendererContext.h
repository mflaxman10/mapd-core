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
#include "RenderSession.h"
#include "Scales/Types.h"
#include "Types.h"
#include "Utils/RapidJSONUtils.h"

namespace QueryRenderer {

typedef std::vector<GeomConfigShPtr> GeomConfigVector;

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
                                const RootCacheShPtr& qrmGpuCache,
                                ::GfxDriver::ShaderCompiler::BuilderShPtr shaderBuilder,
                                bool doHitTest = false,
                                bool doDepthTest = false);

  ~QueryRendererContext();

  const CudaMgr_Namespace::CudaMgr* getCudaMgr() const { return _cudaMgr; }
  const ::GfxDriver::ShaderCompiler::BuilderShPtr getShaderBuilder() const {
    return _shaderBuilder;
  }

  size_t getWidth() const { return _width; }
  size_t getHeight() const { return _height; }
  void setWidthHeight(const size_t width, const size_t height);

  const ::GfxDriver::Math::Matrix2d<float>& getViewProjMatrix() const {
    return _viewProjMatrix.getDataRef();
  }

  SessionId getUserId() const { return _renderSession->getSessionId(); }
  WidgetId getWidgetId() const { return _renderSession->getWidgetId(); }
  const RenderSession& getRenderSession() const { return *_renderSession; }

  bool doHitTest() const { return _doHitTest; }
  bool doDepthTest() const { return _doDepthTest; }
  bool supportsInt64() const { return _supportsInt64; }
  size_t numSamples() const {
    auto qrmGpuCache = _qrmGpuCache.lock();
    CHECK(qrmGpuCache);
    return qrmGpuCache->numSamples;
  }

  Executor* getExecutor() { return executor_; }
  QueryParseCB getQueryParseFunc() { return parseFunc_; }
  QueryExecCB getQueryExecutionFunc() { return execFunc_; }
  std::shared_ptr<RenderQueryExecuteTimer> getRenderTimer() const { return renderTimer_; }
  int16_t getNodeIdx() const { return nodeIdx_; }

  const RapidJSONUtils::JsonCachePtr& getJsonCachePtr() { return _jsonCache; }

  RootCacheShPtr getRootGpuCache() { return _qrmGpuCache.lock(); }
  QueryRenderCompositorShPtr getCompositorPtr() {
    auto rootCache = getRootGpuCache();
    CHECK(rootCache);
    return rootCache->compositorPtr;
  }
  const RootCacheShPtr getRootGpuCache() const { return _qrmGpuCache.lock(); }

  bool hasDataTable(const std::string& tableName) const;
  QueryDataTableShPtr getDataTable(const std::string& tableName) const;
  int getDataIndex(const std::string& tableName) const;

  bool hasProjection(const std::string& projectionConfigName) const;
  ProjectionShPtr getProjection(const std::string& projectionConfigName) const;

  bool hasScale(const std::string& scaleConfigName) const;
  ScaleShPtr getScale(const std::string& scaleConfigName) const;

  bool isJSONCacheUpToDate(const rapidjson::Pointer& objPath,
                           const rapidjson::Value& obj);
  const rapidjson::Value* getJSONObj(const rapidjson::Pointer& objPath);
  bool jsonNeedsUpdating() const;

  const GeomConfigVector getGeomConfigsForPassIdx(const uint16_t passIdx) const;
  size_t getNumTotalMarks() const;
  size_t getNumAggRenderableMarks() const;
  size_t getNumSoloAggRenderableMarks() const;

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

  std::set<GpuId> getUsedGpus() const;

  void addAccumulatorScale(const std::string& scaleName);
  void removeAccumulatorScale(const std::string& scaleName);

  bool isLeafRender() const;
  bool isAggregatorRender() const;
  bool isReadyForRender() const {
    return (!isLeafRender() && !isAggregatorRender()) ||
           getCurrentAggWriteMode() == DistribDataAggMode::POST_AGGREGATION;
  }
  void setAggWriteMode(const DistribDataAggMode aggMode) { _currWriteMode = aggMode; }

  const AggDataMap& getAggDataMapRef(const DistribDataAggMode aggMode) const;
  AggDataMap getAggDataMapAndClearOpp();

  DistribDataAggMode getCurrentAggWriteMode() const { return _currWriteMode; }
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
                                const DistribDataAggMode aggMode);
  void setAggDataMap(const AggDataMap& aggMap, const DistribDataAggMode aggMode);
  void setAggData(const std::string& evaluatorName,
                  const std::string& tableName,
                  const std::string& attrName,
                  const std::string& opType,
                  const AggDataList& value,
                  const DistribDataAggMode aggMode);

  std::string getVegaMetaData() const;

  friend class QueryRenderer;

 private:
  struct ProjectionName {};
  typedef boost::multi_index_container<
      ProjectionShPtr,
      boost::multi_index::indexed_by<
          boost::multi_index::random_access<>,
          // hashed on name
          boost::multi_index::hashed_unique<
              boost::multi_index::tag<ProjectionName>,
              boost::multi_index::
                  const_mem_fun<JSONRefObject, std::string, &JSONRefObject::getName>>>>
      ProjectionConfigMap;
  typedef ProjectionConfigMap::index<ProjectionName>::type ProjectionConfigMap_by_name;

  struct ScaleName {};
  typedef boost::multi_index_container<
      ScaleShPtr,
      boost::multi_index::indexed_by<
          boost::multi_index::random_access<>,

          // hashed on name
          boost::multi_index::hashed_unique<
              boost::multi_index::tag<ScaleName>,
              boost::multi_index::
                  const_mem_fun<JSONRefObject, std::string, &JSONRefObject::getName>>>>
      ScaleConfigMap;

  typedef ScaleConfigMap::index<ScaleName>::type ScaleConfigMap_by_name;

  // extracts a data table's type as a key
  struct DataTableTypeKey {
    // result_type typedef required by boost
    typedef int result_type;

    result_type operator()(
        const QueryDataTableJSONShPtr& table) const;  // operator() must be const
  };

  struct DataTableName {};
  struct DataTableType {};
  typedef boost::multi_index_container<
      QueryDataTableJSONShPtr,
      boost::multi_index::indexed_by<
          boost::multi_index::random_access<>,

          // hashed on name
          boost::multi_index::hashed_unique<
              boost::multi_index::tag<DataTableName>,
              boost::multi_index::
                  const_mem_fun<JSONRefObject, std::string, &JSONRefObject::getName>>,

          boost::multi_index::hashed_non_unique<boost::multi_index::tag<DataTableType>,
                                                DataTableTypeKey>>>
      DataTableMap;

  typedef DataTableMap::index<DataTableName>::type DataTableMap_by_name;
  typedef DataTableMap::index<DataTableType>::type DataTableMap_by_type;

  typedef std::shared_ptr<BaseMark> GeomConfigShPtr;

  typedef std::unordered_map<RefCallbackId, RefEventCallback> EventCallbackMap;
  typedef std::array<EventCallbackMap, static_cast<size_t>(RefEventType::ALL)>
      EventCallbacksArray;

  typedef std::unordered_map<std::string, EventCallbacksArray> EventCallbacksByNameMap;
  typedef std::unordered_map<int, EventCallbacksByNameMap> EventCallbacksMap;

  CudaMgr_Namespace::CudaMgr* _cudaMgr;
  std::weak_ptr<RootCache> _qrmGpuCache;
  ::GfxDriver::ShaderCompiler::BuilderShPtr _shaderBuilder;

  DataTableMap _dataTableMap;
  ProjectionConfigMap _projectionConfigMap;
  ScaleConfigMap _scaleConfigMap;
  GeomConfigVector _geomConfigs;

  std::unordered_set<std::string> _accumulatorScales;

  Executor* executor_;
  QueryParseCB parseFunc_;
  QueryExecCB execFunc_;
  std::shared_ptr<RenderQueryExecuteTimer> renderTimer_;
  int16_t nodeIdx_;

  const RenderSession* _renderSession;

  bool _doHitTest;
  bool _doDepthTest;
  bool _supportsInt64;

  RapidJSONUtils::JsonCachePtr _jsonCache;

  RefCallbackId _currCbId;
  EventCallbacksMap _eventCallbacksMap;

  PropUpdateCallbackId _currPropCbId;

  QueryDataLayoutShPtr _queryDataLayoutPtr;

  DistribDataAggMode _currWriteMode;
  AggDataMap _preAggData;
  AggDataMap _postAggData;

  inline const AggDataMap* const _getAggMapFromMode(
      const DistribDataAggMode aggMode) const {
    switch (aggMode) {
      case DistribDataAggMode::PRE_AGGREGATION:
        return &_preAggData;
      case DistribDataAggMode::POST_AGGREGATION:
        return &_postAggData;
    }
    CHECK(false);
    return &_preAggData;
  }

  inline std::pair<AggDataMap*, AggDataMap*> _getAggMapAndOppositeFromMode(
      const DistribDataAggMode aggMode) {
    switch (aggMode) {
      case DistribDataAggMode::PRE_AGGREGATION:
        return std::make_pair(&_preAggData, &_postAggData);
      case DistribDataAggMode::POST_AGGREGATION:
        return std::make_pair(&_postAggData, &_preAggData);
    }
    CHECK(false);
    return std::make_pair(&_preAggData, &_postAggData);
  }

  void _clear(bool preserveDimensions = false);
  void _updateConfigGpuResources();
  void _postJSONUpdate();

  void _update();

  // TODO(croot): find a better way to handle evented properties generically
  template <typename T>
  class EventedProperty {
    using TParam = typename std::conditional<std::is_fundamental<T>::value, T, T&>::type;
    typedef std::function<void(const TParam, const TParam)> CallbackFunc;

   public:
    EventedProperty() : currval() {}
    EventedProperty(const TParam propDefault) : currval(propDefault) {}

    EventedProperty& operator=(const TParam newval) {
      if (newval != currval) {
        auto oldval = currval;
        currval = newval;
        for (auto& itr : callbacks) {
          itr.second(currval, oldval);
        }
      }
      return *this;
    }

    const T& getDataRef() const { return currval; }

    operator T() const { return currval; }

    void addCallback(const PropUpdateCallbackId cbId, CallbackFunc callback) {
      CHECK(callbacks.find(cbId) == callbacks.end());
      callbacks.insert({cbId, callback});
    }

    bool removeCallback(const PropUpdateCallbackId cbId) {
      return callbacks.erase(cbId) > 0;
    }

   private:
    T currval;
    std::unordered_map<PropUpdateCallbackId, CallbackFunc> callbacks;
  };

  EventedProperty<size_t> _width;
  EventedProperty<size_t> _height;
  EventedProperty<::GfxDriver::Math::Matrix2d<float>> _viewProjMatrix;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYRENDERERCONTEXT_H_
