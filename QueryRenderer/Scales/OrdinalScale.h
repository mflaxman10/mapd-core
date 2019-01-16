#ifndef QUERYRENDERER_SCALES_ORDINAL_SCALE_H_
#define QUERYRENDERER_SCALES_ORDINAL_SCALE_H_

#include "Scale.h"

namespace QueryRenderer {

template <typename DomainType, typename RangeType>
class OrdinalScale : public Scale<DomainType, RangeType> {
 public:
  OrdinalScale(const JSONLocation& json_loc,
               const QueryRendererContextShPtr& ctx,
               const QueryDataType domainDataType,
               const QueryDataType rangeDataType,
               const std::string& name = "")
      : Scale<DomainType, RangeType>(json_loc,
                                     ctx,
                                     domainDataType,
                                     rangeDataType,
                                     name,
                                     ScaleType::ORDINAL,
                                     true,
                                     (static_cast<uint8_t>(AccumulatorType::MIN) |
                                      static_cast<uint8_t>(AccumulatorType::MAX) |
                                      static_cast<uint8_t>(AccumulatorType::BLEND)))
      , _defaultVal() {
    updateFromJSONObj(json_loc);
  }

  ~OrdinalScale() {}

  std::string getRangeDefaultGLSLUniformName() const { return "uDefault_" + this->_name; }

  void bindUniformsToRenderer(::GfxDriver::GL::GLShader* activeShader,
                              std::unordered_map<std::string, std::string>& subroutineMap,
                              const std::string& extraSuffix = "",
                              bool ignoreDomain = false,
                              bool ignoreRange = false,
                              bool ignoreAccumAttrs = false,
                              bool ignoreAccum = false,
                              const SQLTypeInfo* sql_type_info_ptr = nullptr) final {
    if (!ignoreAccum && this->hasAccumulator()) {
      this->_bindUniformsToRenderer(activeShader,
                                    subroutineMap,
                                    extraSuffix,
                                    ignoreDomain,
                                    true,
                                    ignoreAccumAttrs,
                                    ignoreAccum,
                                    false,
                                    sql_type_info_ptr);
    } else {
      this->_bindUniformsToRenderer(activeShader,
                                    subroutineMap,
                                    extraSuffix,
                                    ignoreDomain,
                                    ignoreRange,
                                    ignoreAccumAttrs,
                                    ignoreAccum,
                                    false,
                                    sql_type_info_ptr);

      if (!ignoreRange) {
        activeShader->setUniformAttribute(
            this->getRangeDefaultGLSLUniformName() + extraSuffix, _defaultVal);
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
                                                BaseScale::ScaleShaderType::ORDINAL);

    return shaderCode;
  }

  bool updateFromJSONObj(const JSONLocation& json_loc) final {
    bool drUpdated, cacheUpdated;
    const auto prevAccumType = this->getAccumulatorType();
    std::tie(drUpdated, cacheUpdated) = this->_updateFromJSONObj(json_loc);

    if (!this->_ctx->isJSONCacheUpToDate(_defaultJsonPath, json_loc.getValueRef())) {
      const auto default_loc = json_loc.getMember(JSONSchema_v1::Scales::kDefaultProp);
      if (default_loc.isValid()) {
        const auto itemType =
            RapidJSONUtils::getDataTypeFromJSONObj(default_loc.getValueRef());
        RUNTIME_EX_ASSERT(
            areTypesCompatible(this->_rangePtr.getType(), itemType),
            RapidJSONUtils::getJsonParseErrorStr(
                this->_ctx->getRenderSession(),
                default_loc.getValueRef(),
                "The scale \"" + this->_name + "\" has a type for its \"" +
                    std::string(JSONSchema_v1::Scales::kDefaultProp) + "\" (" +
                    to_string(itemType) + ") that is not the same type as its range (" +
                    to_string(this->_rangePtr.getType()) +
                    "). These types must be equal"));

        _defaultVal = this->_rangePtr.getDataValueFromJSONObj(default_loc);
      } else {
        // set an undefined default
        _defaultVal = RangeType();
      }
    }

    this->_updateState(json_loc.getPathRef(), cacheUpdated);
    _updateDefaultJSONPath(json_loc.getPathRef());

    // add an additional accumulator for "defaults"
    if (this->hasAccumulator()) {
      // null values will be accumulated separately, where appropriate
      this->_setNumAccumulatorVals(
          this->_rangePtr.size() + 1 + (this->_useNullVal ? 1 : 0), prevAccumType);
    }

    return drUpdated;
  }

  std::pair<QueryDataType, std::unordered_map<std::string, boost::any>>
  getRangeTypeUniforms(const std::string& extraSuffix) const {
    auto rtn = Scale<DomainType, RangeType>::getRangeTypeUniforms(extraSuffix);

    rtn.second.emplace(this->getRangeDefaultGLSLUniformName() + extraSuffix, _defaultVal);

    return rtn;
  }

  operator std::string() const final { return "OrdinalScale" + this->_printInfo(); }

 private:
  RangeType _defaultVal;
  rapidjson::Pointer _defaultJsonPath;

  void _updateDefaultJSONPath(const rapidjson::Pointer& objPath) {
    // TODO(croot): expose "default" as a constant somewhere;
    std::string defaultStr = "default";
    _defaultJsonPath = objPath.Append(defaultStr.c_str(), defaultStr.length());
  }

  void bindAccumulatorColors(::GfxDriver::GL::GLShaderShPtr& shaderPtr,
                             const std::string& attrName,
                             bool checkFullSize = true) final {
    RUNTIME_EX_ASSERT(this->_rangePtr.getType() == QueryDataType::COLOR,
                      "Colors are currently the only supported accumulation types.");

    auto overrideData = std::dynamic_pointer_cast<ScaleDomainRangeData<RangeType>>(
        this->_rangeOverrideData);
    auto data =
        (overrideData ? overrideData->getVectorData() : this->_rangePtr.getVectorData());
    data.push_back(_defaultVal);

    // nulls will be last here. The ordinal scale shader accounds for this by doing a
    // and the default val by doing a numDomains_<name> + 1
    if (this->_useNullVal) {
      data.push_back(this->_nullVal);
    }

    CHECK(static_cast<int>(data.size()) == this->getNumAccumulatorValues());
    shaderPtr->setUniformAttribute(attrName, data, checkFullSize);
  }

  void _toJSONInternal(rapidjson::Value& obj,
                       rapidjson::Document::AllocatorType& allocator) const final {
    Scale<DomainType, RangeType>::_toJSONInternal(obj, allocator);
    // TODO(croot): expose "default" as a constant somewhere;
    obj.AddMember(
        "default", RapidJSONUtils::valToJSON(_defaultVal, allocator), allocator);
  }
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_ORDINAL_SCALE_H_
