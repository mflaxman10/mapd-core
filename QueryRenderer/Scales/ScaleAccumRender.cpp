#include "QueryRenderer/Scales/ScaleAccumRender.h"

#include <limits>

#include <boost/algorithm/string/join.hpp>
#include <boost/algorithm/string/replace.hpp>

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Resources/Enums.h"
#include "QueryRenderer/Data/Types.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/PerGpuData.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Rendering/QueryFramebuffer.h"
#include "QueryRenderer/Scales/BaseScale.h"
#include "QueryRenderer/Scales/BaseScaleRef.h"
#include "QueryRenderer/Scales/Utils.h"
#include "QueryRenderer/Utils/StringUtils.h"
#include "Shared/scope.h"

namespace QueryRenderer {

using ::GfxDriver::DeviceContext;
using ::GfxDriver::Framebuffer;
using ::GfxDriver::ShaderManager;
using ::GfxDriver::ShaderStage;
using ::GfxDriver::Texture2d;
using ::GfxDriver::Texture2dArray;
using ::GfxDriver::TypeGLSLShPtr;
using ::GfxDriver::GL::OpenGLContext;

// TODO(croot): may need to templatize this when floating-pt
// atomics are supported
struct RenderAccumStats {
  unsigned int min;
  unsigned int max;
  unsigned int count;
  unsigned int numpixels;
  unsigned int sqdiffsum;
  double avg;
  double variance;
  double stddev;

  RenderAccumStats()
      : min(0)
      , max(0)
      , count(0)
      , numpixels(0)
      , sqdiffsum(0)
      , avg(0)
      , variance(0)
      , stddev(0) {}
  RenderAccumStats(const std::array<unsigned int, 5>& statsarray)
      : min(statsarray[0])
      , max(statsarray[1])
      , count(statsarray[2])
      , numpixels(statsarray[3])
      , sqdiffsum(statsarray[4])
      , avg(numpixels > 0 ? double(count) / double(numpixels) : 0)
      , variance(numpixels > 0 ? double(sqdiffsum) / double(numpixels) : 0)
      , stddev(std::sqrt(variance)) {}
};

TypeGLSLShPtr _getPercentTypeGLSL(const AnyDataType* pctCatValPtr) {
  if (pctCatValPtr) {
    switch (pctCatValPtr->getType()) {
      case QueryDataType::UINT:
        return TypeToQueryDataTypeSelector<
            QueryDataTypeSelector<QueryDataType::UINT>::type>::getTypeGLSLPtr();
        break;
      case QueryDataType::INT:
        return TypeToQueryDataTypeSelector<
            QueryDataTypeSelector<QueryDataType::INT>::type>::getTypeGLSLPtr();
        break;
      case QueryDataType::FLOAT:
        return TypeToQueryDataTypeSelector<
            QueryDataTypeSelector<QueryDataType::FLOAT>::type>::getTypeGLSLPtr();
        break;
      case QueryDataType::DOUBLE:
        return TypeToQueryDataTypeSelector<
            QueryDataTypeSelector<QueryDataType::DOUBLE>::type>::getTypeGLSLPtr();
        break;
      case QueryDataType::UINT64:
        return TypeToQueryDataTypeSelector<
            QueryDataTypeSelector<QueryDataType::UINT64>::type>::getTypeGLSLPtr();
        break;
      case QueryDataType::INT64:
        return TypeToQueryDataTypeSelector<
            QueryDataTypeSelector<QueryDataType::INT64>::type>::getTypeGLSLPtr();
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

    auto type_gl = _getPercentTypeGLSL(pct_cat_val_ptr);
    builder.replaceFirstTag("domainType", type_gl->declString());
    builder.replaceAllTags("domainTypeEnum", type_gl->enumString());
    rtn |= (ScaleShaderUpdateFlags::kDomain | ScaleShaderUpdateFlags::kNumDomains |
            ScaleShaderUpdateFlags::kNumRanges);
  }
  return rtn;
}

template <typename T>
static void _bindPercentUniforms(GfxDriver::Material& material,
                                 const std::string& catUniformName,
                                 const std::string& marginUniformName,
                                 const AnyDataType* pctCatValPtr,
                                 const AnyDataType* pctMarginValPtr) {
  material.setUniformAttribute<T>(catUniformName, pctCatValPtr->getVal<T>());
  material.setUniformAttribute<T>(marginUniformName,
                                  pctMarginValPtr ? pctMarginValPtr->getVal<T>() : (T)0);
}

void ScaleAccumRender::bindPercentUniforms(GfxDriver::Material& material,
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
          material, catName, marginName, pctCatValPtr, pctMarginValPtr);
      break;
    case QueryDataType::INT:
      _bindPercentUniforms<QueryDataTypeSelector<QueryDataType::INT>::type>(
          material, catName, marginName, pctCatValPtr, pctMarginValPtr);
      break;
    case QueryDataType::FLOAT:
      _bindPercentUniforms<QueryDataTypeSelector<QueryDataType::FLOAT>::type>(
          material, catName, marginName, pctCatValPtr, pctMarginValPtr);
      break;
    case QueryDataType::DOUBLE:
      _bindPercentUniforms<QueryDataTypeSelector<QueryDataType::DOUBLE>::type>(
          material, catName, marginName, pctCatValPtr, pctMarginValPtr);
      break;
    case QueryDataType::UINT64:
      _bindPercentUniforms<QueryDataTypeSelector<QueryDataType::UINT64>::type>(
          material, catName, marginName, pctCatValPtr, pctMarginValPtr);
      break;
    case QueryDataType::INT64:
      _bindPercentUniforms<QueryDataTypeSelector<QueryDataType::INT64>::type>(
          material, catName, marginName, pctCatValPtr, pctMarginValPtr);
      break;
    default:
      THROW_RUNTIME_EX("A percent accumulation scale with a category value of type " +
                       to_string(pctCatValPtr->getType()) +
                       " is not supported. Cannot bind attributes.");
  }
}

class ScaleAccumRender::PerGpuData : public BasePerGpuData {
 public:
  std::vector<Texture2d*> accumulatorTexPtrArray;
  GfxDriver::MaterialUqPtr accum2ndPassMaterialSingle;
  GfxDriver::MaterialUqPtr accum2ndPassMaterialArray;

  explicit PerGpuData(RootPerGpuData& rootData) : BasePerGpuData(rootData) {}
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

    auto density_validator = [](const JSONLocation& json_loc,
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
      break;
    }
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
      break;
    }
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
TypeGLSLShPtr ScaleAccumRender::getPercentTypeGLSL() const {
  return _getPercentTypeGLSL(_pctCatValPtr.get());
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
void ScaleAccumRender::bindUniforms(GfxDriver::Material& material,
                                    const std::string& extraSuffix,
                                    const AnyDataType* pctCatValPtr,
                                    const AnyDataType* pctMarginValPtr) {
  auto gpuId = material.getDeviceContext().getGpuId();

  auto itr = this->_perGpuData.find(gpuId);
  CHECK(itr != this->_perGpuData.end());
  material.setImageLoadStoreAttribute("inTxPixelCounter",
                                      itr->second.accumulatorTexPtrArray);

  // TODO(croot): Do we need to be concerned about the possibility of
  // the pct data being overridden?

  // FIXME(scb): Find a better way to handle these Percent specializations, which are
  // scattered everywhere. It *might* be worth subclassing ScaleAccumRenderer, but I
  // don't think that captures all the dependencies across the renderer.
  if (_type == AccumulatorType::kPct) {
    bindPercentUniforms(
        material,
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
      break;
    }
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

std::string ScaleAccumRender::get1stPassFragSrc(ShaderManager::Builder& builder) {
  // TODO(scb): make this work through the builder
  std::string fragSrc;
  auto const& shader_mgr = _ctx.getShaderManager();

  fragSrc = shader_mgr.getTemplate("Scales/accumulatorScale_1stPass.frag");

  builder.makeTag("name");
  boost::replace_all(fragSrc, builder.makeTag("name"), _prntScale.getName());
  boost::replace_all(
      fragSrc, builder.makeTag("numAccumTextures"), std::to_string(_getNumTextures()));

  return fragSrc;
}

void ScaleAccumRender::preRender(const GpuId& gpuId) {
  auto itr = _perGpuData.find(gpuId);
  CHECK(itr != _perGpuData.end()) << "GpuId: " << gpuId;

  uint32_t textureArraySize = _getNumTextures();
  auto compositorPtr = _ctx.getGlobalContext().getCompositorPtr();
  auto& txPool = itr->second.getAccumTxPool(compositorPtr);

  CHECK_EQ(itr->second.accumulatorTexPtrArray.size(), 0u) << "GpuId: " << gpuId;
  itr->second.accumulatorTexPtrArray =
      txPool.acquireAccumTextures(_ctx.getWidth(), _ctx.getHeight(), textureArraySize);
}

void ScaleAccumRender::postRender(const GpuId& gpuId) {
  auto itr = _perGpuData.find(gpuId);
  CHECK(itr != _perGpuData.end()) << "GpuId: " << gpuId;

  auto compositorPtr = _ctx.getGlobalContext().getCompositorPtr();
  auto& txPool = itr->second.getAccumTxPool(compositorPtr);
  txPool.releaseAccumTextures(itr->second.accumulatorTexPtrArray);

  itr->second.accumulatorTexPtrArray.clear();
}

RenderAccumStats ScaleAccumRender::_runExtentsPass(
    const GfxDriver::DeviceContext& device_context,
    const AccumExtentsMaterials& materials,
    Texture2d* extentTx,
    const Texture2d* tx,
    const Texture2dArray* txArray,
    bool calcStdDev) {
  auto glContext = OpenGLContext::getGLFromDevice(device_context);
  // flushing to make sure all commands from the previous passes are complete
  // to ensure that the accumulation buffers are updated properly
  glContext->flush();

  ScopeGuard const unbind = [&] { glContext->bindMaterial(nullptr); };

  static std::vector<uint32_t> initExtents({std::numeric_limits<uint32_t>::max(),
                                            std::numeric_limits<uint32_t>::min(),
                                            0,
                                            0,
                                            0,
                                            0});

  extentTx->setPixels(5, 1, GfxDriver::PixelFormat::kR32UI, initExtents.data());

  if (tx) {
    glContext->bindMaterial(materials.textureExtents.get());
    materials.textureExtents->setImageLoadStoreAttribute("inExtents", *extentTx);
    materials.textureExtents->setSamplerAttribute("inTxPixelCounter", *tx);
  } else if (txArray) {
    glContext->bindMaterial(materials.textureArrayExtents.get());
    materials.textureArrayExtents->setImageLoadStoreAttribute("inExtents", *extentTx);
    materials.textureArrayExtents->setSamplerAttribute("inTxArrayPixelCounter", *txArray);
  }

  glContext->drawFullscreenQuad();

  glContext->bindMaterial(nullptr);

  if (calcStdDev) {
    // flushing to make sure all commands from the above extents pass complete
    // as we're using the extents texture here.
    glContext->flush();

    if (tx) {
      glContext->bindMaterial(materials.textureStdDev.get());
      materials.textureStdDev->setImageLoadStoreAttribute("inExtents", *extentTx);
      materials.textureStdDev->setSamplerAttribute("inTxPixelCounter", *tx);
    } else if (txArray) {
      glContext->bindMaterial(materials.textureArrayStdDev.get());
      materials.textureArrayStdDev->setImageLoadStoreAttribute("inExtents", *extentTx);
      materials.textureArrayStdDev->setSamplerAttribute("inTxArrayPixelCounter",
                                                        *txArray);
    }

    glContext->drawFullscreenQuad();

    glContext->bindMaterial(nullptr);
  }

  std::array<unsigned int, 5> extents({0, 0, 0, 0, 0});
  extentTx->getPixels(5,
                      1,
                      GfxDriver::PixelFormat::kR32UI,
                      extents.data(),
                      sizeof(unsigned int) * extents.size());
  RenderAccumStats stats(extents);

#if 0
  std::cerr << "CROOT - the extents - min: " << stats.min << ", max: " << stats.max << ", allCnt: " << stats.count
            << ", numAccumPixels: " << stats.numpixels << ", mean: " << stats.avg << ", stdDev cnt: " << stats.sqdiffsum
            << ", variance: " << stats.variance << ", std dev: " << stats.stddev << std::endl;
#endif

  return stats;
}

void ScaleAccumRender::render(const GfxDriver::DeviceContext& deviceContext,
                              QueryFramebuffer& boundQueryFramebuffer,
                              const Texture2dArray* compTxArrayPtr) {
  auto gpu_id = deviceContext.getGpuId();
  auto itr = _perGpuData.find(gpu_id);
  CHECK(itr != _perGpuData.end()) << "GpuId: " << gpu_id;

  auto fbo = boundQueryFramebuffer.getFramebuffer();
  CHECK(fbo != nullptr);

  auto gl_context = OpenGLContext::getGLFromDevice(deviceContext);

  Texture2d* extentTx = nullptr;

  // there will be no multisampling for rendering based on
  // accumulation textures
  const auto multisampleEnabled = gl_context->getAttr<bool>(gl::GL_MULTISAMPLE);

  ScopeGuard const unbind_and_set_inactive = [&] {
    gl_context->bindMaterial(nullptr);
    gl_context->setEnabled(gl::GL_MULTISAMPLE, multisampleEnabled);
    if (extentTx) {
      auto compositorPtr = _ctx.getGlobalContext().getCompositorPtr();
      auto& accumTxPool = itr->second.getAccumTxPool(compositorPtr);
      accumTxPool.releaseExtentsTexture(extentTx);
    }
  };

  gl_context->disable(gl::GL_MULTISAMPLE);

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
  fbo->getAttachmentManager().disableAttachment(Framebuffer::Attachment::kColor1);
  fbo->getAttachmentManager().disableAttachment(Framebuffer::Attachment::kColor2);
  fbo->getAttachmentManager().disableAttachment(Framebuffer::Attachment::kColor3);
  fbo->activateEnabledAttachmentsForDrawing();

  if (_type == AccumulatorType::kDensity &&
      (_findMinDensity || _findMaxDensity || _findStdDev)) {
    auto compositorPtr = _ctx.getGlobalContext().getCompositorPtr();
    auto& accumPool = itr->second.getAccumTxPool(compositorPtr);

    // there should only be 1 accumulation texture when the accumulation
    // type is DENSITY

    // Get the extents from the texture pools. This involves building a shader
    // and running a full-screen pass.
    RenderAccumStats accumStats;
    extentTx = accumPool.acquireExtentsTexture();
    CHECK(extentTx);
    if (compTxArrayPtr) {
      CHECK_GE(compTxArrayPtr->getDepth(), 1u) << "GpuId: " << gpu_id;
      accumStats =
          _runExtentsPass(deviceContext,
                          itr->second.getRootPerGpuData().getAccumExtentsMaterials(),
                          extentTx,
                          nullptr,
                          compTxArrayPtr,
                          _findStdDev);
    } else {
      CHECK_EQ(itr->second.accumulatorTexPtrArray.size(), 1u) << "GpuId: " << gpu_id;
      accumStats =
          _runExtentsPass(deviceContext,
                          itr->second.getRootPerGpuData().getAccumExtentsMaterials(),
                          extentTx,
                          itr->second.accumulatorTexPtrArray[0],
                          nullptr,
                          _findStdDev);
    }
    _accumStats = std::make_unique<RenderAccumStats>(std::move(accumStats));
  }

  // make sure the command buffer is flushed to ensure all previous commands are
  // buffered first

  gl_context->flush();

  GfxDriver::Material* accum_material_ptr = nullptr;
  if (compTxArrayPtr) {
    accum_material_ptr = itr->second.accum2ndPassMaterialArray.get();
  } else {
    accum_material_ptr = itr->second.accum2ndPassMaterialSingle.get();
  }
  gl_context->bindMaterial(accum_material_ptr);

  if (compTxArrayPtr) {
    accum_material_ptr->setImageLoadStoreAttribute("inTxArrayPixelCounter",
                                                   *compTxArrayPtr);
  } else {
    accum_material_ptr->setImageLoadStoreAttribute("inTxPixelCounter",
                                                   itr->second.accumulatorTexPtrArray);
  }

  if (_findMinDensity || _findMaxDensity || _findStdDev) {
    CHECK(extentTx);
    accum_material_ptr->setSamplerAttribute("densityExtents", *extentTx);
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

  _prntScale.bindUniforms(*accum_material_ptr,
                          "_ACCUMULATION",  // TODO(croot): expose as a global
                          useDomain,
                          useRange,
                          false,
                          nullptr);

  accum_material_ptr->setUniformAttribute<uint32_t>("minDensity", _minDensity);
  accum_material_ptr->setUniformAttribute<uint32_t>("maxDensity", _maxDensity);
  accum_material_ptr->setUniformAttribute<float>("minStdDev",
                                                 static_cast<float>(_numMinStdDev));
  accum_material_ptr->setUniformAttribute<float>("maxStdDev",
                                                 static_cast<float>(_numMaxStdDev));

  _prntScale.bindAccumulatorColors(*accum_material_ptr, "inColors");

  gl_context->drawFullscreenQuad();
}

const std::vector<Texture2d*>& ScaleAccumRender::getTextureArrayRef(const GpuId& gpuId) {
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

ScaleAccumRender::ShaderBuilderPair ScaleAccumRender::_get2ndPassShaderBuilders(
    uint32_t numTextures) {
  // TODO(scb): full-screen pass builder
  auto& shader_mgr = _ctx.getShaderManager();

  auto builders = shader_mgr.createBuilderVector(
      {{"Rendering/fullScreenTriangle.vert"}, {"Scales/accumulatorScale_2ndPass.frag"}});

  builders[1]->replaceAllTags("name", _prntScale.getName());
  // TODO(scb): resource bindings can be more dynamic (uniforms etc)
  builders[1]->replaceAllTags("numAccumColors", std::to_string(_numVals));
  builders[1]->replaceAllTags("numAccumTextures", std::to_string(numTextures));

  std::string suffix = "_ACCUMULATION";
  std::string scale_code = _prntScale.getGLSLCode(nullptr, suffix, false);
  builders[1]->replaceFunctionDefinition("getDensityColor", scale_code, true);

  const auto func_signature = _prntScale.getScaleGLSLFuncName(suffix, false) + "(pct)";
  builders[1]->replaceAll("getDensityColor(pct)", func_signature);
  builders[1]->replaceAll("getPctColor(pct)", func_signature);

  // handle common subroutines
  _buildSubroutineBindings(*builders[1]);

  // create a multi-gpu builder
  auto builders_multi = shader_mgr.cloneBuilderVector(builders);

  // set single vs multi gpu specific subroutines
  builders[1]->addSubroutineBinding("getAccumulatedCnt", "getTxAccumulatedCnt", true);
  builders_multi[1]->addSubroutineBinding(
      "getAccumulatedCnt", "getTxArrayAccumulatedCnt", true);

  return std::make_pair(std::move(builders), std::move(builders_multi));
}

void ScaleAccumRender::bindScaleSubroutines(ShaderManager::Builder& builder) {
  if (builder.getShaderStage() == ShaderStage::kFragment) {
    builder.addSubroutineBinding("accumulate", _getSubroutineName(), true);
  }
}

void ScaleAccumRender::initGpuResources(QueryRendererContext& ctx, bool initializing) {
  // Get the number of texture to use per-gpu
  uint32_t texture_array_size = _getNumTextures();

  ShaderManager::BuilderShPtrVector builders_single, builders_multi;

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
    std::tie(builders_single, builders_multi) =
        _get2ndPassShaderBuilders(texture_array_size);

    for (auto& itr : _ctx.getGlobalContext().getRootPerGpuData()) {
      auto rtn = _perGpuData.emplace(std::piecewise_construct,
                                     std::forward_as_tuple(itr->getGpuId()),
                                     std::forward_as_tuple(*itr));
      auto& gpu_data = rtn.first->second;
      DeviceContext::ContextGuard ctx_guard(&itr->getDeviceContext(), true);
      gpu_data.accum2ndPassMaterialSingle = itr->getResourceManager().createMaterial(
          "Accum 2nd Pass Single", builders_single);
      gpu_data.accum2ndPassMaterialArray = itr->getResourceManager().createMaterial(
          "Accum 2nd Pass Multi", builders_multi);
    }

    ctx.addAccumulatorScale(_prntScale.getName());
    _justBuilt = true;
    _shaderDirty = false;
  } else if (!_justBuilt && _shaderDirty) {
    std::tie(builders_single, builders_multi) =
        _get2ndPassShaderBuilders(texture_array_size);

    for (auto& gpu_itr : _perGpuData) {
      DeviceContext::ContextGuard ctx_guard(&gpu_itr.second.getDeviceContext(), true);
      gpu_itr.second.accum2ndPassMaterialSingle =
          gpu_itr.second.getResourceManager().createMaterial("Accum 2nd Pass Single",
                                                             builders_single);
      gpu_itr.second.accum2ndPassMaterialArray =
          gpu_itr.second.getResourceManager().createMaterial("Accum 2nd Pass Multi",
                                                             builders_multi);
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
      auto compositorPtr = _ctx.getGlobalContext().getCompositorPtr();
      auto& accumTxPool = gpuData.second.getAccumTxPool(compositorPtr);
      accumTxPool.releaseAccumTextures(gpuData.second.accumulatorTexPtrArray);
    }
    gpuData.second.accum2ndPassMaterialSingle = nullptr;
    gpuData.second.accum2ndPassMaterialArray = nullptr;
  }
}

std::string ScaleAccumRender::toString() const {
  return _prntScale.getName();
}

}  // namespace QueryRenderer
