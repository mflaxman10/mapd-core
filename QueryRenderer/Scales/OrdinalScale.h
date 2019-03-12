#ifndef QUERYRENDERER_SCALES_ORDINAL_SCALE_H_
#define QUERYRENDERER_SCALES_ORDINAL_SCALE_H_

#include "Scale.h"
#include "ScaleAccumRender.h"

namespace QueryRenderer {

template <typename DomainType, typename RangeType>
class OrdinalScale : public Scale<DomainType, RangeType> {
 public:
  OrdinalScale(const JSONLocation& json_loc,
               QueryRendererContext& ctx,
               BaseScale& prntBaseScale,
               const QueryDataType domainDataType,
               const QueryDataType rangeDataType)
      : Scale<DomainType, RangeType>(json_loc,
                                     ctx,
                                     prntBaseScale,
                                     domainDataType,
                                     rangeDataType)
      , _defaultRangeVal() {}

  ~OrdinalScale() override {}

  operator std::string() const final { return "OrdinalScale" + this->_printInfo(); }

 protected:
  AccumulatorType _getValidAccumTypeMask() const final {
    return (AccumulatorType::kMin | AccumulatorType::kMax | AccumulatorType::kBlend);
  }

  BaseScale::RangeTypeUniforms _getRangeTypeUniforms(
      const std::string& extraSuffix) const final {
    auto rtn = Scale<DomainType, RangeType>::_getRangeTypeUniforms(extraSuffix);

    rtn.second.emplace(_getRangeDefaultGLSLUniformName() + extraSuffix, _defaultRangeVal);

    return rtn;
  }

 private:
  RangeType _defaultRangeVal;
  rapidjson::Pointer _rangeDefaultPropJsonPath;

  std::string _getRangeDefaultGLSLUniformName() const {
    return "uDefault_" + this->_prntBaseScale.getName();
  }

  void _updateFromJSONObj(const JSONLocation& json_loc) final {
    const auto default_loc = json_loc.getMember(JSONSchema_v1::Scales::kDefaultProp);
    if (default_loc.isValid()) {
      const auto itemType = RapidJSONUtils::getDataTypeFromJSONObj(default_loc);
      RUNTIME_EX_ASSERT(
          areTypesCompatible(this->_prntBaseScale.getRangeDataType(), itemType),
          RapidJSONUtils::createJsonParseError(
              default_loc,
              "The scale \"" + this->_prntBaseScale.getName() +
                  "\" has a type for its \"" +
                  std::string(JSONSchema_v1::Scales::kDefaultProp) + "\" (" +
                  to_string(itemType) + ") that is not the same type as its range (" +
                  to_string(this->_prntBaseScale.getRangeDataType()) +
                  "). These types must be equal"));

      _defaultRangeVal = this->_getTypedRangeData()->getDataValueFromJSONObj(default_loc);
    } else {
      // set an undefined default
      _defaultRangeVal = RangeType();
    }
    _updateRangeDefaultPropJSONPath(json_loc.getPathRef());
  }

  uint32_t _getNumValuesForAccumulation() const override {
    // null values will be accumulated separately, where appropriate
    // TODO(scb): use rangedata override??
    return this->_prntBaseScale.getRangeData(true)->size() + 1 +
           (this->_hasNullVal ? 1 : 0);
  }

  //
  // Uniform binding
  //
  void _modifyBindOptions(BaseScale::BindOptions& opt) final {
    opt.useNull = true;
    if (opt.useAccum) {
      opt.useRange = false;
    }
  }

  BaseScale::ScaleShaderType _getShaderType() final {
    return BaseScale::ScaleShaderType::kOrdinal;
  }

  void _bindUniforms(::GfxDriver::GL::GLShader& shader,
                     const std::string& extraSuffix,
                     const BaseScale::BindOptions& bindOpt,
                     const SQLTypeInfo* sqlTypeInfoPtr) final {
    Scale<DomainType, RangeType>::_bindUniforms(
        shader, extraSuffix, bindOpt, sqlTypeInfoPtr);
    if (bindOpt.useRange) {
      shader.setUniformAttribute(_getRangeDefaultGLSLUniformName() + extraSuffix,
                                 _defaultRangeVal);
    }
  }

  // FIXME(scb): Boilerplate + coupling. Should be containable to BaseScale + AccumRender.
  void _bindAccumulatorColors(::GfxDriver::GL::GLShader& shader,
                              const std::string& attrName) final {
    RUNTIME_EX_ASSERT(this->_prntBaseScale.getRangeDataType() == QueryDataType::COLOR,
                      "Colors are currently the only supported accumulation types.");

    auto data = this->_getRangeVectorData();
    data.push_back(_defaultRangeVal);

    // nulls will be last here. The ordinal scale shader accounts for this by doing a
    // and the default val by doing a numDomains_<name> + 1
    if (this->_hasNullVal) {
      data.push_back(this->_nullVal);
    }

    CHECK(static_cast<uint32_t>(data.size()) == this->_getNumValuesForAccumulation());
    shader.setUniformAttribute(attrName, data, true);
  }

  //
  // JSON parse / serialization
  //
  void _updateRangeDefaultPropJSONPath(const rapidjson::Pointer& objPath) {
    // TODO(croot): expose "default" as a constant somewhere;
    std::string defaultStr = "default";
    _rangeDefaultPropJsonPath = objPath.Append(defaultStr.c_str(), defaultStr.length());
  }

  void _toJSONInternal(rapidjson::Value& obj,
                       rapidjson::Document::AllocatorType& allocator) const final {
    Scale<DomainType, RangeType>::_toJSONInternal(obj, allocator);
    // TODO(croot): expose "default" as a constant somewhere;
    obj.AddMember(
        "default", RapidJSONUtils::valToJSON(_defaultRangeVal, allocator), allocator);
  }
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_ORDINAL_SCALE_H_
