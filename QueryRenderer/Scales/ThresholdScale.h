#ifndef QUERYRENDERER_SCALES_THRESHOLD_SCALE_H_
#define QUERYRENDERER_SCALES_THRESHOLD_SCALE_H_

#include "Scale.h"

namespace QueryRenderer {

template <typename DomainType, typename RangeType>
class ThresholdScale : public Scale<DomainType, RangeType> {
 public:
  ThresholdScale(const JSONLocation& json_loc,
                 QueryRendererContext& ctx,
                 BaseScale& prntBaseScale,
                 const QueryDataType domainDataType,
                 const QueryDataType rangeDataType)
      : Scale<DomainType, RangeType>(json_loc,
                                     ctx,
                                     prntBaseScale,
                                     domainDataType,
                                     rangeDataType) {}

  ~ThresholdScale() override {}

 public:
  operator std::string() const final { return "ThresholdScale" + this->_printInfo(); }

 private:
  void _updateFromJSONObj(const JSONLocation& json_loc) final {}

  void _postDRDataJSONUpdate(const JSONLocation& json_loc) {
    // FIXME(scb): allow override here? (base, coerced, override consistency)
    _validateDomainRangeSizes(
        this->_prntBaseScale.getDomainData(true)->getJSONLocation());
  }

  uint32_t _getNumValuesForAccumulation() const {
    return this->_prntBaseScale.getRangeData()->size() + (this->_useNullVal ? 1 : 0);
  }

  void _modifyBindOptions(BaseScale::BindOptions& opt) final {
    if (opt.useAccum && this->_prntBaseScale.hasAccumulator()) {
      opt.useRange = false;
      opt.useNull = true;
    } else {
      opt.useNull = true;
    }
  }

  BaseScale::ScaleShaderType _getShaderType() final {
    return BaseScale::ScaleShaderType::THRESHOLD;
  }

  // FIXME(scb): Boilerplate + coupling. Should be containable to BaseScale + AccumRender.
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

  void _validateDomainRangeSizes(const JSONLocation& json_loc) final {
    if (this->_ctx.isReadyForRender(this->_prntBaseScale)) {
      // Only doing this validation in the case where we're not distributed or we're not
      // in post-vega transform aggregation mode
      // TODO(croot): Find a better way to control when validation and evaluation is
      // performed. This would be better controlled by a proper dataflow DAG
      // representation

      // Threshold scales require N + 1 range elements where domain is of size N

      // FIXME(scb): allow override here? (base, coerced, override consistency)
      auto domain_size = this->_prntBaseScale.getDomainData()->size();
      auto range_size = this->_prntBaseScale.getRangeData()->size();

      RUNTIME_EX_ASSERT(range_size == domain_size + 1,
                        RapidJSONUtils::createJsonParseError(
                            json_loc,
                            "Range length must be exactly 1 greater than domain length "
                            "for threshold scale. Num domains: " +
                                std::to_string(domain_size) +
                                ", Num Ranges: " + std::to_string(range_size) + "."));
    }
  }
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_THRESHOLD_SCALE_H_
