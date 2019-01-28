#ifndef QUERYRENDERER_SCALES_THRESHOLD_SCALE_H_
#define QUERYRENDERER_SCALES_THRESHOLD_SCALE_H_

#include "Scale.h"

namespace QueryRenderer {

template <typename DomainType, typename RangeType>
class ThresholdScale : public Scale<DomainType, RangeType> {
 public:
  ThresholdScale(const JSONLocation& json_loc,
                 const QueryRendererContextShPtr& ctx,
                 const QueryDataType domainDataType,
                 const QueryDataType rangeDataType,
                 const std::string& name = "")
      : Scale<DomainType, RangeType>(json_loc,
                                     ctx,
                                     domainDataType,
                                     rangeDataType,
                                     name,
                                     ScaleType::THRESHOLD,
                                     true) {
    updateFromJSONObj(json_loc);
  }

  ~ThresholdScale() {}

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
                                                BaseScale::ScaleShaderType::THRESHOLD);
    return shaderCode;
  }

  bool updateFromJSONObj(const JSONLocation& json_loc) final {
    bool drUpdated, cacheUpdated;
    const auto prevAccumType = this->getAccumulatorType();
    std::tie(drUpdated, cacheUpdated) = this->_updateFromJSONObj(json_loc);
    this->_updateState(json_loc.getPathRef(), cacheUpdated);
    _validateDomainRangeSizes(this->_domainDataPtr->getJSONLocation());

    if (this->hasAccumulator()) {
      // null values will be accumulated separately, where appropriate
      this->_setNumAccumulatorVals(
          this->_rangeDataPtr->size() + (this->_useNullVal ? 1 : 0), prevAccumType);
    }
    return drUpdated;
  }

  operator std::string() const final { return "ThresholdScale" + this->_printInfo(); }

 private:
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

  virtual void _validateDomainRangeSizes(const JSONLocation& json_loc) {
    if (this->_ctx->isReadyForRender(*this)) {
      // Only doing this validation in the case where we're not distributed or we're not
      // in post-vega transform aggregation mode
      // TODO(croot): Find a better way to control when validation and evaulation is
      // performed. This would be better controlled by a proper dataflow DAG
      // representation

      // Threshold scales require N + 1 range elements where domain is of size N
      RUNTIME_EX_ASSERT(
          this->_rangeDataPtr->size() == this->_domainDataPtr->size() + 1,
          RapidJSONUtils::createJsonParseError(
              json_loc,
              "Range length must be exactly 1 greater than domain length for "
              "threshold scale. Num domains: " +
                  std::to_string(this->_domainDataPtr->size()) +
                  ", Num Ranges: " + std::to_string(this->_rangeDataPtr->size()) + "."));
    }
  }
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_THRESHOLD_SCALE_H_
