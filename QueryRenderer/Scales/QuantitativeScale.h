#ifndef QUERYRENDERER_SCALES_QUANTITATIVE_SCALE_H_
#define QUERYRENDERER_SCALES_QUANTITATIVE_SCALE_H_

#include "Scale.h"

#include <boost/algorithm/string/join.hpp>
#include <cfenv>

namespace QueryRenderer {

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
      , _interpType(interpType) {}

  virtual ~QuantitativeScale() {}

  bool hasPropertiesChanged() const final { return hasClampChanged(); }
  bool hasClampChanged() const { return _clampChanged; }

  void _bindQuantitativeUniformsToRenderer(
      ::GfxDriver::GL::GLShader* activeShader,
      std::unordered_map<std::string, std::string>& subroutineMap,
      const std::string& extraSuffix,
      bool ignoreDomain,
      bool ignoreRange,
      const bool ignoreAccumAttrs,
      const bool ignoreAccum,
      const SQLTypeInfo* sql_type_info_ptr,
      std::function<DomainType(const DomainType&)> domainValConvert) {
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
                                  domainValConvert);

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
    }
  }

  virtual void bindUniformsToRenderer(
      ::GfxDriver::GL::GLShader* activeShader,
      std::unordered_map<std::string, std::string>& subroutineMap,
      const std::string& extraSuffix = "",
      bool ignoreDomain = false,
      bool ignoreRange = false,
      bool ignoreAccumAttrs = false,
      bool ignoreAccum = false,
      const SQLTypeInfo* sql_type_info_ptr = nullptr) {
    _bindQuantitativeUniformsToRenderer(activeShader,
                                        subroutineMap,
                                        extraSuffix,
                                        ignoreDomain,
                                        ignoreRange,
                                        ignoreAccumAttrs,
                                        ignoreAccum,
                                        sql_type_info_ptr,
                                        nullptr);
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

  bool _updateQuantitativeFromJSONObj(
      const JSONLocation& json_loc,
      std::function<void(const JSONLocation&, const DomainType&)> domainValidateFunc =
          nullptr) {
    bool drUpdated, cacheUpdated;
    const auto prevAccumType = this->getAccumulatorType();
    std::tie(drUpdated, cacheUpdated) =
        this->_updateFromJSONObj(json_loc, domainValidateFunc);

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
      this->_setNumAccumulatorVals(this->_rangePtr.size() + (this->_useNullVal ? 1 : 0),
                                   prevAccumType);
    }

    this->_updateState(json_loc.getPathRef(), cacheUpdated);

    return drUpdated;
  }

  virtual void _toJSONInternal(rapidjson::Value& obj,
                               rapidjson::Document::AllocatorType& allocator) const {
    Scale<DomainType, RangeType>::_toJSONInternal(obj, allocator);
    // TODO(croot): move the "clamp" prop name into a const somewhere.
    obj.AddMember("clamp", _useClamp, allocator);
  }

 private:
  bool _useClamp;
  ScaleInterpType _interpType;
  bool _clampChanged;

  bool _validateInterpolator(const ScaleInterpType interpType) {
    auto interps = _getSupportedInterpolators();
    for (auto& interp : interps) {
      if (interp == interpType) {
        return true;
      }
    }
    return false;
  }

  template <typename Q = RangeType,
            typename std::enable_if<std::is_arithmetic<Q>::value>::type* = nullptr>
  std::vector<ScaleInterpType> _getSupportedInterpolators() const {
    return {};
  }

  template <typename Q = RangeType,
            typename std::enable_if<::GfxDriver::Colors::is_specific_color<
                Q,
                ::GfxDriver::Colors::ColorRGBA>::value>::type* = nullptr>
  std::vector<ScaleInterpType> _getSupportedInterpolators() const {
    return {ScaleInterpType::InterpolateRgb};
  }

  template <typename Q = RangeType,
            typename std::enable_if<::GfxDriver::Colors::is_specific_color<
                Q,
                ::GfxDriver::Colors::ColorHSL>::value>::type* = nullptr>
  std::vector<ScaleInterpType> _getSupportedInterpolators() const {
    return {ScaleInterpType::InterpolateHsl, ScaleInterpType::InterpolateHslLong};
  }

  template <typename Q = RangeType,
            typename std::enable_if<::GfxDriver::Colors::is_specific_color<
                Q,
                ::GfxDriver::Colors::ColorLAB>::value>::type* = nullptr>
  std::vector<ScaleInterpType> _getSupportedInterpolators() const {
    return {ScaleInterpType::InterpolateLab};
  }

  template <typename Q = RangeType,
            typename std::enable_if<::GfxDriver::Colors::is_specific_color<
                Q,
                ::GfxDriver::Colors::ColorHCL>::value>::type* = nullptr>
  std::vector<ScaleInterpType> _getSupportedInterpolators() const {
    return {ScaleInterpType::InterpolateHcl, ScaleInterpType::InterpolateHclLong};
  }

  void bindAccumulatorColors(::GfxDriver::GL::GLShaderShPtr& shaderPtr,
                             const std::string& attrName,
                             bool checkFullSize = true) final {
    RUNTIME_EX_ASSERT(
        this->_rangePtr.getType() == QueryDataType::COLOR,
        "Colors are currently the only supported accumulation range types.");

    auto overrideData = std::dynamic_pointer_cast<ScaleDomainRangeData<RangeType>>(
        this->_rangeOverrideData);
    auto data =
        (overrideData ? overrideData->getVectorData() : this->_rangePtr.getVectorData());
    if (this->_useNullVal) {
      data.push_back(this->_nullVal);
    }

    CHECK(static_cast<int>(data.size()) == this->getNumAccumulatorValues());
    shaderPtr->setUniformAttribute(attrName, data, checkFullSize);
  }
};

template <typename DomainType, typename RangeType>
class LinearScale : public QuantitativeScale<DomainType, RangeType> {
 public:
  LinearScale(const JSONLocation& json_loc,
              const QueryRendererContextShPtr& ctx,
              const QueryDataType domainDataType,
              const QueryDataType rangeDataType,
              const std::string& name = "",
              const ScaleInterpType interpType = ScaleInterpType::UNDEFINED)
      : QuantitativeScale<DomainType, RangeType>(json_loc,
                                                 ctx,
                                                 domainDataType,
                                                 rangeDataType,
                                                 name,
                                                 ScaleType::LINEAR,
                                                 interpType) {
    updateFromJSONObj(json_loc);
  }

  ~LinearScale() {}

  bool updateFromJSONObj(const JSONLocation& json_loc) final {
    return this->_updateQuantitativeFromJSONObj(json_loc);
  }

  operator std::string() const final { return "LinearScale" + this->_printInfo(); }
};

template <typename DomainType, typename RangeType>
class LogScale : public QuantitativeScale<DomainType, RangeType> {
 public:
  LogScale(const JSONLocation& json_loc,
           const QueryRendererContextShPtr& ctx,
           const QueryDataType domainDataType,
           const QueryDataType rangeDataType,
           const std::string& name = "",
           const ScaleInterpType interpType = ScaleInterpType::UNDEFINED)
      : QuantitativeScale<DomainType, RangeType>(json_loc,
                                                 ctx,
                                                 domainDataType,
                                                 rangeDataType,
                                                 name,
                                                 ScaleType::LOG,
                                                 interpType) {
    updateFromJSONObj(json_loc);
  }

  ~LogScale() {}

  void bindUniformsToRenderer(::GfxDriver::GL::GLShader* activeShader,
                              std::unordered_map<std::string, std::string>& subroutineMap,
                              const std::string& extraSuffix = "",
                              bool ignoreDomain = false,
                              bool ignoreRange = false,
                              bool ignoreAccumAttrs = false,
                              bool ignoreAccum = false,
                              const SQLTypeInfo* sql_type_info_ptr = nullptr) final {
    this->_bindQuantitativeUniformsToRenderer(activeShader,
                                              subroutineMap,
                                              extraSuffix,
                                              ignoreDomain,
                                              ignoreRange,
                                              ignoreAccumAttrs,
                                              ignoreAccum,
                                              sql_type_info_ptr,
                                              logFunc);
  }

  bool updateFromJSONObj(const JSONLocation& json_loc) final {
    return this->_updateQuantitativeFromJSONObj(json_loc, validateLogFunc);
  }

  operator std::string() const final { return "LogScale" + this->_printInfo(); }

 private:
  static void validateLogFunc(const JSONLocation& json_loc, const DomainType& val) {
    RUNTIME_EX_ASSERT(val > 0,
                      RapidJSONUtils::createJsonParseError(
                          json_loc,
                          std::to_string(val) +
                              " is <= 0. Log scales only work with positive values."));
  }

  static DomainType logFunc(const DomainType& val) { return std::log(val); }
};

template <typename DomainType, typename RangeType>
class PowScale : public QuantitativeScale<DomainType, RangeType> {
 public:
  PowScale(const JSONLocation& json_loc,
           const QueryRendererContextShPtr& ctx,
           const QueryDataType domainDataType,
           const QueryDataType rangeDataType,
           const std::string& name = "",
           const ScaleInterpType interpType = ScaleInterpType::UNDEFINED)
      : QuantitativeScale<DomainType, RangeType>(json_loc,
                                                 ctx,
                                                 domainDataType,
                                                 rangeDataType,
                                                 name,
                                                 ScaleType::POW,
                                                 interpType)
      , _exponent(1.0) {
    updateFromJSONObj(json_loc);
  }

  ~PowScale() {}

  void bindUniformsToRenderer(::GfxDriver::GL::GLShader* activeShader,
                              std::unordered_map<std::string, std::string>& subroutineMap,
                              const std::string& extraSuffix = "",
                              bool ignoreDomain = false,
                              bool ignoreRange = false,
                              bool ignoreAccumAttrs = false,
                              bool ignoreAccum = false,
                              const SQLTypeInfo* sql_type_info_ptr = nullptr) final {
    this->_bindQuantitativeUniformsToRenderer(
        activeShader,
        subroutineMap,
        extraSuffix,
        ignoreDomain,
        ignoreRange,
        ignoreAccumAttrs,
        ignoreAccum,
        sql_type_info_ptr,
        std::bind(powFunc, std::placeholders::_1, _exponent));

    if (this->hasAccumulator() == ignoreAccum) {
      activeShader->setUniformAttribute("uExponent_" + this->_name + extraSuffix,
                                        _exponent);
    }
  }

  bool updateFromJSONObj(const JSONLocation& json_loc) final {
    if (!this->_ctx->isJSONCacheUpToDate(this->_jsonPath, json_loc)) {
      const auto exp_loc = json_loc.getMember(JSONSchema_v1::Scales::kExponentProp);
      if (exp_loc.isValid()) {
        RUNTIME_EX_ASSERT(exp_loc.isNumber(),
                          RapidJSONUtils::createJsonParseError(
                              exp_loc, "Expecting a number for pow scales."));

        _exponent = RapidJSONUtils::getNumValFromJSONObj<float>(exp_loc);
      } else {
        // TODO(croot): set a const default for _exponent somewhere
        _exponent = DomainType(1);
      }
    }

    return this->_updateQuantitativeFromJSONObj(
        json_loc,
        std::bind(
            validatePowFunc, std::placeholders::_1, std::placeholders::_2, _exponent));
  }

  operator std::string() const final { return "PowScale" + this->_printInfo(); }

 private:
  // TODO(croot): should this be any type? Right now, it seems we can only do
  // a pow() of a float in glsl. That, and because of polymorphism issues when
  // there's a ScaleRef() object doing type coercion, it's easist to just
  // keep this as a float.
  float _exponent;

  static void validatePowFunc(const JSONLocation& json_loc,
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

  static DomainType powFunc(const DomainType& val, const float exponent) {
    return std::pow(val, exponent);
  }

  void _toJSONInternal(rapidjson::Value& obj,
                       rapidjson::Document::AllocatorType& allocator) const final {
    QuantitativeScale<DomainType, RangeType>::_toJSONInternal(obj, allocator);
    // TODO(croot): move the "exponent" prop name into a const somewhere.
    obj.AddMember("exponent", _exponent, allocator);
  }
};

template <typename DomainType, typename RangeType>
class SqrtScale : public QuantitativeScale<DomainType, RangeType> {
 public:
  SqrtScale(const JSONLocation& json_loc,
            const QueryRendererContextShPtr& ctx,
            const QueryDataType domainDataType,
            const QueryDataType rangeDataType,
            const std::string& name = "",
            const ScaleInterpType interpType = ScaleInterpType::UNDEFINED)
      : QuantitativeScale<DomainType, RangeType>(json_loc,
                                                 ctx,
                                                 domainDataType,
                                                 rangeDataType,
                                                 name,
                                                 ScaleType::SQRT,
                                                 interpType) {
    updateFromJSONObj(json_loc);
  }

  ~SqrtScale() {}

  void bindUniformsToRenderer(::GfxDriver::GL::GLShader* activeShader,
                              std::unordered_map<std::string, std::string>& subroutineMap,
                              const std::string& extraSuffix = "",
                              bool ignoreDomain = false,
                              bool ignoreRange = false,
                              bool ignoreAccumAttrs = false,
                              bool ignoreAccum = false,
                              const SQLTypeInfo* sql_type_info_ptr = nullptr) final {
    this->_bindQuantitativeUniformsToRenderer(activeShader,
                                              subroutineMap,
                                              extraSuffix,
                                              ignoreDomain,
                                              ignoreRange,
                                              ignoreAccumAttrs,
                                              ignoreAccum,
                                              sql_type_info_ptr,
                                              sqrtFunc);
  }

  bool updateFromJSONObj(const JSONLocation& json_loc) final {
    return this->_updateQuantitativeFromJSONObj(json_loc, sqrtValidateFunc);
  }

  operator std::string() const final { return "SqrtScale" + this->_printInfo(); }

 private:
  static void sqrtValidateFunc(const JSONLocation& json_loc, const DomainType& val) {
    RUNTIME_EX_ASSERT(
        val >= 0,
        RapidJSONUtils::createJsonParseError(
            json_loc,
            std::to_string(val) + " is < 0. sqrt scales only work with positive values"));
  }

  static DomainType sqrtFunc(const DomainType& val) { return std::sqrt(val); }
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_QUANTITATIVE_SCALE_H_
