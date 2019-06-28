#include "Data/BaseQueryDataTable.h"
#include "Marks/BaseMark.h"
#include "Projections/Projection.h"
#include "QueryRenderer.h"
#include "RenderSession.h"
#include "Rendering/QueryFramebuffer.h"
#include "Rendering/QueryRenderCompositor.h"
#include "Scales/BaseScale.h"

#include <GfxDriver/Resources/ResourceManager.h>

#include <png.h>
#include <cstring>
#include <thread>
#include <vector>
#include "rapidjson/error/en.h"
#include "rapidjson/stringbuffer.h"
#include "rapidjson/writer.h"

namespace QueryRenderer {

QueryRendererContext::DataTableTypeKey::result_type
QueryRendererContext::DataTableTypeKey::operator()(
    const QueryDataTableJSONShPtr& table) const {
  auto dataTable = dynamic_cast<const BaseQueryDataTable*>(table.get());
  QueryDataTableType rtn(QueryDataTableType::UNSUPPORTED);
  if (dataTable) {
    rtn = dataTable->getType();
  }
  return static_cast<result_type>(rtn);
}

QueryRendererContext::QueryRendererContext(CudaMgr_Namespace::CudaMgr* cudaMgr,
                                           const RenderSession* render_session,
                                           RootCache& qrmGpuCache,
                                           GfxDriver::ShaderManager& shaderMgr,
                                           bool doHitTest,
                                           bool doDepthTest)
    : _cudaMgr(cudaMgr)
    , _qrmGpuCache(qrmGpuCache)
    , _shaderMgr(shaderMgr)
    , executor_(nullptr)
    , _renderSession(render_session)
    , _doHitTest(doHitTest)
    , _doDepthTest(doDepthTest)
    , _jsonCache(nullptr)
    , _currWriteMode(DistribDataAggMode::POST_AGGREGATION)
    , _currCbId(0)
    , _currPropCbId(0)
    , _width(0)
    , _height(0) {}

QueryRendererContext::~QueryRendererContext() {
  _clear();
}

void QueryRendererContext::_clear(bool preserveDimensions) {
  if (!preserveDimensions) {
    _width = 0;
    _height = 0;
  }
  _dataTableMap.clear();
  _projectionConfigMap.clear();
  _scaleConfigMap.clear();
  _markConfigs.clear();
  _eventCallbacksMap.clear();
  _jsonCache = nullptr;
}

void QueryRendererContext::_updateConfigGpuResources() {
  for (auto dataPtr : _dataTableMap) {
    auto dtPtr = std::dynamic_pointer_cast<BaseQueryDataTable>(dataPtr);
    CHECK(dtPtr);
    if (dtPtr->_initGpuResources(getRootGpuCache())) {
      auto jsonPtr = std::dynamic_pointer_cast<JSONRefObject>(dtPtr);
      if (jsonPtr) {
        fireRefEvent(RefEventType::UPDATE, jsonPtr);
      }
    }
  }

  for (auto& scalePtr : _scaleConfigMap) {
    if (scalePtr->getAccumRender() != nullptr) {
      scalePtr->getAccumRender()->initGpuResources(*this, false);
    }
  }

  for (auto& markItr : _markConfigs) {
    markItr->_initGpuResources(*this, false);
  }
}

void QueryRendererContext::_postJSONUpdate() {
  for (auto dataPtr : _dataTableMap) {
    dataPtr->_postJSONUpdate();
  }

  for (auto& scalePtr : _scaleConfigMap) {
    scalePtr->postJSONUpdate();
  }

  for (auto& markItr : _markConfigs) {
    markItr->_postJSONUpdate();
  }
}

void QueryRendererContext::_setWidthHeight(const size_t width, const size_t height) {
  _width = width;
  _height = height;

  auto fwidth = static_cast<float>(width);
  auto fheight = static_cast<float>(height);
  auto proja = 2.0f / fwidth;
  auto projb = 2.0f / fheight;
  ::GfxDriver::Math::Matrix2d<float> tmp = {{{proja, 0, 0, projb, -1, -1}}};
  _viewProjMatrix = tmp;
}

SessionId QueryRendererContext::getUserId() const {
  return _renderSession->getSessionId();
}
WidgetId QueryRendererContext::getWidgetId() const {
  return _renderSession->getWidgetId();
}
const RenderSession& QueryRendererContext::getRenderSession() const {
  return *_renderSession;
}

const GfxDriver::Math::Matrix2d<float>& QueryRendererContext::getViewProjMatrix() const {
  return _viewProjMatrix.getDataRef();
}

size_t QueryRendererContext::numSamples() const {
  return _qrmGpuCache.getNumSamples();
}

const rapidjson::Value* QueryRendererContext::getJsonCachePtr() const {
  return _jsonCache.get();
}

QueryRenderCompositor* QueryRendererContext::getCompositorPtr() {
  return getRootGpuCache().getCompositorPtr();
}

bool QueryRendererContext::hasDataTable(const std::string& tableName) const {
  auto& nameLookup = _dataTableMap.get<DataTableName>();
  return (nameLookup.find(tableName) != nameLookup.end());
}

QueryDataTableShPtr QueryRendererContext::getDataTable(
    const std::string& tableName) const {
  QueryDataTableShPtr rtn(nullptr);

  auto& nameLookup = _dataTableMap.get<DataTableName>();
  auto itr = nameLookup.find(tableName);
  if (itr != nameLookup.end()) {
    rtn = std::dynamic_pointer_cast<BaseQueryDataTable>(*itr);
    CHECK(rtn);
  }

  return rtn;
}

int QueryRendererContext::getDataIndex(const std::string& tableName) const {
  auto& nameLookup = _dataTableMap.get<DataTableName>();
  auto itr = nameLookup.find(tableName);
  if (itr != nameLookup.end()) {
    auto seqitr = _dataTableMap.project<0>(itr);
    return seqitr - _dataTableMap.begin();
  }
  return -1;
}

bool QueryRendererContext::hasProjection(const std::string& projectionConfigName) const {
  auto& nameLookup = _projectionConfigMap.get<ProjectionName>();
  return (nameLookup.find(projectionConfigName) != nameLookup.end());
}

ProjectionShPtr QueryRendererContext::getProjection(
    const std::string& projectionConfigName) const {
  ProjectionShPtr rtn(nullptr);

  auto& nameLookup = _projectionConfigMap.get<ProjectionName>();
  auto itr = nameLookup.find(projectionConfigName);
  if (itr != nameLookup.end()) {
    rtn = *itr;
  }

  return rtn;
}

bool QueryRendererContext::hasScale(const std::string& scaleConfigName) const {
  auto& nameLookup = _scaleConfigMap.get<ScaleName>();
  return (nameLookup.find(scaleConfigName) != nameLookup.end());
}

ScaleShPtr QueryRendererContext::getScale(const std::string& scaleConfigName) const {
  ScaleShPtr rtn(nullptr);

  auto& nameLookup = _scaleConfigMap.get<ScaleName>();
  auto itr = nameLookup.find(scaleConfigName);
  if (itr != nameLookup.end()) {
    rtn = *itr;
  }

  return rtn;
}

bool QueryRendererContext::isJSONCacheUpToDate(const rapidjson::Pointer& prev_path,
                                               const JSONLocation& obj_loc) const {
  if (!_jsonCache) {
    return false;
  }

  const rapidjson::Value* cachedVal = GetValueByPointer(*_jsonCache, prev_path);

  return (cachedVal ? (*cachedVal == obj_loc.getValueRef()) : false);
}

JSONLocation QueryRendererContext::getJSONObj(const rapidjson::Pointer& objPath) {
  return JSONLocation(getRenderSession(),
                      _jsonCache ? GetValueByPointer(*_jsonCache, objPath) : nullptr,
                      objPath);
}

bool QueryRendererContext::jsonNeedsUpdating() const {
  for (auto dataPtr : _dataTableMap) {
    if (dataPtr->jsonNeedsUpdating()) {
      return true;
    }
  }
  return false;
}

const MarkConfigVector QueryRendererContext::getMarkConfigsForPassIdx(
    const uint16_t passIdx) const {
  MarkConfigVector rtn;

  RUNTIME_EX_ASSERT(passIdx <= _markConfigs.size(),
                    "Invalid pass index: " + std::to_string(passIdx) +
                        ". There is at most " + std::to_string(_markConfigs.size()) +
                        " passes.");

  uint16_t passCnt(0);
  std::string activeAccumulator, currAccumulator;
  for (size_t i = 0; i < _markConfigs.size(); ++i) {
    if (_markConfigs[i]->hasAccumulator()) {
      currAccumulator = _markConfigs[i]->getAccumulatorScaleName();
      if (activeAccumulator != currAccumulator) {
        passCnt++;
        activeAccumulator = currAccumulator;
      }
    } else {
      activeAccumulator = "";
      passCnt++;
    }

    if (passCnt == passIdx + 1) {
      rtn.push_back(_markConfigs[i].get());
    } else if (passCnt > passIdx) {
      break;
    }
  }

  return rtn;
}

size_t QueryRendererContext::getNumTotalMarks() const {
  return _markConfigs.size();
}

void QueryRendererContext::buildMarkShaders(
    BaseMark& mark,
    const MarkGpuResourceSlot slot,
    GfxDriver::ShaderManager::BuilderShPtrVector builders) const {
  GfxDriver::DeviceContext::ContextGuard ctx_guard(nullptr, false);
  for (auto& itr : mark._perGpuData) {
    auto& qrmGpuData = itr.second.getRootPerGpuData();
    ctx_guard.activate(&qrmGpuData.getDeviceContext());
    auto shader = qrmGpuData.getResourceManager().createShader(builders);
    switch (slot) {
      case MarkGpuResourceSlot::kFill:
        itr.second.fillShaders.push_back(std::move(shader));
        break;
      case MarkGpuResourceSlot::kStroke:
        itr.second.strokeShaders.push_back(std::move(shader));
        break;
      default:
        CHECK(false);
    }
  }
  if (_vegaMetaData && (_vegaMetaData->shaderArtifactsToSave !=
                        GfxDriver::ShaderArtifactTypeBits::kNone)) {
    for (auto const builder : builders) {
      _shaderMgr.saveArtifacts(
          *builder, _vegaMetaData->shortName, _vegaMetaData->shaderArtifactsToSave);
    }
  }
}

void QueryRendererContext::clearMarkShaders(BaseMark& mark) const {
  GfxDriver::DeviceContext::ContextGuard ctx_guard(nullptr, false);
  for (auto& itr : mark._perGpuData) {
    auto& qrmGpuData = itr.second.getRootPerGpuData();
    ctx_guard.activate(&qrmGpuData.getDeviceContext());
    itr.second.fillShaders.clear();
    itr.second.strokeShaders.clear();
  }
}

bool QueryRendererContext::drawMark(BaseMark& mark,
                                    const GfxDriver::DeviceContext& deviceContext) const {
  auto itr = mark._perGpuData.find(deviceContext.getGpuId());
  if (itr == mark._perGpuData.end() || mark._isEmpty) {
    return false;
  }
  return mark.draw(deviceContext, itr->second);
}

namespace {
bool isAggRenderableMark(const BaseQueryDataTableSQLJSON* query_data_ptr) {
  if (!query_data_ptr ||
      (query_data_ptr->getResultRows() && !query_data_ptr->couldRunInSitu())) {
    return true;
  }
  return false;
}
}  // namespace

size_t QueryRendererContext::getNumAggRenderableMarks() const {
  // TODO(croot): Improve the logic here to determine what's determined an agg query and
  // what's not. Perhaps add a bool to BaseQueryDataTableJSON that is true if it's an agg
  // query or not.
  // TODO(scb): elaborating on the above, I would generalize this even further by having
  // some way to pass along query properties. A set of bit flags for boolean stuff, and if
  // needed a lightweight class or struct that carries additional information / has
  // useful functions. Another use case is the sql string parsing I had to add to symbols
  // to handle the binning case.
  return std::count_if(
      _markConfigs.begin(), _markConfigs.end(), [](const BaseMarkUqPtr& markConfig) {
        auto dataPtr = markConfig->getDataPtr();
        if (dataPtr) {
          auto queryDataPtr =
              std::dynamic_pointer_cast<const BaseQueryDataTableSQLJSON>(dataPtr);
          return isAggRenderableMark(queryDataPtr.get());
        } else {
          return true;
        }
        return false;
      });
}

size_t QueryRendererContext::getNumSoloAggRenderableMarks() const {
  return std::count_if(
      _markConfigs.begin(), _markConfigs.end(), [](const BaseMarkUqPtr& markConfig) {
        const auto dataRefPtrs = markConfig->getDataRefs();
        for (const auto& dataRefPtr : dataRefPtrs) {
          auto queryDataPtr = dynamic_cast<BaseQueryDataTableSQLJSON*>(dataRefPtr.get());
          if (!isAggRenderableMark(queryDataPtr)) {
            return false;
          } else if (!queryDataPtr) {
            auto querySourceDataPtr =
                dynamic_cast<QuerySourceDataTable*>(dataRefPtr.get());
            if (querySourceDataPtr) {
              auto source = querySourceDataPtr->getSourceDataRef();
              queryDataPtr = dynamic_cast<BaseQueryDataTableSQLJSON*>(source.get());
              if (!isAggRenderableMark(queryDataPtr)) {
                return false;
              }
            }
          }
        }
        return true;
      });
}

RefCallbackId QueryRendererContext::subscribeToRefEvent(const RefEventType eventType,
                                                        const RefObjShPtr& eventObj,
                                                        RefEventCallback cb) {
  auto refType = eventObj->getRefType();
  const std::string& eventObjName = eventObj->getNameRef();

  switch (refType) {
    case RefType::DATA: {
      RUNTIME_EX_ASSERT(hasDataTable(eventObjName),
                        "QueryRendererContext " + std::string(*_renderSession) +
                            ": Cannot subscribe to event for data table \"" +
                            eventObj->getNameRef() +
                            "\". The data table does not exist.");
    } break;
    case RefType::SCALE:
      RUNTIME_EX_ASSERT(hasScale(eventObjName),
                        "QueryRendererContext " + std::string(*_renderSession) +
                            ": Cannot subscribe to event for scale \"" +
                            eventObj->getNameRef() + "\". The scale does not exist.");
      break;
    case RefType::PROJECTION:
      RUNTIME_EX_ASSERT(hasProjection(eventObjName),
                        "QueryRendererContext " + std::string(*_renderSession) +
                            ": Cannot subscribe to event for projection \"" +
                            eventObj->getNameRef() +
                            "\". The projection does not exist.");
      break;
    default:
      THROW_RUNTIME_EX("QueryRendererContext " + std::string(*_renderSession) +
                       ": Cannot subscribe to event for an object of type " +
                       to_string(refType) + ". " + to_string(refType) +
                       " is an unsupported type.");
  }

  auto refTypeConv = static_cast<int>(refType);
  auto id = ++_currCbId;

  EventCallbacksByNameMap::iterator nameItr;
  EventCallbacksMap::iterator typeItr;

  if ((typeItr = _eventCallbacksMap.find(refTypeConv)) == _eventCallbacksMap.end()) {
    EventCallbacksByNameMap nameMap = {{eventObjName, EventCallbacksArray()}};
    typeItr = _eventCallbacksMap.insert(typeItr,
                                        std::make_pair(refTypeConv, std::move(nameMap)));
    nameItr = typeItr->second.begin();
  } else if ((nameItr = typeItr->second.find(eventObjName)) == typeItr->second.end()) {
    nameItr = typeItr->second.insert(nameItr,
                                     std::make_pair(eventObjName, EventCallbacksArray()));
  }

  size_t idx = static_cast<size_t>(eventType);
  if (eventType == RefEventType::ALL) {
    for (size_t i = 0; i < idx; ++i) {
      CHECK(nameItr->second[i].emplace(id, cb).second);
    }
  } else {
    CHECK(nameItr->second[idx].emplace(id, cb).second);
  }

  return id;
}

void QueryRendererContext::unsubscribeFromRefEvent(const RefEventType eventType,
                                                   const RefObjShPtr& eventObj,
                                                   const RefCallbackId cbId) {
  EventCallbacksByNameMap::iterator nitr;
  EventCallbacksMap::iterator mitr;
  EventCallbackMap::iterator sitr;

  const std::string& eventObjName = eventObj->getNameRef();
  auto refType = static_cast<int>(eventObj->getRefType());

  if ((mitr = _eventCallbacksMap.find(refType)) != _eventCallbacksMap.end() &&
      (nitr = mitr->second.find(eventObjName)) != mitr->second.end()) {
    size_t idx = static_cast<size_t>(eventType);

    if (eventType == RefEventType::ALL) {
      for (size_t i = 0; i < idx; ++i) {
        if ((sitr = nitr->second[i].find(cbId)) != nitr->second[i].end()) {
          nitr->second[i].erase(sitr);
        }
      }
    } else {
      if ((sitr = nitr->second[idx].find(cbId)) != nitr->second[idx].end()) {
        nitr->second[idx].erase(sitr);
      }
    }

    if (!nitr->second[0].size() && !nitr->second[1].size() && !nitr->second[2].size()) {
      mitr->second.erase(eventObjName);
    }
    if (!mitr->second.size()) {
      _eventCallbacksMap.erase(refType);
    }
  }

  // TODO(croot): throw an error or warning?
}

PropUpdateCallbackId QueryRendererContext::subscribeToPropEvent(
    const std::string& propName,
    std::function<void(const size_t, const size_t)> cbFunc) {
  auto cbId = ++_currPropCbId;
  if (propName == "width") {
    _width.addCallback(cbId, cbFunc);
  } else if (propName == "height") {
    _height.addCallback(cbId, cbFunc);
  } else {
    _currPropCbId--;  // restore callback id
    THROW_RUNTIME_EX("Invalid size_t property: " + propName);
  }

  return cbId;
}

PropUpdateCallbackId QueryRendererContext::subscribeToPropEvent(
    const std::string& propName,
    std::function<void(const ::GfxDriver::Math::Matrix2d<float>&,
                       const ::GfxDriver::Math::Matrix2d<float>&)> cbFunc) {
  auto cbId = ++_currPropCbId;
  if (propName == "viewProjMatrix") {
    _viewProjMatrix.addCallback(cbId, cbFunc);
  } else {
    _currPropCbId--;  // restore callback id
    THROW_RUNTIME_EX("Invalid matrix2d property: " + propName);
  }

  return cbId;
}

void QueryRendererContext::unsubscribeFromPropEvent(const PropUpdateCallbackId cbId) {
  if (_width.removeCallback(cbId) || _height.removeCallback(cbId) ||
      _viewProjMatrix.removeCallback(cbId)) {
    return;
  }
  THROW_RUNTIME_EX("Invalid callback id: " + std::to_string(cbId));
}

std::set<GpuId> QueryRendererContext::getUsedGpus() const {
  std::set<GpuId> rtn;

  for (auto& markConfig : _markConfigs) {
    for (auto gpuId : markConfig->getUsedGpus()) {
      rtn.insert(gpuId);
    }
  }

  return rtn;
}

void QueryRendererContext::addAccumulatorScale(const std::string& scaleName) {
  _accumulatorScales.insert(scaleName);
}

void QueryRendererContext::removeAccumulatorScale(const std::string& scaleName) {
  _accumulatorScales.erase(scaleName);
}

bool QueryRendererContext::isLeafRender() const {
  return nodeIdx_ >= 0 && nodeIdx_ < QueryRenderManager::AGGREGATOR_NODE_IDX;
}

bool QueryRendererContext::isAggregatorRender() const {
  return nodeIdx_ == QueryRenderManager::AGGREGATOR_NODE_IDX;
}

bool QueryRendererContext::_isReadyForRenderInternal(const BaseScale& scale) const {
  auto data_refs = scale.getDataRefs();
  for (auto data_ref : data_refs) {
    auto json_data_ref = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(data_ref);
    if (json_data_ref) {
      if (_preAggData.find(json_data_ref->getNameRef()) != _preAggData.end()) {
        return false;
      }
    }
  }
  return true;
}

bool QueryRendererContext::isReadyForRender(const BaseScale& scale) const {
  if (!isLeafRender() && !isAggregatorRender()) {
    return true;
  }
  return _isReadyForRenderInternal(scale);
}

bool QueryRendererContext::isReadyForRender(const BaseMark& mark) const {
  if (!isLeafRender() && !isAggregatorRender()) {
    return true;
  }
  auto mark_scales = mark.getScaleRefs();
  for (const auto scale : mark_scales) {
    if (!_isReadyForRenderInternal(*scale)) {
      return false;
    }
  }
  return true;
}

const AggDataMap& QueryRendererContext::getAggDataMapRef(
    const DistribDataAggMode aggMode) const {
  const auto used_agg_data = _getAggMapFromMode(aggMode);
  return *used_agg_data;
}

AggDataMap QueryRendererContext::getAggDataMapAndClearOpp() {
  AggDataMap *currAggData, *oppAggData;
  std::tie(currAggData, oppAggData) = _getAggMapAndOppositeFromMode(
      isAggregatorRender() ? DistribDataAggMode::POST_AGGREGATION
                           : DistribDataAggMode::PRE_AGGREGATION);
  oppAggData->clear();
  return *currAggData;
}

bool QueryRendererContext::hasAggData(const DistribDataAggMode aggMode) const {
  const auto used_agg_data = _getAggMapFromMode(aggMode);
  return used_agg_data->size();
}

bool QueryRendererContext::hasAggData(const std::string& evaluatorName,
                                      const DistribDataAggMode aggMode) const {
  const auto used_agg_data = _getAggMapFromMode(aggMode);
  if (used_agg_data->size()) {
    auto itr = used_agg_data->find(evaluatorName);
    return (itr != used_agg_data->end() && itr->second.size());
  }
  return false;
}

bool QueryRendererContext::hasAggData(const std::string& evaluatorName,
                                      const std::string& tableName,
                                      const std::string& attrName,
                                      const std::string& opType,
                                      const DistribDataAggMode aggMode) const {
  const auto used_agg_data = _getAggMapFromMode(aggMode);

  try {
    auto& evalmap = used_agg_data->at(evaluatorName);
    auto& attrmap = evalmap.at(tableName);
    auto& opmap = attrmap.at(attrName);
    opmap.at(opType);
  } catch (std::out_of_range& err) {
    return false;
  }

  return true;
}

namespace {
std::string to_string(const QueryRendererContext::DistribDataAggMode mode) {
  switch (mode) {
    case QueryRendererContext::DistribDataAggMode::PRE_AGGREGATION:
      return "pre";
    case QueryRendererContext::DistribDataAggMode::POST_AGGREGATION:
      return "post";
  }
  CHECK(false);
  return "";
}
}  // namespace

const AggDataList& QueryRendererContext::getAggData(
    const std::string& evaluatorName,
    const std::string& tableName,
    const std::string& attrName,
    const std::string& opType,
    const DistribDataAggMode aggMode) const {
  const auto used_agg_data = _getAggMapFromMode(aggMode);
  try {
    auto& tablemap = used_agg_data->at(evaluatorName);
    try {
      auto& attrmap = tablemap.at(tableName);
      try {
        auto& opmap = attrmap.at(attrName);
        try {
          return opmap.at(opType);
        } catch (std::out_of_range& err) {
          THROW_RUNTIME_EX("Cannot get " + to_string(aggMode) +
                           " aggregate data for operator " + opType + " for attr \"" +
                           attrName + "\" in table \"" + tableName +
                           "\" for evaluator \"" + evaluatorName + "\".");
        }
      } catch (std::out_of_range& err) {
        THROW_RUNTIME_EX("Cannot get " + to_string(aggMode) +
                         " aggregate data for attr \"" + attrName + "\" in table \"" +
                         tableName + "\" for evaluator \"" + evaluatorName + "\".");
      }
    } catch (std::out_of_range& err) {
      THROW_RUNTIME_EX("Cannot get " + to_string(aggMode) +
                       " aggregate data for table \"" + tableName +
                       "\" for evaluator \"" + evaluatorName + "\".");
    }
  } catch (std::out_of_range& err) {
    THROW_RUNTIME_EX("Cannot get " + to_string(aggMode) +
                     " aggregate data for evaluator \"" + evaluatorName + "\".");
  }

  CHECK(false);
  return used_agg_data->begin()->second.begin()->second.begin()->second.begin()->second;
}

void QueryRendererContext::setAggDataMap(const AggDataMap& aggMap,
                                         const DistribDataAggMode aggMode) {
  AggDataMap *currAggData, *oppAggData;
  std::tie(currAggData, oppAggData) = _getAggMapAndOppositeFromMode(aggMode);
  oppAggData->clear();  // clear out the other map
  *currAggData = aggMap;
  _currWriteMode = aggMode;

  if (aggMode == DistribDataAggMode::POST_AGGREGATION) {
    // force an update of any marks/scales that reference the data tables in the agg map.
    auto& dataLookup = _dataTableMap.get<DataTableName>();
    for (auto& eval_item : aggMap) {
      auto dataitr = dataLookup.find(eval_item.first);
      if (dataitr != dataLookup.end()) {
        auto sourceDataTable = dynamic_cast<QuerySourceDataTable*>(dataitr->get());
        CHECK(sourceDataTable);
        sourceDataTable->_markAggXformsDirtyAfterRenderStep();
        fireRefEvent(RefEventType::UPDATE, *dataitr);
      }
    }
    _postJSONUpdate();  // clear out any post-update flags that might have been set
                        // in the above UPDATE event fire.
  }
}

void QueryRendererContext::setAggData(const std::string& evaluatorName,
                                      const std::string& tableName,
                                      const std::string& attrName,
                                      const std::string& opType,
                                      const AggDataList& value,
                                      const DistribDataAggMode aggMode) {
  AggDataMap* used_agg_data = nullptr;
  switch (aggMode) {
    case DistribDataAggMode::PRE_AGGREGATION:
      used_agg_data = &_preAggData;
      break;
    case DistribDataAggMode::POST_AGGREGATION:
      used_agg_data = &_postAggData;
      break;
  }
  CHECK(used_agg_data);
  (*used_agg_data)[evaluatorName][tableName][attrName][opType] = value;
  _currWriteMode = aggMode;
}

void QueryRendererContext::clearAggDataForEvaluator(const std::string& evaluatorName) {
  auto aggMap = isAggregatorRender() ? &_postAggData : &_preAggData;
  aggMap->erase(evaluatorName);
}

std::string QueryRendererContext::serializeToVega() const {
  rapidjson::StringBuffer s;
  rapidjson::Writer<rapidjson::StringBuffer> writer(s);

  rapidjson::Document d;
  auto& allocator = d.GetAllocator();

  d.SetObject();
  std::unique_ptr<rapidjson::Value> arrval;
  std::unordered_set<std::string> visited_scales;
  std::for_each(_markConfigs.begin(),
                _markConfigs.end(),
                [&arrval, &allocator, &visited_scales](const BaseMarkUqPtr& markConfig) {
                  const auto scales = markConfig->getScaleRefs();
                  for (const auto& scale : scales) {
                    if ((scale->hasDataRef() ||
                         scale->getAccumulatorType() == AccumulatorType::kDensity) &&
                        visited_scales.find(scale->getName()) == visited_scales.end()) {
                      if (!arrval) {
                        arrval =
                            std::make_unique<rapidjson::Value>(rapidjson::kArrayType);
                      }
                      arrval->PushBack(scale->toJSON(&allocator), allocator);
                      visited_scales.insert(scale->getName());
                    }
                  }
                });
  if (arrval) {
    d.AddMember("scales", *arrval, allocator);
  }
  d.Accept(writer);
  return s.GetString();
}

void QueryRendererContext::fireRefEvent(const RefEventType eventType,
                                        const RefObjShPtr& eventObj) {
  CHECK(eventType != RefEventType::ALL);

  EventCallbacksByNameMap::iterator nitr;
  EventCallbacksMap::iterator mitr;

  auto refType = static_cast<int>(eventObj->getRefType());
  auto& eventObjName = eventObj->getNameRef();

  if ((mitr = _eventCallbacksMap.find(refType)) != _eventCallbacksMap.end() &&
      (nitr = mitr->second.find(eventObjName)) != mitr->second.end()) {
    size_t idx = static_cast<size_t>(eventType);

    std::vector<RefEventCallback> callbacksToCall(nitr->second[idx].size());

    int i = 0;
    for (auto& cb : nitr->second[idx]) {
      // callbacks have the ability to subscribe and unsubscribe from the events
      // so we can't just call them here while looping through the data structure
      // that holds the callbacks as that data structure can be modified mid-stream.
      // So we'll store an additional data structure for all callbacks that need
      // calling and call them.
      callbacksToCall[i++] = cb.second;
    }

    for (auto& cb : callbacksToCall) {
      cb(eventType, eventObj);
    }
  }

  // TODO(croot): throw an error or warning if eventObj not found in map?
}

void QueryRendererContext::fireRefEvent(const RefEventType eventType,
                                        const JSONRefObject* eventObj) {
  auto sptr = dynamic_cast<const BaseScale*>(eventObj);
  if (sptr) {
    auto& scaleLookup = _scaleConfigMap.get<ScaleName>();
    auto sitr = scaleLookup.find(eventObj->getName());
    CHECK(sitr != scaleLookup.end());
    fireRefEvent(eventType, *sitr);
  } else {
    auto dptr = dynamic_cast<const BaseQueryDataTableJSON*>(eventObj);
    RUNTIME_EX_ASSERT(dptr,
                      "Cannot find the JSON object \"" + eventObj->getName() +
                          "\" as either a valid scale or data json object. Cannot fire "
                          "reference event type " +
                          to_string(eventType) + ".");
    auto& dataLookup = _dataTableMap.get<DataTableName>();
    auto ditr = dataLookup.find(eventObj->getName());

    fireRefEvent(eventType, *ditr);
  }
}

void QueryRendererContext::_update() {
  for (auto& markConfig : _markConfigs) {
    markConfig->update();
  }
}

}  // namespace QueryRenderer
