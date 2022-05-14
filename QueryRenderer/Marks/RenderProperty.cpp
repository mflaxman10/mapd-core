#include "QueryRenderer/Marks/RenderProperty.h"

#include <boost/algorithm/string/join.hpp>

#include "QueryRenderer/Data/BaseQueryDataTable.h"
#include "QueryRenderer/Data/QueryDataTable.h"
#include "QueryRenderer/Data/QueryLineDataTable.h"
#include "QueryRenderer/Data/QueryPolyDataTable.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/Marks/BaseMark.h"
#include "QueryRenderer/Marks/Utils.h"
#include "QueryRenderer/Scales/BaseScale.h"
#include "Shared/sqltypes.h"

namespace QueryRenderer {

using ::gfx::ColorUnion;
using ::gfx::TypeGLSLShPtr;

BaseRenderProperty::~BaseRenderProperty() {
  unsubscribeFromDataEvent();
  unsubscribeFromScaleEvent(scale_);
}

void BaseRenderProperty::initializeFromJSONObj(const JSONLocation& obj_loc,
                                               const QueryDataTableShPtr& data) {
  if (obj_loc.isObject()) {
    bool has_data = false;
    bool has_scale = false, update_scale = false;

    auto const scale_loc = obj_loc.getMember(JSONSchema_v1::Marks::kScaleProp);
    if (scale_loc.isValid()) {
      if (!ctx_.isJSONCacheUpToDate(scale_json_path_, scale_loc)) {
        RUNTIME_EX_ASSERT(
            use_scale_,
            RapidJSONUtils::createJsonParseError(
                scale_loc,
                "Render property \"" + name_ + "\" does not support scale references."));
        update_scale = true;
      } else if (scale_ && ctx_.getScale(scale_->getName()) != scale_) {
        update_scale = true;
      }

      scale_json_path_ = scale_loc.getPathRef();
      has_scale = true;
    } else {
      // need to clear out the scale_json_path_
      scale_json_path_ = rapidjson::Pointer();
    }

    auto const field_loc = obj_loc.getMember(JSONSchema_v1::Marks::kFieldProp);
    if (field_loc.isValid()) {
      // need to clear out the value path
      value_json_path_ = rapidjson::Pointer();

      if (!ctx_.isJSONCacheUpToDate(field_json_path_, field_loc) || data != data_) {
        RUNTIME_EX_ASSERT(
            data != nullptr,
            RapidJSONUtils::createJsonParseError(
                field_loc,
                "A data reference for the mark is not defined. Cannot access \"" +
                    std::string(JSONSchema_v1::Marks::kFieldProp) + "\"."));
        RUNTIME_EX_ASSERT(field_loc.isString(),
                          RapidJSONUtils::createJsonParseError(
                              field_loc, "Property must be a string."));

        internalInitFromData(field_loc.getString(), data, has_scale, update_scale);
      }

      field_json_path_ = field_loc.getPathRef();

      has_data = true;
    } else {
      // need to clear out the field path
      clearFieldPath();
    }

    auto const value_loc = obj_loc.getMember(JSONSchema_v1::Marks::kValueProp);
    if (value_loc.isValid()) {
      if (!ctx_.isJSONCacheUpToDate(value_json_path_, value_loc)) {
        initValueFromJSONObj(value_loc, has_scale, !has_data);
      } else if (!has_data && vbo_init_type_ == VboInitType::kFromDataRef) {
        if (!has_scale) {
          resetTypes();
        } else {
          resetTypes(true, false);
        }
        validateValue(has_scale, value_loc.getPathRef());
      }
      value_json_path_ = value_loc.getPathRef();

      has_data = true;
    } else {
      resetValue();
      value_json_path_ = rapidjson::Pointer();
    }

    if (update_scale) {
      // initialize according to the scale
      clearScalePtr();

      // NOTE: not resetting the in/out types as they will be set in
      // the following initScaleFromJSONobj() call

      initScaleFromJSONObj(scale_loc);
      validateScale();
    }

    if (!has_scale) {
      // need some value source, either by "field" or by "value" if there's no scale
      // reference
      RUNTIME_EX_ASSERT(has_data,
                        RapidJSONUtils::createJsonParseError(
                            obj_loc,
                            "Invalid mark property object. Must contain a data reference "
                            "via a \"field\" property or a \"value\" property."));

      clearScalePtr();
      if (vbo_init_type_ == VboInitType::kFromScaleRef) {
        resetTypes();
        validateValue(
            false, value_loc.isValid() ? value_loc.getPathRef() : obj_loc.getPathRef());
      } else if (vbo_init_type_ == VboInitType::kFromDataRef) {
        if (!out_type_ || !in_type_ || !validateOutType(out_type_)) {
          if (flexible_type_ || !in_type_) {
            out_type_ = in_type_;
          } else {
            out_type_ = createDefaultType();
          }
          setShaderDirty();
        }
      } else {
        resetTypes(false, true);
      }
    }

    initFromJSONObj(obj_loc);

  } else {
    // need to clear out the object paths
    clearFieldPath();
    clearScalePtr();

    value_json_path_ = rapidjson::Pointer();
    scale_json_path_ = rapidjson::Pointer();
    initValueFromJSONObj(obj_loc, false, true);
  }
  json_path_ = obj_loc.getPathRef();
}

bool BaseRenderProperty::initializeFromData(const std::string& attr_name,
                                            const QueryDataTableShPtr& data) {
  return internalInitFromData(attr_name, data, false, false);
}

bool BaseRenderProperty::internalInitFromData(const std::string& attr_name,
                                              const QueryDataTableShPtr& data,
                                              const bool has_scale,
                                              const bool updating_scale) {
  RUNTIME_EX_ASSERT(data != nullptr,
                    std::string(*this) + ": Cannot initialize mark property " + name_ +
                        " from data. A valid data reference hasn't been initialized.");

  bool data_changed = data != data_;
  if (data_changed) {
    unsubscribeFromDataEvent();
  }

  data_ = data;
  vbo_attr_name_ = attr_name;

  RUNTIME_EX_ASSERT(initBuffers(data_->getAttributeDataBuffers(attr_name)),
                    "Cannot initialize mark property " + name_ +
                        " from data. The attr \"" + attr_name +
                        "\" does not exist in the data buffers.");
  vbo_init_type_ = VboInitType::kFromDataRef;

  auto [in_changed, out_changed] = initTypeFromBuffer(has_scale);

  int real_col_id = -1, real_table_id = -1;
  auto layout = getDataLayoutForAttribute(data_, vbo_attr_name_);
  if (layout && layout->isKnownAlias(vbo_attr_name_)) {
    auto const& aliasinfo = layout->getAliasInfo(vbo_attr_name_);
    real_table_id = aliasinfo.tableid;
    real_col_id = aliasinfo.colid;
  }
  bool real_col_changed =
      (real_col_id != real_col_id_ || real_table_id != real_table_id_);
  real_col_id_ = real_col_id;
  real_table_id_ = real_table_id;

  if (in_changed || out_changed) {
    if (in_changed && has_scale && !updating_scale && scale_) {
      // need to make sure our scale reference is properly
      // adjusted for a possible new data type
      updateScalePtr(scale_);
    }
    setPropsDirty();
  } else if (real_col_changed && has_scale && !updating_scale && scale_ &&
             scale_->getPrimaryDomainDataType() == QueryDataType::STRING) {
    // we've got a scenario where the vbo_attr_name_ hasn't changed between queries, but
    // it is an alias and the column it references has changed and it is a
    // dictionary-encoded string column. The scale in this case should be using strings
    // for its domain, so the scale ref needs to be rebuilt to account for the new column
    // so the dictionary-encoded values for the new column are rebuilt
    updateScalePtr(scale_);
  }

  if (data_changed) {
    // setup callbacks for data updates
    CHECK_EQ(data_ref_subscription_id_, RefCallbackId(0));
    auto data_json = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(data);
    CHECK(data_json);
    data_ref_subscription_id_ =
        ctx_.subscribeToRefEvent(RefEventType::kAll, data_json, [this](auto&&... args) {
          return this->dataRefUpdateCB(std::forward<decltype(args)>(args)...);
        });

    setPropsDirty();  // if the data reference changed in any way, be sure to set the
                      // props dirty to rebuild the vao
  }

  return in_changed || out_changed;
}

int BaseRenderProperty::size(const GpuId& gpu_id) const {
  auto itr = per_gpu_data_.find(gpu_id);
  if (itr != per_gpu_data_.end() && !itr->second.vbo.expired()) {
    auto data = std::dynamic_pointer_cast<BaseQueryDataTableSQLJSON>(data_);
    return itr->second.vbo.lock()->numVertices(data ? data->getVboQueryDataLayout()
                                                    : nullptr);
  }
  return 0;
}

bool BaseRenderProperty::hasVboPtr() const {
  for (auto const& itr : per_gpu_data_) {
    if (!itr.second.vbo.expired()) {
      return true;
    }
  }
  return false;
}

bool BaseRenderProperty::hasVboPtr(const GpuId& gpu_id) const {
  auto itr = per_gpu_data_.find(gpu_id);

  return (itr != per_gpu_data_.end() && !itr->second.vbo.expired());
}

QueryVertexBufferShPtr BaseRenderProperty::getVboPtr(const GpuId& gpu_id) const {
  auto itr = per_gpu_data_.find(gpu_id);
  if (itr != per_gpu_data_.end()) {
    return itr->second.vbo.lock();
  }

  return nullptr;
}

QueryVertexBufferShPtr BaseRenderProperty::getVboPtr() const {
  auto itr = per_gpu_data_.begin();
  if (itr != per_gpu_data_.end()) {
    return itr->second.vbo.lock();
  }

  return nullptr;
}

bool BaseRenderProperty::hasSsboPtr() const {
  for (auto const& itr : per_gpu_data_) {
    if (!itr.second.ssbo.expired()) {
      return true;
    }
  }
  return false;
}

bool BaseRenderProperty::hasSsboPtr(const GpuId& gpu_id) const {
  auto itr = per_gpu_data_.find(gpu_id);

  return (itr != per_gpu_data_.end() && !itr->second.ssbo.expired());
}

QueryShaderStorageBufferShPtr BaseRenderProperty::getSsboPtr(const GpuId& gpu_id) const {
  auto itr = per_gpu_data_.find(gpu_id);
  if (itr != per_gpu_data_.end()) {
    return itr->second.ssbo.lock();
  }

  return nullptr;
}

QueryShaderStorageBufferShPtr BaseRenderProperty::getSsboPtr() const {
  auto itr = per_gpu_data_.begin();
  if (itr != per_gpu_data_.end()) {
    return itr->second.ssbo.lock();
  }

  return nullptr;
}

std::string BaseRenderProperty::getInGLSLType() const {
  RUNTIME_EX_ASSERT(in_type_ != nullptr,
                    std::string(*this) + " getInGLSLType(): input type for \"" + name_ +
                        "\" is uninitialized.");

  return in_type_->declString();
}

const gfx::TypeGLSLShPtr& BaseRenderProperty::getInTypeGLSL() const {
  RUNTIME_EX_ASSERT(in_type_ != nullptr,
                    std::string(*this) + " getInTypeGLSL(): input type for \"" + name_ +
                        "\" is uninitialized.");

  return in_type_;
}

std::string BaseRenderProperty::getOutGLSLType() const {
  if (scale_config_) {
    return scale_config_->getRangeTypeGLSL()->declString();
  } else if (scale_) {
    return scale_->getRangeTypeGLSL()->declString();
  }

  RUNTIME_EX_ASSERT(out_type_ != nullptr,
                    std::string(*this) +
                        " getOutGLSLType(): output type for mark property \"" + name_ +
                        "\" is uninitialized.");

  return (out_type_->declString());
}

const gfx::TypeGLSLShPtr& BaseRenderProperty::getOutTypeGLSL() const {
  if (scale_config_) {
    return scale_config_->getRangeTypeGLSL();
  } else if (scale_) {
    return scale_->getRangeTypeGLSL();
  }

  RUNTIME_EX_ASSERT(out_type_ != nullptr,
                    std::string(*this) + " getOutTypeGLSL(): input type for \"" + name_ +
                        "\" is uninitialized.");

  return out_type_;
}

void BaseRenderProperty::addToPrimitiveAssemblyAttrInfo(
    const GpuId& gpu_id,
    gfx::PrimitiveAssemblyAttrInfo& attr_info) const {
  auto itr = per_gpu_data_.find(gpu_id);

  CHECK(itr != per_gpu_data_.end()) << std::string(*this);
  RUNTIME_EX_ASSERT(!itr->second.vbo.expired(),
                    std::string(*this) +
                        " addToPrimitiveAssemblyAttrInfo(): A vertex buffer is not "
                        "defined. Cannot add vbo attrs to "
                        "vbo->shader attr map.");

  auto const* vertex_buffer = itr->second.vbo.lock()->unmapForDraw();
  auto data = std::dynamic_pointer_cast<BaseQueryDataTableSQLJSON>(data_);

  auto layout = data ? data->getVboBufferLayout() : nullptr;
  if (attr_info.vbo_and_layout.first) {
    // VBO and layout must be the same for all attrs in this info
    CHECK_EQ(attr_info.vbo_and_layout.first, vertex_buffer);
    CHECK_EQ(attr_info.vbo_and_layout.second.get(), layout.get());
  } else {
    attr_info.vbo_and_layout.first = vertex_buffer;
    attr_info.vbo_and_layout.second = layout;
  }
  attr_info.attr_pairs.emplace_back(vbo_attr_name_, name_);
}

void BaseRenderProperty::setDecimalScaleUniformAttribute(
    gfx::Material& active_material) const {
  if (decimal_exp_scale_ > 0) {
    active_material.setUniformAttribute<uint64_t>(name_ + "_ExpScale",
                                                  decimal_exp_scale_);
  }
}

bool BaseRenderProperty::initGpuResources(const std::vector<GpuId>& add_gpus,
                                          const std::vector<GpuId>& remove_gpus) {
  bool reset = false;
  auto const& global_gpu_data_map = ctx_.getGlobalContext().getRootPerGpuData();
  for (auto const& gpu_id : add_gpus) {
    if (per_gpu_data_.find(gpu_id) == per_gpu_data_.end()) {
      auto qrm_itr = global_gpu_data_map.find(gpu_id);
      CHECK(qrm_itr != global_gpu_data_map.end());
      auto [per_gpu_itr, emplace_succeeded] =
          per_gpu_data_.try_emplace(gpu_id, **qrm_itr);
      CHECK(emplace_succeeded);
      auto& gpu_data = per_gpu_itr->second;
      if (data_) {
        if (data_->hasAttribute(vbo_attr_name_)) {
          QueryLayoutBufferShPtr buffer =
              data_->getAttributeDataBuffer(gpu_id, vbo_attr_name_).lock();
          switch (buffer->getResourceType()) {
            case gfx::ResourceType::kVertexBuffer:
              gpu_data.vbo = std::dynamic_pointer_cast<QueryVertexBuffer>(buffer);
              CHECK(!gpu_data.vbo.expired());
              break;
            case gfx::ResourceType::kShaderStorageBuffer:
              gpu_data.ssbo = std::dynamic_pointer_cast<QueryShaderStorageBuffer>(buffer);
              CHECK(!gpu_data.ssbo.expired());
              break;
            default:
              CHECK(false) << "Unsupported resource type " << buffer->getResourceType()
                           << " for render properties.";
          }
        } else if (!isUndefined()) {
          // could just be empty data, so only reset if it's not empty data
          // TODO(croot): add an API at the data level to query whether it's empty or not
          // For polygons that could mean a cached ibo/vbo exists, but the ubo would
          // be empty. If that is the preferred route, then need to remove
          // BaseMark::_isEmpty and possibly remove BaseRenderProperty::isUndefined()
          reset = true;
          break;
        }
      }
    }
  }

  for (auto const& gpu_id : remove_gpus) {
    per_gpu_data_.erase(gpu_id);
  }

  if (reset) {
    // reaching this code likely means that there was an attempt to initGpuResources
    // before a complete update was performed, so clearing everything out first.
    LOG(WARNING) << "Possible sync issue when updating render property " << printInfo();
    clearFieldPath();
    clearScalePtr();
    resetTypes();
  }

  return !reset;
}

void BaseRenderProperty::setShaderDirty() {
  parent_mark_->setShaderDirty();
}

void BaseRenderProperty::setPropsDirty() {
  parent_mark_->setPropsDirty();
}

void BaseRenderProperty::setUniformsDirty() {
  parent_mark_->setUniformsDirty();
}

std::string BaseRenderProperty::printInfo() const {
  return "(property name: " + name_ + ", vbo attr name: \"" + vbo_attr_name_ +
         "\", parent mark type: " + to_string(parent_mark_->getType()) + ") " +
         std::string(ctx_.getRenderSessionKey());
}

bool BaseRenderProperty::initBuffers(
    const std::map<GpuId, QueryLayoutBufferWkPtr>& buffer_map) {
  RENDER_LOG_SCOPE();
  std::vector<GpuId> add_gpus;
  for (auto const& itr : buffer_map) {
    if (per_gpu_data_.find(itr.first) == per_gpu_data_.end()) {
      add_gpus.push_back(itr.first);
    }
  }
  std::vector<GpuId> remove_gpus;
  for (auto const& kv : per_gpu_data_) {
    if (buffer_map.find(kv.first) == buffer_map.end()) {
      remove_gpus.push_back(kv.first);
    }
  }

  auto rtn = initGpuResources(add_gpus, remove_gpus);
  if (!rtn) {
    return false;
  }
  CHECK(buffer_map.size() == per_gpu_data_.size());

  if (!buffer_map.size()) {
    return true;
  }

  auto first_item = buffer_map.begin();
  CHECK(!first_item->second.expired());
  auto rsrc_type = first_item->second.lock()->getResourceType();

  switch (rsrc_type) {
    case gfx::ResourceType::kVertexBuffer: {
      QueryVertexBufferShPtr qvbo;
      for (auto const& itr : buffer_map) {
        auto my_itr = per_gpu_data_.find(itr.first);
        CHECK(my_itr != per_gpu_data_.end() && !itr.second.expired());
        auto rsrc = itr.second.lock();
        CHECK(rsrc_type == rsrc->getResourceType());
        qvbo = std::dynamic_pointer_cast<QueryVertexBuffer>(rsrc);
        CHECK(qvbo);
        my_itr->second.vbo = qvbo;
      }
      break;
    }
    case gfx::ResourceType::kShaderStorageBuffer: {
      QueryShaderStorageBufferShPtr qssbo;
      for (auto const& itr : buffer_map) {
        auto my_itr = per_gpu_data_.find(itr.first);
        CHECK(my_itr != per_gpu_data_.end() && !itr.second.expired());
        auto rsrc = itr.second.lock();
        CHECK(rsrc_type == rsrc->getResourceType());
        qssbo = std::dynamic_pointer_cast<QueryShaderStorageBuffer>(rsrc);
        my_itr->second.ssbo = qssbo;
      }
      break;
    }

    default:
      CHECK(false) << "Unsupported resource type " << rsrc_type
                   << " for render properties.";
  }

  return true;
}

void BaseRenderProperty::dataRefUpdateCB(RefEventType ref_event_type,
                                         const RefObjShPtr& ref_obj) {
  auto data = std::dynamic_pointer_cast<BaseQueryDataTable>(ref_obj);
  CHECK(data);
  switch (ref_event_type) {
    case RefEventType::kUpdate:
      CHECK(data == data_);
    // pass thru to the REPLACE code
    case RefEventType::kReplace: {
      CHECK(vbo_attr_name_.size());
      auto const* sql_data = dynamic_cast<BaseQueryDataTableSQLJSON*>(data.get());
      // TODO(croot): do an improved check here for when we're doing a distributed render?
      // The getResultSet() check here verifies that the query was actually performed
      // on this node, but the chris/vega_xforms branch has some slightly improved ways
      // of determining distributed queries that might be better here.
      if ((!sql_data || sql_data->getResultSet()) && data->hasData() &&
          !data->hasAttribute(vbo_attr_name_)) {
        if (reset_on_empty_data_update_) {
          clearReferences();
        } else {
          THROW_RUNTIME_EX(std::string(*this) + " The data table " +
                           RapidJSONUtils::getPointerPath(ref_obj->getJsonPathRef()) +
                           " does not contain the attribute \"" + vbo_attr_name_ +
                           "\". Cannot update render property from a " +
                           to_string(ref_event_type) + " data event.");
        }
      } else {
        if (internalInitFromData(vbo_attr_name_,
                                 data,
                                 scale_config_ != nullptr || scale_ != nullptr,
                                 (scale_ ? scale_->isMarkedForDeletion() : false))) {
          setShaderDirty();
        }
      }
      break;
    }
    case RefEventType::kRemove:
      THROW_RUNTIME_EX(
          std::string(*this) + ": Error, data table " + ref_obj->getName() +
          " has been removed but is still being referenced by this render property.")
      break;
    default:
      THROW_RUNTIME_EX(std::string(*this) + ": Ref event type: " +
                       std::to_string(static_cast<int>(ref_event_type)) +
                       " isn't currently supported for data reference updates.");
      break;
  }
}

void BaseRenderProperty::clearFieldPath() {
  field_json_path_ = rapidjson::Pointer();
  clearDataPtr();
  vbo_attr_name_ = "";
  decimal_exp_scale_ = 0;
}

void BaseRenderProperty::clearDataPtr() {
  unsubscribeFromDataEvent();
  data_ = nullptr;
}

void BaseRenderProperty::clearScalePtr() {
  if (scale_config_ || scale_) {
    setShaderDirty();
  }

  unsubscribeFromScaleEvent(scale_);
  clearAccumulatorFromScale(scale_);
  scale_config_ = nullptr;
  scale_ = nullptr;
}

void BaseRenderProperty::clearScalePtrForReplacement(const ScaleShPtr& scale) {
  unsubscribeFromScaleEvent(scale);
  clearAccumulatorFromScale(scale);
  setShaderDirty();
}

bool BaseRenderProperty::checkAccumulator(const ScaleShPtr& scale) {
  bool scale_accumulation = scale->hasAccumulator();
  RUNTIME_EX_ASSERT(allows_accumulator_scale_ || !scale_accumulation,
                    std::string(*this) + " The scale \"" + scale->getName() +
                        "\" is an accumulator scale but " +
                        to_string(parent_mark_->getType()) + " mark property \"" + name_ +
                        "\" doesn't accept accumulator scales.");
  return scale_accumulation;
}

void BaseRenderProperty::setAccumulatorFromScale(const ScaleShPtr& scale) {
  if (scale && scale->hasAccumulator()) {
    // TODO(croot): what if there are two accumulator scales in the
    // same mark properties?
    RUNTIME_EX_ASSERT(!parent_mark_->hasAccumulator() ||
                          scale->getName() == parent_mark_->getAccumulatorScaleName(),
                      std::string(*parent_mark_) +
                          " has more that one accumulator scale attached to it. There "
                          "can only be one accumulator scale per mark.");
    parent_mark_->setAccumulatorScale(scale, scale_config_);
  }
}

void BaseRenderProperty::clearAccumulatorFromScale(const ScaleShPtr& scale) {
  if (parent_mark_ && scale &&
      scale->getName() == parent_mark_->getAccumulatorScaleName()) {
    // TODO(croot): what if there are two accumulator scales in the
    // same mark properties?
    parent_mark_->clearAccumulatorScale();
  }
}

void BaseRenderProperty::unsubscribeFromScaleEvent(const ScaleShPtr& scale) {
  if (scale && scale_ref_subscription_id_) {
    ctx_.unsubscribeFromRefEvent(RefEventType::kAll, scale, scale_ref_subscription_id_);
    scale_ref_subscription_id_ = 0;
  }
}

void BaseRenderProperty::unsubscribeFromDataEvent() {
  if (data_ && data_ref_subscription_id_) {
    auto data_json = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(data_);
    CHECK(data_json);
    ctx_.unsubscribeFromRefEvent(
        RefEventType::kAll, data_json, data_ref_subscription_id_);
    data_ref_subscription_id_ = 0;
  }
}

void BaseRenderProperty::updateScalePtr(const ScaleShPtr& scale) {
  scale_ = scale;
  setAccumulatorFromScale(scale);
}

template <>
RenderProperty<ColorUnion, 1>::RenderProperty(BaseMark* parent_mark,
                                              const std::string& name,
                                              QueryRendererContext& ctx,
                                              const bool use_scale,
                                              const bool flexible_type,
                                              const bool allows_accumulator_scale,
                                              const bool allows_non_color_strings,
                                              const bool reset_on_empty_data_update)
    : BaseRenderProperty(parent_mark,
                         name,
                         ctx,
                         use_scale,
                         flexible_type,
                         allows_accumulator_scale,
                         allows_non_color_strings,
                         reset_on_empty_data_update)
    , mult_{}
    , offset_{} {
  resetValue();
  in_type_ = ColorUnion::getTypeGLSLPtr();
  out_type_ = ColorUnion::getTypeGLSLPtr();
}

template <>
gfx::TypeGLSLShPtr RenderProperty<ColorUnion, 1>::createDefaultType() const {
  return ColorUnion::getTypeGLSLPtr();
}

template <>
void RenderProperty<gfx::ColorUnion, 1>::resetValue() {
  uniform_val_.set(QueryDataType::COLOR, ColorUnion());
}

template <>
ColorUnion RenderProperty<ColorUnion, 1>::getUniformValue() const {
  if (uniform_val_.getType() == QueryDataType::COLOR) {
    return uniform_val_.getColorRef<ColorUnion>();
  }

  THROW_RUNTIME_EX(std::string(*this) +
                   " Cannot get the uniform value of the color property \"" + name_ +
                   "\". The property is referencing a scale with a domain that is not a "
                   "color type and therefore its "
                   "uniform value is not a color.");

  return ColorUnion();
}

template <>
void RenderProperty<ColorUnion, 1>::setUniformAttribute(
    gfx::Material& active_material,
    const std::string& uniform_attr_name) const {
  if (in_type_) {
    if (vbo_init_type_ == VboInitType::kFromScaleRef) {
      if (dynamic_cast<gfx::TypeGLSL<int, 1>*>(in_type_.get())) {
        active_material.setUniformAttribute<int>(uniform_attr_name,
                                                 uniform_val_.getVal<int>());
      } else if (dynamic_cast<gfx::TypeGLSL<unsigned int, 1>*>(in_type_.get())) {
        active_material.setUniformAttribute<unsigned int>(
            uniform_attr_name, uniform_val_.getVal<unsigned int>());
      } else if (dynamic_cast<gfx::TypeGLSL<float, 1>*>(in_type_.get())) {
        active_material.setUniformAttribute<float>(uniform_attr_name,
                                                   uniform_val_.getVal<float>());
      } else if (dynamic_cast<gfx::TypeGLSL<double, 1>*>(in_type_.get())) {
        active_material.setUniformAttribute<double>(uniform_attr_name,
                                                    uniform_val_.getVal<double>());
      } else if (dynamic_cast<gfx::TypeGLSL<int64_t, 1>*>(in_type_.get())) {
        active_material.setUniformAttribute<int64_t>(uniform_attr_name,
                                                     uniform_val_.getVal<int64_t>());
      } else if (dynamic_cast<gfx::TypeGLSL<uint64_t, 1>*>(in_type_.get())) {
        active_material.setUniformAttribute<uint64_t>(uniform_attr_name,
                                                      uniform_val_.getVal<uint64_t>());
      } else {
        CHECK(false) << "Unsupported type: " << uniform_val_.getType() << " "
                     << in_type_->declString();
      }
    } else {
      active_material.setUniformAttribute<std::array<float, 4>>(
          uniform_attr_name, uniform_val_.getColorRef<ColorUnion>().getColorArrayRef());
    }
  }
}

bool ColorRenderProperty::isPackedColorType(const SQLTypeInfo& attr_type) {
  return IS_INTEGER(attr_type.get_type());
}

void ColorRenderProperty::initFromJSONObj(const JSONLocation& obj_loc) {
  // TODO: what about offsets / mults for colors?

  // NOTE: this function is called by the base class during initialization, so we
  // know at this point that obj is an json Object

  // TODO(croot): move the following prop strings to a const somewhere
  auto const colorspace_loc = obj_loc.getMember(JSONSchema_v1::Marks::kColorSpaceProp);
  if (colorspace_loc.isValid()) {
    auto color_type = gfx::ColorType::RGBA;

    RUNTIME_EX_ASSERT(colorspace_loc.isString(),
                      RapidJSONUtils::createJsonParseError(colorspace_loc,
                                                           "Property must be a string"));

    auto color_string = std::string(colorspace_loc.getString());
    try {
      color_type = gfx::getColorTypeFromColorPrefix(color_string);
    } catch (gfx::RenderError& err) {
      THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
          colorspace_loc,
          "The string \"" + color_string +
              "\" is not a valid color space. The supported color spaces are: [" +
              boost::algorithm::join(gfx::getAllColorPrefixes(), ",") + "]"));
    }

    if (vbo_init_type_ == VboInitType::kFromValue) {
      auto& uniform_color = uniform_val_.getColorRef<ColorUnion>();
      if (color_init_type_ == ColorInitType::kFromPackedUInt) {
        // re-initialize the color based on this new space
        if (color_type != uniform_color.getType()) {
          auto packed_color = uniform_color.getPackedColor();
          try {
            uniform_color.initFromPackedUInt(packed_color, color_type);
          } catch (gfx::RenderError& err) {
            THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
                obj_loc,
                "The packed color " + std::to_string(packed_color) +
                    " is not a valid packed color. " + err.getDetails()));
          }
        }
      } else {
        RUNTIME_EX_ASSERT(
            uniform_color.getType() == color_type,
            RapidJSONUtils::createJsonParseError(
                obj_loc,
                "The color space \"" + color_string + "\" does not match the " +
                    gfx::to_string(uniform_color.getType()) +
                    " color space defined by value"));
      }
    } else if (vbo_init_type_ == VboInitType::kFromDataRef) {
      bool is_packed_type = false;
      if (in_type_) {
        is_packed_type = ColorUnion::isPackedTypeGLSL(in_type_);
      } else {
        auto layout = getDataLayoutForAttribute(data_, vbo_attr_name_);
        if (layout) {
          is_packed_type =
              isPackedColorType(layout->getAttrSQLTypeInfoRef(vbo_attr_name_));
        }
      }
      if (is_packed_type) {
        // verify that the color type is valid
        RUNTIME_EX_ASSERT(
            ColorUnion::isValidPackedType(color_type),
            RapidJSONUtils::createJsonParseError(
                obj_loc,
                "The data attribute \"" + vbo_attr_name_ +
                    "\" is being used as a packed color, but the color space \"" +
                    color_string +
                    "\" is not a valid packed color type. The supported packed color "
                    "types are [" +
                    boost::algorithm::join(ColorUnion::getPackedColorPrefixes(), ",") +
                    "]"));
      }

      // TODO(croot)
      uniform_val_.set(QueryDataType::COLOR,
                       ColorUnion(0.0f, 0.0f, 0.0f, 1.0f, color_type));
    }
  }
}

void ColorRenderProperty::validateValue(const bool has_scale,
                                        const rapidjson::Pointer& value_path) {
  if (!has_scale) {
    auto type = uniform_val_.getType();
    RUNTIME_EX_ASSERT(type == QueryDataType::COLOR || type == QueryDataType::INT ||
                          type == QueryDataType::UINT,
                      JSONRefErrorLogger(
                          ctx_.getRenderSessionKey(),
                          value_path,
                          "value for color property \"" + name_ +
                              "\" must be a string or a color packed into an int/uint."));

    if (type == QueryDataType::INT || type == QueryDataType::UINT) {
      ColorUnion color;
      auto num = uniform_val_.getVal<uint32_t>();
      try {
        color.initFromPackedUInt(num);
      } catch (gfx::RenderError& err) {
        THROW_RUNTIME_EX(JSONRefErrorLogger(ctx_.getRenderSessionKey(),
                                            value_path,
                                            "The packed color " + std::to_string(num) +
                                                " is not a valid packed color. " +
                                                err.what()));
      }
      color_init_type_ = ColorInitType::kFromPackedUInt;
      uniform_val_.set(QueryDataType::COLOR, color);
    }
  }
}

template <typename T>
static ScaleRefShPtr createColorScaleRef(const gfx::ColorType color_type,
                                         QueryRendererContext& ctx,
                                         const ScaleShPtr& scale,
                                         BaseRenderProperty* rndr_prop) {
  switch (color_type) {
    case gfx::ColorType::RGBA:
      return ScaleRefShPtr(new ScaleRef<T, gfx::ColorRGBA>(ctx, scale, rndr_prop));
      break;
    case gfx::ColorType::HSL:
      return ScaleRefShPtr(new ScaleRef<T, gfx::ColorHSL>(ctx, scale, rndr_prop));
      break;
    case gfx::ColorType::LAB:
      return ScaleRefShPtr(new ScaleRef<T, gfx::ColorLAB>(ctx, scale, rndr_prop));
      break;
    case gfx::ColorType::HCL:
      return ScaleRefShPtr(new ScaleRef<T, gfx::ColorHCL>(ctx, scale, rndr_prop));
      break;
    default:
      THROW_RUNTIME_EX(
          "Unsupported color type: " + std::to_string(static_cast<int>(color_type)) +
          ". Cannot create a color scale ref.");
  }

  return nullptr;
}

template <>
void RenderProperty<gfx::ColorUnion, 1>::updateScalePtr(const ScaleShPtr& scale) {
  CHECK(scale);
  const bool is_current_scale = (scale == scale_);

  const bool scale_accumulation = checkAccumulator(scale);
  const bool scale_density_pct_accumulation =
      (scale_accumulation && (scale->getAccumulatorType() == AccumulatorType::kDensity ||
                              scale->getAccumulatorType() == AccumulatorType::kPct));

  auto in_type_to_use = in_type_;
  if (in_type_to_use) {
    if (!scale_config_) {
      setShaderDirty();
    }

    if (vbo_init_type_ != VboInitType::kFromDataRef) {
      auto* scale_accum_state = scale->getAccumState();
      // FIXME(scb): accum renderer should handle this logic
      if (scale_accumulation && scale_accum_state &&
          scale_accum_state->getType() == AccumulatorType::kPct) {
        in_type_to_use = scale_accum_state->getPercentTypeGLSL();
      } else {
        in_type_to_use = scale->getDomainTypeGLSL();
      }
      CHECK(in_type_to_use);
      if (in_type_ != in_type_to_use && (*in_type_) != (*in_type_to_use)) {
        setShaderDirty();
      }
      in_type_ = in_type_to_use;
      vbo_init_type_ = VboInitType::kFromScaleRef;
      validateValue(
          true,
          RapidJSONUtils::isValidPath(value_json_path_) ? value_json_path_ : json_path_);
    }

    auto* range_data = scale->getRangeData();

    gfx::ColorType color_type = gfx::ColorType::RGBA;
    if (dynamic_cast<ScaleDomainRangeData<gfx::ColorRGBA>*>(range_data)) {
      color_type = gfx::ColorType::RGBA;
    } else if (dynamic_cast<ScaleDomainRangeData<gfx::ColorHSL>*>(range_data)) {
      color_type = gfx::ColorType::HSL;
    } else if (dynamic_cast<ScaleDomainRangeData<gfx::ColorLAB>*>(range_data)) {
      color_type = gfx::ColorType::LAB;
    } else if (dynamic_cast<ScaleDomainRangeData<gfx::ColorHCL>*>(range_data)) {
      color_type = gfx::ColorType::HCL;
    } else {
      THROW_RUNTIME_EX(
          std::string(*this) +
          ": Trying to add a color scale with an unsupported color type for its range.");
    }

    if (isDecimal()) {
      scale_config_ = createColorScaleRef<double>(color_type, ctx_, scale, this);
    } else if (dynamic_cast<gfx::TypeGLSL<unsigned int, 1>*>(in_type_to_use.get())) {
      scale_config_ = createColorScaleRef<unsigned int>(color_type, ctx_, scale, this);
    } else if (dynamic_cast<gfx::TypeGLSL<int, 1>*>(in_type_to_use.get())) {
      scale_config_ = createColorScaleRef<int>(color_type, ctx_, scale, this);
    } else if (dynamic_cast<gfx::TypeGLSL<float, 1>*>(in_type_to_use.get())) {
      scale_config_ = createColorScaleRef<float>(color_type, ctx_, scale, this);
    } else if (dynamic_cast<gfx::TypeGLSL<double, 1>*>(in_type_to_use.get())) {
      scale_config_ = createColorScaleRef<double>(color_type, ctx_, scale, this);
    } else if (dynamic_cast<gfx::TypeGLSL<int64_t, 1>*>(in_type_to_use.get())) {
      scale_config_ = createColorScaleRef<int64_t>(color_type, ctx_, scale, this);
    } else if (dynamic_cast<gfx::TypeGLSL<uint64_t, 1>*>(in_type_to_use.get())) {
      scale_config_ = createColorScaleRef<uint64_t>(color_type, ctx_, scale, this);
    } else {
      RUNTIME_EX_ASSERT(scale_density_pct_accumulation,
                        std::string(*this) + ": Scale domain with shader type \"" +
                            scale->getDomainTypeGLSL()->declString() +
                            "\" and data with shader type \"" +
                            in_type_to_use->declString() +
                            "\" are not supported to work together.");

      switch (scale->getDomainDataType()) {
        case QueryDataType::DOUBLE:
          scale_config_ = createColorScaleRef<double>(color_type, ctx_, scale, this);
          break;
        default:
          THROW_RUNTIME_EX(
              std::string(*this) +
              ": Unsupported density accumulator scale with domain of type " +
              to_string(scale->getDomainDataType()));
      }
    }
  } else {
    if (scale_config_) {
      setShaderDirty();
    }
    scale_config_ = nullptr;
  }

  if (!is_current_scale) {
    clearScalePtrForReplacement(scale_);
  }
  BaseRenderProperty::updateScalePtr(scale);
  if (!is_current_scale) {
    setupScaleCB(scale);
  }
}

template <>
bool RenderProperty<ColorUnion, 1>::validateInType(const gfx::TypeGLSLShPtr& type) {
  auto& uniform_color = uniform_val_.getColorRef<ColorUnion>();
  return uniform_color.isValidTypeGLSL(type);
}

template <>
void RenderProperty<ColorUnion, 1>::validateScale() {
  RUNTIME_EX_ASSERT(scale_config_ != nullptr || scale_ != nullptr,
                    std::string(*this) + ": Cannot verify scale for mark property \"" +
                        name_ + "\". Scale reference is uninitialized.");

  // colors need to be a specific type
  auto* range_data =
      (scale_config_ ? scale_config_->getRangeData() : scale_->getRangeData());

  RUNTIME_EX_ASSERT(
      dynamic_cast<ScaleDomainRangeData<gfx::ColorRGBA>*>(range_data) ||
          dynamic_cast<ScaleDomainRangeData<gfx::ColorHSL>*>(range_data) ||
          dynamic_cast<ScaleDomainRangeData<gfx::ColorLAB>*>(range_data) ||
          dynamic_cast<ScaleDomainRangeData<gfx::ColorHCL>*>(range_data),
      std::string(*this) + ": The scale \"" +
          (scale_config_ ? scale_config_->getName() : scale_->getName()) +
          " does not have a range with a valid color type for mark property \"" + name_ +
          "\".");
}

gfx::ColorType ColorRenderProperty::getColorType() const {
  if (scale_config_ || scale_) {
    auto* range_data =
        (scale_config_ ? scale_config_->getRangeData() : scale_->getRangeData());

    if (dynamic_cast<ScaleDomainRangeData<gfx::ColorRGBA>*>(range_data)) {
      return gfx::ColorType::RGBA;
    } else if (dynamic_cast<ScaleDomainRangeData<gfx::ColorHSL>*>(range_data)) {
      return gfx::ColorType::HSL;
    } else if (dynamic_cast<ScaleDomainRangeData<gfx::ColorLAB>*>(range_data)) {
      return gfx::ColorType::LAB;
    } else if (dynamic_cast<ScaleDomainRangeData<gfx::ColorHCL>*>(range_data)) {
      return gfx::ColorType::HCL;
    } else {
      THROW_RUNTIME_EX(
          std::string(*this) +
          ": Trying to add a color scale with an unsupported color type for its range.");
    }
  } else if (data_) {
    auto embedded_data = std::dynamic_pointer_cast<DataTable>(data_);
    if (embedded_data) {
      auto column = embedded_data->getColumn(vbo_attr_name_);
      if (std::dynamic_pointer_cast<TDataColumn<gfx::ColorRGBA>>(column)) {
        return gfx::ColorType::RGBA;
      } else if (std::dynamic_pointer_cast<TDataColumn<gfx::ColorHSL>>(column)) {
        return gfx::ColorType::HSL;
      } else if (std::dynamic_pointer_cast<TDataColumn<gfx::ColorLAB>>(column)) {
        return gfx::ColorType::LAB;
      } else if (std::dynamic_pointer_cast<TDataColumn<gfx::ColorHCL>>(column)) {
        return gfx::ColorType::HCL;
      } else if (std::dynamic_pointer_cast<TDataColumn<int>>(column) ||
                 std::dynamic_pointer_cast<TDataColumn<unsigned int>>(column)) {
        // The color is packed into an int here, so the type of the packed color will be
        // determined by the uniform, which holds the type of the color
        auto& uniform_color = uniform_val_.getColorRef<ColorUnion>();
        return uniform_color.getType();
      } else {
        THROW_RUNTIME_EX(std::string(*this) +
                         ": Trying to use a color embedded in the data with an "
                         "unsupported color type.");
      }
    }

    // NOTE: if a color is provided via a SQL query, it is defined by either a packed
    // uint, or a vec4f. In either case, we don't know what color space this color is
    // defined in. This is determined in Vega like so:
    //
    // fillColor: {
    //     field: "color",    // the name of the attr from the resulting sql
    //     colorSpace: "rgb"  // the space the color is defined in, in this case "rgb".
    //                        // Can also be "hsl", "lab", or "hcl"
    // },
    //
    // So the actual space will be determined in the uniform_val_ that will be set to the
    // appropriate space already.
  }

  auto& uniform_color = uniform_val_.getColorRef<ColorUnion>();
  return uniform_color.getType();
}

bool ColorRenderProperty::isColorPacked() const {
  if (scale_config_ || scale_) {
    // TODO(croot): support packed colors in scales?
    return false;
  }
  CHECK(in_type_);
  return ColorUnion::isPackedTypeGLSL(in_type_);
}

bool ColorRenderProperty::hasAccumulator() const {
  if (scale_config_) {
    return scale_config_->hasAccumulator();
  }
  if (scale_) {
    return scale_->hasAccumulator();
  }
  return false;
}

void EnumRenderProperty::validateValue(const bool has_scale,
                                       const rapidjson::Pointer& value_path) {
  int val = 0;
  if (uniform_val_.getType() == QueryDataType::STRING) {
    RUNTIME_EX_ASSERT(string_convert_func_ != nullptr,
                      JSONRefErrorLogger(ctx_.getRenderSessionKey(),
                                         value_path,
                                         "Enum property does not support strings."));

    auto strval = uniform_val_.getStringVal();
    val = string_convert_func_(strval);

    RUNTIME_EX_ASSERT(val >= 0,
                      JSONRefErrorLogger(ctx_.getRenderSessionKey(),
                                         value_path,
                                         "Enum value " + strval + " is not supported."));
  } else {
    val = uniform_val_.getVal<int>();
  }

  uniform_val_.set(QueryDataType::INT, val);
}

void BoolRenderProperty::validateValue(const bool has_scale,
                                       const rapidjson::Pointer& value_path) {
  int val = 0;
  if (uniform_val_.getType() == QueryDataType::STRING) {
    RUNTIME_EX_ASSERT(string_convert_func_ != nullptr,
                      JSONRefErrorLogger(ctx_.getRenderSessionKey(),
                                         value_path,
                                         "Bool property does not support strings."));

    auto strval = uniform_val_.getStringVal();
    val = string_convert_func_(strval);

    RUNTIME_EX_ASSERT(val >= 0,
                      JSONRefErrorLogger(ctx_.getRenderSessionKey(),
                                         value_path,
                                         "Bool value " + strval + " is not supported."));
  } else {
    val = uniform_val_.getVal<int>();
  }

  uniform_val_.set(QueryDataType::INT, val);
}

}  // namespace QueryRenderer
