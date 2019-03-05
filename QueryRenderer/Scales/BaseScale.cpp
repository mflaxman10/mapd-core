#include "BaseScale.h"
#include "ScaleRef.h"
#include "Utils.h"

#include "../Utils/ShaderUtils.h"

#include <GfxDriver/ShaderCompiler/Builder.h>

namespace QueryRenderer {

BaseScale::BaseScale(const JSONLocation& json_loc,
                     QueryRendererContext& ctx,
                     const std::string& name,
                     const ScaleType type)
    : JSONRefObject(ctx, RefType::SCALE, name, json_loc.getPathRef())
    , _type(type)
    , _drChangedFlags(ScaleDRChangedFlags::None)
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
  bool domainRangeUpdated = false;
  if (!_ctx.isJSONCacheUpToDate(_jsonPath, json_loc)) {
    RUNTIME_EX_ASSERT(
        json_loc.isObject(),
        RapidJSONUtils::createJsonParseError(json_loc, "Scale items must be objects."));

    // Update implementation first - allowing validate and convert functions to
    // properly initialize before updating input DomainRangeData objects
    _implPtr->_updateFromJSONObj(json_loc);

    // Update DomainRangeData inputs
    _drChangedFlags |= _implPtr->_updateDRDataFromJSONObj(json_loc);
    domainRangeUpdated = _drChangedFlags != ScaleDRChangedFlags::None;

    if (hasDomainDataChanged()) {
      _domainOverrideData.reset();
    }

    if (hasRangeDataChanged()) {
      _rangeOverrideData.reset();
    }

    // Final parse cleanup and validation
    if (domainRangeUpdated) {
      _implPtr->_postDRDataJSONUpdate(json_loc);
    }

    // Implementation specific null handling
    _implPtr->_initNullValueFromJSONObj(json_loc);

    // Update the accumulator (create/validate/destroy)
    // TODO(scb): Ideally this call can be moved out of BaseScale and handled by QRC
    if (_implPtr->_allowsAccumulation()) {
      const bool accumUpdated = _updateAccumulatorFromJSONObj(json_loc);
      domainRangeUpdated = domainRangeUpdated || accumUpdated;
      QueryDataType dtype = getDomainDataType();
      RUNTIME_EX_ASSERT(
          getAccumulatorType() != AccumulatorType::DENSITY ||
              dtype == QueryDataType::FLOAT || dtype == QueryDataType::DOUBLE,
          RapidJSONUtils::createJsonParseError(
              json_loc,
              "Density accumulator scales must have floats/doubles as its domain "
              "values which are used as percentages of the final accumulation "
              "counts."));
    }

  } else if (_jsonPath != json_loc.getPathRef()) {
    _drChangedFlags = ScaleDRChangedFlags::None;
    _domainDataPtr->updateJSONPath(json_loc.getPathRef(), false);
    _rangeDataPtr->updateJSONPath(json_loc.getPathRef(), false);
  }
  _setJSONPathRef(json_loc.getPathRef());

  return domainRangeUpdated;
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
  if (_accumRender != nullptr && _accumRender->getType() == AccumulatorType::PCT &&
      _accumRender->getPercentCategoryVal()) {
    return _accumRender->getPercentCategoryVal()->getType();
  }

  return getDomainDataType();
}

const ::GfxDriver::GL::TypeGLShPtr& BaseScale::getDomainTypeGL() {
  RUNTIME_EX_ASSERT(
      _domainTypeGL != nullptr,
      std::string(*this) + " getDomainTypeGL(): the domain type is uninitialized.");
  return _domainTypeGL;
}

const ::GfxDriver::GL::TypeGLShPtr& BaseScale::getRangeTypeGL() {
  RUNTIME_EX_ASSERT(
      _rangeTypeGL != nullptr,
      std::string(*this) + " getRangeTypeGL(): the range type is uninitialized.");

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
    const std::string& extra_suffix,
    const SQLTypeInfo* sql_type_info_ptr) const {
  const auto type = sql_type_info_ptr ? convertToQueryDataType(*sql_type_info_ptr)
                                      : getDomainDataType();
  std::pair<QueryDataType, std::unordered_map<std::string, boost::any>> rtn(
      type, std::unordered_map<std::string, boost::any>());
  if (sql_type_info_ptr) {
    if (_implPtr->_useNullValue()) {
      boost::any null_val;
      switch (rtn.first) {
        case QueryDataType::INT:
          null_val =
              getNullValueFromTypeInfo<QueryDataTypeSelector<QueryDataType::INT>::type>(
                  *sql_type_info_ptr);
          break;
        case QueryDataType::INT64:
          null_val =
              getNullValueFromTypeInfo<QueryDataTypeSelector<QueryDataType::INT64>::type>(
                  *sql_type_info_ptr);
          break;
        case QueryDataType::FLOAT:
          null_val =
              getNullValueFromTypeInfo<QueryDataTypeSelector<QueryDataType::FLOAT>::type>(
                  *sql_type_info_ptr);
          break;
        case QueryDataType::DOUBLE:
          null_val = getNullValueFromTypeInfo<
              QueryDataTypeSelector<QueryDataType::DOUBLE>::type>(*sql_type_info_ptr);
          break;
        case QueryDataType::BOOL:
          null_val =
              getNullValueFromTypeInfo<QueryDataTypeSelector<QueryDataType::BOOL>::type>(
                  *sql_type_info_ptr);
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
                       << sql_type_info_ptr->get_type_name() << " to " << type;
      }
      rtn.second.emplace(_getNullGLSLAttrName(extra_suffix), null_val);
    }
  }

  _implPtr->_getDomainTypeUniformsInternal(rtn, extra_suffix, sql_type_info_ptr);

  return rtn;
}

BaseScale::RangeTypeUniforms BaseScale::getRangeTypeUniforms(
    const std::string& extraSuffix) const {
  return _implPtr->_getRangeTypeUniforms(extraSuffix);
}

std::string BaseScale::getScaleGLSLFuncName(const std::string& extraSuffix,
                                            const bool useAccumulator) {
  std::string scaleName;

  // TODO(scb): move this
  if (useAccumulator && getAccumulatorType() == AccumulatorType::PCT) {
    return "getPctScale_" + _name + extraSuffix;
  }

  switch (_type) {
    case ScaleType::LINEAR:
    case ScaleType::LOG:
    case ScaleType::POW:
    case ScaleType::SQRT:
      scaleName = "Quantitative";
      break;
    case ScaleType::ORDINAL:
      scaleName = "Ordinal";
      break;
    case ScaleType::QUANTIZE:
      scaleName = "Quantize";
      break;
    case ScaleType::THRESHOLD:
      scaleName = "Threshold";
      break;
    default:
      THROW_RUNTIME_EX(std::string(*this) +
                       " getScaleGLSLFuncName(): scale type is not supported.");
  }

  return "get" + scaleName + "Scale_" + _name + extraSuffix;
}

void BaseScale::_bindCommonSubroutines(
    ::GfxDriver::GL::GLShader& shader,
    std::unordered_map<std::string, std::string>& subroutineMap,  // TODO(scb): alias
    const std::string& extraSuffix,
    const BindOptions& bindOpt) {
  // NOTE: when rendering the final accumulation pass, the null val func
  // can be turned off.
  // TODO(croot): Should we find a better way to deactive null vals for
  // accumulation passes?
  const bool isPctAccum = getAccumulatorType() == AccumulatorType::PCT;
  if (bindOpt.useNull &&
      (!isPctAccum || bindOpt.useAccum != isPctAccum)) {  // TODO(scb): clarify
    if (_implPtr->_useNullValue() && bindOpt.useAccum) {
      subroutineMap["isNullValFunc_" + _name + extraSuffix] =
          "isNullVal_" + _name + extraSuffix;
    } else {
      subroutineMap["isNullValFunc_" + _name + extraSuffix] =
          "isNullValPassThru_" + _name + extraSuffix;
    }
  } else if (shader.hasSubroutine("isNullValFunc_" + _name + extraSuffix)) {
    subroutineMap["isNullValFunc_" + _name + extraSuffix] =
        "isNullValPassThru_" + _name + extraSuffix;
  }
}

//
// Accumulation rendering
//
uint8_t BaseScale::getValidAccumTypeMask() const {
  return _implPtr->_getValidAccumTypeMask();
}

ScaleAccumRender* BaseScale::getAccumRender() const {
  return _accumRender.get();
}

AccumulatorType BaseScale::getAccumulatorType() const {
  return _accumRender != nullptr ? _accumRender->getType() : AccumulatorType::UNDEFINED;
}

bool BaseScale::hasAccumulator() const {
  return _accumRender != nullptr;
}

uint32_t BaseScale::getNumValuesForAccumulation() const {
  return _implPtr->_getNumValuesForAccumulation();
}

bool BaseScale::_updateAccumulatorFromJSONObj(const JSONLocation& json_loc) {
  auto type = getScaleAccumulatorTypeFromJSONObj(json_loc);
  if (type != AccumulatorType::UNDEFINED) {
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
                             bool useAccumAttrs,
                             bool useAccum,
                             const SQLTypeInfo* sql_type_info_ptr) {
  // configure binding options
  BindOptions bind_options{useDomain, useRange, useAccumAttrs, useAccum, true};
  _implPtr->_modifyBindOptions(bind_options);

  // Common uniforms are handled by Scale, covering the domain and range inputs
  // Implementation uniforms are for specific features of the scale such as
  // the Range default in OrdinalScale.

  // FIXME(scb): in the original implementation, uniforms were updated in the
  // order captured here. Need to check if that is required (can accum go last).
  // That would allow folding the common/impl uniform update calls together,
  // and possibly lifting accum uniforms out entirely.

  // common bindings
  _implPtr->_bindCommonUniforms(shader, extraSuffix, bind_options, sql_type_info_ptr);

  // Handle accumulation uniforms
  if (useAccum && _accumRender) {
    _accumRender->bindUniforms(shader, extraSuffix, useAccumAttrs);
  }

  // implementation bindings (minimal, put here for now to preserve original call order)
  _implPtr->_bindImplementationUniforms(
      shader, extraSuffix, bind_options, sql_type_info_ptr);
}

void BaseScale::bindSubroutines(
    ::GfxDriver::GL::GLShader& shader,
    std::unordered_map<std::string, std::string>& subroutineMap,
    const std::string& extraSuffix,
    bool useDomain,
    bool useRange,
    bool useAccumAttrs,
    bool useAccum) {
  // configure binding options
  BindOptions bind_options{useDomain, useRange, useAccumAttrs, useAccum, true};
  _implPtr->_modifyBindOptions(bind_options);

  // Handle accumulation subroutines
  if (useAccum && hasAccumulator()) {
    subroutineMap["accumulate"] = _accumRender->getSubroutineName();
  }
  _bindCommonSubroutines(shader, subroutineMap, extraSuffix, bind_options);

  _implPtr->_bindImplementationSubroutines(subroutineMap, extraSuffix, bind_options);
}

namespace {
// FIXME(scb): Push these out into the implementations. Revisit with shader builder.
static std::string getScaleShaderTemplate(
    const BaseScale::ScaleShaderType type,
    const GfxDriver::ShaderCompiler::Builder& builder) {
  std::string rtn;
  switch (type) {
    case BaseScale::ScaleShaderType::QUANTITATIVE:
      rtn = builder.getTemplate("Scales/quantitativeScaleTemplate.vert");
      break;
    case BaseScale::ScaleShaderType::ORDINAL:
      rtn = builder.getTemplate("Scales/ordinalScaleTemplate.vert");
      break;
    case BaseScale::ScaleShaderType::QUANTIZE:
      rtn = builder.getTemplate("Scales/quantizeScaleTemplate.vert");
      break;
    case BaseScale::ScaleShaderType::THRESHOLD:
      rtn = builder.getTemplate("Scales/thresholdScaleTemplate.vert");
      break;
    default:
      THROW_RUNTIME_EX("getScaleShaderTemplate(): scale type is not supported.");
  }
  return rtn;
}
}  // namespace

std::string BaseScale::getGLSLCode(const std::string& extraSuffix,
                                   const bool useDomain,
                                   const bool useRange,
                                   const bool useAccumAttrs,
                                   const bool useAccum) {
  const auto scaleShaderType = _implPtr->_getShaderType();
  CHECK(!_domainOverrideData.dataPtr ||
        _domainOverrideData.dataPtr->size() == getDomainData()->size());
  RUNTIME_EX_ASSERT(getDomainData()->size() > 0 && getRangeData()->size() > 0,
                    std::string(*this) + " getGLSLCode(): domain/range of scale \"" +
                        _name + "\" has no value.");

  bool hasAccum = useAccum && hasAccumulator();
  bool hasPctAccum = hasAccum && getAccumulatorType() == AccumulatorType::PCT;

  std::string shaderCode;
  // FIXME(scb): Push accumulation shader handling into the accumulator
  if (hasPctAccum) {
    shaderCode =
        _ctx.getShaderBuilder()->getTemplate("Scales/accumulatorScalePct_1stPass.vert");

    if (useAccumAttrs) {
      _accumRender->updatePercentShaderSrc(shaderCode,
                                           _accumRender->getPercentCategoryVal(),
                                           _accumRender->getPercentMargin());
    }

    if (useRange) {
      // TODO(croot): Right now, since PCT accumulation is the only accumulation
      // type requiring a specific shader such as this, we can get by with
      // this logic, but if other accumulation types come along, we
      // probably need to designate between domain-related accumAttrs and
      // range-related accumAttrs
      boost::replace_first(shaderCode, "<rangeType>", _rangeTypeGL->glslType());
      boost::replace_all(shaderCode,
                         "<rangeTypeEnum>",
                         std::to_string(static_cast<int>(_rangeTypeGL->glslGLType())));
    }
  } else {
    shaderCode = getScaleShaderTemplate(scaleShaderType, *_ctx.getShaderBuilder());
  }

  std::ostringstream ss;

  if (!hasPctAccum) {
    if (useDomain) {  // false when coerced or called from _buildAccumulationShader
                      // below
      auto typeGLToUse = _domainTypeGL;
      if (_domainOverrideData.dataPtr) {
        typeGLToUse = _domainOverrideData.dataPtr->getTypeGL();
      }

      CHECK(typeGLToUse);
      boost::replace_first(shaderCode, "<domainType>", typeGLToUse->glslType());
      boost::replace_all(shaderCode,
                         "<domainTypeEnum>",
                         std::to_string(static_cast<int>(typeGLToUse->glslGLType())));
    }

    if (useRange) {  // false when coerced or called from from _buildAccumulationShader
                     // below
      // NOTE: not using the range override data here because it should
      // be the same type as the original range data
      boost::replace_first(shaderCode, "<rangeType>", _rangeTypeGL->glslType());
      boost::replace_all(shaderCode,
                         "<rangeTypeEnum>",
                         std::to_string(static_cast<int>(_rangeTypeGL->glslGLType())));
    }

    ss << getDomainData()->size();
    boost::replace_first(shaderCode, "<numDomains>", ss.str());

    ss.str("");
    ss << getRangeData()->size();
    boost::replace_first(shaderCode, "<numRanges>", ss.str());
    boost::replace_all(shaderCode, "<doAccum>", std::to_string(hasAccum));
  }

  boost::replace_all(shaderCode, "<name>", _name + extraSuffix);

  shaderCode += '\n';

  _implPtr->_modifyShaderTemplate(shaderCode);

  return shaderCode;
}

void BaseScale::postJSONUpdate() {
  // unset from update
  // TODO(croot): should scales have an update function much like a mark
  // that's called in QueryRendererContext::update?
  _drChangedFlags = ScaleDRChangedFlags::None;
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

bool BaseScale::hasPropertiesChanged() const {
  return _implPtr->_hasPropertiesChanged();
};

bool BaseScale::isShaderValid() const {
  bool size_changed =
      ScaleDRChangedFlags::None != (_drChangedFlags & (ScaleDRChangedFlags::DomainSize |
                                                       ScaleDRChangedFlags::RangeSize));
  if (hasPropertiesChanged() || _accumulatorChanged || size_changed) {
    return false;
  }
  if (_accumRender) {
    return _accumRender->hasTypeChanged() || _accumRender->hasNumTexturesChanged();
  }
  return true;
}

void BaseScale::_setDRChangedFlags(ScaleDRChangedFlags flags) {
  _drChangedFlags |= flags;
  if ((flags & ScaleDRChangedFlags::DomainSize) != ScaleDRChangedFlags::None) {
    _implPtr->_validateDomainRangeSizes(_domainDataPtr->getJSONLocation());
  }
  if ((flags & ScaleDRChangedFlags::RangeSize) != ScaleDRChangedFlags::None) {
    _implPtr->_validateDomainRangeSizes(_rangeDataPtr->getJSONLocation());
  }
}

std::string BaseScale::_printInfo() const {
  return "(name: " + _name + ") " + std::string(_ctx.getRenderSession());
}

}  // namespace QueryRenderer
