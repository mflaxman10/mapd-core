#ifndef QUERYRENDERER_SCALES_QUANTITATIVE_SCALE_H_
#define QUERYRENDERER_SCALES_QUANTITATIVE_SCALE_H_

#include "Scale.h"

#include <boost/algorithm/string/join.hpp>
#include <cfenv>

namespace QueryRenderer {

template <typename T>
using EnableIfDouble = std::enable_if_t<std::is_same<T, double>::value>;

template <typename T>
using EnableIfNotDouble = std::enable_if_t<!std::is_same<T, double>::value>;

namespace details {
template <typename T, EnableIfDouble<T>* = nullptr>
ConvertFuncT<T> getQuantConvertFunc(const ScaleType scale_type,
                                    const float exponent = 1.0) {
  switch (scale_type) {
    // NOTE: need to do the static_cast<> in order to grab the right overloaded function
    case ScaleType::LINEAR:
      return nullptr;
    case ScaleType::SQRT:
      return static_cast<T (*)(T)>(std::sqrt);
    case ScaleType::LOG:
      return static_cast<T (*)(T)>(std::log);
    case ScaleType::POW:
      return std::bind(static_cast<T (*)(T, T)>(std::pow),
                       std::placeholders::_1,
                       static_cast<T>(exponent));
    default:
      CHECK(false) << "Invalid scale type: " << static_cast<int>(scale_type);
  }
  return nullptr;
}

template <typename T, EnableIfNotDouble<T>* = nullptr>
ConvertFuncT<T> getQuantConvertFunc(const ScaleType scale_type,
                                    const float exponent = 1.0) {
  return nullptr;
}
}  // namespace details

template <typename DomainType, typename RangeType>
class QuantitativeScale : public Scale<DomainType, RangeType> {
 public:
  QuantitativeScale(const JSONLocation& json_loc,
                    const QueryRendererContextShPtr& ctx,
                    const QueryDataType domainDataType,
                    const QueryDataType rangeDataType,
                    const std::string& name,
                    const ScaleType scaleType,
                    const ScaleInterpType interpType = ScaleInterpType::UNDEFINED)
      : Scale<DomainType, RangeType>(json_loc,
                                     ctx,
                                     domainDataType,
                                     rangeDataType,
                                     name,
                                     scaleType,
                                     true,
                                     static_cast<uint8_t>(AccumulatorType::DENSITY) |
                                         static_cast<uint8_t>(AccumulatorType::PCT))
      , _useClamp(false)
      , _interpType(interpType)
      , _domainValidateFunc(nullptr)
      , _domainConvertFunc(nullptr)
      , _powExponent(1.0f) {
    // Map external scale type to internal quantitative type
    switch (scaleType) {
      case ScaleType::LINEAR:
        _quantitativeType = QuantitativeType::kLinear;
        break;
      case ScaleType::LOG:
        _quantitativeType = QuantitativeType::kLog;
        _domainValidateFunc = _validateLogFunc<DomainType>;
        break;
      case ScaleType::SQRT:
        _quantitativeType = QuantitativeType::kSqrt;
        _domainValidateFunc = _validateSqrtFunc<DomainType>;
        break;
      case ScaleType::POW:
        _quantitativeType = QuantitativeType::kPow;
        _domainValidateFunc = std::bind(_validatePowFunc<DomainType>,
                                        std::placeholders::_1,
                                        std::placeholders::_2,
                                        _powExponent);
        break;
      default:
        THROW_RUNTIME_EX("Invalid QuantitativeScale type");
    }
    _domainConvertFunc = details::getQuantConvertFunc<DomainType>(scaleType);

    updateFromJSONObj(json_loc);
  }

  virtual ~QuantitativeScale() {}

  bool hasPropertiesChanged() const final { return hasClampChanged(); }
  bool hasClampChanged() const { return _clampChanged; }

  // void bindUniformsToRenderer(...)
  //
  // Required from BaseScale. Not implemented in Scale.
  // This is called by ScaleRef::bindUniformsToRenderer (via Marks), which is the source
  // of the ignore* flags. ignoreDomain and ignoreRange are set if the domain or range
  // are being coerced to different values. ignoreRange may be further forced to true by
  // Ordinal, Quantize, and Threshold when using accumulation.

  // This method will call parent Scale, possibly modifying the ignoreFlags. This
  // modification appears to be the only reason for this leaf->parent call order.

  // Parent Scale will do a bunch of override stuff and then call its parent
  // BaseScale::_bindUniformsToRenderer, which does more accumulation stuff, before
  // returning back here where we do more subroutine stuff.
  //
  //
  // Ordinal, Quantize, and Threshold force ignoreRange to true when accumulation is
  // active. Active is defined as !ignoreAccum && BaseScale::hasAccumulator==true
  // (latter is just an enum check). ignoreAccum==true if when accum
  void bindUniformsToRenderer(::GfxDriver::GL::GLShader* activeShader,
                              std::unordered_map<std::string, std::string>& subroutineMap,
                              const std::string& extraSuffix,
                              bool ignoreDomain,
                              bool ignoreRange,
                              const bool ignoreAccumAttrs,
                              const bool ignoreAccum,
                              const SQLTypeInfo* sql_type_info_ptr) final {
    bool doAccum = false;
    if (!ignoreAccum && this->hasAccumulator()) {
      ignoreDomain = true;
      ignoreRange = true;
      doAccum = true;
    }

    this->_bindUniformsToRenderer(activeShader,
                                  subroutineMap,
                                  extraSuffix,
                                  ignoreDomain,
                                  ignoreRange,
                                  ignoreAccumAttrs,
                                  ignoreAccum,
                                  doAccum,
                                  sql_type_info_ptr,
                                  _domainConvertFunc);
    if (!doAccum) {
      // TODO(croot): cache these name bindings so we're not building up these strings
      // every time.

      std::string transformFunc;
      std::string interpFunc;
      switch (this->_type) {
        case ScaleType::LINEAR:
          transformFunc = "passThruTransform";
          break;
        case ScaleType::LOG:
          transformFunc = "logTransform";
          break;
        case ScaleType::POW:
          transformFunc = "powTransform";
          break;
        case ScaleType::SQRT:
          transformFunc = "sqrtTransform";
          break;
        default:
          THROW_RUNTIME_EX("ScaleType " + to_string(this->_type) +
                           " does not have a supported glsl transform func.");
      }

      switch (_interpType) {
        case ScaleInterpType::InterpolateHsl:
        case ScaleInterpType::InterpolateHcl:
          interpFunc = "colorInterpHslHcl";
          break;
        case ScaleInterpType::InterpolateHslLong:
        case ScaleInterpType::InterpolateHclLong:
          interpFunc = "colorInterpHslHclLong";
          break;
        default:
          interpFunc = "defaultInterp";
          break;
      }

      transformFunc += "_" + this->_name + extraSuffix;
      interpFunc += "_" + this->_name + extraSuffix;

      subroutineMap["quantTransform_" + this->_name + extraSuffix] = transformFunc;
      subroutineMap["quantInterp_" + this->_name + extraSuffix] = interpFunc;

      if (_quantitativeType == QuantitativeType::kPow) {
        activeShader->setUniformAttribute("uExponent_" + this->_name + extraSuffix,
                                          _powExponent);
      }
    }
  }

  std::string getGLSLCode(const std::string& extraSuffix = "",
                          const bool ignoreDomain = false,
                          const bool ignoreRange = false,
                          const bool ignoreAccumAttrs = false,
                          const bool ignoreAccum = false) final {
    std::string shaderCode = this->_getGLSLCode(extraSuffix,
                                                ignoreDomain,
                                                ignoreRange,
                                                ignoreAccumAttrs,
                                                ignoreAccum,
                                                BaseScale::ScaleShaderType::QUANTITATIVE);

    std::ostringstream ss;
    ss << _useClamp;
    boost::replace_all(shaderCode, "<useClamp>", ss.str());

    return shaderCode;
  }

  bool updateFromJSONObj(const JSONLocation& json_loc) final {
    bool drUpdated, cacheUpdated;
    const auto prevAccumType = this->getAccumulatorType();

    if (!this->_ctx->isJSONCacheUpToDate(this->_jsonPath, json_loc)) {
      if (_quantitativeType == QuantitativeType::kPow) {
        const auto exp_loc = json_loc.getMember(JSONSchema_v1::Scales::kExponentProp);
        if (exp_loc.isValid()) {
          RUNTIME_EX_ASSERT(exp_loc.isNumber(),
                            RapidJSONUtils::createJsonParseError(
                                exp_loc, "Expecting a number for pow scales."));

          _powExponent = RapidJSONUtils::getNumValFromJSONObj<float>(exp_loc);
        } else {
          // TODO(croot): set a const default for _powExponent somewhere
          _powExponent = 1.0f;
        }

        _domainValidateFunc = std::bind(_validatePowFunc<DomainType>,
                                        std::placeholders::_1,
                                        std::placeholders::_2,
                                        _powExponent);
        _domainConvertFunc =
            details::getQuantConvertFunc<DomainType>(this->getType(), _powExponent);
      }
    }

    std::tie(drUpdated, cacheUpdated) =
        this->_updateFromJSONObj(json_loc, _domainValidateFunc);

    if (drUpdated || cacheUpdated) {
      const bool prevClamp = _useClamp;
      const auto clamp_loc = json_loc.getMember(JSONSchema_v1::Scales::kClampProp);
      if (clamp_loc.isValid()) {
        RUNTIME_EX_ASSERT(clamp_loc.isBool(),
                          RapidJSONUtils::createJsonParseError(
                              clamp_loc, "The property must be a boolean."));
        _useClamp = clamp_loc.getBool();
      } else {
        // TODO(croot): set a const default for _useClamp somewhere
        // Clamping by default makes sense for DENSITY accumulation.
        // TODO(croot): should that be a default for other types?
        _useClamp =
            (this->getAccumulatorType() == AccumulatorType::DENSITY ? true : false);
      }

      if (prevClamp != _useClamp) {
        _clampChanged = true;
      } else {
        _clampChanged = false;
      }

      auto interpType = getScaleInterpTypeFromJSONObj(*this->_ctx, json_loc);
      if (interpType != ScaleInterpType::UNDEFINED) {
        RUNTIME_EX_ASSERT(
            _validateInterpolator(interpType),
            RapidJSONUtils::createJsonParseError(
                json_loc,
                "Invalid type " + to_string(interpType) + ". " + to_string(this->_type) +
                    " scales with a range of type " +
                    to_string(this->getRangeDataType()) +
                    " only support the following interpolators: [" +
                    boost::algorithm::join(
                        getScaleInterpTypes(_getSupportedInterpolators()), ", ") +
                    "]"));
      }
      _interpType = interpType;
    }

    if (this->hasAccumulator()) {
      // null values will be accumulated separately, where appropriate
      this->_setNumAccumulatorVals(
          this->_rangeDataPtr->size() + (this->_useNullVal ? 1 : 0), prevAccumType);
    }

    this->_updateState(json_loc.getPathRef(), cacheUpdated);

    return drUpdated;
  }

  virtual void _toJSONInternal(rapidjson::Value& obj,
                               rapidjson::Document::AllocatorType& allocator) const {
    Scale<DomainType, RangeType>::_toJSONInternal(obj, allocator);
    // TODO(croot): move the "clamp" prop name into a const somewhere.
    obj.AddMember("clamp", _useClamp, allocator);
    if (_quantitativeType == QuantitativeType::kPow) {
      obj.AddMember("exponent", _powExponent, allocator);
    }
  }

  operator std::string() const final {
    switch (_quantitativeType) {
      case QuantitativeType::kLinear:
        return "LinearScale " + this->_printInfo();
      case QuantitativeType::kLog:
        return "LogScale " + this->_printInfo();
      case QuantitativeType::kPow:
        return "PowScale " + this->_printInfo();
      case QuantitativeType::kSqrt:
        return "SqrtScale " + this->_printInfo();
      default:
        return std::string();
    }
  }

 private:
  // Internal enum controlling type, isolated from the public enum which spans all
  // scale types.
  enum class QuantitativeType { kLinear, kLog, kPow, kSqrt };

  QuantitativeType _quantitativeType;

  bool _useClamp;
  ScaleInterpType _interpType;
  ValidateFuncT<DomainType> _domainValidateFunc;
  ConvertFuncT<DomainType> _domainConvertFunc;
  bool _clampChanged;

  // Log support (DomainType=double only)
  template <typename T = DomainType, EnableIfDouble<T>* = nullptr>
  static void _validateLogFunc(const JSONLocation& json_loc, const T& val) {
    RUNTIME_EX_ASSERT(val > 0,
                      RapidJSONUtils::createJsonParseError(
                          json_loc,
                          std::to_string(val) +
                              " is <= 0. Log scales only work with positive values."));
  }

  template <typename T = DomainType, EnableIfNotDouble<T>* = nullptr>
  static void _validateLogFunc(const JSONLocation& json_loc, const T& val) {}

  // Sqrt scale support (DomainType=double only)
  template <typename T = DomainType, EnableIfDouble<T>* = nullptr>
  static void _validateSqrtFunc(const JSONLocation& json_loc, const T& val) {
    RUNTIME_EX_ASSERT(
        val >= 0,
        RapidJSONUtils::createJsonParseError(
            json_loc,
            std::to_string(val) + " is < 0. sqrt scales only work with positive values"));
  }

  template <typename T = DomainType, EnableIfNotDouble<T>* = nullptr>
  static void _validateSqrtFunc(const JSONLocation& json_loc, const T& val) {}

  // Pow scale support

  // TODO(croot): should this be any type? Right now, it seems we can only do
  // a pow() of a float in glsl. That, and because of polymorphism issues when
  // there's a ScaleRef() object doing type coercion, it's easiest to just
  // keep this as a float.
  float _powExponent;

  template <typename T = DomainType, EnableIfDouble<T>* = nullptr>
  static void _validatePowFunc(const JSONLocation& json_loc,
                               const DomainType& val,
                               const float exponent) {
    if (math_errhandling & MATH_ERREXCEPT) {
      std::feclearexcept(FE_ALL_EXCEPT);
      std::pow(val, exponent);
      RUNTIME_EX_ASSERT(
          !std::fetestexcept(FE_DIVBYZERO),
          RapidJSONUtils::createJsonParseError(json_loc,
                                               "pow(" + std::to_string(val) + ", " +
                                                   std::to_string(exponent) +
                                                   ") results in a divide-by-zero."));
      RUNTIME_EX_ASSERT(!std::fetestexcept(FE_INVALID),
                        RapidJSONUtils::createJsonParseError(
                            json_loc,
                            "pow(" + std::to_string(val) + ", " +
                                std::to_string(exponent) + ") cannot be evaluated."));
      RUNTIME_EX_ASSERT(
          !std::fetestexcept(FE_OVERFLOW),
          RapidJSONUtils::createJsonParseError(json_loc,
                                               "pow(" + std::to_string(val) + ", " +
                                                   std::to_string(exponent) +
                                                   ") results in an overflow error."));
      RUNTIME_EX_ASSERT(
          !std::fetestexcept(FE_UNDERFLOW),
          RapidJSONUtils::createJsonParseError(json_loc,
                                               "pow(" + std::to_string(val) + ", " +
                                                   std::to_string(exponent) +
                                                   ") results in an underflow error."));
    } else {
      errno = 0;
      std::pow(val, exponent);
      RUNTIME_EX_ASSERT(
          errno != ERANGE,
          RapidJSONUtils::createJsonParseError(
              json_loc,
              "pow(" + std::to_string(val) + ", " + std::to_string(exponent) +
                  ") results in a divide-by-zero or overflow or underflow error."));
      RUNTIME_EX_ASSERT(!std::fetestexcept(EDOM),
                        RapidJSONUtils::createJsonParseError(
                            json_loc,
                            "pow(" + std::to_string(val) + ", " +
                                std::to_string(exponent) + ") cannot be evaluated."));
    }
  }

  template <typename T = DomainType, EnableIfNotDouble<T>* = nullptr>
  static void _validatePowFunc(const JSONLocation& json_loc,
                               const DomainType& val,
                               const float exponent) {}

  // Interpolator support
  bool _validateInterpolator(const ScaleInterpType interpType) {
    auto interps = _getSupportedInterpolators();
    for (auto& interp : interps) {
      if (interp == interpType) {
        return true;
      }
    }
    return false;
  }

  template <typename T = RangeType,
            typename std::enable_if_t<std::is_arithmetic<T>::value>* = nullptr>
  std::vector<ScaleInterpType> _getSupportedInterpolators() const {
    return {};
  }

  template <typename T = RangeType,
            ::GfxDriver::EnableIfSpecificColorType<T, ::GfxDriver::ColorRGBA>* = nullptr>
  std::vector<ScaleInterpType> _getSupportedInterpolators() const {
    return {ScaleInterpType::InterpolateRgb};
  }

  template <typename T = RangeType,
            ::GfxDriver::EnableIfSpecificColorType<T, ::GfxDriver::ColorHSL>* = nullptr>
  std::vector<ScaleInterpType> _getSupportedInterpolators() const {
    return {ScaleInterpType::InterpolateHsl, ScaleInterpType::InterpolateHslLong};
  }

  template <typename T = RangeType,
            ::GfxDriver::EnableIfSpecificColorType<T, ::GfxDriver::ColorLAB>* = nullptr>
  std::vector<ScaleInterpType> _getSupportedInterpolators() const {
    return {ScaleInterpType::InterpolateLab};
  }

  template <typename T = RangeType,
            ::GfxDriver::EnableIfSpecificColorType<T, ::GfxDriver::ColorHCL>* = nullptr>
  std::vector<ScaleInterpType> _getSupportedInterpolators() const {
    return {ScaleInterpType::InterpolateHcl, ScaleInterpType::InterpolateHclLong};
  }

  void bindAccumulatorColors(::GfxDriver::GL::GLShaderShPtr& shaderPtr,
                             const std::string& attrName,
                             bool checkFullSize = true) final {
    RUNTIME_EX_ASSERT(
        this->_rangeDataPtr->getType() == QueryDataType::COLOR,
        "Colors are currently the only supported accumulation range types.");

    auto overrideData = std::dynamic_pointer_cast<ScaleDomainRangeData<RangeType>>(
        this->_rangeOverrideData);
    auto data = (overrideData ? overrideData->getVectorData()
                              : this->_rangeDataPtr->getVectorData());
    if (this->_useNullVal) {
      data.push_back(this->_nullVal);
    }

    CHECK(static_cast<int>(data.size()) == this->getNumAccumulatorValues());
    shaderPtr->setUniformAttribute(attrName, data, checkFullSize);
  }
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_QUANTITATIVE_SCALE_H_
