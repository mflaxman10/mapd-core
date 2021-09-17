#include "QueryRenderer/QueryRendererContext.h"

#include <png.h>
#include <cstring>
#include <thread>
#include <vector>

#include <rapidjson/error/en.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "QueryRenderer/Cache/ResultCache.h"
#include "QueryRenderer/Data/BaseQueryDataTable.h"
#include "QueryRenderer/Data/QueryLineDataTable.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/Marks/BaseMark.h"
#include "QueryRenderer/Projections/Projection.h"
#include "QueryRenderer/Rendering/QueryFramebuffer.h"
#include "QueryRenderer/Scales/BaseScale.h"

#define LOG_MEMORY_SUMMARY 0
#if LOG_MEMORY_SUMMARY
#include <iostream>
#endif

namespace QueryRenderer {

QueryRendererContext::DataTableTypeKey::result_type
QueryRendererContext::DataTableTypeKey::operator()(
    const QueryDataTableJSONShPtr& table) const {
  auto const* data_table = dynamic_cast<const BaseQueryDataTable*>(table.get());
  return static_cast<result_type>(data_table == nullptr ? DataInputFormat::kUnsupported
                                                        : data_table->getInputFormat());
}

QueryRendererContext::QueryRendererContext(const RenderSessionKey& render_session_key,
                                           GlobalRenderContext& global_context,
                                           bool do_hit_test,
                                           bool do_depth_test)
    : num_required_accumulator_textures_{0}
    , global_context_{global_context}
    , render_session_key_{render_session_key}
    , do_hit_test_{do_hit_test}
    , do_depth_test_{do_depth_test}
    , hit_test_buffers_{std::make_unique<HitTestBuffers>(*this)}
    , json_cache_{nullptr}
    , curr_write_mode_{DistribDataAggMode::kPostAggregation}
    , curr_callback_id_{0}
    , curr_prop_callback_id_{0}
    , width_{0}
    , height_{0}
    , force_mark_uniform_update_{false} {}

QueryRendererContext::~QueryRendererContext() {
  clear();
}

void QueryRendererContext::clear() {
  // clear dependent resources
  hit_test_buffers_->releasePbo();
  releaseLineOrPolyBuffers();
  // clear internals
  width_ = 0;
  height_ = 0;
  data_table_map_.clear();
  projection_config_map_.clear();
  scale_config_map_.clear();
  mark_configs_.clear();
  event_callbacks_map_.clear();
  json_cache_ = nullptr;
  num_required_accumulator_textures_ = 0;
  force_mark_uniform_update_ = false;
}

Data_Namespace::DataMgr* QueryRendererContext::getDataMgr() const {
  return global_context_.getDataMgr();
}

const CudaMgr_Namespace::CudaMgr* QueryRendererContext::getCudaMgr() const {
  return global_context_.getCudaMgr();
}

void QueryRendererContext::updateConfigGpuResources() {
  RENDER_LOG_SCOPE();
  for (auto data_table : data_table_map_) {
    auto base_data_table = std::dynamic_pointer_cast<BaseQueryDataTable>(data_table);
    CHECK(base_data_table);
    if (base_data_table->initGpuResources(getGlobalContext())) {
      auto json_ref_obj = std::dynamic_pointer_cast<JSONRefObject>(base_data_table);
      if (json_ref_obj) {
        fireRefEvent(RefEventType::kUpdate, json_ref_obj);
      }
    }
  }

  num_required_accumulator_textures_ = 0;
  for (auto& scale : scale_config_map_) {
    auto* accum_state = scale->getAccumState();
    auto* accum_render_state = scale->getAccumRenderState();
    if (accum_state && accum_render_state) {
      accum_render_state->initGpuResources(*this, false);
      num_required_accumulator_textures_ =
          std::max(num_required_accumulator_textures_, accum_state->getNumTextures());
    }
  }

  for (auto& mark : mark_configs_) {
    mark->initGpuResources();
  }
}

void QueryRendererContext::postJSONUpdate() {
  RENDER_LOG_SCOPE();
  for (auto data_table : data_table_map_) {
    data_table->postJSONUpdate();
  }

  for (auto& scale : scale_config_map_) {
    scale->postJSONUpdate();
  }
}

void QueryRendererContext::setWidthHeight(const uint32_t width, const uint32_t height) {
  if ((width != width_) || (height != height_)) {
    width_ = width;
    height_ = height;

    auto fwidth = static_cast<float>(width);
    auto fheight = static_cast<float>(height);
    auto proja = 2.0f / fwidth;
    auto projb = 2.0f / fheight;
    gfx::Math::Matrix2d<float> tmp = {{{proja, 0, 0, projb, -1, -1}}};
    view_proj_matrix_ = tmp;

    if (do_hit_test_) {
      hit_test_buffers_->resize(width, height);
    }

    // Ensure view dependent uniforms update
    force_mark_uniform_update_ = true;
  }
}

void QueryRendererContext::setViewRenderOptions(
    const ViewRenderOptions& view_render_options) {
  view_render_options_ = view_render_options;
}

const gfx::ShaderManager& QueryRendererContext::getShaderManager() const {
  return global_context_.getGfxContext().getShaderManager();
}

SessionId QueryRendererContext::getUserId() const {
  return render_session_key_.getSessionId();
}
WidgetId QueryRendererContext::getWidgetId() const {
  return render_session_key_.getWidgetId();
}
const RenderSessionKey& QueryRendererContext::getRenderSessionKey() const {
  return render_session_key_;
}

const gfx::Math::Matrix2d<float>& QueryRendererContext::getViewProjMatrix() const {
  return view_proj_matrix_.getDataRef();
}

const rapidjson::Value* QueryRendererContext::getJsonCachePtr() const {
  return json_cache_.get();
}

bool QueryRendererContext::hasDataTable(const std::string& table_name) const {
  auto& name_lookup = data_table_map_.get<DataTableName>();
  return (name_lookup.find(table_name) != name_lookup.end());
}

QueryDataTableShPtr QueryRendererContext::getDataTable(
    const std::string& table_name) const {
  QueryDataTableShPtr rtn;
  RENDER_LOG_SCOPE() << "table_name: " << table_name;
  auto& name_lookup = data_table_map_.get<DataTableName>();
  auto itr = name_lookup.find(table_name);
  if (itr != name_lookup.end()) {
    rtn = std::dynamic_pointer_cast<BaseQueryDataTable>(*itr);
    CHECK(rtn);
  }

  return rtn;
}

int QueryRendererContext::getDataIndex(const std::string& table_name) const {
  auto& name_lookup = data_table_map_.get<DataTableName>();
  auto itr = name_lookup.find(table_name);
  if (itr != name_lookup.end()) {
    auto seqitr = data_table_map_.project<0>(itr);
    return seqitr - data_table_map_.begin();
  }
  return -1;
}

bool QueryRendererContext::hasProjection(const std::string& projection_name) const {
  auto& name_lookup = projection_config_map_.get<ProjectionName>();
  return (name_lookup.find(projection_name) != name_lookup.end());
}

ProjectionShPtr QueryRendererContext::getProjection(
    const std::string& projection_name) const {
  ProjectionShPtr rtn;

  auto& name_lookup = projection_config_map_.get<ProjectionName>();
  auto itr = name_lookup.find(projection_name);
  if (itr != name_lookup.end()) {
    rtn = *itr;
  }

  return rtn;
}

bool QueryRendererContext::hasScale(const std::string& scale_name) const {
  auto& name_lookup = scale_config_map_.get<ScaleName>();
  return (name_lookup.find(scale_name) != name_lookup.end());
}

ScaleShPtr QueryRendererContext::getScale(const std::string& scale_name) const {
  ScaleShPtr rtn;

  auto& name_lookup = scale_config_map_.get<ScaleName>();
  auto itr = name_lookup.find(scale_name);
  if (itr != name_lookup.end()) {
    rtn = *itr;
  }

  return rtn;
}

bool QueryRendererContext::isJSONCacheUpToDate(const rapidjson::Pointer& prev_path,
                                               const JSONLocation& obj_location) const {
  if (!json_cache_) {
    return false;
  }

  const rapidjson::Value* cached_val = GetValueByPointer(*json_cache_, prev_path);

  return (cached_val ? (*cached_val == obj_location.getValueRef()) : false);
}

JSONLocation QueryRendererContext::getJSONObj(const rapidjson::Pointer& obj_path) {
  return JSONLocation(render_session_key_,
                      json_cache_ ? GetValueByPointer(*json_cache_, obj_path) : nullptr,
                      obj_path);
}

bool QueryRendererContext::jsonNeedsUpdating(const JSONLocation& root_json) const {
  if (!json_cache_ || *json_cache_ != root_json.getValueRef() ||
      (vega_meta_data_ && vega_meta_data_->clear_caches)) {
    return true;
  }

  for (auto data_table : data_table_map_) {
    if (data_table->jsonNeedsUpdating()) {
      return true;
    }
  }
  return false;
}

const MarkConfigVector QueryRendererContext::getMarkConfigsForPassIndex(
    const uint16_t pass_index) const {
  MarkConfigVector rtn;

  RUNTIME_EX_ASSERT(pass_index <= mark_configs_.size(),
                    "Invalid pass index: " + std::to_string(pass_index) +
                        ". There is at most " + std::to_string(mark_configs_.size()) +
                        " passes.");

  uint16_t pass_count{0};
  std::string active_accumulator, curr_accumulator;
  for (size_t i = 0; i < mark_configs_.size(); ++i) {
    if (mark_configs_[i]->hasAccumulator()) {
      curr_accumulator = mark_configs_[i]->getAccumulatorScaleName();
      if (active_accumulator != curr_accumulator) {
        pass_count++;
        active_accumulator = curr_accumulator;
      }
    } else {
      active_accumulator = "";
      pass_count++;
    }

    if (pass_count == pass_index + 1) {
      rtn.push_back(mark_configs_[i].get());
    } else if (pass_count > pass_index) {
      break;
    }
  }

  return rtn;
}

size_t QueryRendererContext::getNumTotalMarks() const {
  return mark_configs_.size();
}

void QueryRendererContext::buildMarkShaders(
    BaseMark& mark,
    const MarkGpuResourceSlot slot,
    const std::string& resource_tracking_string,
    gfx::ShaderManager::BuilderUqPtrVector builders) const {
  RENDER_LOG_SCOPE();
  gfx::DeviceContext::ContextGuard ctx_guard(nullptr, false);

  if (vega_meta_data_ &&
      (vega_meta_data_->shader_artifacts_to_save != gfx::ShaderArtifactTypeBits::kNone)) {
    for (auto const& builder : builders) {
      getShaderManager().saveArtifacts(*builder,
                                       vega_meta_data_->short_name,
                                       vega_meta_data_->shader_artifacts_to_save);
    }
  }

  auto caches = getShaderManager().createCacheVector(std::move(builders));
  mark.buildMaterials(slot, resource_tracking_string, caches, mark.getUsedGpus());

  switch (slot) {
    case MarkGpuResourceSlot::kFill:
      mark.fill_shader_caches_.emplace_back(resource_tracking_string, std::move(caches));
      break;
    case MarkGpuResourceSlot::kStroke:
      mark.stroke_shader_caches_.emplace_back(resource_tracking_string,
                                              std::move(caches));
      break;
  }
}

void QueryRendererContext::clearMarkShaders(BaseMark& mark) const {
  gfx::DeviceContext::ContextGuard ctx_guard(nullptr, false);
  for (auto& itr : mark.per_gpu_data_) {
    auto& mark_per_gpu_data = itr.second;
    auto& root_per_gpu_data = mark_per_gpu_data.getRootPerGpuData();
    ctx_guard.activate(&root_per_gpu_data.getDeviceContext());
    mark_per_gpu_data.fill_materials.clear();
    mark_per_gpu_data.stroke_materials.clear();
  }
  mark.fill_shader_caches_.clear();
  mark.stroke_shader_caches_.clear();
}

bool QueryRendererContext::drawMark(const uint32_t mark_config_index,
                                    const gfx::DeviceContext& device_context,
                                    gfx::Framebuffer& framebuffer,
                                    const int accumulator_index) const {
  CHECK(mark_config_index < mark_configs_.size());
  auto& mark = *mark_configs_[mark_config_index];
  if (mark.is_empty_ || !mark.isVisible()) {
    return false;
  }
  auto itr = mark.per_gpu_data_.find(device_context.getGpuId());
  if (itr == mark.per_gpu_data_.end()) {
    return false;
  }
  return mark.draw(device_context, itr->second, framebuffer, accumulator_index);
}

HitInfo QueryRendererContext::getIdAt(uint32_t x, uint32_t y, uint32_t pixel_radius) {
  try {
    return hit_test_buffers_->getIdAt(x, y, pixel_radius);
  } catch (...) {
    hit_test_buffers_->releasePbo();
    releaseLineOrPolyBuffers();
    clear();
    std::rethrow_exception(std::current_exception());
  }
}

std::string QueryRendererContext::getVegaDataNameFromIndex(const int8_t data_id) const {
  if (data_id < 0 || static_cast<size_t>(data_id) >= data_table_map_.size()) {
    return "";
  }

  return data_table_map_[data_id]->getName();
}

DataOutputFormat QueryRendererContext::getVegaDataOutputFormatForResultCache(
    const ResultCacheId cache_id) const {
  RUNTIME_EX_ASSERT(
      cache_id != QueryResultCache::kEmptyCacheId,
      "cache_id " + std::to_string(cache_id) + " is not a valid result cache id.");

  // TODO(croot): improve the performance here with a different data structure
  // for the data objects that is query-able by table id?
  // I don't expect the number of tables in a vega to be very many, so just iterating
  // over them all shouldn't be a big deal for now.
  DataOutputFormat output_format = DataOutputFormat::kUnsupported;
  std::for_each(
      data_table_map_.begin(), data_table_map_.end(), [&](const auto& data_table) {
        auto sql_table = std::dynamic_pointer_cast<BaseQueryDataTableSQL>(data_table);
        if (sql_table && sql_table->getResultCacheId() == cache_id) {
          auto base_table = std::dynamic_pointer_cast<BaseQueryDataTable>(data_table);
          CHECK(base_table);
          if (output_format == DataOutputFormat::kUnsupported) {
            output_format = base_table->getOutputFormat();
          } else {
            RUNTIME_EX_ASSERT(base_table->getOutputFormat() == output_format,
                              std::string(render_session_key_) +
                                  ": There is more than 1 table in the vega with the "
                                  "same table id, but the tables have "
                                  "differing table types. Cannot distinguish the table "
                                  "type for table id " +
                                  std::to_string(cache_id));
          }
        }
      });

  RUNTIME_EX_ASSERT(output_format != DataOutputFormat::kUnsupported,
                    std::string(render_session_key_) + ": The cache id " +
                        std::to_string(cache_id) +
                        " is not used by any of the vega tables.");

  return output_format;
}

void QueryRendererContext::setQueryExecutionParams(
    RenderQueryRunnerUqPtr render_query_runner,
    std::shared_ptr<RenderQueryExecuteTimer>& render_timer,
    const int16_t node_index) {
  render_query_runner_ = std::move(render_query_runner);
  render_timer_ = render_timer;

  CHECK(node_index >= QueryRenderManager::kNonDistributedNodeIndex &&
        node_index <= QueryRenderManager::kAggregatorNodeIndex);
  node_index_ = node_index;
}

void QueryRendererContext::unsetQueryExecutionParams() {
  render_query_runner_.reset();
  render_timer_.reset();
  node_index_ = -1;

  releaseLineOrPolyBuffers();
}

void QueryRendererContext::releaseLineOrPolyBuffers() {
  // first tell all the data tables to release their shared ptrs to any
  // line/poly buffers, so that they are then ONLY owned by their pools
  for (auto data : data_table_map_) {
    auto line_data = std::dynamic_pointer_cast<SqlQueryLineDataTableJSON>(data);
    if (line_data) {
      line_data->cleanupGpuResources();
    } else {
      auto poly_data = std::dynamic_pointer_cast<SqlQueryPolyDataTableJSON>(data);
      if (poly_data) {
        poly_data->cleanupGpuResources();
      }
    }
  }

  // then actually inactivate the buffer resources via their pools
  // and forget the buffer pointers completely
  auto& qrm_per_gpu_data = global_context_.getRootPerGpuData();
  for (auto& gpu_data : qrm_per_gpu_data) {
    gfx::DeviceContext::ContextGuard ctx_guard(&gpu_data->getDeviceContext(), false);
    gpu_data->releaseLineAndPolyBuffers();
  }
}

namespace {
bool is_agg_renderable_mark(const BaseQueryDataTableSQLJSON* query_data) {
  if (!query_data || (query_data->getResultRows() && !query_data->couldRunInSitu())) {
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
      mark_configs_.begin(), mark_configs_.end(), [](const BaseMarkUqPtr& mark) {
        auto data_table = mark->getDataPtr();
        if (data_table) {
          auto query_data =
              std::dynamic_pointer_cast<const BaseQueryDataTableSQLJSON>(data_table);
          return is_agg_renderable_mark(query_data.get());
        } else {
          return true;
        }
        return false;
      });
}

size_t QueryRendererContext::getNumSoloAggRenderableMarks() const {
  return std::count_if(
      mark_configs_.begin(), mark_configs_.end(), [](const BaseMarkUqPtr& mark) {
        const auto data_refs = mark->getDataRefs();
        for (const auto& data_ref : data_refs) {
          auto* query_data = dynamic_cast<BaseQueryDataTableSQLJSON*>(data_ref.get());
          if (!is_agg_renderable_mark(query_data)) {
            return false;
          } else if (!query_data) {
            auto* query_source_data = dynamic_cast<QuerySourceDataTable*>(data_ref.get());
            if (query_source_data) {
              auto source = query_source_data->getSourceDataRef();
              query_data = dynamic_cast<BaseQueryDataTableSQLJSON*>(source.get());
              if (!is_agg_renderable_mark(query_data)) {
                return false;
              }
            }
          }
        }
        return true;
      });
}

RefCallbackId QueryRendererContext::subscribeToRefEvent(const RefEventType event_type,
                                                        const RefObjShPtr& event_obj,
                                                        RefEventCallback callback) {
  auto ref_type = event_obj->getRefType();
  const std::string& event_obj_name = event_obj->getNameRef();

  switch (ref_type) {
    case RefType::kData: {
      RUNTIME_EX_ASSERT(hasDataTable(event_obj_name),
                        "QueryRendererContext " + std::string(render_session_key_) +
                            ": Cannot subscribe to event for data table \"" +
                            event_obj->getNameRef() +
                            "\". The data table does not exist.");
      break;
    }
    case RefType::kScale:
      RUNTIME_EX_ASSERT(hasScale(event_obj_name),
                        "QueryRendererContext " + std::string(render_session_key_) +
                            ": Cannot subscribe to event for scale \"" +
                            event_obj->getNameRef() + "\". The scale does not exist.");
      break;
    case RefType::kProjection:
      RUNTIME_EX_ASSERT(hasProjection(event_obj_name),
                        "QueryRendererContext " + std::string(render_session_key_) +
                            ": Cannot subscribe to event for projection \"" +
                            event_obj->getNameRef() +
                            "\". The projection does not exist.");
      break;
    default:
      THROW_RUNTIME_EX("QueryRendererContext " + std::string(render_session_key_) +
                       ": Cannot subscribe to event for an object of type " +
                       to_string(ref_type) + ". " + to_string(ref_type) +
                       " is an unsupported type.");
  }

  auto ref_type_conv = static_cast<int>(ref_type);
  auto id = ++curr_callback_id_;

  EventCallbacksByNameMap::iterator name_itr;
  EventCallbacksMap::iterator type_itr;

  if ((type_itr = event_callbacks_map_.find(ref_type_conv)) ==
      event_callbacks_map_.end()) {
    EventCallbacksByNameMap name_map = {{event_obj_name, EventCallbacksArray()}};
    type_itr = event_callbacks_map_.insert(
        type_itr, std::make_pair(ref_type_conv, std::move(name_map)));
    name_itr = type_itr->second.begin();
  } else if ((name_itr = type_itr->second.find(event_obj_name)) ==
             type_itr->second.end()) {
    name_itr = type_itr->second.insert(
        name_itr, std::make_pair(event_obj_name, EventCallbacksArray()));
  }

  size_t idx = static_cast<size_t>(event_type);
  if (event_type == RefEventType::kAll) {
    for (size_t i = 0; i < idx; ++i) {
      CHECK(name_itr->second[i].emplace(id, callback).second);
    }
  } else {
    CHECK(name_itr->second[idx].emplace(id, callback).second);
  }

  return id;
}

void QueryRendererContext::unsubscribeFromRefEvent(const RefEventType event_type,
                                                   const RefObjShPtr& event_obj,
                                                   const RefCallbackId callback_id) {
  EventCallbacksByNameMap::iterator name_itr;
  EventCallbacksMap::iterator mitr;
  EventCallbackMap::iterator sitr;

  const std::string& event_obj_name = event_obj->getNameRef();
  auto ref_type = static_cast<int>(event_obj->getRefType());

  if ((mitr = event_callbacks_map_.find(ref_type)) != event_callbacks_map_.end() &&
      (name_itr = mitr->second.find(event_obj_name)) != mitr->second.end()) {
    size_t idx = static_cast<size_t>(event_type);

    if (event_type == RefEventType::kAll) {
      for (size_t i = 0; i < idx; ++i) {
        if ((sitr = name_itr->second[i].find(callback_id)) != name_itr->second[i].end()) {
          name_itr->second[i].erase(sitr);
        }
      }
    } else {
      if ((sitr = name_itr->second[idx].find(callback_id)) !=
          name_itr->second[idx].end()) {
        name_itr->second[idx].erase(sitr);
      }
    }

    if (!name_itr->second[0].size() && !name_itr->second[1].size() &&
        !name_itr->second[2].size()) {
      mitr->second.erase(event_obj_name);
    }
    if (!mitr->second.size()) {
      event_callbacks_map_.erase(ref_type);
    }
  }

  // TODO(croot): throw an error or warning?
}

PropUpdateCallbackId QueryRendererContext::subscribeToPropEvent(
    const std::string& prop_name,
    std::function<void(const uint32_t, const uint32_t)> callback_func) {
  auto callback_id = ++curr_prop_callback_id_;
  if (prop_name == "width") {
    width_.addCallback(callback_id, callback_func);
  } else if (prop_name == "height") {
    height_.addCallback(callback_id, callback_func);
  } else {
    curr_prop_callback_id_--;  // restore callback id
    THROW_RUNTIME_EX("Invalid size_t property: " + prop_name);
  }

  return callback_id;
}

PropUpdateCallbackId QueryRendererContext::subscribeToPropEvent(
    const std::string& prop_name,
    std::function<void(const gfx::Math::Matrix2d<float>&,
                       const gfx::Math::Matrix2d<float>&)> callback_func) {
  auto callback_id = ++curr_prop_callback_id_;
  if (prop_name == "viewProjMatrix") {
    view_proj_matrix_.addCallback(callback_id, callback_func);
  } else {
    curr_prop_callback_id_--;  // restore callback id
    THROW_RUNTIME_EX("Invalid matrix2d property: " + prop_name);
  }

  return callback_id;
}

void QueryRendererContext::unsubscribeFromPropEvent(
    const PropUpdateCallbackId callback_id) {
  if (width_.removeCallback(callback_id) || height_.removeCallback(callback_id) ||
      view_proj_matrix_.removeCallback(callback_id)) {
    return;
  }
  THROW_RUNTIME_EX("Invalid callback id: " + std::to_string(callback_id));
}

std::set<GpuId> QueryRendererContext::getUsedGpus() const {
  std::set<GpuId> rtn;

  for (auto& mark : mark_configs_) {
    if (mark->isVisible()) {
      for (auto gpu_id : mark->getUsedGpus()) {
        rtn.insert(gpu_id);
      }
    }
  }

  return rtn;
}

uint32_t QueryRendererContext::getNumRequiredAccumulatorTextures() const {
  return num_required_accumulator_textures_;
}

bool QueryRendererContext::isLeafRender() const {
  return node_index_ >= 0 && node_index_ < QueryRenderManager::kAggregatorNodeIndex;
}

bool QueryRendererContext::isAggregatorRender() const {
  return node_index_ == QueryRenderManager::kAggregatorNodeIndex;
}

bool QueryRendererContext::isReadyForRenderInternal(const BaseScale& scale) const {
  auto data_refs = scale.getDataRefs();
  for (auto data_ref : data_refs) {
    auto json_data_ref = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(data_ref);
    if (json_data_ref) {
      if (pre_agg_data_.find(json_data_ref->getNameRef()) != pre_agg_data_.end()) {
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
  return isReadyForRenderInternal(scale);
}

bool QueryRendererContext::isReadyForRender(const BaseMark& mark) const {
  if (!isLeafRender() && !isAggregatorRender()) {
    return true;
  }
  auto mark_scales = mark.getScaleRefs();
  for (const auto scale : mark_scales) {
    if (!isReadyForRenderInternal(*scale)) {
      return false;
    }
  }
  return true;
}

const AggDataMap& QueryRendererContext::getAggDataMapRef(
    const DistribDataAggMode agg_mode) const {
  auto const* used_agg_data = getAggMapFromMode(agg_mode);
  return *used_agg_data;
}

AggDataMap QueryRendererContext::getAggDataMapAndClearOpp() {
  auto [curr_agg_data, opp_agg_data] = getAggMapAndOppositeFromMode(
      isAggregatorRender() ? DistribDataAggMode::kPostAggregation
                           : DistribDataAggMode::kPreAggregation);
  opp_agg_data->clear();
  return *curr_agg_data;
}

bool QueryRendererContext::hasAggData(const DistribDataAggMode agg_mode) const {
  auto const* used_agg_data = getAggMapFromMode(agg_mode);
  return used_agg_data->size();
}

bool QueryRendererContext::hasAggData(const std::string& evaluator_name,
                                      const DistribDataAggMode agg_mode) const {
  auto const* used_agg_data = getAggMapFromMode(agg_mode);
  if (used_agg_data->size()) {
    auto itr = used_agg_data->find(evaluator_name);
    return (itr != used_agg_data->end() && itr->second.size());
  }
  return false;
}

bool QueryRendererContext::hasAggData(const std::string& evaluator_name,
                                      const std::string& table_name,
                                      const std::string& attr_name,
                                      const std::string& op_type,
                                      const DistribDataAggMode agg_mode) const {
  auto const* used_agg_data = getAggMapFromMode(agg_mode);

  try {
    auto& eval_map = used_agg_data->at(evaluator_name);
    auto& attr_map = eval_map.at(table_name);
    auto& op_map = attr_map.at(attr_name);
    op_map.at(op_type);
  } catch (std::out_of_range& err) {
    return false;
  }

  return true;
}

namespace {
std::string to_string(const QueryRendererContext::DistribDataAggMode mode) {
  switch (mode) {
    case QueryRendererContext::DistribDataAggMode::kPreAggregation:
      return "pre";
    case QueryRendererContext::DistribDataAggMode::kPostAggregation:
      return "post";
  }
  CHECK(false);
  return "";
}
}  // namespace

const AggDataList& QueryRendererContext::getAggData(
    const std::string& evaluator_name,
    const std::string& table_name,
    const std::string& attr_name,
    const std::string& op_type,
    const DistribDataAggMode agg_mode) const {
  auto const* used_agg_data = getAggMapFromMode(agg_mode);
  try {
    auto& table_map = used_agg_data->at(evaluator_name);
    try {
      auto& attr_map = table_map.at(table_name);
      try {
        auto& op_map = attr_map.at(attr_name);
        try {
          return op_map.at(op_type);
        } catch (std::out_of_range& err) {
          THROW_RUNTIME_EX("Cannot get " + to_string(agg_mode) +
                           " aggregate data for operator " + op_type + " for attr \"" +
                           attr_name + "\" in table \"" + table_name +
                           "\" for evaluator \"" + evaluator_name + "\".");
        }
      } catch (std::out_of_range& err) {
        THROW_RUNTIME_EX("Cannot get " + to_string(agg_mode) +
                         " aggregate data for attr \"" + attr_name + "\" in table \"" +
                         table_name + "\" for evaluator \"" + evaluator_name + "\".");
      }
    } catch (std::out_of_range& err) {
      THROW_RUNTIME_EX("Cannot get " + to_string(agg_mode) +
                       " aggregate data for table \"" + table_name +
                       "\" for evaluator \"" + evaluator_name + "\".");
    }
  } catch (std::out_of_range& err) {
    THROW_RUNTIME_EX("Cannot get " + to_string(agg_mode) +
                     " aggregate data for evaluator \"" + evaluator_name + "\".");
  }

  CHECK(false);
  return used_agg_data->begin()->second.begin()->second.begin()->second.begin()->second;
}

void QueryRendererContext::setAggDataMap(const AggDataMap& agg_map,
                                         const DistribDataAggMode agg_mode) {
  auto [curr_agg_data, opp_agg_data] = getAggMapAndOppositeFromMode(agg_mode);
  opp_agg_data->clear();  // clear out the other map
  *curr_agg_data = agg_map;
  curr_write_mode_ = agg_mode;

  if (agg_mode == DistribDataAggMode::kPostAggregation) {
    // force an update of any marks/scales that reference the data tables in the agg map.
    auto& data_lookup = data_table_map_.get<DataTableName>();
    for (auto& eval_item : agg_map) {
      auto data_itr = data_lookup.find(eval_item.first);
      if (data_itr != data_lookup.end()) {
        auto source_data_table = dynamic_cast<QuerySourceDataTable*>(data_itr->get());
        CHECK(source_data_table);
        source_data_table->markAggXformsDirtyAfterRenderStep();
        fireRefEvent(RefEventType::kUpdate, *data_itr);
      }
    }
    postJSONUpdate();  // clear out any post-update flags that might have been set
                       // in the above UPDATE event fire.
  }
}

void QueryRendererContext::setAggData(const std::string& evaluator_name,
                                      const std::string& table_name,
                                      const std::string& attr_name,
                                      const std::string& op_type,
                                      const AggDataList& value,
                                      const DistribDataAggMode agg_mode) {
  AggDataMap* used_agg_data = nullptr;
  switch (agg_mode) {
    case DistribDataAggMode::kPreAggregation:
      used_agg_data = &pre_agg_data_;
      break;
    case DistribDataAggMode::kPostAggregation:
      used_agg_data = &post_agg_data_;
      break;
  }
  CHECK(used_agg_data);
  (*used_agg_data)[evaluator_name][table_name][attr_name][op_type] = value;
  curr_write_mode_ = agg_mode;
}

void QueryRendererContext::clearAggDataForEvaluator(const std::string& evaluator_name) {
  auto* agg_map = isAggregatorRender() ? &post_agg_data_ : &pre_agg_data_;
  agg_map->erase(evaluator_name);
}

std::string QueryRendererContext::serializeToVega() const {
  rapidjson::StringBuffer s;
  rapidjson::Writer<rapidjson::StringBuffer> writer(s);

  rapidjson::Document d;
  auto& allocator = d.GetAllocator();

  d.SetObject();
  std::unique_ptr<rapidjson::Value> array_val;
  std::unordered_set<std::string> visited_scales;
  std::for_each(mark_configs_.begin(),
                mark_configs_.end(),
                [&array_val, &allocator, &visited_scales](const BaseMarkUqPtr& mark) {
                  const auto scales = mark->getScaleRefs();
                  for (const auto& scale : scales) {
                    if ((scale->hasDataRef() ||
                         scale->getAccumulatorType() == AccumulatorType::kDensity) &&
                        visited_scales.find(scale->getName()) == visited_scales.end()) {
                      if (!array_val) {
                        array_val =
                            std::make_unique<rapidjson::Value>(rapidjson::kArrayType);
                      }
                      array_val->PushBack(scale->toJSON(&allocator), allocator);
                      visited_scales.insert(scale->getName());
                    }
                  }
                });
  if (array_val) {
    d.AddMember("scales", *array_val, allocator);
  }
  d.Accept(writer);
  return s.GetString();
}

void QueryRendererContext::fireRefEvent(const RefEventType event_type,
                                        const RefObjShPtr& event_obj) {
  CHECK(event_type != RefEventType::kAll);

  EventCallbacksByNameMap::iterator name_itr;
  EventCallbacksMap::iterator mitr;

  auto ref_type = static_cast<int>(event_obj->getRefType());
  auto& event_obj_name = event_obj->getNameRef();

  if ((mitr = event_callbacks_map_.find(ref_type)) != event_callbacks_map_.end() &&
      (name_itr = mitr->second.find(event_obj_name)) != mitr->second.end()) {
    size_t idx = static_cast<size_t>(event_type);

    std::vector<RefEventCallback> callbacks_to_call(name_itr->second[idx].size());

    int i = 0;
    for (auto& cb : name_itr->second[idx]) {
      // callbacks have the ability to subscribe and unsubscribe from the events
      // so we can't just call them here while looping through the data structure
      // that holds the callbacks as that data structure can be modified mid-stream.
      // So we'll store an additional data structure for all callbacks that need
      // calling and call them.
      callbacks_to_call[i++] = cb.second;
    }

    for (auto& cb : callbacks_to_call) {
      cb(event_type, event_obj);
    }
  }

  // TODO(croot): throw an error or warning if eventObj not found in map?
}

void QueryRendererContext::fireRefEvent(const RefEventType event_type,
                                        const JSONRefObject* event_obj) {
  auto const* scale = dynamic_cast<const BaseScale*>(event_obj);
  if (scale) {
    auto& scale_lookup = scale_config_map_.get<ScaleName>();
    auto scale_itr = scale_lookup.find(event_obj->getName());
    CHECK(scale_itr != scale_lookup.end());
    fireRefEvent(event_type, *scale_itr);
  } else {
    auto const* data_table = dynamic_cast<const BaseQueryDataTableJSON*>(event_obj);
    RUNTIME_EX_ASSERT(data_table,
                      "Cannot find the JSON object \"" + event_obj->getName() +
                          "\" as either a valid scale or data json object. Cannot fire "
                          "reference event type " +
                          to_string(event_type) + ".");
    auto& data_lookup = data_table_map_.get<DataTableName>();
    auto data_itr = data_lookup.find(event_obj->getName());

    fireRefEvent(event_type, *data_itr);
  }
}

void QueryRendererContext::updateSceneGraph() {
  RENDER_LOG_SCOPE();
  for (auto& mark : mark_configs_) {
    if (force_mark_uniform_update_) {
      mark->setUniformsDirty();
    }
    mark->update();
  }
  force_mark_uniform_update_ = false;

  // now notify that resource update is complete - essentially means the entire scene
  // graph is green-lit to render, so any per-frame state can be cleared.
  // TODO(croot): use a proper signal/slot for this - use boost::signals2
  // TODO(croot): handle scales/projections/marks?
  for (auto data_table : data_table_map_) {
    data_table->postSceneGraphUpdate();
  }

#if LOG_MEMORY_SUMMARY
  global_context_.logMemorySummary(std::cout);
  std::cout.flush();
#endif
}

}  // namespace QueryRenderer
