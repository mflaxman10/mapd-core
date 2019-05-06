#include "BaseScale.h"
#include "ScaleRef.h"
#include "Utils.h"

#include "../Utils/ShaderUtils.h"

#include <GfxDriver/ShaderCompiler/ShaderManager.h>

namespace QueryRenderer {

BaseScale::BaseScale(const JSONLocation& json_loc,
                     QueryRendererContext& ctx,
                     const std::string& name,
                     const ScaleType type)
    : JSONRefObject(ctx, RefType::SCALE, name, json_loc.getPathRef())
    , _type(type)
    , _drChangedFlags(ScaleDRChangedFlags::kNone)
    , _accumulatorChanged(false)
    , _markedForDeletion(false) {}

BaseScale::~BaseScale() {}

void BaseScale::setScaleImpl(ScaleImplUqPtr scalePtr) {
  CHECK(_implPtr == nullptr);
  _implPtr = std::move(scalePtr);
}

void BaseScale::setDomainData(ScaleDomainRangeDataUqPtr domainDataPtr) {
  _domainDataPtr = std::move(domainDataPtr);
  _domainDataPtr->setParentScale(this);
  _domainTypeGL = _domainDataPtr->getTypeGL();
}
void BaseScale::setRangeData(ScaleDomainRangeDataUqPtr rangeDataPtr) {
  _rangeDataPtr = std::move(rangeDataPtr);
  _rangeDataPtr->setParentScale(this);
  _rangeTypeGL = _rangeDataPtr->getTypeGL();
}

bool BaseScale::updateFromJSONObj(const JSONLocation& json_loc) {
  bool changed = false;
  if (!_ctx.isJSONCacheUpToDate(_jsonPath, json_loc)) {
    RUNTIME_EX_ASSERT(
        json_loc.isObject(),
        RapidJSONUtils::createJsonParseError(json_loc, "Scale items must be objects."));

    // Update implementation first - allowing validate and convert functions to
    // properly initialize before updating input DomainRangeData objects
    _implPtr->_updateFromJSONObj(json_loc);

    // Update DomainRangeData inputs
    _drChangedFlags |= _implPtr->_updateDRDataFromJSONObj(json_loc);
    changed = _drChangedFlags != ScaleDRChangedFlags::kNone;

    if (hasDomainDataChanged()) {
      _domainOverrideData.reset();
    }

    if (hasRangeDataChanged()) {
      _rangeOverrideData.reset();
    }

    // Final parse cleanup and validation
    if (changed) {
      _implPtr->_postDRDataJSONUpdate(json_loc);
    }

    // TODO(scb): unify validity tracking
    // There needs to be more clarity over changes that trigger uniform updates and
    // changes that may require shader code changes (eg null presence or clamp enable),
    // though technically clamp could be made a uniform or vulkan push constant.

    // Implementation specific null handling
    _implPtr->_initNullValueFromJSONObj(json_loc);

    // Check if any other special properties have changed (eg clamp)
    bool propsChanged = _implPtr->_havePropertiesChanged();

    // Update the accumulator (create/validate/destroy)
    // TODO(scb): Ideally this call can be moved out of BaseScale and handled by QRC
    const bool accumUpdated = _updateAccumulatorFromJSONObj(json_loc);

    changed = changed || accumUpdated || propsChanged;
    QueryDataType dtype = getDomainDataType();
    RUNTIME_EX_ASSERT(
        getAccumulatorType() != AccumulatorType::kDensity ||
            dtype == QueryDataType::FLOAT || dtype == QueryDataType::DOUBLE,
        RapidJSONUtils::createJsonParseError(
            json_loc,
            "Density accumulator scales must have floats/doubles as its domain "
            "values which are used as percentages of the final accumulation "
            "counts."));

    if (_accumRender != nullptr) {
      // Let the accumulation render do any processing/validation post json update.
      // Also let the accumulation render know if any properties changed so it can rebuild
      // the second pass shader
      // TODO(croot): Would this be better if it were a pull system rather than a push?
      _accumRender->postScaleUpdateFromJSONObj(propsChanged);
    }
  } else if (_jsonPath != json_loc.getPathRef()) {
    _drChangedFlags = ScaleDRChangedFlags::kNone;
    _domainDataPtr->updateJSONPath(json_loc.getPathRef(), false);
    _rangeDataPtr->updateJSONPath(json_loc.getPathRef(), false);
  }
  _setJSONPathRef(json_loc.getPathRef());

  return changed;
}

const BaseScaleDomainRangeData* BaseScale::getDomainData(const bool getOrig) const {
  if (!getOrig && _domainOverrideData.dataPtr) {
    return _domainOverrideData.dataPtr.get();
  }
  return _domainDataPtr.get();
};

const BaseScaleDomainRangeData* BaseScale::getRangeData(const bool getOrig) const {
  if (!getOrig && _rangeOverrideData) {
    return _rangeOverrideData.get();
  }
  return _rangeDataPtr.get();
};

QueryDataType BaseScale::getDomainDataType() const {
  return _domainDataPtr->getType();
}
QueryDataType BaseScale::getRangeDataType() const {
  return _rangeDataPtr->getType();
}

::GfxDriver::ColorType BaseScale::getRangeColorType() const {
  return _implPtr->_getRangeColorType();
}

QueryDataType BaseScale::getPrimaryDomainDataType() const {
  // FIXME(scb): Called by RenderProperty in this very specific circumstance. This logic
  // really needs to be elsewhere, since it's a coupling between RenderProperty and
  // accumulation, and Scales are caught in the crossfire.
  if (_accumRender != nullptr && _accumRender->getType() == AccumulatorType::kPct &&
      _accumRender->getPercentCategoryVal()) {
    return _accumRender->getPercentCategoryVal()->getType();
  }

  return getDomainDataType();
}

const ::GfxDriver::GL::TypeGLShPtr& BaseScale::getDomainTypeGL(bool getOrig) const {
  RUNTIME_EX_ASSERT(
      _domainTypeGL != nullptr,
      std::string(*this) + " getDomainTypeGL(): the domain type is uninitialized.");
  if (!getOrig && _domainOverrideData.dataPtr) {
    return _domainOverrideData.dataPtr->getTypeGL();
  }
  return _domainTypeGL;
}

const ::GfxDriver::GL::TypeGLShPtr& BaseScale::getRangeTypeGL(bool getOrig) const {
  RUNTIME_EX_ASSERT(
      _rangeTypeGL != nullptr,
      std::string(*this) + " getRangeTypeGL(): the range type is uninitialized.");
  if (!getOrig && _rangeOverrideData) {
    return _rangeOverrideData->getTypeGL();
  }
  return _rangeTypeGL;
}

bool BaseScale::hasDataRef() const {
  auto domain = getDomainData(true);
  auto range = getRangeData(true);
  CHECK(domain && range);
  return domain->hasDataRef() || range->hasDataRef();
}

const std::unordered_set<QueryDataTableShPtr> BaseScale::getDataRefs() const {
  std::unordered_set<QueryDataTableShPtr> rtn;
  auto domain = getDomainData(true);
  auto domainDataRef = domain->getDataRef();
  if (domainDataRef) {
    rtn.insert(domainDataRef);
  }
  auto range = getRangeData(true);
  auto rangeDataRef = range->getDataRef();
  if (rangeDataRef) {
    rtn.insert(rangeDataRef);
  }
  return rtn;
}

BaseScale::DomainTypeUniforms BaseScale::getDomainTypeUniforms(
    const std::string& extraSuffix,
    const SQLTypeInfo* sqlTypeInfoPtr) const {
  const auto type =
      sqlTypeInfoPtr ? convertToQueryDataType(*sqlTypeInfoPtr) : getDomainDataType();
  std::pair<QueryDataType, std::unordered_map<std::string, boost::any>> rtn(
      type, std::unordered_map<std::string, boost::any>());
  if (sqlTypeInfoPtr) {
    if (_implPtr->_hasNullValue()) {
      boost::any null_val;
      switch (rtn.first) {
        case QueryDataType::INT:
          null_val =
              getNullValueFromTypeInfo<QueryDataTypeSelector<QueryDataType::INT>::type>(
                  *sqlTypeInfoPtr);
          break;
        case QueryDataType::INT64:
          null_val =
              getNullValueFromTypeInfo<QueryDataTypeSelector<QueryDataType::INT64>::type>(
                  *sqlTypeInfoPtr);
          break;
        case QueryDataType::FLOAT:
          null_val =
              getNullValueFromTypeInfo<QueryDataTypeSelector<QueryDataType::FLOAT>::type>(
                  *sqlTypeInfoPtr);
          break;
        case QueryDataType::DOUBLE:
          null_val = getNullValueFromTypeInfo<
              QueryDataTypeSelector<QueryDataType::DOUBLE>::type>(*sqlTypeInfoPtr);
          break;
        case QueryDataType::BOOL:
          null_val =
              getNullValueFromTypeInfo<QueryDataTypeSelector<QueryDataType::BOOL>::type>(
                  *sqlTypeInfoPtr);
          break;
        case QueryDataType::STRING:  // strings will be int32_t (dict-encoded). So update
                                     // the return type and null value accordingly
          rtn.first = TypeToQueryDataTypeSelector<TypeToQueryDataTypeSelector<
              QueryDataTypeSelector<QueryDataType::STRING>::type>::BufferType>::
              getQueryDataType();
          null_val = getNullValue<TypeToQueryDataTypeSelector<
              QueryDataTypeSelector<QueryDataType::STRING>::type>::BufferType>();
          break;
        default:
          CHECK(false) << "Unsupported sql type conversion from "
                       << sqlTypeInfoPtr->get_type_name() << " to " << type;
      }
      rtn.second.emplace(_getNullGLSLAttrName(extraSuffix), null_val);
    }
  }

  _implPtr->_getDomainTypeUniformsInternal(rtn, extraSuffix, sqlTypeInfoPtr);

  return rtn;
}

BaseScale::RangeTypeUniforms BaseScale::getRangeTypeUniforms(
    const std::string& extraSuffix) const {
  return _implPtr->_getRangeTypeUniforms(extraSuffix);
}

// Creates a mangled name for evaluating the scale.
// Examples: "evalQuantitativeScale_pos_x", "evalOrdinalScale_color_color"
std::string BaseScale::getScaleGLSLFuncName(const std::string& extraSuffix,
                                            const bool useAccumulator) {
  std::string scaleName;

  // FIXME(scb): move to accumulator
  if (useAccumulator && getAccumulatorType() == AccumulatorType::kPct) {
    return "evalPctScale_" + _name + extraSuffix;
  }

  // FIXME(scb): move to impl
  switch (_type) {
    case ScaleType::kLinear:
    case ScaleType::kLog:
    case ScaleType::kPow:
    case ScaleType::kSqrt:
      scaleName = "Quantitative";
      break;
    case ScaleType::kOrdinal:
      scaleName = "Ordinal";
      break;
    case ScaleType::kQuantize:
      scaleName = "Quantize";
      break;
    case ScaleType::kThreshold:
      scaleName = "Threshold";
      break;
    default:
      THROW_RUNTIME_EX(std::string(*this) +
                       " getScaleGLSLFuncName(): scale type is not supported.");
  }

  return "eval" + scaleName + "Scale_" + _name + extraSuffix;
}

//
// Accumulation rendering
//
AccumulatorType BaseScale::getValidAccumTypeMask() const {
  return _implPtr->_getValidAccumTypeMask();
}

bool BaseScale::supportsAccumNulls() const {
  return _implPtr->_supportsAccumNulls();
}

ScaleAccumRender* BaseScale::getAccumRender() const {
  return _accumRender.get();
}

AccumulatorType BaseScale::getAccumulatorType() const {
  return _accumRender != nullptr ? _accumRender->getType() : AccumulatorType::kUndefined;
}

bool BaseScale::hasAccumulator() const {
  return _accumRender != nullptr;
}

uint32_t BaseScale::getNumValuesForAccumulation() const {
  return _implPtr->_getNumValuesForAccumulation();
}

bool BaseScale::_updateAccumulatorFromJSONObj(const JSONLocation& json_loc) {
  auto type = getScaleAccumulatorTypeFromJSONObj(json_loc);
  if (type != AccumulatorType::kUndefined) {
    if (_accumRender == nullptr) {
      _accumRender = std::make_unique<ScaleAccumRender>(*this, _ctx);
      CHECK(_accumRender);
    }
    _accumulatorChanged = _accumRender->updateFromJSONObj(json_loc);
  } else if (_accumRender != nullptr) {
    // purge existing accumulation renderer
    _accumRender = nullptr;
    _accumulatorChanged = true;
  }
  return _accumulatorChanged;
}

void BaseScale::bindAccumulatorColors(::GfxDriver::GL::GLShader& shader,
                                      const std::string& attrName) {
  _implPtr->_bindAccumulatorColors(shader, attrName);
}

void BaseScale::bindUniforms(::GfxDriver::GL::GLShader& shader,
                             const std::string& extraSuffix,
                             bool useDomain,
                             bool useRange,
                             bool useAccum,
                             const SQLTypeInfo* sqlTypeInfoPtr) {
  // configure binding options
  BindOptions bind_options{
      useDomain, useRange, useAccum && (_accumRender != nullptr), true};
  _implPtr->_modifyBindOptions(bind_options);
  _implPtr->_bindUniforms(shader, extraSuffix, bind_options, sqlTypeInfoPtr);
}

void BaseScale::buildSubroutineBindings(::GfxDriver::ShaderManager::Builder& builder,
                                        const std::string& extraSuffix,
                                        bool isAccumFinalPass) {
  // Most scales only get integrated into the vertex shader, but we can
  // end up here due to the need for accumulation to manipulate the fragment shader,
  // which is handled in ScaleRef (just up the call stack from here). Marks (top of
  // the stack), have to call down here with both vertex and fragment builders as
  // a result. If a scale ever needs to modify the fragment shader as well we'll need
  // to improve this
  if (isAccumFinalPass || builder.getShaderStage() == ::GfxDriver::ShaderStage::kVertex) {
    _implPtr->_bindImplementationSubroutines(builder, extraSuffix, isAccumFinalPass);

    // Handle null value test
    // useNullValue is only false during the second accumulation pass
    const std::string postfix = _name + extraSuffix;
    // only allow custom null values if
    // - shader defines null value test AND
    // - one has been set AND
    // - not accumulating OR
    // - accumulator allows it AND NOT
    // - final accumulation pass
    if (!isAccumFinalPass && _implPtr->_hasNullValue() &&
        ((_accumRender == nullptr) || _accumRender->supportsCustomNullValue())) {
      builder.addSubroutineBinding(
          "isNullValFunc_" + postfix, "isNullVal_" + postfix, false);
    } else {
      builder.addSubroutineBinding(
          "isNullValFunc_" + postfix, "isNullValPassThru_" + postfix, false);
    }
  }
}

namespace {
// FIXME(scb): Push these out into the implementations?
static std::string get_scale_shader_template_name(const BaseScale::ScaleShaderType type) {
  std::string rtn;
  switch (type) {
    case BaseScale::ScaleShaderType::kQuantitative:
      return std::string("Scales/quantitativeScaleTemplate.vert");
    case BaseScale::ScaleShaderType::kOrdinal:
      return std::string("Scales/ordinalScaleTemplate.vert");
    case BaseScale::ScaleShaderType::kQuantize:
      return std::string("Scales/quantizeScaleTemplate.vert");
    case BaseScale::ScaleShaderType::kThreshold:
      return std::string("Scales/thresholdScaleTemplate.vert");
    default:
      THROW_RUNTIME_EX("getScaleShaderTemplate(): scale type is not supported.");
  }
}
}  // namespace

// TODO(scb): This code eventually passes through the ShaderBuilder
// which performs all the tag substitutions. When the builder has
// sub-components (multi-string), we should use that instead to keep
// the Scale code in a separate parse tree.

// NOTE: refPtr will be null when called from ScaleAccumRender
std::string BaseScale::getGLSLCode(const BaseScaleRef* refPtr,
                                   const std::string& extraSuffix,
                                   bool useAccum) const {
  const auto scale_shader_type = _implPtr->_getShaderType();

  // FIXME(scb): update this
  CHECK(!_domainOverrideData.dataPtr ||
        _domainOverrideData.dataPtr->size() == getDomainData()->size());
  RUNTIME_EX_ASSERT(getDomainData()->size() > 0 && getRangeData()->size() > 0,
                    std::string(*this) +
                        " updateShaderBuilder(): domain/range of scale \"" + _name +
                        "\" has no value.");

  ScaleShaderUpdateFlags updated_flags = ScaleShaderUpdateFlags::kTemplate;

  bool enable_accum = useAccum && hasAccumulator();
  std::string template_name;
  if (enable_accum) {
    template_name = _accumRender->getScaleShaderTemplateOverride();
  }
  if (template_name.empty()) {
    template_name = get_scale_shader_template_name(scale_shader_type);
  }

#ifdef HAVE_SPIRV
  // Using spirv, be sure to grab the appropriate template.
  // TODO(scb): Drop this once we always use the spirv friendly templates
  template_name = "Spirv/" + template_name;
#endif

  // ShaderStage is irrelevant here, but is a required parameter.
  // TODO(scb): Ultimately we should be able to add this as a child component
  // to the primary builder. There are several approaches to that, but I prefer
  // to wait until after we shed the non-Spirv code path.
  auto sub_builder = _ctx.getShaderManager().createBuilder(
      template_name, GfxDriver::ShaderStage::kVertex);

  if (enable_accum) {
    updated_flags |= _accumRender->updateScaleShaderBuilder(refPtr, *sub_builder);
  }

  if ((ScaleShaderUpdateFlags::kDomain & updated_flags) ==
      ScaleShaderUpdateFlags::kNone) {
    auto type_gl_to_use =
        refPtr != nullptr ? refPtr->getDomainTypeGL() : getDomainTypeGL(false);
    CHECK(type_gl_to_use);
    auto glsl_type = type_gl_to_use->glslType();
    sub_builder->replaceFirstTag("domainType", glsl_type);
    sub_builder->replaceAllTags(
        "domainTypeEnum", std::to_string(static_cast<int>(type_gl_to_use->glslGLType())));
  }

  if ((ScaleShaderUpdateFlags::kRange & updated_flags) == ScaleShaderUpdateFlags::kNone) {
    // NOTE(croot): not using the range override data here because it should
    // be the same type as the original range data
    auto type_gl_to_use =
        refPtr != nullptr ? refPtr->getRangeTypeGL() : getRangeTypeGL(true);
    CHECK(type_gl_to_use);
    auto glsl_type = type_gl_to_use->glslType();
    sub_builder->replaceFirstTag("rangeType", glsl_type);
    sub_builder->replaceAllTags(
        "rangeTypeEnum", std::to_string(static_cast<int>(type_gl_to_use->glslGLType())));
  }

  if ((ScaleShaderUpdateFlags::kNumDomains & updated_flags) ==
      ScaleShaderUpdateFlags::kNone) {
    sub_builder->replaceFirstTag("numDomains", std::to_string(getDomainData()->size()));
  }

  if ((ScaleShaderUpdateFlags::kNumRanges & updated_flags) ==
      ScaleShaderUpdateFlags::kNone) {
    sub_builder->replaceFirstTag("numRanges", std::to_string(getRangeData()->size()));
  }

  // TODO(scb): global accum flag? scoped to scale? etc.
  sub_builder->replaceAllTags("doAccum", std::to_string(enable_accum));
  sub_builder->replaceAllTags("name", _name + extraSuffix);

  _implPtr->_modifyShaderTemplate(*sub_builder);

  return _ctx.getShaderManager().buildGlslSubString(*sub_builder);
}

void BaseScale::postJSONUpdate() {
  // unset from update
  // TODO(croot): should scales have an update function much like a mark
  // that's called in QueryRendererContext::update?
  _drChangedFlags = ScaleDRChangedFlags::kNone;
  _accumulatorChanged = false;
  if (_accumRender) {
    _accumRender->resetChangedFlags();
  }

  auto domainPtr = getDomainData();
  if (domainPtr) {
    domainPtr->postJSONUpdate();
  }

  auto rangePtr = getRangeData();
  if (rangePtr) {
    rangePtr->postJSONUpdate();
  }
}

void BaseScale::markForDeletion() {
  auto domainPtr = getDomainData();
  if (domainPtr) {
    domainPtr->markForDeletion();
  }
  auto rangePtr = getRangeData();
  if (rangePtr) {
    rangePtr->markForDeletion();
  }
  _markedForDeletion = true;
}

void BaseScale::_toJSONInternal(rapidjson::Value& obj,
                                rapidjson::Document::AllocatorType& allocator) const {
  obj.AddMember(
      "type", RapidJSONUtils::valToJSON(to_string(_type), allocator), allocator);

  auto domainPtr = getDomainData(true);
  CHECK(domainPtr);
  obj.AddMember("domain", domainPtr->toJSON(allocator), allocator);
  auto rangePtr = getRangeData(true);
  CHECK(rangePtr);
  obj.AddMember("range", rangePtr->toJSON(allocator), allocator);

  if (_accumRender != nullptr) {
    _accumRender->toJSON(obj, allocator);
  }

  _implPtr->_toJSONInternal(obj, allocator);
}

void BaseScale::_setDomainOverride(const ScaleDomainRangeDataShPtr& domainOverridePtr,
                                   const QueryDataTableSqlShPtr& domainOverrideTablePtr) {
  _domainOverrideData.dataPtr = domainOverridePtr;
  _domainOverrideData.dataTablePtr = domainOverrideTablePtr;
}

void BaseScale::_setRangeOverride(const ScaleDomainRangeDataShPtr& rangeOverridePtr) {
  if (rangeOverridePtr) {
    auto rangeData = getRangeData(true);
    CHECK(rangeData->getTypeInfo() == rangeOverridePtr->getTypeInfo() &&
          rangeData->size() == rangeOverridePtr->size());
  }
  _rangeOverrideData = rangeOverridePtr;
}

bool BaseScale::_hasDomainOverride() const {
  return _domainOverrideData.dataPtr != nullptr;
}

bool BaseScale::_hasRangeOverride() const {
  return _rangeOverrideData != nullptr;
}

std::string BaseScale::_getDomainOverrideTableName() const {
  auto tablePtr =
      std::dynamic_pointer_cast<BaseQueryDataTableSQL>(_domainOverrideData.dataTablePtr);
  if (tablePtr) {
    return tablePtr->getPrimaryTableName();
  }
  return "";
}

bool BaseScale::isShaderDirty() const {
  bool size_changed =
      ScaleDRChangedFlags::kNone != (_drChangedFlags & (ScaleDRChangedFlags::kDomainSize |
                                                        ScaleDRChangedFlags::kRangeSize));
  if (_implPtr->_havePropertiesChanged() || _accumulatorChanged || size_changed) {
    return true;
  }
  if (_accumRender && _accumRender->hasNumTexturesChanged()) {
    return true;
  }
  return false;
}

void BaseScale::_setDRChangedFlags(ScaleDRChangedFlags flags) {
  _drChangedFlags |= flags;
  if ((flags & ScaleDRChangedFlags::kDomainSize) != ScaleDRChangedFlags::kNone) {
    _implPtr->_validateDomainRangeSizes(_domainDataPtr->getJSONLocation());
  }
  if ((flags & ScaleDRChangedFlags::kRangeSize) != ScaleDRChangedFlags::kNone) {
    _implPtr->_validateDomainRangeSizes(_rangeDataPtr->getJSONLocation());
  }
}

std::string BaseScale::_printInfo() const {
  return "(name: " + _name + ") " + std::string(_ctx.getRenderSession());
}

}  // namespace QueryRenderer
