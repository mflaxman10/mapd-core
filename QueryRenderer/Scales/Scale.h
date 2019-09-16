#ifndef QUERYRENDERER_SCALES_SCALE_H_
#define QUERYRENDERER_SCALES_SCALE_H_

#include "BaseScale.h"
#include "ScaleDomainRangeData.h"

#include <GfxDriver/ShaderCompiler/ShaderManager.h>

#include "GfxDriver/Pipeline/Material.h"

namespace QueryRenderer {

// WIP(scb): experimental builder code, do not use yet
#if 0
template <typename T>
class ScaleValueValidator {
  void operator()(const JSONLocation& json_loc, const T& val);
};

template <typename T>
using ScaleValueValidatorUqPtr = std::unique_ptr<ScaleValueValidator<T>>;

template <typename Derived>
class ScaleBuilder {
 public:
  template <typename DomainType, typename RangeType>
  ScaleShPtr<DomainType, RangeType> createScale(const JSONLocation& json_loc,
                                                QueryRendererContext& ctx,
                                                const QueryDataType domainType,
                                                const QueryDataType rangeType,
                                                const std::string& scaleName,
                                                const ScaleType scaleType,
                                                const ScaleInterpType interpType) {
    auto domainDataPtr = std::make_unique<ScaleDomainRangeData<DomainType>>()
    return Derived._createScale<DomainType, RangeType>(
        json_loc, ctx, domainType, rangeType, scaleName, scaleType, interpType);
  }
  template <typename T>
  ConvertFuncT<T> getDomainConvertFunction() {
    return Derived._getDomainConvertFunction<T>();
  }

  template <typename T, ScaleType scaleType>
  ScaleValueValidatorUqPtr<T, scaleType> getDomainValidator() {
    return Derived._getScaleValueValidatorUqPtr<T, scaleType>();
  }
};
#endif

template <typename DomainType, typename RangeType>
class Scale : public ScaleImplBase {
 public:
  Scale(const JSONLocation& json_loc,
        QueryRendererContext& ctx,
        BaseScale& prntBaseScale,
        const QueryDataType domainDataType,
        const QueryDataType rangeDataType)
      : _prntBaseScale(prntBaseScale)
      , _hasNullVal(false)
      , _hasNullChanged(false)
      , _nullVal()
      , _ctx(ctx) {}

  ~Scale() override {}

 protected:
  BaseScale& _prntBaseScale;
  bool _hasNullVal;
  bool _hasNullChanged;
  RangeType _nullVal;
  const QueryRendererContext& _ctx;

  AccumulatorType _getValidAccumTypeMask() const override {
    return AccumulatorType::kAll;
  }

  bool _supportsAccumNulls() const override { return true; }

  virtual ConvertFuncT<DomainType> _getDomainConvertFunction() { return nullptr; }
  virtual ValidateFuncT<DomainType> _getDomainValidateFunction() { return nullptr; }

  // Only used during accumulation rendering - called by derived class (Quantize)
  std::vector<RangeType> _getRangeVectorData() {
    auto overrideData = std::dynamic_pointer_cast<ScaleDomainRangeData<RangeType>>(
        _prntBaseScale._rangeOverrideData);

    return overrideData ? overrideData->getVectorData()
                        : _getTypedRangeData()->getVectorData();
  }

  void _validateDomainRangeSizes(const JSONLocation&) override {
    // Only implemented by ThresholdScale
    // no-op everywhere else
  }

  // TODO(scb): There are currently only two properties we flag here "hasNullVal" and
  // QuantitativeScale's clamp. Changing these values invalidates the shader, causing
  // a rebuild. The current ad-hoc flag system works for now, but as we get more scales
  // and they become more complex, we're going to want a more robust system.
  bool _havePropertiesChanged() const override { return _hasNullChanged; }

  ScaleDRChangedFlags _updateDRDataFromJSONObj(const JSONLocation& json_loc) final {
    ScaleDRChangedFlags flags(ScaleDRChangedFlags::kNone);
    flags |= _getTypedDomainData()->initializeFromJSONObj(
        json_loc, _prntBaseScale.getType(), _getDomainValidateFunction());

    // FIXME(scb): Add remaining code path for range validation (nothing needs it yet)
    flags |= _getTypedRangeData()->initializeFromJSONObj(
        json_loc, _prntBaseScale.getType(), nullptr);
    return flags;
  }

  void _initNullValueFromJSONObj(const JSONLocation& json_loc) override {
    // TODO(scb): use boost::/std:: Optional for null value and remove bool flag
    const auto nullval_loc = json_loc.getMember(JSONSchema_v1::Scales::kNullValueProp);
    bool origHasNull = _hasNullVal;
    if (nullval_loc.isValid()) {
      const auto itemType = RapidJSONUtils::getDataTypeFromJSONObj(nullval_loc);
      RUNTIME_EX_ASSERT(
          areTypesCompatible(_prntBaseScale.getRangeDataType(), itemType),
          RapidJSONUtils::createJsonParseError(
              nullval_loc,
              "The scale \"" + _prntBaseScale.getName() + "\" has a range of type " +
                  to_string(_prntBaseScale.getRangeDataType()) +
                  " which is not compatible with a \"" +
                  std::string(JSONSchema_v1::Scales::kNullValueProp) + "\" of type " +
                  to_string(itemType) + "."));

      _nullVal = _getTypedRangeData()->getDataValueFromJSONObj(nullval_loc);
      _hasNullVal = true;
    } else {
      _nullVal = RangeType();
      _hasNullVal = false;
    }
    _hasNullChanged = (origHasNull != _hasNullVal);
  }

  bool _hasNullValue() const override { return _hasNullVal; }

  // Derived classes must call Scale::_bindUniforms() if they override this method
  void _bindUniforms(GfxDriver::Material& material,
                     const std::string& extraSuffix,
                     const BaseScale::BindOptions& bindOpt,
                     const SQLTypeInfo* sqlTypeInfoPtr) override {
    const auto domainValConvert = _getDomainConvertFunction();

    const bool isPctAccum = _prntBaseScale.getAccumulatorType() == AccumulatorType::kPct;
    if (bindOpt.useDomain && (!isPctAccum || !bindOpt.useAccum)) {
      // call appropriate _bindDomainUniforms
      auto overridePtr = _prntBaseScale._domainOverrideData.dataPtr.get();
      if (overridePtr) {
        // NOTE: an overridePtr should only be set when strings are used in the domain
        // and accumulation rendering is activated. So there's no need to do any value
        // conversion
        CHECK(!domainValConvert);

        // TODO(scb): replace dynamic_cast<> with type_index lookup (scalemanager)
        if (auto uintDomain =
                dynamic_cast<ScaleDomainRangeData<unsigned int>*>(overridePtr)) {
          _bindDomainUniforms(
              material, extraSuffix, uintDomain->getVectorDataRef(), sqlTypeInfoPtr);
        } else if (auto intDomain =
                       dynamic_cast<ScaleDomainRangeData<int>*>(overridePtr)) {
          _bindDomainUniforms(
              material, extraSuffix, intDomain->getVectorDataRef(), sqlTypeInfoPtr);
        } else if (auto floatDomain =
                       dynamic_cast<ScaleDomainRangeData<float>*>(overridePtr)) {
          _bindDomainUniforms(
              material, extraSuffix, floatDomain->getVectorDataRef(), sqlTypeInfoPtr);
        } else if (auto doubleDomain =
                       dynamic_cast<ScaleDomainRangeData<double>*>(overridePtr)) {
          _bindDomainUniforms(
              material, extraSuffix, doubleDomain->getVectorDataRef(), sqlTypeInfoPtr);
        } else {
          THROW_RUNTIME_EX("Override domain type " + to_string(overridePtr->getType()) +
                           " not supported.");
        }
      } else {
        _bindDomainUniforms(material,
                            extraSuffix,
                            domainValConvert
                                ? _getTypedDomainData()->getVectorData(domainValConvert)
                                : _getTypedDomainData()->getVectorDataRef(),
                            sqlTypeInfoPtr);
      }
    }

    // Only true if NOT accumulating and NOT coerced
    if (bindOpt.useRange) {
      if (_prntBaseScale._rangeOverrideData) {
        auto overrideData = std::dynamic_pointer_cast<ScaleDomainRangeData<RangeType>>(
            _prntBaseScale._rangeOverrideData);
        CHECK(overrideData);
        material.setUniformAttribute(
            _prntBaseScale.getRangeGLSLUniformName() + extraSuffix,
            overrideData->getVectorDataRef());
      } else {
        material.setUniformAttribute(
            _prntBaseScale.getRangeGLSLUniformName() + extraSuffix,
            _getTypedRangeData()->getVectorDataRef());
      }

      if (_hasNullVal) {
        material.setUniformAttribute(
            "nullRangeVal_" + _prntBaseScale.getName() + extraSuffix, _nullVal);
      }
    }
  }

  ::GfxDriver::ColorType _getRangeColorType() const final {
    return _getRangeColorTypeInternal();
  }

  BaseScale::RangeTypeUniforms _getRangeTypeUniforms(
      const std::string& extraSuffix) const override {
    BaseScale::RangeTypeUniforms rtn(_prntBaseScale.getRangeDataType(),
                                     std::unordered_map<std::string, boost::any>());

    if (_hasNullVal) {
      rtn.second.emplace("nullRangeVal_" + _prntBaseScale.getName() + extraSuffix,
                         _nullVal);
    }

    return rtn;
  }

  // FIXME(scb): External entry point needs to move to BaseScale?
  void _toJSONInternal(rapidjson::Value& obj,
                       rapidjson::Document::AllocatorType& allocator) const override {
    if (_hasNullVal) {  // TODO(scb): can this all just go in BaseScale?
      // TODO(croot): expose "nullValue" as a constant somewhere;
      obj.AddMember(
          "nullValue", RapidJSONUtils::valToJSON(_nullVal, allocator), allocator);
    }
  }

  std::string _printInfo() const {
    return "<" + std::string(typeid(DomainType).name()) + ", " +
           std::string(typeid(RangeType).name()) + ">" + _prntBaseScale._printInfo();
  }

  ScaleDomainRangeData<DomainType>* _getTypedDomainData() {
    CHECK(_prntBaseScale.getDomainData());
    return dynamic_cast<ScaleDomainRangeData<DomainType>*>(
        _prntBaseScale._domainDataPtr.get());
  }
  ScaleDomainRangeData<RangeType>* _getTypedRangeData() {
    CHECK(_prntBaseScale.getRangeData());
    return dynamic_cast<ScaleDomainRangeData<RangeType>*>(
        _prntBaseScale._rangeDataPtr.get());
  }

 private:
  void _setParentBaseScale(BaseScale& prnt) { _prntBaseScale = prnt; }

  void _getDomainTypeUniformsInternal(BaseScale::DomainTypeUniforms& uniform_data,
                                      const std::string& extra_suffix,
                                      const SQLTypeInfo* sql_type_info_ptr) const final {
    if (!sql_type_info_ptr) {
      using OutputBufferType =
          typename TypeToQueryDataTypeSelector<DomainType>::BufferType;
      CHECK_EQ(uniform_data.second.size(), 0u);
      uniform_data.first =
          TypeToQueryDataTypeSelector<OutputBufferType>::getQueryDataType();
      if (_hasNullVal) {
        uniform_data.second.emplace(_prntBaseScale._getNullGLSLAttrName(extra_suffix),
                                    getNullValue<OutputBufferType>());
      }
    }
  }

  template <typename T = RangeType,
            typename std::enable_if_t<::GfxDriver::is_color<T>::value>* = nullptr>
  ::GfxDriver::ColorType _getRangeColorTypeInternal() const {
    return ::GfxDriver::getColorType<T>();
  }

  template <typename T = RangeType,
            typename std::enable_if_t<std::is_arithmetic<T>::value>* = nullptr>
  ::GfxDriver::ColorType _getRangeColorTypeInternal() const {
    THROW_RUNTIME_EX(std::string(*this) + " The range values are not color types.");
    return ::GfxDriver::ColorType::RGBA;
  }

  // Specialization for non-color types
  template <typename T = DomainType,
            typename std::enable_if_t<std::is_arithmetic<T>::value ||
                                      std::is_same<T, std::string>::value>* = nullptr>
  void _bindDomainUniforms(GfxDriver::Material& material,
                           const std::string& extraSuffix,
                           const std::vector<T>& domain,
                           const SQLTypeInfo* sql_type_info_ptr) {
    material.setUniformAttribute(_prntBaseScale.getDomainGLSLUniformName() + extraSuffix,
                                 domain);
    if (_hasNullVal) {
      using OutputBufferType = typename TypeToQueryDataTypeSelector<T>::BufferType;
      material.setUniformAttribute(
          _prntBaseScale._getNullGLSLAttrName(extraSuffix),
          sql_type_info_ptr
              ? getNullValueFromTypeInfo<OutputBufferType>(*sql_type_info_ptr)
              : getNullValue<OutputBufferType>());
    }
  }

  template <typename T = DomainType, ::GfxDriver::EnableIfColorType<T>* = nullptr>
  void _bindDomainUniforms(GfxDriver::Material& material,
                           const std::string& extraSuffix,
                           const std::vector<T>& domain,
                           const SQLTypeInfo* sql_type_info_ptr) {
    RUNTIME_EX_ASSERT(_hasNullVal, "NULL values not yet supported for colors.");
    material.setUniformAttribute(_prntBaseScale.getDomainGLSLUniformName() + extraSuffix,
                                 domain);
  }

  virtual operator std::string() const = 0;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_SCALE_H_
