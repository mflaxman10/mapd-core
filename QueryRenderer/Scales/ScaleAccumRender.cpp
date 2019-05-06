#include "ScaleAccumRender.h"
#include "BaseScale.h"
#include "BaseScaleRef.h"
#include "Utils.h"

#include "../Data/Types.h"
#include "../PerGpuData.h"
#include "../QueryRendererContext.h"
#include "../Utils/ShaderUtils.h"
#include "../Utils/StringUtils.h"

#include <GfxDriver/Drivers/GL/GLResourceManager.h>
#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include <GfxDriver/Drivers/GL/Resources/GLTexture2dArray.h>

#include <boost/algorithm/string/join.hpp>

using namespace gl;

namespace QueryRenderer {

// TODO(scb): It might be worth just pulling GfxDriver::GL into scope in this file, or
// we could create an alias like 'using gfxgl = ::GfxDriver::GL' which would still
// improve readability.
using ::GfxDriver::DeviceContext;
using ::GfxDriver::ShaderManager;
using ::GfxDriver::ShaderStage;
using ::GfxDriver::GL::FboBind;
using ::GfxDriver::GL::GLShader;
using ::GfxDriver::GL::GLShaderShPtr;
using ::GfxDriver::GL::GLTexture2d;
using ::GfxDriver::GL::GLTexture2dArray;
using ::GfxDriver::GL::GLVertexArrayShPtr;
using ::GfxDriver::GL::GLVertexBufferShPtr;
using ::GfxDriver::GL::OpenGLContext;
using ::GfxDriver::GL::TypeGLShPtr;

TypeGLShPtr _getPercentTypeGL(const AnyDataType* pctCatValPtr) {
  if (pctCatValPtr) {
    switch (pctCatValPtr->getType()) {
      case QueryDataType::UINT:
        return TypeToQueryDataTypeSelector<
            QueryDataTypeSelector<QueryDataType::UINT>::type>::getTypeGLPtr();
        break;
      case QueryDataType::INT:
        return TypeToQueryDataTypeSelector<
            QueryDataTypeSelector<QueryDataType::INT>::type>::getTypeGLPtr();
        break;
      case QueryDataType::FLOAT:
        return TypeToQueryDataTypeSelector<
            QueryDataTypeSelector<QueryDataType::FLOAT>::type>::getTypeGLPtr();
        break;
      case QueryDataType::DOUBLE:
        return TypeToQueryDataTypeSelector<
            QueryDataTypeSelector<QueryDataType::DOUBLE>::type>::getTypeGLPtr();
        break;
      case QueryDataType::UINT64:
        return TypeToQueryDataTypeSelector<
            QueryDataTypeSelector<QueryDataType::UINT64>::type>::getTypeGLPtr();
        break;
      case QueryDataType::INT64:
        return TypeToQueryDataTypeSelector<
            QueryDataTypeSelector<QueryDataType::INT64>::type>::getTypeGLPtr();
        break;
      default:
        THROW_RUNTIME_EX("A percent accumulation scale with a category value of type " +
                         to_string(pctCatValPtr->getType()) + " is not supported.");
    }
  }
  return nullptr;
}

// TODO(scb): maxTextures seems quite arbitrary, and needs to handled at a higher level
// in conjunction with device introspection.
const uint32_t ScaleAccumRender::maxTextures = 30;

uint32_t ScaleAccumRender::convertNumTexturesToNumVals(const uint32_t numTextures,
                                                       const AccumulatorType type) {
  RUNTIME_EX_ASSERT(
      type != AccumulatorType::kDensity && type != AccumulatorType::kPct,
      "Cannot determine the number of accumulator values from a density/pct accumulator "
      "type.");
  return numTextures * 2;
}

std::string ScaleAccumRender::getScaleShaderTemplateOverride() const {
  if (_type == AccumulatorType::kPct) {
    return std::string("Scales/accumulatorScalePct_1stPass.vert");
  } else {
    return std::string();
  }
}

ScaleShaderUpdateFlags ScaleAccumRender::updateScaleShaderBuilder(
    const BaseScaleRef* scaleRef,
    GfxDriver::ShaderManager::Builder& builder) const {
  ScaleShaderUpdateFlags rtn = ScaleShaderUpdateFlags::kNone;
  if (_type == AccumulatorType::kPct) {
    bool use_ref_pct_cat =
        (scaleRef != nullptr) && (scaleRef->getPctCatValPtr() != nullptr);
    const auto pct_cat_val_ptr =
        use_ref_pct_cat ? scaleRef->getPctCatValPtr() : _pctCatValPtr.get();
    const auto pct_margin_val_ptr =
        use_ref_pct_cat ? scaleRef->getPctMarginValPtr() : _pctMarginValPtr.get();

    CHECK(pct_cat_val_ptr && (!pct_margin_val_ptr || (pct_cat_val_ptr->getType() ==
                                                      pct_margin_val_ptr->getType())));

    auto type_gl = _getPercentTypeGL(pct_cat_val_ptr);
    builder.replaceFirstTag("domainType", type_gl->glslType());
    builder.replaceAllTags("domainTypeEnum",
                           std::to_string(static_cast<int>(type_gl->glslGLType())));
    rtn |= (ScaleShaderUpdateFlags::kDomain | ScaleShaderUpdateFlags::kNumDomains |
            ScaleShaderUpdateFlags::kNumRanges);
  }
  return rtn;
}

template <typename T>
static void _bindPercentUniforms(GLShader& shader,
                                 const std::string& catUniformName,
                                 const std::string& marginUniformName,
                                 const AnyDataType* pctCatValPtr,
                                 const AnyDataType* pctMarginValPtr) {
  shader.setUniformAttribute<T>(catUniformName, pctCatValPtr->getVal<T>());
  shader.setUniformAttribute<T>(marginUniformName,
                                pctMarginValPtr ? pctMarginValPtr->getVal<T>() : (T)0);
}

void ScaleAccumRender::bindPercentUniforms(GLShader& shader,
                                           const std::string& extraSuffix,
                                           const AnyDataType* pctCatValPtr,
                                           const AnyDataType* pctMarginValPtr) {
  CHECK(pctCatValPtr &&
        (!pctMarginValPtr || pctCatValPtr->getType() == pctMarginValPtr->getType()));
  auto catName = _getPercentCategoryUniformName() + extraSuffix;
  auto marginName = _getPercentMarginUniformName() + extraSuffix;

  switch (pctCatValPtr->getType()) {
    case QueryDataType::UINT:
      _bindPercentUniforms<QueryDataTypeSelector<QueryDataType::UINT>::type>(
          shader, catName, marginName, pctCatValPtr, pctMarginValPtr);
      break;
    case QueryDataType::INT:
      _bindPercentUniforms<QueryDataTypeSelector<QueryDataType::INT>::type>(
          shader, catName, marginName, pctCatValPtr, pctMarginValPtr);
      break;
    case QueryDataType::FLOAT:
      _bindPercentUniforms<QueryDataTypeSelector<QueryDataType::FLOAT>::type>(
          shader, catName, marginName, pctCatValPtr, pctMarginValPtr);
      break;
    case QueryDataType::DOUBLE:
      _bindPercentUniforms<QueryDataTypeSelector<QueryDataType::DOUBLE>::type>(
          shader, catName, marginName, pctCatValPtr, pctMarginValPtr);
      break;
    case QueryDataType::UINT64:
      _bindPercentUniforms<QueryDataTypeSelector<QueryDataType::UINT64>::type>(
          shader, catName, marginName, pctCatValPtr, pctMarginValPtr);
      break;
    case QueryDataType::INT64:
      _bindPercentUniforms<QueryDataTypeSelector<QueryDataType::INT64>::type>(
          shader, catName, marginName, pctCatValPtr, pctMarginValPtr);
      break;
    default:
      THROW_RUNTIME_EX("A percent accumulation scale with a category value of type " +
                       to_string(pctCatValPtr->getType()) +
                       " is not supported. Cannot bind attributes.");
  }
}

class ScaleAccumRender::PerGpuData : public BasePerGpuData {
 public:
  std::vector<GLTexture2d*> accumulatorTexPtrArray;
  GLShaderShPtr accum2ndPassShaderPtr_Single;
  GLShaderShPtr accum2ndPassShaderPtr_Array;

  explicit PerGpuData(RootPerGpuData& rootData,
                      const GLShaderShPtr& accum2ndPassShaderPtr_Single = nullptr,
                      const GLShaderShPtr& accum2ndPassShaderPtr_Array = nullptr)
      : BasePerGpuData(rootData)
      , accum2ndPassShaderPtr_Single(accum2ndPassShaderPtr_Single)
      , accum2ndPassShaderPtr_Array(accum2ndPassShaderPtr_Array) {}

  ~PerGpuData() override {
    // need to make active to properly delete gpu resources
    DeviceContext::ContextGuard ctx_guard(&getDeviceContext(), false);
  }
};

ScaleAccumRender::ScaleAccumRender(BaseScale& prnt, QueryRendererContext& ctx)
    : _prntScale(prnt)
    , _type(AccumulatorType::kUndefined)
    , _ctx(ctx)
    , _typeChanged(false)
    , _scalePropsChanged(false)
    , _numVals(0)
    , _numValsChanged(false)
    , _numTexturesChanged(false)
    , _shaderDirty(false)
    , _numMinStdDev(0)
    , _minDensity(0)
    , _findMinDensity(false)
    , _numMaxStdDev(0)
    , _maxDensity(0)
    , _findMaxDensity(false)
    , _findStdDev(false)
    , _pctAccumChanged(false)
    , _justBuilt(false) {}

ScaleAccumRender::~ScaleAccumRender() {
  _clearResources();
  _perGpuData.clear();
  _ctx.removeAccumulatorScale(_prntScale.getName());
}

bool ScaleAccumRender::supportsDomainCoercion() const {
  return (_type != AccumulatorType::kDensity) && (_type != AccumulatorType::kPct);
}

bool ScaleAccumRender::supportsCustomNullValue() const {
  return (_type != AccumulatorType::kDensity) && (_type != AccumulatorType::kPct);
}

bool ScaleAccumRender::updateFromJSONObj(const JSONLocation& json_loc) {
  // NOTE: obj should be a JSON object by the time it reaches here
  CHECK(json_loc.isValid() && json_loc.isObject())
      << RapidJSONUtils::getPointerPath(json_loc.getPathRef());

  auto type = getScaleAccumulatorTypeFromJSONObj(json_loc);

  CHECK(type != AccumulatorType::kUndefined);

  bool density_accum_changed = false;
  if (type == AccumulatorType::kDensity) {
    bool orig_find_min_density = _findMinDensity;
    bool orig_find_max_density = _findMaxDensity;
    bool orig_find_std_dev = _findStdDev;

    _findStdDev = false;
    _numMinStdDev = 0;
    _numMaxStdDev = 0;

    auto density_validator = [this](const JSONLocation& json_loc,
                                    const char property_name[],
                                    uint32_t& density_val,
                                    uint8_t& stddev_num,
                                    bool& auto_find_density,
                                    const std::array<std::string, 3>& valid_strs) {
      constexpr int kMaxIdx = 0;
      constexpr int kStdIdx1 = 1;
      constexpr int kStdIdx2 = 2;
      constexpr char kStdStr1[] = "1st";
      constexpr char kStdStr2[] = "2nd";

      bool use_std_dev = false;
      const auto density_loc = json_loc.getMember(property_name);
      RUNTIME_EX_ASSERT(
          density_loc.isValid(),
          RapidJSONUtils::createJsonParseError(
              json_loc,
              "A \"" + std::string(property_name) +
                  "\" attribute is required for density-based accumulations"));

      const auto item_type = RapidJSONUtils::getDataTypeFromJSONObj(density_loc, true);
      RUNTIME_EX_ASSERT(
          item_type == QueryDataType::UINT || item_type == QueryDataType::INT ||
              item_type == QueryDataType::STRING,
          RapidJSONUtils::createJsonParseError(
              density_loc,
              "Property must be an integer or one of the following strings: " +
                  boost::algorithm::join(valid_strs, ", ") + "."));

      if (item_type == QueryDataType::STRING) {
        const auto val = makeLowerCase(density_loc.getString());
        RUNTIME_EX_ASSERT(
            val == makeLowerCase(valid_strs[kMaxIdx]) ||
                (use_std_dev = (val == makeLowerCase(valid_strs[kStdIdx1]))) ||
                (use_std_dev = (val == makeLowerCase(valid_strs[kStdIdx2]))),
            RapidJSONUtils::createJsonParseError(
                density_loc,
                "Property must be an integer or one of the following strings: " +
                    boost::algorithm::join(valid_strs, ", ") + "."));

        auto_find_density = true;
        if (use_std_dev) {
          if (val.find(kStdStr1) != std::string::npos) {
            stddev_num = 1;
          } else if (val.find(kStdStr2) != std::string::npos) {
            stddev_num = 2;
          } else {
            CHECK(false) << val;
          }
        }
      } else if (item_type == QueryDataType::INT) {
        RUNTIME_EX_ASSERT(density_loc.getInt() >= 0,
                          RapidJSONUtils::createJsonParseError(
                              density_loc, "Property must be an integer > 0."));
        density_val = static_cast<uint32_t>(density_loc.getInt());
      } else {
        density_val = static_cast<uint32_t>(density_loc.getUint());
      }
      return use_std_dev;
    };

    _findStdDev = density_validator(json_loc,
                                    JSONSchema_v1::Scales::kDensityMaxProp,
                                    _maxDensity,
                                    _numMaxStdDev,
                                    _findMaxDensity,
                                    {"max", "1stStdDev", "2ndStdDev"});

    _findStdDev = density_validator(json_loc,
                                    JSONSchema_v1::Scales::kDensityMinProp,
                                    _minDensity,
                                    _numMinStdDev,
                                    _findMinDensity,
                                    {"min", "-1stStdDev", "-2ndStdDev"}) ||
                  _findStdDev;

    density_accum_changed = (orig_find_min_density != _findMinDensity) ||
                            (orig_find_max_density != _findMaxDensity) ||
                            (orig_find_std_dev != _findStdDev);

    if (density_accum_changed) {
      _setFindDensityExtentsChanged();
    }
  } else if (type == AccumulatorType::kPct) {
    const auto pctcat_loc = json_loc.getMember(JSONSchema_v1::Scales::kPctCatProp);
    RUNTIME_EX_ASSERT(pctcat_loc.isValid(),
                      RapidJSONUtils::createJsonParseError(
                          json_loc,
                          "A \"" + std::string(JSONSchema_v1::Scales::kPctCatProp) +
                              "\" attribute is missing which is required for "
                              "percent-based accumulations"));

    if (!_pctCatValPtr) {
      _pctCatValPtr = std::make_unique<AnyDataType>();
    }
    const auto newPctCatVal = RapidJSONUtils::getAnyDataFromJSONObj(pctcat_loc, true);
    if (newPctCatVal != (*_pctCatValPtr)) {
      _pctAccumChanged = true;
      (*_pctCatValPtr) = newPctCatVal;
    }
    const auto pctCatType = _pctCatValPtr->getType();
    JSONLocation pctmargin_loc;
    if (isArithmeticQueryDataType(pctCatType) &&
        (pctmargin_loc = json_loc.getMember(JSONSchema_v1::Scales::kPctCatMarginProp))
            .isValid()) {
      RUNTIME_EX_ASSERT(
          pctmargin_loc.isNumber(),
          RapidJSONUtils::createJsonParseError(
              pctmargin_loc,
              "Property must be a numeric value for percent-based accumulations"));

      if (!_pctMarginValPtr) {
        _pctMarginValPtr = std::make_unique<AnyDataType>();
      }
      const auto newPctMargin =
          RapidJSONUtils::getAnyDataFromJSONObj(pctmargin_loc, false);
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
  }

  RUNTIME_EX_ASSERT(
      (_prntScale.getValidAccumTypeMask() & type) != AccumulatorType::kUndefined,
      RapidJSONUtils::createJsonParseError(
          json_loc,
          "Scale of type " + to_string(_type) +
              " does not support an accumulator of type " + to_string(type) + "."));

  if (type != AccumulatorType::kPct) {
    _pctCatValPtr.reset();
    _pctMarginValPtr.reset();
    _pctAccumChanged = (_type == AccumulatorType::kPct);
  } else if (type != AccumulatorType::kDensity) {
    _accumStats.reset();
  }

  CHECK_EQ(_typeChanged, false);
  if (type != _type) {
    _setTypeChanged();
    _type = type;
  }

  return _typeChanged || _pctAccumChanged;
}

void ScaleAccumRender::postScaleUpdateFromJSONObj(const bool scale_props_changed) {
  if (scale_props_changed) {
    _setScalePropsChanged();
  }
  _setNumVals(_prntScale.getNumValuesForAccumulation());
}

void ScaleAccumRender::resetChangedFlags() {
  _typeChanged = false;
  _scalePropsChanged = false;
  _numValsChanged = false;
  _numTexturesChanged = false;
  _pctAccumChanged = false;
}

void ScaleAccumRender::toJSON(rapidjson::Value& obj,
                              rapidjson::Document::AllocatorType& allocator) const {
  obj.AddMember(
      "accumulator", RapidJSONUtils::valToJSON(to_string(_type), allocator), allocator);
  switch (_type) {
    case AccumulatorType::kPct: {
      rapidjson::Value pct;
      if (_pctCatValPtr) {
        pct = RapidJSONUtils::valToJSON(*_pctCatValPtr, allocator);
      } else {
        pct = rapidjson::Value("undefined");
      }
      obj.AddMember("pctCategory", pct, allocator);
      if (_pctMarginValPtr) {
        obj.AddMember("pctCategoryMargin",
                      RapidJSONUtils::valToJSON(*_pctMarginValPtr, allocator),
                      allocator);
      }
    } break;
    case AccumulatorType::kDensity: {
      rapidjson::Value densityv;
      if (!_findMinDensity) {
        densityv = _minDensity;
      } else {
        if (_accumStats) {
          if (_numMinStdDev) {
            densityv = std::max(double(_accumStats->min),
                                _accumStats->avg - _numMinStdDev * _accumStats->stddev);
          } else {
            densityv = _accumStats->min;
          }
        } else {
          densityv = "undefined";
        }
      }
      obj.AddMember("minDensityCnt", densityv, allocator);
      // TODO(croot): make sure this doesn't mess up the min value added above
      if (!_findMaxDensity) {
        densityv = _maxDensity;
      } else {
        if (_accumStats) {
          if (_numMaxStdDev) {
            densityv = std::min(double(_accumStats->max),
                                _accumStats->avg + _numMaxStdDev * _accumStats->stddev);
          } else {
            densityv = _accumStats->max;
          }
        } else {
          densityv = "undefined";
        }
      }
      obj.AddMember("maxDensityCnt", densityv, allocator);
    } break;
    case AccumulatorType::kMin:
    case AccumulatorType::kMax:
    case AccumulatorType::kBlend:
    case AccumulatorType::kUndefined:
    case AccumulatorType::kAll:
      // noop
      break;
  }
}

//
// PctAccum
//
TypeGLShPtr ScaleAccumRender::getPercentTypeGL() const {
  return _getPercentTypeGL(_pctCatValPtr.get());
}
const AnyDataType* ScaleAccumRender::getPercentCategoryVal() const {
  return _pctCatValPtr.get();
}
const AnyDataType* ScaleAccumRender::getPercentMargin() const {
  return _pctMarginValPtr.get();
}
std::string ScaleAccumRender::_getPercentCategoryUniformName() const {
  return "uPctVal_" + _prntScale.getName();
}
std::string ScaleAccumRender::_getPercentMarginUniformName() const {
  return "uPctMargin_" + _prntScale.getName();
}

//
// Values and Textures
//
namespace {
size_t convertNumValsToNumTextures(const size_t numVals, const AccumulatorType type) {
  switch (type) {
    case AccumulatorType::kDensity:
      return 1;
    case AccumulatorType::kPct:
      return 2;
    case AccumulatorType::kBlend:
    case AccumulatorType::kMin:
    case AccumulatorType::kMax:
      return (numVals + 1) / 2;
    case AccumulatorType::kUndefined:
      return 0;
    case AccumulatorType::kAll:
      CHECK(false);
  }
  return 0;
}
}  // namespace

void ScaleAccumRender::_setNumVals(const uint32_t numVals) {
  RUNTIME_EX_ASSERT(numVals > 0, toString() + ", need to have at least 1 accumulator.");
  if (numVals != _numVals) {
    _setNumValsChanged();

    size_t newNumTextures = convertNumValsToNumTextures(_numVals, _type);
    RUNTIME_EX_ASSERT(newNumTextures <= maxTextures,
                      toString() +
                          " There are too many accumulator values to do a render-based "
                          "accumation as it requires too many textures. There are " +
                          std::to_string(numVals) +
                          " values requested for accumulation requiring " +
                          std::to_string(newNumTextures) + " but there's a limit of " +
                          std::to_string(maxTextures) + " textures");
    _numVals = numVals;
    _numTexturesChanged = (_numTextures != newNumTextures);
    _numTextures = newNumTextures;
  }
}

//
// Uniforms
//
void ScaleAccumRender::bindUniforms(GLShader& shader,
                                    const std::string& extraSuffix,
                                    const AnyDataType* pctCatValPtr,
                                    const AnyDataType* pctMarginValPtr) {
  auto gpuId = shader.getDeviceContext().getGpuId();

  auto itr = this->_perGpuData.find(gpuId);
  CHECK(itr != this->_perGpuData.end());
  shader.setImageLoadStoreAttribute("inTxPixelCounter",
                                    itr->second.accumulatorTexPtrArray);

  // TODO(croot): Do we need to be concerned about the possibility of
  // the pct data being overridden?

  // FIXME(scb): Find a better way to handle these Percent specializations, which are
  // scattered everywhere. It *might* be worth subclassing ScaleAccumRenderer, but I
  // don't think that captures all the dependencies across the renderer.
  if (_type == AccumulatorType::kPct) {
    bindPercentUniforms(
        shader,
        extraSuffix,
        pctCatValPtr != nullptr ? pctCatValPtr : _pctCatValPtr.get(),
        pctMarginValPtr != nullptr ? pctMarginValPtr : _pctMarginValPtr.get());
  }
}

//
// Subroutines
//
std::string ScaleAccumRender::_getSubroutineName() const {
  // TODO(croot): should we verify that subroutines of the
  // same name don't exist? I'm choosing not to as I'm
  // assuming the shader compilation would fail if there are two
  // subroutines of the same name.
  switch (_type) {
    case AccumulatorType::kMin:
    case AccumulatorType::kMax:
    case AccumulatorType::kBlend:
      return std::string("minMaxBlendAccumulate");
      break;
    case AccumulatorType::kDensity:
      return std::string("densityAccumulate");
      break;
    case AccumulatorType::kPct: {
      return std::string("pctAccumulate");
    } break;
    default:
      THROW_RUNTIME_EX("Accumulator type " + to_string(_type) +
                       " is not currently supported for mark rendering.");
      break;
  }
  return std::string();
}

//
// Rendering
//

// Get the number of textures to use per-gpu in the first pass rendering.
uint32_t ScaleAccumRender::_getNumTextures() {
  return convertNumValsToNumTextures(_numVals, _type);
}

std::string ScaleAccumRender::get1stPassFragSrc() {
#ifndef HAVE_SPIRV
  std::string fragSrc =
      _ctx.getShaderManager().getTemplate("Scales/accumulatorScale_1stPass.frag");
#else
  std::string fragSrc =
      _ctx.getShaderManager().getTemplate("Spirv/Scales/accumulatorScale_1stPass.frag");
#endif

  boost::replace_all(fragSrc, "<name>", _prntScale.getName());
  boost::replace_all(fragSrc, "<numAccumTextures>", std::to_string(_getNumTextures()));

  return fragSrc;
}

void ScaleAccumRender::preRender(const GpuId& gpuId) {
  auto itr = _perGpuData.find(gpuId);
  CHECK(itr != _perGpuData.end()) << "GpuId: " << gpuId;

  uint32_t textureArraySize = _getNumTextures();
  auto compositorPtr = _ctx.getCompositorPtr();
  auto& txPool = itr->second.getAccumTxPool(compositorPtr);

  CHECK_EQ(itr->second.accumulatorTexPtrArray.size(), 0) << "GpuId: " << gpuId;
  itr->second.accumulatorTexPtrArray =
      txPool.getInactiveAccumTx(_ctx.getWidth(), _ctx.getHeight(), textureArraySize);
}

void ScaleAccumRender::postRender(const GpuId& gpuId) {
  auto itr = _perGpuData.find(gpuId);
  CHECK(itr != _perGpuData.end()) << "GpuId: " << gpuId;

  auto compositorPtr = _ctx.getCompositorPtr();
  auto& txPool = itr->second.getAccumTxPool(compositorPtr);
  txPool.setAccumTxInactive(itr->second.accumulatorTexPtrArray);

  itr->second.accumulatorTexPtrArray.clear();
}

void ScaleAccumRender::render(OpenGLContext* glContext,
                              const GpuId& gpuId,
                              const GLTexture2dArray* compTxArrayPtr) {
  auto itr = _perGpuData.find(gpuId);
  CHECK(itr != _perGpuData.end()) << "GpuId: " << gpuId;

  // unnecessary checks?
  // TODO(croot): should I pass the fbo as an argument
  auto fbo = glContext->getBoundFramebuffer(FboBind::READ_AND_DRAW);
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

  GLTexture2d* extentTx = nullptr;
  if (_type == AccumulatorType::kDensity &&
      (_findMinDensity || _findMaxDensity || _findStdDev)) {
    auto compositorPtr = _ctx.getCompositorPtr();
    auto& accumPool = itr->second.getAccumTxPool(compositorPtr);

    // there should only be 1 accumulation texture when the accumulation
    // type is DENSITY

    // Get the extents from the texture pools. This involves building a shader
    // and running a full-screen pass.
    // TODO(scb): Move the pass rendering into this class (or a utils function)
    // and move the TxPools into GfxDriver
    RenderAccumStats accumStats;
    if (compTxArrayPtr) {
      CHECK_GE(compTxArrayPtr->getDepth(), 1) << "GpuId: " << gpuId;
      std::tie(extentTx, accumStats) =
          accumPool.runExtentsPass(compTxArrayPtr, _findStdDev);
    } else {
      CHECK_EQ(itr->second.accumulatorTexPtrArray.size(), 1) << "GpuId: " << gpuId;
      std::tie(extentTx, accumStats) =
          accumPool.runExtentsPass(itr->second.accumulatorTexPtrArray[0], _findStdDev);
    }
    _accumStats = std::make_unique<RenderAccumStats>(std::move(accumStats));
  }

  // make sure the command buffer is flushed to ensure all previous commands are
  // buffered first

  glContext->flush();

  GLShaderShPtr accum_shader;
  if (compTxArrayPtr) {
    accum_shader = itr->second.accum2ndPassShaderPtr_Array;
  } else {
    accum_shader = itr->second.accum2ndPassShaderPtr_Single;
  }

  glContext->bindShader(accum_shader);

  if (compTxArrayPtr) {
    // match the binding unit from the shader
    accum_shader->setImageLoadStoreImageUnit("inTxArrayPixelCounter",
                                             compTxArrayPtr->getDepth());
    accum_shader->setImageLoadStoreAttribute("inTxArrayPixelCounter", compTxArrayPtr);
  } else {
    accum_shader->setImageLoadStoreAttribute("inTxPixelCounter",
                                             itr->second.accumulatorTexPtrArray);
  }

  if (_findMinDensity || _findMaxDensity || _findStdDev) {
    CHECK(extentTx);
    accum_shader->setSamplerTextureImageUnit("densityExtents", GL_TEXTURE0);
    accum_shader->setSamplerAttribute("densityExtents", extentTx);
  }

  bool useDomain, useRange;
  switch (_type) {
    case AccumulatorType::kMin:
    case AccumulatorType::kMax:
    case AccumulatorType::kBlend:
      useDomain = false;
      useRange = false;
      break;
    case AccumulatorType::kDensity:
    case AccumulatorType::kPct:
      useDomain = true;
      useRange = true;
      break;
    default:
      THROW_RUNTIME_EX("Accumulator type " + to_string(_type) +
                       " is currently unsupported for rendering");
  }

  _prntScale.bindUniforms(*accum_shader,
                          "_ACCUMULATION",  // TODO(croot): expose as a global
                          useDomain,
                          useRange,
                          false,
                          nullptr);

  accum_shader->setUniformAttribute<uint32_t>("minDensity", _minDensity);
  accum_shader->setUniformAttribute<uint32_t>("maxDensity", _maxDensity);
  accum_shader->setUniformAttribute<float>("minStdDev",
                                           static_cast<float>(_numMinStdDev));
  accum_shader->setUniformAttribute<float>("maxStdDev",
                                           static_cast<float>(_numMaxStdDev));

#ifndef HAVE_SPIRV
  accum_shader->setSubroutines(compTxArrayPtr ? _subroutineMap_Multi
                                              : _subroutineMap_Single);
  accum_shader->bindSubroutines();  // Non-spirv only
#endif

  _prntScale.bindAccumulatorColors(*accum_shader, "inColors");

  glContext->drawFullscreenQuad();

  // restore state/multi-sampling
  glContext->setEnabled(GL_MULTISAMPLE, multisampleEnabled);

  if (extentTx) {
    auto compositorPtr = _ctx.getCompositorPtr();
    auto& accumTxPool = itr->second.getAccumTxPool(compositorPtr);
    accumTxPool.setExtentsTxInactive(extentTx);
  }
}

const std::vector<GLTexture2d*>& ScaleAccumRender::getTextureArrayRef(
    const GpuId& gpuId) {
  auto itr = _perGpuData.find(gpuId);
  RUNTIME_EX_ASSERT(
      itr != _perGpuData.end(),
      toString() + ": " + std::to_string(gpuId) + " is not a valid gpu id.");

  return itr->second.accumulatorTexPtrArray;
}

void ScaleAccumRender::_buildSubroutineBindings(ShaderManager::Builder& builder) {
  builder.addSubroutineBinding("getAccumulatedColor", "", true);

  builder.addSubroutineBinding("getMinDensity", "getUniformMinDensity", true);
  builder.addSubroutineBinding("getMaxDensity", "getUniformMaxDensity", true);
  builder.addSubroutineBinding("calcMeanStdDev", "getEmptyMeanStdDev", true);

  if (_findMinDensity || _findMaxDensity || _findStdDev) {
    if (_findMinDensity) {
      if (_numMinStdDev > 0) {
        builder.addSubroutineBinding("getMinDensity", "getStdDevMinDensity", true);
      } else {
        builder.addSubroutineBinding("getMinDensity", "getTextureMinDensity", true);
      }
    }

    if (_findMaxDensity) {
      if (_numMaxStdDev > 0) {
        builder.addSubroutineBinding("getMaxDensity", "getStdDevMaxDensity", true);
      } else {
        builder.addSubroutineBinding("getMaxDensity", "getTextureMaxDensity", true);
      }
    }

    if (_findStdDev) {
      builder.addSubroutineBinding("calcMeanStdDev", "getTextureMeanStdDev", true);
    }
  }

  std::string accumFunc;
  switch (_type) {
    case AccumulatorType::kMin:
      accumFunc = "getMinAccumulatedColor";
      break;
    case AccumulatorType::kMax:
      accumFunc = "getMaxAccumulatedColor";
      break;
    case AccumulatorType::kBlend:
      accumFunc = "getBlendAccumulatedColor";
      break;
    case AccumulatorType::kDensity:
      accumFunc = "getDensityAccumulatedColor";
      break;
    case AccumulatorType::kPct:
      accumFunc = "getPctAccumulatedColor";
      break;
    default:
      THROW_RUNTIME_EX("Accumulator type " + to_string(_type) +
                       " is currently unsupported for rendering");
  }
  builder.addSubroutineBinding("getAccumulatedColor", accumFunc, true);

  _prntScale.buildSubroutineBindings(builder,
                                     "_ACCUMULATION",  // TODO(croot): expose as a global
                                     true);
}

std::pair<ShaderManager::BuilderUqPtr, ShaderManager::BuilderUqPtr>
ScaleAccumRender::_get2ndPassShaderBuilders(uint32_t numTextures) {
  // TODO(scb): full-screen pass builder
  auto& shader_mgr = _ctx.getShaderManager();
  auto builder = shader_mgr.createBuilder("Scales/accumulatorScale_2ndPass.frag",
                                          ShaderStage::kFragment);

  builder->replaceAllTags("name", _prntScale.getName());
  // TODO(scb): resource bindings can be more dynamic (uniforms etc)
  builder->replaceAllTags("numAccumColors", std::to_string(_numVals));
  builder->replaceAllTags("numAccumTextures", std::to_string(numTextures));

  std::string suffix = "_ACCUMULATION";
  std::string scale_code = _prntScale.getGLSLCode(nullptr, suffix, false);
  builder->replaceFunctionDefinition("getDensityColor", scale_code, true);

  const auto func_signature = _prntScale.getScaleGLSLFuncName(suffix, false) + "(pct)";
  builder->replaceAll("getDensityColor(pct)", func_signature);
  builder->replaceAll("getPctColor(pct)", func_signature);

  // handle common subroutines
  _buildSubroutineBindings(*builder);

  // create a multi-gpu builder
  auto builder_multi = shader_mgr.cloneBuilder(*builder);

  // set single vs multi gpu specific subroutines
  builder->addSubroutineBinding("getAccumulatedCnt", "getTxAccumulatedCnt", true);
  builder_multi->addSubroutineBinding(
      "getAccumulatedCnt", "getTxArrayAccumulatedCnt", true);

#ifndef HAVE_SPIRV
  _subroutineMap_Single = builder->getSubroutineMap();
  _subroutineMap_Multi = builder_multi->getSubroutineMap();
#endif

  return std::make_pair(std::move(builder), std::move(builder_multi));
}

void ScaleAccumRender::bindScaleSubroutines(ShaderManager::Builder& builder) {
  if (builder.getShaderStage() == ShaderStage::kFragment) {
    builder.addSubroutineBinding("accumulate", _getSubroutineName(), true);
  }
}

void ScaleAccumRender::initGpuResources(QueryRendererContext& ctx, bool initializing) {
  // Get the number of texture to use per-gpu
  uint32_t texture_array_size = _getNumTextures();
  auto& shader_mgr = ctx.getShaderManager();

  ShaderManager::BuilderUqPtr builder_single, builder_multi;

  if (!_perGpuData.size()) {
    if (!initializing) {
      // doing a lazy init, so only initialize when properly instructed to do so
      return;
    }

    // There's currently no clear way to determine if a query is going to result in
    // single or multi-gpu results from here, so we build two versions of the shaders
    // in advance, and select the correct one during the render call.
    // If we switch to always using texture arrays, or we are able to cleanly determine
    // single vs multi-gpu earlier in the setup process we can change this, but this is
    // low overhead enough to not stress about it.
    std::tie(builder_single, builder_multi) =
        _get2ndPassShaderBuilders(texture_array_size);

#ifndef HAVE_SPIRV
    auto vert_shader = shader_mgr.getTemplate("Rendering/fullScreenTriangle.vert");
    auto frag_shader_single = shader_mgr.buildGlsl(*builder_single);
    auto frag_shader_multi = shader_mgr.buildGlsl(*builder_multi);
#else
    auto vert_builder = shader_mgr.createBuilder("Rendering/fullScreenTriangle.vert",
                                                 ShaderStage::kVertex);
    auto vert_spirv = shader_mgr.buildSpirv(*vert_builder);
    auto frag_spirv_single = shader_mgr.buildSpirv(*builder_single);
    auto frag_spirv_multi = shader_mgr.buildSpirv(*builder_multi);
#endif

    for (auto& itr : _ctx.getRootGpuCache().getRootPerGpuData()) {
      auto rtn = _perGpuData.emplace(std::piecewise_construct,
                                     std::forward_as_tuple(itr->getGpuId()),
                                     std::forward_as_tuple(*itr));
      auto& gpu_data = rtn.first->second;
      DeviceContext::ContextGuard ctx_guard(&itr->getDeviceContext(), false);
#ifndef HAVE_SPIRV
      gpu_data.accum2ndPassShaderPtr_Single =
          itr->getResourceManager().createShader(vert_shader, frag_shader_single);
      gpu_data.accum2ndPassShaderPtr_Array =
          itr->getResourceManager().createShader(vert_shader, frag_shader_multi);
#else
      gpu_data.accum2ndPassShaderPtr_Single = itr->getResourceManager().createShader(
          vert_spirv, frag_spirv_single, GfxDriver::spirv_t());
      gpu_data.accum2ndPassShaderPtr_Array = itr->getResourceManager().createShader(
          vert_spirv, frag_spirv_multi, GfxDriver::spirv_t());
#endif
    }

    ctx.addAccumulatorScale(_prntScale.getName());
    _justBuilt = true;
    _shaderDirty = false;
  } else if (!_justBuilt && _shaderDirty) {
    std::tie(builder_single, builder_multi) =
        _get2ndPassShaderBuilders(texture_array_size);

#ifndef HAVE_SPIRV
    auto vert_shader = shader_mgr.getTemplate("Rendering/fullScreenTriangle.vert");
    auto frag_shader_single = shader_mgr.buildGlsl(*builder_single);
    auto frag_shader_multi = shader_mgr.buildGlsl(*builder_multi);
#else
    auto vert_builder = shader_mgr.createBuilder("Rendering/fullScreenTriangle.vert",
                                                 ShaderStage::kVertex);
    auto vert_spirv = shader_mgr.buildSpirv(*vert_builder);
    auto frag_spirv_single = shader_mgr.buildSpirv(*builder_single);
    auto frag_spirv_multi = shader_mgr.buildSpirv(*builder_multi);
#endif
    for (auto& gpu_itr : _perGpuData) {
      DeviceContext::ContextGuard ctx_guard(&gpu_itr.second.getDeviceContext(), false);
#ifndef HAVE_SPIRV
      gpu_itr.second.accum2ndPassShaderPtr_Single =
          gpu_itr.second.getResourceManager().createShader(vert_shader,
                                                           frag_shader_single);
      gpu_itr.second.accum2ndPassShaderPtr_Array =
          gpu_itr.second.getResourceManager().createShader(vert_shader,
                                                           frag_shader_multi);
#else
      gpu_itr.second.accum2ndPassShaderPtr_Single =
          gpu_itr.second.getResourceManager().createShader(
              vert_spirv, frag_spirv_single, GfxDriver::spirv_t());
      gpu_itr.second.accum2ndPassShaderPtr_Array =
          gpu_itr.second.getResourceManager().createShader(
              vert_spirv, frag_spirv_multi, GfxDriver::spirv_t());
#endif
    }
    _shaderDirty = false;
  } else {
    _justBuilt = false;
  }
}

void ScaleAccumRender::_clearResources() {
  // need to clear out the accumulation buffers if we still have them checked out
  DeviceContext::ContextGuard ctx_guard(nullptr, true);
  for (auto& gpuData : _perGpuData) {
    if (gpuData.second.accumulatorTexPtrArray.size() && gpuData.second.hasAccumTxPool()) {
      ctx_guard.activate(&gpuData.second.getDeviceContext());
      auto compositorPtr = _ctx.getCompositorPtr();
      auto& accumTxPool = gpuData.second.getAccumTxPool(compositorPtr);
      accumTxPool.setAccumTxInactive(gpuData.second.accumulatorTexPtrArray);
    }
  }
}

std::string ScaleAccumRender::toString() const {
  return _prntScale.getName();
}

}  // namespace QueryRenderer
