#ifndef QUERYRENDERER_SCALES_QUANTITATIVE_SCALE_H_
#define QUERYRENDERER_SCALES_QUANTITATIVE_SCALE_H_

#include "Scale.h"

#include <boost/algorithm/string/join.hpp>
#include <boost/algorithm/string/replace.hpp>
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

// WIP(scb): experimental builder code, do not use yet
#if 0
static void validateSqrt(const JSONLocation& json_loc, const double& val) {
  RUNTIME_EX_ASSERT(
      val >= 0,
      RapidJSONUtils::createJsonParseError(
          json_loc,
          std::to_string(val) + " is < 0. sqrt scales only work with positive values"));
}

static void validateLog(const JSONLocation& json_loc, const double& val) {
  RUNTIME_EX_ASSERT(
      val > 0,
      RapidJSONUtils::createJsonParseError(
          json_loc,
          std::to_string(val) + " is <= 0. Log scales only work with positive values."));
}

static void validatePow(const JSONLocation& json_loc,
                        const double& val,
                        const double _exponent) {
  if (math_errhandling & MATH_ERREXCEPT) {
    std::feclearexcept(FE_ALL_EXCEPT);
    std::pow(val, _exponent);
    RUNTIME_EX_ASSERT(
        !std::fetestexcept(FE_DIVBYZERO),
        RapidJSONUtils::createJsonParseError(json_loc,
                                             "pow(" + std::to_string(val) + ", " +
                                                 std::to_string(_exponent) +
                                                 ") results in a divide-by-zero."));
    RUNTIME_EX_ASSERT(!std::fetestexcept(FE_INVALID),
                      RapidJSONUtils::createJsonParseError(
                          json_loc,
                          "pow(" + std::to_string(val) + ", " +
                              std::to_string(_exponent) + ") cannot be evaluated."));
    RUNTIME_EX_ASSERT(
        !std::fetestexcept(FE_OVERFLOW),
        RapidJSONUtils::createJsonParseError(json_loc,
                                             "pow(" + std::to_string(val) + ", " +
                                                 std::to_string(_exponent) +
                                                 ") results in an overflow error."));
    RUNTIME_EX_ASSERT(
        !std::fetestexcept(FE_UNDERFLOW),
        RapidJSONUtils::createJsonParseError(json_loc,
                                             "pow(" + std::to_string(val) + ", " +
                                                 std::to_string(_exponent) +
                                                 ") results in an underflow error."));
  } else {
    errno = 0;
    std::pow(val, _exponent);
    RUNTIME_EX_ASSERT(
        errno != ERANGE,
        RapidJSONUtils::createJsonParseError(json_loc,
                                             "pow(" + std::to_string(val) + ", " +
                                                 std::to_string(_exponent) +
                                                 ") results in a divide-by-zero or "
                                                 "overflow or underflow error."));
    RUNTIME_EX_ASSERT(!std::fetestexcept(EDOM),
                      RapidJSONUtils::createJsonParseError(
                          json_loc,
                          "pow(" + std::to_string(val) + ", " +
                              std::to_string(_exponent) + ") cannot be evaluated."));
  }
}

template <typename T>
class QuantitativeValidator : public ScaleValueValidator<T> {
 public:
  void setExponent(T e) {}
  void operator()(const JSONLocation& json_loc, const T& val) {}
};
template <>
class QuantitativeValidator<double> {
 public:
  QuantitativeValidator(ScaleType scaleType) { _scaleType = scaleType; }
  void setExponent(double e) { _exponent = e; }
  void operator()(const JSONLocation& json_loc, const double& val) {
    switch (_scaleType) {
      case ScaleType::LINEAR:
        break;
      case ScaleType::SQRT:
        validateSqrt(json_loc, val);
        break;
      case ScaleType::LOG:
        validateLog(json_loc, val);
        break;
      case ScaleType::POW:
        validatePow(json_loc, val, _exponent);
        break;
      default:
        CHECK(false);
    }
  }

 private:
  ScaleType _scaleType = ScaleType::LINEAR;
  double _exponent = 1.0;
};

class QuantitativeScaleBuilder : public ScaleBuilder<QuantitativeScaleBuilder> {
  template <typename T>
  ConvertFuncT<T> getDomainConvertFunction() {
    return nullptr;
  }

  template <typename T>
  ScaleValueValidatorUqPtr<T> getDomainValidator() {
    return make_unique<QuantitativeValidator>(scaleType);
  }
};

template <>
ConvertFuncT<double> QuantitativeScaleBuilder::getDomainConvertFunction() {
  return nullptr;
}

template <>
ScaleValueValidatorUqPtr<double, scaleType>
QuantitativeScaleBuilder::getDomainValidator() {
  return std::make_unique<QuantitativeValidator<double, scaleType>>;
}
#endif
}  // namespace details

template <typename DomainType, typename RangeType>
class QuantitativeScale : public Scale<DomainType, RangeType> {
 public:
  QuantitativeScale(const JSONLocation& json_loc,
                    QueryRendererContext& ctx,
                    BaseScale& prntBaseScale,
                    const QueryDataType domainDataType,
                    const QueryDataType rangeDataType,
                    const ScaleInterpType interpType = ScaleInterpType::UNDEFINED)
      : Scale<DomainType, RangeType>(json_loc,
                                     ctx,
                                     prntBaseScale,
                                     domainDataType,
                                     rangeDataType)

      , _useClamp(false)
      , _interpType(interpType)
      , _domainValidateFunc(nullptr)
      , _domainConvertFunc(nullptr)
      , _powExponent(1.0f) {
    // Map external scale type to internal quantitative type
    auto scale_type = prntBaseScale.getType();

    switch (scale_type) {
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
    _domainConvertFunc = details::getQuantConvertFunc<DomainType>(scale_type);
  }

  ~QuantitativeScale() override {}

  ConvertFuncT<DomainType> _getDomainConvertFunction() final {
    return _domainConvertFunc;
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

 protected:
  virtual uint8_t _getValidAccumTypeMask() const {
    return (static_cast<uint8_t>(AccumulatorType::DENSITY) |
            static_cast<uint8_t>(AccumulatorType::PCT));
  }

  bool _hasPropertiesChanged() const final { return _hasClampChanged(); }

  ValidateFuncT<DomainType> _getDomainValidateFunction() { return _domainValidateFunc; }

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

  void _updateFromJSONObj(const JSONLocation& json_loc) final {
    // Pull special properties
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
      _domainConvertFunc = details::getQuantConvertFunc<DomainType>(
          this->_prntBaseScale.getType(), _powExponent);
    }

    // Handle clamp updating
    {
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
        _useClamp = (this->_prntBaseScale.getAccumulatorType() == AccumulatorType::DENSITY
                         ? true
                         : false);
      }

      if (prevClamp != _useClamp) {
        _clampChanged = true;
      } else {
        _clampChanged = false;
      }
    }
  }

  void _postDRDataJSONUpdate(const JSONLocation& json_loc) final {
    auto interpType = getScaleInterpTypeFromJSONObj(json_loc);
    if (interpType != ScaleInterpType::UNDEFINED) {
      RUNTIME_EX_ASSERT(
          _validateInterpolator(interpType),
          RapidJSONUtils::createJsonParseError(
              json_loc,
              "Invalid type " + to_string(interpType) + ". " +
                  to_string(this->_prntBaseScale.getType()) +
                  " scales with a range of type " +
                  to_string(this->_prntBaseScale.getRangeDataType()) +
                  " only support the following interpolators: [" +
                  boost::algorithm::join(
                      getScaleInterpTypes(_getSupportedInterpolators()), ", ") +
                  "]"));
    }
    _interpType = interpType;
  }

  uint32_t _getNumValuesForAccumulation() const {
    // null values will be accumulated separately, where appropriate
    // FIXME(scb): allow override here? (base, coerced, override consistency)
    return this->_prntBaseScale.getRangeData(true)->size() + (this->_useNullVal ? 1 : 0);
  }

  bool _hasClampChanged() const { return _clampChanged; }

  void _toJSONInternal(rapidjson::Value& obj,
                       rapidjson::Document::AllocatorType& allocator) const override {
    Scale<DomainType, RangeType>::_toJSONInternal(obj, allocator);
    // TODO(croot): move the "clamp" prop name into a const somewhere.
    obj.AddMember("clamp", _useClamp, allocator);
    if (_quantitativeType == QuantitativeType::kPow) {
      obj.AddMember("exponent", _powExponent, allocator);
    }
  }

  void _modifyBindOptions(BaseScale::BindOptions& opt) final {
    if (opt.useAccum && this->_prntBaseScale.hasAccumulator()) {
      opt.useDomain = false;
      opt.useRange = false;
      opt.useNull = false;
    } else {
      opt.useNull = true;
    }
  }

  void _bindImplementationUniforms(::GfxDriver::GL::GLShader& shader,
                                   const std::string& extraSuffix,
                                   const BaseScale::BindOptions& bindOpt,
                                   const SQLTypeInfo* sql_type_info_ptr) final {
    // uniforms (stays here)
    if (_quantitativeType == QuantitativeType::kPow) {
      shader.setUniformAttribute(
          "uExponent_" + this->_prntBaseScale.getName() + extraSuffix, _powExponent);
    }
  }

  void _bindImplementationSubroutines(
      std::unordered_map<std::string, std::string>& subroutineMap,
      const std::string& extraSuffix,
      const BaseScale::BindOptions& bindOpt) final {
    bool doAccum = bindOpt.useAccum && this->_prntBaseScale.hasAccumulator();
    if (!doAccum) {
      // TODO(croot): cache these name bindings so we're not building up these strings
      // every time.

      std::string transformFunc;
      std::string interpFunc;
      switch (this->_prntBaseScale.getType()) {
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
          THROW_RUNTIME_EX("ScaleType " + to_string(this->_prntBaseScale.getType()) +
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

      // TODO: string_view
      const std::string name = this->_prntBaseScale.getName();
      transformFunc += "_" + name + extraSuffix;
      interpFunc += "_" + name + extraSuffix;

      subroutineMap["quantTransform_" + name + extraSuffix] = transformFunc;
      subroutineMap["quantInterp_" + name + extraSuffix] = interpFunc;
    }
  }

  BaseScale::ScaleShaderType _getShaderType() final {
    return BaseScale::ScaleShaderType::QUANTITATIVE;
  }

  void _modifyShaderTemplate(std::string& source) final {
    std::ostringstream ss;
    ss << _useClamp;
    boost::replace_all(source, "<useClamp>", ss.str());
  }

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

  void _bindAccumulatorColors(::GfxDriver::GL::GLShader& shader,
                              const std::string& attrName) final {
    RUNTIME_EX_ASSERT(this->_prntBaseScale.getRangeDataType() == QueryDataType::COLOR,
                      "Colors are currently the only supported accumulation types.");

    auto data = this->_getRangeVectorData();
    if (this->_useNullVal) {
      data.push_back(this->_nullVal);
    }

    CHECK(static_cast<uint32_t>(data.size()) == _getNumValuesForAccumulation());
    shader.setUniformAttribute(attrName, data, true);
  }
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_QUANTITATIVE_SCALE_H_
