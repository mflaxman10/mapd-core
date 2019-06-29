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
  auto data_table = dynamic_cast<const BaseQueryDataTable*>(table.get());
  QueryDataTableType rtn(QueryDataTableType::UNSUPPORTED);
  if (data_table) {
    rtn = data_table->getType();
  }
  return static_cast<result_type>(rtn);
}

QueryRendererContext::QueryRendererContext(CudaMgr_Namespace::CudaMgr* cudaMgr,
                                           const RenderSession* render_session,
                                           RootCache& qrmGpuCache,
                                           GfxDriver::ShaderManager& shaderMgr,
                                           bool doHitTest,
                                           bool doDepthTest)
    : cudaMgr_(cudaMgr)
    , qrmGpuCache_(qrmGpuCache)
    , shaderMgr_(shaderMgr)
    , executor_(nullptr)
    , renderSession_(render_session)
    , doHitTest_(doHitTest)
    , doDepthTest_(doDepthTest)
    , jsonCache_(nullptr)
    , currWriteMode_(DistribDataAggMode::POST_AGGREGATION)
    , currCbId_(0)
    , currPropCbId_(0)
    , width_(0)
    , height_(0) {}

QueryRendererContext::~QueryRendererContext() {
  clear_();
}

void QueryRendererContext::clear_(bool preserveDimensions) {
  if (!preserveDimensions) {
    width_ = 0;
    height_ = 0;
  }
  dataTableMap_.clear();
  projectionConfigMap_.clear();
  scaleConfigMap_.clear();
  markConfigs_.clear();
  eventCallbacksMap_.clear();
  jsonCache_ = nullptr;
}

void QueryRendererContext::updateConfigGpuResources_() {
  for (auto data_ptr : dataTableMap_) {
    auto base_data_ptr = std::dynamic_pointer_cast<BaseQueryDataTable>(data_ptr);
    CHECK(base_data_ptr);
    if (base_data_ptr->_initGpuResources(getRootGpuCache())) {
      auto json_ptr = std::dynamic_pointer_cast<JSONRefObject>(base_data_ptr);
      if (json_ptr) {
        fireRefEvent(RefEventType::UPDATE, json_ptr);
      }
    }
  }

  for (auto& scale : scaleConfigMap_) {
    if (scale->getAccumRender() != nullptr) {
      scale->getAccumRender()->initGpuResources(*this, false);
    }
  }

  for (auto& mark : markConfigs_) {
    mark->_initGpuResources(*this, false);
  }
}

void QueryRendererContext::postJSONUpdate_() {
  for (auto data : dataTableMap_) {
    data->_postJSONUpdate();
  }

  for (auto& scale : scaleConfigMap_) {
    scale->postJSONUpdate();
  }

  for (auto& mark : markConfigs_) {
    mark->_postJSONUpdate();
  }
}

void QueryRendererContext::setWidthHeight_(const size_t width, const size_t height) {
  width_ = width;
  height_ = height;

  auto fwidth = static_cast<float>(width);
  auto fheight = static_cast<float>(height);
  auto proja = 2.0f / fwidth;
  auto projb = 2.0f / fheight;
  ::GfxDriver::Math::Matrix2d<float> tmp = {{{proja, 0, 0, projb, -1, -1}}};
  viewProjMatrix_ = tmp;
}

SessionId QueryRendererContext::getUserId() const {
  return renderSession_->getSessionId();
}
WidgetId QueryRendererContext::getWidgetId() const {
  return renderSession_->getWidgetId();
}
const RenderSession& QueryRendererContext::getRenderSession() const {
  return *renderSession_;
}

const GfxDriver::Math::Matrix2d<float>& QueryRendererContext::getViewProjMatrix() const {
  return viewProjMatrix_.getDataRef();
}

size_t QueryRendererContext::numSamples() const {
  return qrmGpuCache_.getNumSamples();
}

const rapidjson::Value* QueryRendererContext::getJsonCachePtr() const {
  return jsonCache_.get();
}

QueryRenderCompositor* QueryRendererContext::getCompositorPtr() {
  return getRootGpuCache().getCompositorPtr();
}

bool QueryRendererContext::hasDataTable(const std::string& tableName) const {
  auto& name_lookup = dataTableMap_.get<DataTableName>();
  return (name_lookup.find(tableName) != name_lookup.end());
}

QueryDataTableShPtr QueryRendererContext::getDataTable(
    const std::string& tableName) const {
  QueryDataTableShPtr rtn(nullptr);

  auto& name_lookup = dataTableMap_.get<DataTableName>();
  auto itr = name_lookup.find(tableName);
  if (itr != name_lookup.end()) {
    rtn = std::dynamic_pointer_cast<BaseQueryDataTable>(*itr);
    CHECK(rtn);
  }

  return rtn;
}

int QueryRendererContext::getDataIndex(const std::string& tableName) const {
  auto& name_lookup = dataTableMap_.get<DataTableName>();
  auto itr = name_lookup.find(tableName);
  if (itr != name_lookup.end()) {
    auto seqitr = dataTableMap_.project<0>(itr);
    return seqitr - dataTableMap_.begin();
  }
  return -1;
}

bool QueryRendererContext::hasProjection(const std::string& projectionConfigName) const {
  auto& name_lookup = projectionConfigMap_.get<ProjectionName>();
  return (name_lookup.find(projectionConfigName) != name_lookup.end());
}

ProjectionShPtr QueryRendererContext::getProjection(
    const std::string& projectionConfigName) const {
  ProjectionShPtr rtn(nullptr);

  auto& name_lookup = projectionConfigMap_.get<ProjectionName>();
  auto itr = name_lookup.find(projectionConfigName);
  if (itr != name_lookup.end()) {
    rtn = *itr;
  }

  return rtn;
}

bool QueryRendererContext::hasScale(const std::string& scaleConfigName) const {
  auto& name_lookup = scaleConfigMap_.get<ScaleName>();
  return (name_lookup.find(scaleConfigName) != name_lookup.end());
}

ScaleShPtr QueryRendererContext::getScale(const std::string& scaleConfigName) const {
  ScaleShPtr rtn(nullptr);

  auto& name_lookup = scaleConfigMap_.get<ScaleName>();
  auto itr = name_lookup.find(scaleConfigName);
  if (itr != name_lookup.end()) {
    rtn = *itr;
  }

  return rtn;
}

bool QueryRendererContext::isJSONCacheUpToDate(const rapidjson::Pointer& prevPath,
                                               const JSONLocation& objLoc) const {
  if (!jsonCache_) {
    return false;
  }

  const rapidjson::Value* cached_val = GetValueByPointer(*jsonCache_, prevPath);

  return (cached_val ? (*cached_val == objLoc.getValueRef()) : false);
}

JSONLocation QueryRendererContext::getJSONObj(const rapidjson::Pointer& objPath) {
  return JSONLocation(getRenderSession(),
                      jsonCache_ ? GetValueByPointer(*jsonCache_, objPath) : nullptr,
                      objPath);
}

bool QueryRendererContext::jsonNeedsUpdating() const {
  for (auto data : dataTableMap_) {
    if (data->jsonNeedsUpdating()) {
      return true;
    }
  }
  return false;
}

const MarkConfigVector QueryRendererContext::getMarkConfigsForPassIdx(
    const uint16_t passIdx) const {
  MarkConfigVector rtn;

  RUNTIME_EX_ASSERT(passIdx <= markConfigs_.size(),
                    "Invalid pass index: " + std::to_string(passIdx) +
                        ". There is at most " + std::to_string(markConfigs_.size()) +
                        " passes.");

  uint16_t pass_cnt(0);
  std::string active_accumulator, curr_accumulator;
  for (size_t i = 0; i < markConfigs_.size(); ++i) {
    if (markConfigs_[i]->hasAccumulator()) {
      curr_accumulator = markConfigs_[i]->getAccumulatorScaleName();
      if (active_accumulator != curr_accumulator) {
        pass_cnt++;
        active_accumulator = curr_accumulator;
      }
    } else {
      active_accumulator = "";
      pass_cnt++;
    }

    if (pass_cnt == passIdx + 1) {
      rtn.push_back(markConfigs_[i].get());
    } else if (pass_cnt > passIdx) {
      break;
    }
  }

  return rtn;
}

size_t QueryRendererContext::getNumTotalMarks() const {
  return markConfigs_.size();
}

void QueryRendererContext::buildMarkShaders(
    BaseMark& mark,
    const MarkGpuResourceSlot slot,
    GfxDriver::ShaderManager::BuilderShPtrVector builders) const {
  GfxDriver::DeviceContext::ContextGuard ctx_guard(nullptr, false);
  for (auto& itr : mark._perGpuData) {
    auto& qrm_gpu_data = itr.second.getRootPerGpuData();
    ctx_guard.activate(&qrm_gpu_data.getDeviceContext());
    auto shader = qrm_gpu_data.getResourceManager().createShader(builders);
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
  if (vegaMetaData_ && (vegaMetaData_->shaderArtifactsToSave !=
                        GfxDriver::ShaderArtifactTypeBits::kNone)) {
    for (auto const builder : builders) {
      shaderMgr_.saveArtifacts(
          *builder, vegaMetaData_->shortName, vegaMetaData_->shaderArtifactsToSave);
    }
  }
}

void QueryRendererContext::clearMarkShaders(BaseMark& mark) const {
  GfxDriver::DeviceContext::ContextGuard ctx_guard(nullptr, false);
  for (auto& itr : mark._perGpuData) {
    auto& qrm_gpu_data = itr.second.getRootPerGpuData();
    ctx_guard.activate(&qrm_gpu_data.getDeviceContext());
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
      markConfigs_.begin(), markConfigs_.end(), [](const BaseMarkUqPtr& markConfig) {
        auto data_ptr = markConfig->getDataPtr();
        if (data_ptr) {
          auto query_data_ptr =
              std::dynamic_pointer_cast<const BaseQueryDataTableSQLJSON>(data_ptr);
          return isAggRenderableMark(query_data_ptr.get());
        } else {
          return true;
        }
        return false;
      });
}

size_t QueryRendererContext::getNumSoloAggRenderableMarks() const {
  return std::count_if(
      markConfigs_.begin(), markConfigs_.end(), [](const BaseMarkUqPtr& markConfig) {
        const auto data_ref_ptrs = markConfig->getDataRefs();
        for (const auto& data_ref_ptr : data_ref_ptrs) {
          auto query_data_ptr =
              dynamic_cast<BaseQueryDataTableSQLJSON*>(data_ref_ptr.get());
          if (!isAggRenderableMark(query_data_ptr)) {
            return false;
          } else if (!query_data_ptr) {
            auto query_source_data_ptr =
                dynamic_cast<QuerySourceDataTable*>(data_ref_ptr.get());
            if (query_source_data_ptr) {
              auto source = query_source_data_ptr->getSourceDataRef();
              query_data_ptr = dynamic_cast<BaseQueryDataTableSQLJSON*>(source.get());
              if (!isAggRenderableMark(query_data_ptr)) {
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
  auto ref_type = eventObj->getRefType();
  const std::string& event_obj_name = eventObj->getNameRef();

  switch (ref_type) {
    case RefType::DATA: {
      RUNTIME_EX_ASSERT(hasDataTable(event_obj_name),
                        "QueryRendererContext " + std::string(*renderSession_) +
                            ": Cannot subscribe to event for data table \"" +
                            eventObj->getNameRef() +
                            "\". The data table does not exist.");
    } break;
    case RefType::SCALE:
      RUNTIME_EX_ASSERT(hasScale(event_obj_name),
                        "QueryRendererContext " + std::string(*renderSession_) +
                            ": Cannot subscribe to event for scale \"" +
                            eventObj->getNameRef() + "\". The scale does not exist.");
      break;
    case RefType::PROJECTION:
      RUNTIME_EX_ASSERT(hasProjection(event_obj_name),
                        "QueryRendererContext " + std::string(*renderSession_) +
                            ": Cannot subscribe to event for projection \"" +
                            eventObj->getNameRef() +
                            "\". The projection does not exist.");
      break;
    default:
      THROW_RUNTIME_EX("QueryRendererContext " + std::string(*renderSession_) +
                       ": Cannot subscribe to event for an object of type " +
                       to_string(ref_type) + ". " + to_string(ref_type) +
                       " is an unsupported type.");
  }

  auto ref_type_conv = static_cast<int>(ref_type);
  auto id = ++currCbId_;

  EventCallbacksByNameMap::iterator name_itr;
  EventCallbacksMap::iterator type_itr;

  if ((type_itr = eventCallbacksMap_.find(ref_type_conv)) == eventCallbacksMap_.end()) {
    EventCallbacksByNameMap name_map = {{event_obj_name, EventCallbacksArray()}};
    type_itr = eventCallbacksMap_.insert(
        type_itr, std::make_pair(ref_type_conv, std::move(name_map)));
    name_itr = type_itr->second.begin();
  } else if ((name_itr = type_itr->second.find(event_obj_name)) ==
             type_itr->second.end()) {
    name_itr = type_itr->second.insert(
        name_itr, std::make_pair(event_obj_name, EventCallbacksArray()));
  }

  size_t idx = static_cast<size_t>(eventType);
  if (eventType == RefEventType::ALL) {
    for (size_t i = 0; i < idx; ++i) {
      CHECK(name_itr->second[i].emplace(id, cb).second);
    }
  } else {
    CHECK(name_itr->second[idx].emplace(id, cb).second);
  }

  return id;
}

void QueryRendererContext::unsubscribeFromRefEvent(const RefEventType eventType,
                                                   const RefObjShPtr& eventObj,
                                                   const RefCallbackId cbId) {
  EventCallbacksByNameMap::iterator nitr;
  EventCallbacksMap::iterator mitr;
  EventCallbackMap::iterator sitr;

  const std::string& event_obj_name = eventObj->getNameRef();
  auto ref_type = static_cast<int>(eventObj->getRefType());

  if ((mitr = eventCallbacksMap_.find(ref_type)) != eventCallbacksMap_.end() &&
      (nitr = mitr->second.find(event_obj_name)) != mitr->second.end()) {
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
      mitr->second.erase(event_obj_name);
    }
    if (!mitr->second.size()) {
      eventCallbacksMap_.erase(ref_type);
    }
  }

  // TODO(croot): throw an error or warning?
}

PropUpdateCallbackId QueryRendererContext::subscribeToPropEvent(
    const std::string& propName,
    std::function<void(const size_t, const size_t)> cbFunc) {
  auto cb_id = ++currPropCbId_;
  if (propName == "width") {
    width_.addCallback(cb_id, cbFunc);
  } else if (propName == "height") {
    height_.addCallback(cb_id, cbFunc);
  } else {
    currPropCbId_--;  // restore callback id
    THROW_RUNTIME_EX("Invalid size_t property: " + propName);
  }

  return cb_id;
}

PropUpdateCallbackId QueryRendererContext::subscribeToPropEvent(
    const std::string& propName,
    std::function<void(const ::GfxDriver::Math::Matrix2d<float>&,
                       const ::GfxDriver::Math::Matrix2d<float>&)> cbFunc) {
  auto cb_id = ++currPropCbId_;
  if (propName == "viewProjMatrix") {
    viewProjMatrix_.addCallback(cb_id, cbFunc);
  } else {
    currPropCbId_--;  // restore callback id
    THROW_RUNTIME_EX("Invalid matrix2d property: " + propName);
  }

  return cb_id;
}

void QueryRendererContext::unsubscribeFromPropEvent(const PropUpdateCallbackId cbId) {
  if (width_.removeCallback(cbId) || height_.removeCallback(cbId) ||
      viewProjMatrix_.removeCallback(cbId)) {
    return;
  }
  THROW_RUNTIME_EX("Invalid callback id: " + std::to_string(cbId));
}

std::set<GpuId> QueryRendererContext::getUsedGpus() const {
  std::set<GpuId> rtn;

  for (auto& mark : markConfigs_) {
    for (auto gpuId : mark->getUsedGpus()) {
      rtn.insert(gpuId);
    }
  }

  return rtn;
}

void QueryRendererContext::addAccumulatorScale(const std::string& scaleName) {
  accumulatorScales_.insert(scaleName);
}

void QueryRendererContext::removeAccumulatorScale(const std::string& scaleName) {
  accumulatorScales_.erase(scaleName);
}

bool QueryRendererContext::isLeafRender() const {
  return nodeIdx_ >= 0 && nodeIdx_ < QueryRenderManager::AGGREGATOR_NODE_IDX;
}

bool QueryRendererContext::isAggregatorRender() const {
  return nodeIdx_ == QueryRenderManager::AGGREGATOR_NODE_IDX;
}

bool QueryRendererContext::isReadyForRenderInternal_(const BaseScale& scale) const {
  auto data_refs = scale.getDataRefs();
  for (auto data_ref : data_refs) {
    auto json_data_ref = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(data_ref);
    if (json_data_ref) {
      if (preAggData_.find(json_data_ref->getNameRef()) != preAggData_.end()) {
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
  return isReadyForRenderInternal_(scale);
}

bool QueryRendererContext::isReadyForRender(const BaseMark& mark) const {
  if (!isLeafRender() && !isAggregatorRender()) {
    return true;
  }
  auto mark_scales = mark.getScaleRefs();
  for (const auto scale : mark_scales) {
    if (!isReadyForRenderInternal_(*scale)) {
      return false;
    }
  }
  return true;
}

const AggDataMap& QueryRendererContext::getAggDataMapRef(
    const DistribDataAggMode aggMode) const {
  const auto used_agg_data = getAggMapFromMode_(aggMode);
  return *used_agg_data;
}

AggDataMap QueryRendererContext::getAggDataMapAndClearOpp() {
  AggDataMap *curr_agg_data, *opp_agg_data;
  std::tie(curr_agg_data, opp_agg_data) = getAggMapAndOppositeFromMode_(
      isAggregatorRender() ? DistribDataAggMode::POST_AGGREGATION
                           : DistribDataAggMode::PRE_AGGREGATION);
  opp_agg_data->clear();
  return *curr_agg_data;
}

bool QueryRendererContext::hasAggData(const DistribDataAggMode aggMode) const {
  const auto used_agg_data = getAggMapFromMode_(aggMode);
  return used_agg_data->size();
}

bool QueryRendererContext::hasAggData(const std::string& evaluatorName,
                                      const DistribDataAggMode aggMode) const {
  const auto used_agg_data = getAggMapFromMode_(aggMode);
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
  const auto used_agg_data = getAggMapFromMode_(aggMode);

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
  const auto used_agg_data = getAggMapFromMode_(aggMode);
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
  AggDataMap *curr_agg_data, *opp_agg_data;
  std::tie(curr_agg_data, opp_agg_data) = getAggMapAndOppositeFromMode_(aggMode);
  opp_agg_data->clear();  // clear out the other map
  *curr_agg_data = aggMap;
  currWriteMode_ = aggMode;

  if (aggMode == DistribDataAggMode::POST_AGGREGATION) {
    // force an update of any marks/scales that reference the data tables in the agg map.
    auto& data_lookup = dataTableMap_.get<DataTableName>();
    for (auto& eval_item : aggMap) {
      auto dataitr = data_lookup.find(eval_item.first);
      if (dataitr != data_lookup.end()) {
        auto source_data_table = dynamic_cast<QuerySourceDataTable*>(dataitr->get());
        CHECK(source_data_table);
        source_data_table->_markAggXformsDirtyAfterRenderStep();
        fireRefEvent(RefEventType::UPDATE, *dataitr);
      }
    }
    postJSONUpdate_();  // clear out any post-update flags that might have been set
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
      used_agg_data = &preAggData_;
      break;
    case DistribDataAggMode::POST_AGGREGATION:
      used_agg_data = &postAggData_;
      break;
  }
  CHECK(used_agg_data);
  (*used_agg_data)[evaluatorName][tableName][attrName][opType] = value;
  currWriteMode_ = aggMode;
}

void QueryRendererContext::clearAggDataForEvaluator(const std::string& evaluatorName) {
  auto aggMap = isAggregatorRender() ? &postAggData_ : &preAggData_;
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
  std::for_each(markConfigs_.begin(),
                markConfigs_.end(),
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

  auto ref_type = static_cast<int>(eventObj->getRefType());
  auto& event_obj_name = eventObj->getNameRef();

  if ((mitr = eventCallbacksMap_.find(ref_type)) != eventCallbacksMap_.end() &&
      (nitr = mitr->second.find(event_obj_name)) != mitr->second.end()) {
    size_t idx = static_cast<size_t>(eventType);

    std::vector<RefEventCallback> callbacks_to_call(nitr->second[idx].size());

    int i = 0;
    for (auto& cb : nitr->second[idx]) {
      // callbacks have the ability to subscribe and unsubscribe from the events
      // so we can't just call them here while looping through the data structure
      // that holds the callbacks as that data structure can be modified mid-stream.
      // So we'll store an additional data structure for all callbacks that need
      // calling and call them.
      callbacks_to_call[i++] = cb.second;
    }

    for (auto& cb : callbacks_to_call) {
      cb(eventType, eventObj);
    }
  }

  // TODO(croot): throw an error or warning if eventObj not found in map?
}

void QueryRendererContext::fireRefEvent(const RefEventType eventType,
                                        const JSONRefObject* eventObj) {
  auto sptr = dynamic_cast<const BaseScale*>(eventObj);
  if (sptr) {
    auto& scale_lookup = scaleConfigMap_.get<ScaleName>();
    auto sitr = scale_lookup.find(eventObj->getName());
    CHECK(sitr != scale_lookup.end());
    fireRefEvent(eventType, *sitr);
  } else {
    auto dptr = dynamic_cast<const BaseQueryDataTableJSON*>(eventObj);
    RUNTIME_EX_ASSERT(dptr,
                      "Cannot find the JSON object \"" + eventObj->getName() +
                          "\" as either a valid scale or data json object. Cannot fire "
                          "reference event type " +
                          to_string(eventType) + ".");
    auto& data_lookup = dataTableMap_.get<DataTableName>();
    auto ditr = data_lookup.find(eventObj->getName());

    fireRefEvent(eventType, *ditr);
  }
}

void QueryRendererContext::update_() {
  for (auto& mark : markConfigs_) {
    mark->update();
  }
}

}  // namespace QueryRenderer
