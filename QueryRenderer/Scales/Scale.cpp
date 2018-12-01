#include "Scale.h"
#include "ScaleRef.h"
#include "Utils.h"

#include "../Rendering/QueryAccumTxPool.h"
#include "../Utils/ShaderUtils.h"

#include <GfxDriver/Drivers/GL/GLResourceManager.h>
#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include <GfxDriver/Drivers/GL/Resources/GLTexture2dArray.h>

using namespace gl;

namespace QueryRenderer {

ScaleInterpType getScaleInterpTypeFromJSONObj(const rapidjson::Value& obj) {
  ScaleInterpType rtn = ScaleInterpType::UNDEFINED;
  CHECK(obj.IsObject());
  auto itr = obj.FindMember("interpolator");
  if (itr == obj.MemberEnd()) {
    return rtn;
  }

  RUNTIME_EX_ASSERT(itr->value.IsString(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        itr->value,
                        "Unsupported interpolator type. Scale interpolators must be one "
                        "of the following strings: [" +
                            boost::algorithm::join(getScaleInterpTypes(), ", ") + "]"));

  auto strVal = std::string(itr->value.GetString());

  static std::vector<std::regex> interpRegex;
  if (!interpRegex.size()) {
    auto interpStrings = getScaleInterpTypes();
    for (auto& interpStr : interpStrings) {
      interpRegex.emplace_back("^\\s*" + interpStr + "\\s*$",
                               std::regex_constants::icase);
    }
  }

  for (size_t i = 0; i < interpRegex.size(); ++i) {
    if (std::regex_match(strVal, interpRegex[i])) {
      return static_cast<ScaleInterpType>(i);
    }
  }

  THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
      itr->value,
      "Interpolator \"" + strVal +
          "\" is not a supported interpolator type. Supported validators are [" +
          boost::algorithm::join(getScaleInterpTypes(), ", ") + "]"));
}

const size_t BaseScale::maxAccumTextures = 30;
size_t BaseScale::convertNumAccumValsToNumAccumTextures(const size_t numAccumVals,
                                                        const AccumulatorType accumType) {
  switch (accumType) {
    case AccumulatorType::DENSITY:
      return 1;
    case AccumulatorType::PCT:
      return 2;
    case AccumulatorType::BLEND:
    case AccumulatorType::MIN:
    case AccumulatorType::MAX:
      return (numAccumVals + 1) / 2;
    case AccumulatorType::UNDEFINED:
      return 0;
    case AccumulatorType::ALL:
      CHECK(false);
  }
  return 0;
}

size_t BaseScale::convertNumAccumTexturesToNumAccumVals(const size_t numAccumTxts,
                                                        const AccumulatorType accumType) {
  RUNTIME_EX_ASSERT(
      accumType != AccumulatorType::DENSITY && accumType != AccumulatorType::PCT,
      "Cannot determine the number of accumulator values from a density/pct accumulator "
      "type.");
  return numAccumTxts * 2;
}

::GfxDriver::GL::TypeGLShPtr BaseScale::getPctAccumulatorTypeGL(
    BaseScale* scalePtr,
    const std::unique_ptr<AnyDataType>& pctCatValPtr) {
  CHECK(scalePtr);
  if (pctCatValPtr) {
    auto rootGpuCache = scalePtr->_ctx->getRootGpuCache();
    CHECK(rootGpuCache);
    switch (pctCatValPtr->getType()) {
      case QueryDataType::UINT:
        return TypeToQueryDataTypeSelector<QueryDataTypeSelector<
            QueryDataType::UINT>::type>::getTypeGLPtr(rootGpuCache->useInt64);
        break;
      case QueryDataType::INT:
        return TypeToQueryDataTypeSelector<QueryDataTypeSelector<
            QueryDataType::INT>::type>::getTypeGLPtr(rootGpuCache->useInt64);
        break;
      case QueryDataType::FLOAT:
        return TypeToQueryDataTypeSelector<QueryDataTypeSelector<
            QueryDataType::FLOAT>::type>::getTypeGLPtr(rootGpuCache->useInt64);
        break;
      case QueryDataType::DOUBLE:
        return TypeToQueryDataTypeSelector<QueryDataTypeSelector<
            QueryDataType::DOUBLE>::type>::getTypeGLPtr(rootGpuCache->useInt64);
        break;
      case QueryDataType::UINT64:
        return TypeToQueryDataTypeSelector<QueryDataTypeSelector<
            QueryDataType::UINT64>::type>::getTypeGLPtr(rootGpuCache->useInt64);
        break;
      case QueryDataType::INT64:
        return TypeToQueryDataTypeSelector<QueryDataTypeSelector<
            QueryDataType::INT64>::type>::getTypeGLPtr(rootGpuCache->useInt64);
        break;
      default:
        THROW_RUNTIME_EX("A percent accumulation scale with a category value of type " +
                         to_string(pctCatValPtr->getType()) + " is not supported.");
    }
  }
  return nullptr;
}

void BaseScale::updatePctAccumulatorShaderSrc(
    std::string& shaderCode,
    BaseScale* scalePtr,
    const std::unique_ptr<AnyDataType>& pctCatValPtr,
    const std::unique_ptr<AnyDataType>& pctMarginValPtr) {
  CHECK(scalePtr && pctCatValPtr &&
        (!pctMarginValPtr || pctCatValPtr->getType() == pctMarginValPtr->getType()));
  auto typeGLPtr = getPctAccumulatorTypeGL(scalePtr, pctCatValPtr);
  boost::replace_first(shaderCode, "<domainType>", typeGLPtr->glslType());
  boost::replace_all(shaderCode,
                     "<domainTypeEnum>",
                     std::to_string(static_cast<int>(typeGLPtr->glslGLType())));
}

template <typename T>
static void bindPctUniforms(::GfxDriver::GL::GLShader* activeShader,
                            BaseScale* scalePtr,
                            const std::string& extraSuffix,
                            const std::unique_ptr<AnyDataType>& pctCatValPtr,
                            const std::unique_ptr<AnyDataType>& pctMarginValPtr) {
  CHECK(scalePtr && pctCatValPtr &&
        (!pctMarginValPtr || pctCatValPtr->getType() == pctMarginValPtr->getType()));
  activeShader->setUniformAttribute(
      scalePtr->getPctAccumCategoryUniformName() + extraSuffix,
      pctCatValPtr->getVal<T>());
  if (pctMarginValPtr) {
    activeShader->setUniformAttribute(
        scalePtr->getPctAccumMarginUniformName() + extraSuffix,
        pctMarginValPtr->getVal<T>());
  }
}

void BaseScale::bindPctAccumulatorUniforms(
    ::GfxDriver::GL::GLShader* activeShader,
    BaseScale* scalePtr,
    const std::string& extraSuffix,
    const std::unique_ptr<AnyDataType>& pctCatValPtr,
    const std::unique_ptr<AnyDataType>& pctMarginValPtr) {
  CHECK(scalePtr && pctCatValPtr);
  switch (pctCatValPtr->getType()) {
    case QueryDataType::UINT:
      bindPctUniforms<QueryDataTypeSelector<QueryDataType::UINT>::type>(
          activeShader, scalePtr, extraSuffix, pctCatValPtr, pctMarginValPtr);
      break;
    case QueryDataType::INT:
      bindPctUniforms<QueryDataTypeSelector<QueryDataType::INT>::type>(
          activeShader, scalePtr, extraSuffix, pctCatValPtr, pctMarginValPtr);
      break;
    case QueryDataType::FLOAT:
      bindPctUniforms<QueryDataTypeSelector<QueryDataType::FLOAT>::type>(
          activeShader, scalePtr, extraSuffix, pctCatValPtr, pctMarginValPtr);
      break;
    case QueryDataType::DOUBLE:
      bindPctUniforms<QueryDataTypeSelector<QueryDataType::DOUBLE>::type>(
          activeShader, scalePtr, extraSuffix, pctCatValPtr, pctMarginValPtr);
      break;
    case QueryDataType::UINT64:
      bindPctUniforms<QueryDataTypeSelector<QueryDataType::UINT64>::type>(
          activeShader, scalePtr, extraSuffix, pctCatValPtr, pctMarginValPtr);
      break;
    case QueryDataType::INT64:
      bindPctUniforms<QueryDataTypeSelector<QueryDataType::INT64>::type>(
          activeShader, scalePtr, extraSuffix, pctCatValPtr, pctMarginValPtr);
      break;
    default:
      THROW_RUNTIME_EX("A percent accumulation scale with a category value of type " +
                       to_string(pctCatValPtr->getType()) +
                       " is not supported. Cannot bind attributes.");
  }
}

BaseScale::BaseScale(const rapidjson::Value& obj,
                     const rapidjson::Pointer& objPath,
                     const QueryRendererContextShPtr& ctx,
                     const std::string& name,
                     const ScaleType type,
                     const bool allowsAccumulator,
                     const uint8_t accumTypeMask)
    : JSONRefObject(RefType::SCALE, name, objPath)
    , _type(type)
    , _domainTypeGL(nullptr)
    , _rangeTypeGL(nullptr)
    , _ctx(ctx)
    , _allowsAccumulator(allowsAccumulator)
    , _useNullVal(false)
    , _accumType(AccumulatorType::UNDEFINED)
    , _accumTypeChanged(false)
    , _accumTypeMask(accumTypeMask)
    , _numAccumulatorVals(0)
    , _numAccumulatorValsChanged(false)
    , _numAccumulatorTxtsChanged(false)
    , _numMinStdDev(0)
    , _minDensity(0)
    , _findMinDensity(false)
    , _numMaxStdDev(0)
    , _maxDensity(0)
    , _findMaxDensity(false)
    , _findStdDev(false)
    , _pctAccumChanged(false)
    , _justBuilt(false)
    , _markedForDeletion(false) {}

BaseScale::~BaseScale() {
  _clearResources();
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

std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
BaseScale::getDomainTypeUniforms(const std::string& extra_suffix,
                                 const SQLTypeInfo* sql_type_info_ptr) const {
  const auto type = sql_type_info_ptr ? convertToQueryDataType(*sql_type_info_ptr)
                                      : getDomainDataType();
  std::pair<QueryDataType, std::unordered_map<std::string, boost::any>> rtn(
      type, std::unordered_map<std::string, boost::any>());
  if (sql_type_info_ptr) {
    if (_useNullVal) {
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

  _getDomainTypeUniformsInternal(rtn, extra_suffix, sql_type_info_ptr);

  return rtn;
}

std::string BaseScale::getScaleGLSLFuncName(const std::string& extraSuffix,
                                            const bool ignoreAccumulator) {
  std::string scaleName;

  if (!ignoreAccumulator && _accumType == AccumulatorType::PCT) {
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

std::string BaseScale::getAccumulator1stPassFragSrc() const {
  CHECK(hasAccumulator() && _perGpuData.size());

  std::string fragSrc =
      _ctx->getShaderBuilder()->getTemplate("Scales/accumulatorScale_1stPass.frag");

  boost::replace_all(fragSrc, "<name>", _name);
  boost::replace_all(
      fragSrc, "<numAccumTextures>", std::to_string(getNumAccumulatorTextures()));

  return fragSrc;
}

void BaseScale::accumulationPreRender(const GpuId& gpuId) {
  CHECK(hasAccumulator());

  auto itr = _perGpuData.find(gpuId);
  CHECK(itr != _perGpuData.end()) << "GpuId: " << gpuId;

  size_t textureArraySize = getNumAccumulatorTextures();
  auto compositorPtr = _ctx->getCompositorPtr();
  auto txPool = itr->second.getAccumTxPool(compositorPtr);

  CHECK_EQ(itr->second.accumulatorTexPtrArray.size(), 0) << "GpuId: " << gpuId;
  itr->second.accumulatorTexPtrArray =
      txPool->getInactiveAccumTx(_ctx->getWidth(), _ctx->getHeight(), textureArraySize);
}

void BaseScale::accumulationPostRender(const GpuId& gpuId) {
  CHECK(hasAccumulator());

  auto itr = _perGpuData.find(gpuId);
  CHECK(itr != _perGpuData.end()) << "GpuId: " << gpuId;

  auto compositorPtr = _ctx->getCompositorPtr();
  auto txPool = itr->second.getAccumTxPool(compositorPtr);
  txPool->setAccumTxInactive(itr->second.accumulatorTexPtrArray);

  itr->second.accumulatorTexPtrArray.clear();
}

void BaseScale::renderAccumulation(
    ::GfxDriver::GL::OpenGLContext* glContext,
    const GpuId& gpuId,
    const ::GfxDriver::GL::GLTexture2dArrayShPtr& compTxArrayPtr) {
  CHECK(hasAccumulator());

  auto itr = _perGpuData.find(gpuId);
  CHECK(itr != _perGpuData.end()) << "GpuId: " << gpuId;

  // unneccesary checks?
  // TODO(croot): should I pass the fbo as an argument
  auto fbo = glContext->getBoundFramebuffer(::GfxDriver::GL::FboBind::READ_AND_DRAW);
  CHECK(fbo != nullptr);

  // there will be no multisampling for rendering based on
  // accumulation textures
  const auto multisampleEnabled = glContext->getAttr<bool>(GL_MULTISAMPLE);
  glContext->disable(GL_MULTISAMPLE);

  // the 2nd pass of the accumulation, when using 1 gpu, does not
  // do anything with the ids, or in other words GL_COLOR_ATTACHMENT1 of
  // the fbo, so disable it.

  // TODO(croot): re-activate GL_COLOR_ATTACHMENT1/2 after we're all done?
  // TODO(croot): improve this API:
  // 1) the enable/disableAttachment functions should maybe return true/false
  //    if the attachment was changed? But how would we deal with the multiple
  //    attachment methods?
  // 2) add a separate activate method just for drawing and only temporarily
  //    enables/disables the attachments provided?
  // 3) improve the activateEnabledAttachmentsForDrawing method name?
  fbo->disableAttachment(GL_COLOR_ATTACHMENT1);
  fbo->disableAttachment(GL_COLOR_ATTACHMENT2);
  fbo->disableAttachment(GL_COLOR_ATTACHMENT3);
  fbo->activateEnabledAttachmentsForDrawing();

  ::GfxDriver::GL::GLTexture2dShPtr extentTx;
  if (_accumType == AccumulatorType::DENSITY &&
      (_findMinDensity || _findMaxDensity || _findStdDev)) {
    auto compositorPtr = _ctx->getCompositorPtr();
    auto accumPool = itr->second.getAccumTxPool(compositorPtr);

    // there should only be 1 accumulation texture when the accumulation
    // type is DENSITY

    RenderAccumStats accumStats;
    if (compTxArrayPtr) {
      CHECK_GE(compTxArrayPtr->getDepth(), 1) << "GpuId: " << gpuId;
      std::tie(extentTx, accumStats) =
          accumPool->getInactiveExtentsTx(compTxArrayPtr, _findStdDev);
    } else {
      CHECK_EQ(itr->second.accumulatorTexPtrArray.size(), 1) << "GpuId: " << gpuId;
      std::tie(extentTx, accumStats) = accumPool->getInactiveExtentsTx(
          itr->second.accumulatorTexPtrArray[0], _findStdDev);
    }
    _accumStats.reset(new RenderAccumStats(std::move(accumStats)));
  }

  // make sure the command buffer is flushed to ensure all previous commands are buffered
  // first
  glContext->flush();
  glContext->bindShader(itr->second.accumulator2ndPassShaderPtr);

  if (compTxArrayPtr) {
    // match the binding unit from the shader
    itr->second.accumulator2ndPassShaderPtr->setImageLoadStoreImageUnit(
        "inTxArrayPixelCounter", compTxArrayPtr->getDepth());
    itr->second.accumulator2ndPassShaderPtr->setImageLoadStoreAttribute(
        "inTxArrayPixelCounter", compTxArrayPtr);
  } else {
    itr->second.accumulator2ndPassShaderPtr->setImageLoadStoreAttribute(
        "inTxPixelCounter", itr->second.accumulatorTexPtrArray);
  }

  std::unordered_map<std::string, std::string> subroutines(
      {{"getAccumulatedColor", ""},
       {"getAccumulatedCnt",
        (compTxArrayPtr != nullptr ? "getTxArrayAccumulatedCnt" : "getTxAccumulatedCnt")},
       {"getMinDensity", "getUniformMinDensity"},
       {"getMaxDensity", "getUniformMaxDensity"},
       {"calcMeanStdDev", "getEmptyMeanStdDev"}});

  if (_findMinDensity || _findMaxDensity || _findStdDev) {
    CHECK(extentTx);
    itr->second.accumulator2ndPassShaderPtr->setSamplerTextureImageUnit("densityExtents",
                                                                        GL_TEXTURE0);
    itr->second.accumulator2ndPassShaderPtr->setSamplerAttribute("densityExtents",
                                                                 extentTx);

    if (_findMinDensity) {
      if (_numMinStdDev > 0) {
        subroutines["getMinDensity"] = "getStdDevMinDensity";
      } else {
        subroutines["getMinDensity"] = "getTextureMinDensity";
      }
    }

    if (_findMaxDensity) {
      if (_numMaxStdDev > 0) {
        subroutines["getMaxDensity"] = "getStdDevMaxDensity";

      } else {
        subroutines["getMaxDensity"] = "getTextureMaxDensity";
      }
    }

    if (_findStdDev) {
      subroutines["calcMeanStdDev"] = "getTextureMeanStdDev";
    }
  }

  std::string accumFunc;
  bool ignoreDomain = true, ignoreRange = true;
  switch (_accumType) {
    case AccumulatorType::MIN:
      accumFunc = "getMinAccumulatedColor";
      break;
    case AccumulatorType::MAX:
      accumFunc = "getMaxAccumulatedColor";
      break;
    case AccumulatorType::BLEND:
      accumFunc = "getBlendAccumulatedColor";
      break;
    case AccumulatorType::DENSITY:
      accumFunc = "getDensityAccumulatedColor";
      ignoreDomain = false;
      ignoreRange = false;
      break;
    case AccumulatorType::PCT:
      accumFunc = "getPctAccumulatedColor";
      ignoreDomain = false;
      ignoreRange = false;
      break;
    default:
      THROW_RUNTIME_EX("Accumulator type " + to_string(_accumType) +
                       " is currently unsupported for rendering");
  }
  subroutines["getAccumulatedColor"] = accumFunc;

  bindUniformsToRenderer(itr->second.accumulator2ndPassShaderPtr.get(),
                         subroutines,
                         "_ACCUMULATION",  // TODO(croot): expose as a global
                         ignoreDomain,
                         ignoreRange,
                         true,
                         true);

  itr->second.accumulator2ndPassShaderPtr->setSubroutines(subroutines);
  itr->second.accumulator2ndPassShaderPtr->setUniformAttribute<uint32_t>("minDensity",
                                                                         _minDensity);
  itr->second.accumulator2ndPassShaderPtr->setUniformAttribute<uint32_t>("maxDensity",
                                                                         _maxDensity);
  itr->second.accumulator2ndPassShaderPtr->setUniformAttribute<float>(
      "minStdDev", static_cast<float>(_numMinStdDev));
  itr->second.accumulator2ndPassShaderPtr->setUniformAttribute<float>(
      "maxStdDev", static_cast<float>(_numMaxStdDev));

  bindAccumulatorColors(itr->second.accumulator2ndPassShaderPtr, "inColors");

  glContext->bindVertexArray(itr->second.vao);
  glContext->drawVertexBuffers(GL_TRIANGLE_STRIP);

  // restore state/multi-sampling
  glContext->setEnabled(GL_MULTISAMPLE, multisampleEnabled);

  if (extentTx) {
    auto compositorPtr = _ctx->getCompositorPtr();
    auto accumTxPool = itr->second.getAccumTxPool(compositorPtr);
    accumTxPool->setExtentsTxInactive(extentTx);
  }
}

const std::vector<::GfxDriver::GL::GLTexture2dShPtr>&
BaseScale::getAccumulatorTextureArrayRef(const GpuId& gpuId) {
  RUNTIME_EX_ASSERT(
      hasAccumulator(),
      std::string(*this) +
          ": The scale is not an accumulator scale. Cannot get accumulator textures.");

  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      std::string(*this) + ": " + std::to_string(gpuId) + " is not a valid gpu id.");

  return itr->second.accumulatorTexPtrArray;
}

void BaseScale::bindAccumulatorColors(::GfxDriver::GL::GLShaderShPtr& shaderPtr,
                                      const std::string& attrName,
                                      bool checkFullSize) {
  THROW_RUNTIME_EX("Accumulation is not activated for the scale type: " +
                   to_string(_type));
}

std::string BaseScale::_printInfo() const {
  return "(name: " + _name + ") " + std::string(_ctx->getRenderSession());
}

bool BaseScale::_updateAccumulatorFromJSONObj(const rapidjson::Value& obj,
                                              const rapidjson::Pointer& objPath) {
  // NOTE: obj should be a JSON object by the time it reaches here
  CHECK(obj.IsObject());

  AccumulatorType type;
  bool rtn;

  // TODO(croot): expose "accumulator" as a constant somewhere;
  static const std::string accumulatorStr = "accumulator";
  rapidjson::Value::ConstMemberIterator mitr;

  if ((mitr = obj.FindMember(accumulatorStr.c_str())) != obj.MemberEnd()) {
    QueryDataType itemType = RapidJSONUtils::getDataTypeFromJSONObj(mitr->value, true);

    RUNTIME_EX_ASSERT(itemType == QueryDataType::STRING,
                      RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getRenderSession(),
                          mitr->value,
                          "scale \"" + _name + "\" accumulator must be a string."));

    std::string accumTypeStr(makeUpperCase(mitr->value.GetString()));

    if (accumTypeStr == "MIN") {
      type = AccumulatorType::MIN;
    } else if (accumTypeStr == "MAX") {
      type = AccumulatorType::MAX;
    } else if (accumTypeStr == "BLEND") {
      type = AccumulatorType::BLEND;
    } else if (accumTypeStr == "DENSITY") {
      type = AccumulatorType::DENSITY;

      _findStdDev = false;
      _numMinStdDev = 0;
      _numMaxStdDev = 0;

      const std::string densityMin = "minDensityCnt";
      const std::string densityMax = "maxDensityCnt";

      RUNTIME_EX_ASSERT((mitr = obj.FindMember(densityMax.c_str())) != obj.MemberEnd(),
                        RapidJSONUtils::getJsonParseErrorStr(
                            _ctx->getRenderSession(),
                            obj,
                            "A \"" + densityMax +
                                "\" attribute is missing which is required for "
                                "density-based accumulations"));

      itemType = RapidJSONUtils::getDataTypeFromJSONObj(mitr->value, true);
      RUNTIME_EX_ASSERT(itemType == QueryDataType::UINT ||
                            itemType == QueryDataType::INT ||
                            itemType == QueryDataType::STRING,
                        RapidJSONUtils::getJsonParseErrorStr(
                            _ctx->getRenderSession(),
                            obj,
                            "Density max must be an integer or the string \"max\"."));

      if (mitr->value.IsString()) {
        std::string val = std::string(mitr->value.GetString());
        RUNTIME_EX_ASSERT(val == "max" || (_findStdDev = (val == "1stStdDev")) ||
                              (_findStdDev = (val == "2ndStdDev")),
                          RapidJSONUtils::getJsonParseErrorStr(
                              _ctx->getRenderSession(),
                              obj,
                              "Density max must be an integer or the string \"max\", "
                              "\"1stStdDev\", or \"2ndStdDev\"."));

        if (_findStdDev) {
          switch (val[0]) {
            case '1':
              _numMaxStdDev = 1;
              break;
            case '2':
              _numMaxStdDev = 2;
              break;
            default:
              THROW_RUNTIME_EX(std::string(*this) + ": stddev string: " + val +
                               " is unsupported.");
          }
        }

        _findMaxDensity = true;
      } else if (mitr->value.IsInt()) {
        RUNTIME_EX_ASSERT(
            mitr->value.GetInt() >= 0,
            RapidJSONUtils::getJsonParseErrorStr(
                _ctx->getRenderSession(), obj, "Density max must be an integer > 0."));

        _maxDensity = static_cast<uint32_t>(mitr->value.GetInt());
      } else {
        _maxDensity = static_cast<uint32_t>(mitr->value.GetUint());
      }

      if ((mitr = obj.FindMember(densityMin.c_str())) != obj.MemberEnd()) {
        itemType = RapidJSONUtils::getDataTypeFromJSONObj(mitr->value, true);
        RUNTIME_EX_ASSERT(itemType == QueryDataType::UINT ||
                              itemType == QueryDataType::INT ||
                              itemType == QueryDataType::STRING,
                          RapidJSONUtils::getJsonParseErrorStr(
                              _ctx->getRenderSession(),
                              obj,
                              "Density min must be an integer or the string \"min\"."));

        if (mitr->value.IsString()) {
          bool useStdDev = false;
          std::string val = std::string(mitr->value.GetString());
          RUNTIME_EX_ASSERT(val == "min" || (useStdDev = (val == "-1stStdDev")) ||
                                (useStdDev = (val == "-2ndStdDev")),
                            RapidJSONUtils::getJsonParseErrorStr(
                                _ctx->getRenderSession(),
                                obj,
                                "Density min must be an integer or the string \"min\", "
                                "\"-1stStdDev\", or \"-2ndStdDev\"."));
          _findMinDensity = true;

          if (useStdDev) {
            switch (val[1]) {
              case '1':
                _numMinStdDev = 1;
                break;
              case '2':
                _numMinStdDev = 2;
                break;
              default:
                THROW_RUNTIME_EX(std::string(*this) + ": stddev string: " + val +
                                 " is unsupported.");
            }
          }
          _findStdDev = (_findStdDev || useStdDev);
        } else if (mitr->value.IsInt()) {
          RUNTIME_EX_ASSERT(
              mitr->value.GetInt() >= 0,
              RapidJSONUtils::getJsonParseErrorStr(
                  _ctx->getRenderSession(), obj, "Density min must be an integer > 0."));

          _minDensity = static_cast<uint32_t>(mitr->value.GetInt());
        } else {
          _minDensity = static_cast<uint32_t>(mitr->value.GetUint());
        }
      } else {
        _minDensity = 0;
      }
    } else if (accumTypeStr == "PCT") {
      type = AccumulatorType::PCT;

      const std::string pctCat = "pctCategory";
      const std::string pctCatMargin = "pctCategoryMargin";

      RUNTIME_EX_ASSERT((mitr = obj.FindMember(pctCat.c_str())) != obj.MemberEnd(),
                        RapidJSONUtils::getJsonParseErrorStr(
                            _ctx->getRenderSession(),
                            obj,
                            "A \"" + pctCat +
                                "\" attribute is missing which is required for "
                                "percent-based accumulations"));

      if (!_pctCatValPtr) {
        _pctCatValPtr.reset(new AnyDataType());
      }
      const auto newPctCatVal = RapidJSONUtils::getAnyDataFromJSONObj(mitr->value, true);
      if (newPctCatVal != (*_pctCatValPtr)) {
        _pctAccumChanged = true;
        (*_pctCatValPtr) = newPctCatVal;
      }
      const auto pctCatType = _pctCatValPtr->getType();
      if (isArithmeticQueryDataType(pctCatType) &&
          (mitr = obj.FindMember(pctCatMargin.c_str())) != obj.MemberEnd()) {
        RUNTIME_EX_ASSERT(mitr->value.IsNumber(),
                          RapidJSONUtils::getJsonParseErrorStr(
                              _ctx->getRenderSession(),
                              obj,
                              "A \"" + pctCatMargin +
                                  "\" attribute must be a numeric value for "
                                  "percent-based accumulations"));

        if (!_pctMarginValPtr) {
          _pctMarginValPtr.reset(new AnyDataType());
        }
        const auto newPctMargin =
            RapidJSONUtils::getAnyDataFromJSONObj(mitr->value, false);
        if (newPctMargin != (*_pctMarginValPtr)) {
          _pctAccumChanged = true;
          (*_pctMarginValPtr) = newPctMargin;
        }
        auto mainType =
            RapidJSONUtils::getHigherPriorityDataType(*_pctCatValPtr, *_pctMarginValPtr);
        if (mainType != pctCatType) {
          _pctAccumChanged = true;
          _pctCatValPtr->convertToType(mainType);
        }

        if (mainType != _pctMarginValPtr->getType()) {
          _pctAccumChanged = true;
          _pctMarginValPtr->convertToType(mainType);
        }
      } else {
        if (_pctMarginValPtr) {
          _pctAccumChanged = true;
        }
        _pctMarginValPtr.reset();
      }
    } else {
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          _ctx->getRenderSession(),
          mitr->value,
          "scale \"" + _name + "\" accumulator \"" + accumTypeStr +
              "\" is not a supported accumulation type."));
    }

    RUNTIME_EX_ASSERT(
        (_accumTypeMask & static_cast<uint8_t>(type)) > 0,
        RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getRenderSession(),
            obj,
            "Scale of type " + to_string(_type) +
                " does not support an accumulator of type " + to_string(type) + "."));
  } else {
    // set an undefined default
    type = AccumulatorType::UNDEFINED;
  }

  if (type != AccumulatorType::PCT) {
    _pctCatValPtr.reset();
    _pctMarginValPtr.reset();
    _pctAccumChanged = (_accumType == AccumulatorType::PCT);
  } else if (type != AccumulatorType::DENSITY) {
    _accumStats.reset();
  }

  rtn = (type != _accumType);

  _accumType = type;
  _accumTypeChanged = rtn;

  if (rtn && !hasAccumulator()) {
    // clean out the gpu resources if the scale has changed to not be an accumulator
    _clearResources();
    _perGpuData.clear();
    _ctx->removeAccumulatorScale(_name);
  }

  return rtn || _pctAccumChanged;
}

void BaseScale::_setNumAccumulatorVals(const int numAccumulatorVals,
                                       const AccumulatorType prevAccumType) {
  RUNTIME_EX_ASSERT(numAccumulatorVals > 0,
                    std::string(*this) + ", need to have at least 1 accumulator.");
  if (numAccumulatorVals != _numAccumulatorVals) {
    _numAccumulatorValsChanged = true;

    auto prevNumTxts =
        convertNumAccumValsToNumAccumTextures(_numAccumulatorVals, prevAccumType);
    RUNTIME_EX_ASSERT(
        convertNumAccumValsToNumAccumTextures(numAccumulatorVals, _accumType) <=
            maxAccumTextures,
        std::string(*this) +
            " There are too many accumulator values to do a render-based accumation as "
            "it requires too "
            "many textures. There are " +
            std::to_string(numAccumulatorVals) +
            " values requested for accumulation requiring " +
            std::to_string(
                convertNumAccumValsToNumAccumTextures(numAccumulatorVals, _accumType)) +
            " but there's a limit of " + std::to_string(maxAccumTextures) + " textures");
    _numAccumulatorVals = numAccumulatorVals;
    auto newNumTxts =
        convertNumAccumValsToNumAccumTextures(_numAccumulatorVals, _accumType);

    _numAccumulatorTxtsChanged = (prevNumTxts != newNumTxts);
  } else {
    _numAccumulatorValsChanged = false;
    _numAccumulatorTxtsChanged = false;
  }
}

void BaseScale::_bindUniformsToRenderer(
    ::GfxDriver::GL::GLShader* activeShader,
    std::unordered_map<std::string, std::string>& subroutineMap,
    const std::string& extraSuffix,
    const bool ignoreAccumAttrs,
    const bool ignoreAccum) {
  if (!ignoreAccum && hasAccumulator()) {
    auto gpuId = activeShader->getDeviceContext()->getGpuId();
    auto itr = this->_perGpuData.find(gpuId);
    CHECK(itr != this->_perGpuData.end());
    activeShader->setImageLoadStoreAttribute("inTxPixelCounter",
                                             itr->second.accumulatorTexPtrArray);

    std::string accumFunc;
    switch (getAccumulatorType()) {
      case AccumulatorType::MIN:
      case AccumulatorType::MAX:
      case AccumulatorType::BLEND:
        accumFunc = "minMaxBlendAccumulate";
        break;
      case AccumulatorType::DENSITY:
        accumFunc = "densityAccumulate";
        break;
      case AccumulatorType::PCT: {
        accumFunc = "pctAccumulate";

        if (!ignoreAccumAttrs) {
          // TODO(croot): Do we need to be concerned about the possibility of
          // the pct data being overridden?
          bindPctAccumulatorUniforms(
              activeShader, this, extraSuffix, _pctCatValPtr, _pctMarginValPtr);
        }
      } break;
      default:
        THROW_RUNTIME_EX("Accumulator type " + to_string(getAccumulatorType()) +
                         " is not currently supported for mark rendering.");
        break;
    }

    // TODO(croot): should we verify that subroutines of the
    // same name don't exist? I'm choosing not to as I'm
    // assuming the shader compilation would fail if there are two
    // subroutines of the same name.
    subroutineMap["accumulate"] = accumFunc;
  }
}

::GfxDriver::GL::GLShaderShPtr BaseScale::_buildAccumulatorShader(
    ::GfxDriver::GL::GLResourceManagerShPtr& rsrcMgr,
    size_t numTextures) {
  auto builder = _ctx->getShaderBuilder();
  std::string vertSrc = builder->getTemplate("Scales/accumulatorScale_2ndPass.vert");
  std::string fragSrc = builder->getTemplate("Scales/accumulatorScale_2ndPass.frag");

  boost::replace_all(fragSrc, "<name>", _name);
  boost::replace_all(fragSrc, "<numAccumColors>", std::to_string(_numAccumulatorVals));
  boost::replace_all(fragSrc, "<numAccumTextures>", std::to_string(numTextures));

  std::string suffix = "_ACCUMULATION";
  auto funcRange = ShaderUtils::getGLSLFunctionBounds(fragSrc, "getDensityColor");
  std::string scaleCode = getGLSLCode(suffix, false, false, true, true);
  boost::replace_range(fragSrc, funcRange, scaleCode);

  const auto funcSignature = getScaleGLSLFuncName(suffix, true) + "(pct)";
  boost::replace_all(fragSrc, "getDensityColor(pct)", funcSignature);
  boost::replace_all(fragSrc, "getPctColor(pct)", funcSignature);

  return rsrcMgr->createShader(builder->addExtensionAndPreprocessorInfo(vertSrc),
                               builder->addExtensionAndPreprocessorInfo(fragSrc));
}

void BaseScale::_initGpuResources(QueryRendererContext* ctx, bool initializing) {
  if (!hasAccumulator()) {
    return;
  }

  ::GfxDriver::GL::GLResourceManagerShPtr rsrcMgr;

  size_t textureArraySize = getNumAccumulatorTextures();

  if (!_perGpuData.size()) {
    if (!initializing) {
      // doing a lazy init, so only initialize when properly instructed to do so
      return;
    }

    auto rootGpuCache = ctx->getRootGpuCache();
    CHECK(rootGpuCache);
    auto qrmPerGpuDataPtr = rootGpuCache->perGpuData;
    CHECK(qrmPerGpuDataPtr);

    auto bufferLayout = std::make_shared<::GfxDriver::GL::GLInterleavedBufferLayout>();
    bufferLayout->addAttribute<float, 2>("pos");

    for (auto& itr : *qrmPerGpuDataPtr) {
      auto rtn = _perGpuData.emplace(std::piecewise_construct,
                                     std::forward_as_tuple(itr->gpuId),
                                     std::forward_as_tuple(itr));
      auto& gpuData = rtn.first->second;

      auto deviceContext = itr->getDeviceContextShPtr().get();
      CHECK(deviceContext);
      auto glContext = dynamic_cast<::GfxDriver::GL::OpenGLContext*>(deviceContext);
      rsrcMgr = glContext->getResourceManager();
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(glContext, false);
      gpuData.accumulator2ndPassShaderPtr =
          _buildAccumulatorShader(rsrcMgr, textureArraySize);

      gpuData.rectvbo = rsrcMgr->createVertexBuffer<float>(
          {-1.0, -1.0, 1.0, -1.0, -1.0, 1.0, 1.0, 1.0}, bufferLayout);

      glContext->bindShader(gpuData.accumulator2ndPassShaderPtr);
      gpuData.vao = rsrcMgr->createVertexArray({{gpuData.rectvbo, {}}});
    }

    ctx->addAccumulatorScale(_name);
    _justBuilt = true;
  } else if (!_justBuilt &&
             (hasNumAccumulatorValsChanged() || hasAccumulatorTypeChanged())) {
    for (auto& gpuItr : _perGpuData) {
      auto deviceContext = gpuItr.second.getDeviceContextShPtr().get();
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(deviceContext, false);
      rsrcMgr = dynamic_cast<::GfxDriver::GL::OpenGLContext*>(deviceContext)
                    ->getResourceManager();
      gpuItr.second.accumulator2ndPassShaderPtr =
          _buildAccumulatorShader(rsrcMgr, textureArraySize);
    }
  } else {
    _justBuilt = false;
  }
}

void BaseScale::_postJSONUpdate() {
  // unset from update
  // TODO(croot): should scales have an update function much like a mark
  // that's called in QueryRendererContext::update?
  _domainSizeChanged = false;
  _domainValsChanged = false;
  _rangeSizeChanged = false;
  _rangeValsChanged = false;
  _accumTypeChanged = false;
  _numAccumulatorValsChanged = false;
  _numAccumulatorTxtsChanged = false;
  _pctAccumChanged = false;

  auto domainPtr = getDomainData();
  if (domainPtr) {
    domainPtr->_postJSONUpdate();
  }

  auto rangePtr = getRangeData();
  if (rangePtr) {
    rangePtr->_postJSONUpdate();
  }
}

void BaseScale::_evalToJSONInternal(
    rapidjson::Writer<rapidjson::StringBuffer>& writer) const {
  writer.Key("type");
  writer.String(makeLowerCase(to_string(_type)).c_str());

  auto domainPtr = getDomainData(true);
  CHECK(domainPtr);
  domainPtr->evalToJSON(writer);
  auto rangePtr = getRangeData(true);
  CHECK(rangePtr);
  rangePtr->evalToJSON(writer);

  if (_accumType != AccumulatorType::UNDEFINED) {
    writer.Key("accumulator");
    writer.String(makeLowerCase(to_string(_accumType)).c_str());
    switch (_accumType) {
      case AccumulatorType::PCT:
        writer.Key("pctCategory");
        if (_pctCatValPtr) {
          RapidJSONUtils::writeValToJSON(writer, *_pctCatValPtr);
        } else {
          RapidJSONUtils::writeValToJSON(writer, "undefined");
        }
        if (_pctMarginValPtr) {
          writer.Key("pctCategoryMargin");
          RapidJSONUtils::writeValToJSON(writer, *_pctMarginValPtr);
        }
        break;
      case AccumulatorType::DENSITY:
        writer.Key("minDensityCnt");
        if (!_findMinDensity) {
          RapidJSONUtils::writeValToJSON(writer, _minDensity);
        } else {
          if (_accumStats) {
            if (_numMinStdDev) {
              RapidJSONUtils::writeValToJSON(
                  writer,
                  std::max(double(_accumStats->min),
                           _accumStats->avg - _numMinStdDev * _accumStats->stddev));
            } else {
              RapidJSONUtils::writeValToJSON(writer, _accumStats->min);
            }
          } else {
            RapidJSONUtils::writeValToJSON(writer, "undefined");
          }
        }
        writer.Key("maxDensityCnt");
        if (!_findMaxDensity) {
          RapidJSONUtils::writeValToJSON(writer, _maxDensity);
        } else {
          if (_accumStats) {
            if (_numMaxStdDev) {
              RapidJSONUtils::writeValToJSON(
                  writer,
                  std::min(double(_accumStats->max),
                           _accumStats->avg + _numMaxStdDev * _accumStats->stddev));
            } else {
              RapidJSONUtils::writeValToJSON(writer, _accumStats->max);
            }
          } else {
            RapidJSONUtils::writeValToJSON(writer, "undefined");
          }
        }
        break;
      case AccumulatorType::MIN:
      case AccumulatorType::MAX:
      case AccumulatorType::BLEND:
      case AccumulatorType::UNDEFINED:
      case AccumulatorType::ALL:
        // noop
        break;
    }
  }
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

void BaseScale::_clearResources() {
  // need to clear out the accumulation buffers if we still have them checked out
  ::GfxDriver::DeviceContext::ContextGuard ctx_guard(nullptr, true);
  for (auto& gpuData : _perGpuData) {
    if (gpuData.second.accumulatorTexPtrArray.size() && gpuData.second.hasAccumTxPool()) {
      ctx_guard.activate(gpuData.second.getDeviceContextShPtr().get());
      auto compositorPtr = _ctx->getCompositorPtr();
      auto accumTxPool = gpuData.second.getAccumTxPool(compositorPtr);
      accumTxPool->setAccumTxInactive(gpuData.second.accumulatorTexPtrArray);
    }
  }
}

}  // namespace QueryRenderer
