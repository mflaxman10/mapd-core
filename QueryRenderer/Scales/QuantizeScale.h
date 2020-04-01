#ifndef QUERYRENDERER_SCALES_QUANTIZE_SCALE_H_
#define QUERYRENDERER_SCALES_QUANTIZE_SCALE_H_

#include "Scale.h"

namespace QueryRenderer {

template <typename DomainType, typename RangeType>
class QuantizeScale : public Scale<DomainType, RangeType> {
 public:
  QuantizeScale(const JSONLocation& json_loc,
                QueryRendererContext& ctx,
                BaseScale& prntBaseScale,
                const QueryDataType domainDataType,
                const QueryDataType rangeDataType)
      : Scale<DomainType, RangeType>(json_loc,
                                     ctx,
                                     prntBaseScale,
                                     domainDataType,
                                     rangeDataType) {}

  ~QuantizeScale() override {}

 public:
  operator std::string() const final { return "QuantizeScale" + this->_printInfo(); }

 private:
  void _modifyBindOptions(BaseScale::BindOptions& opt) final {
    opt.useNull = true;
    if (opt.useAccum) {
      opt.useRange = false;
    }
  }

  BaseScale::ScaleShaderType _getShaderType() final {
    return BaseScale::ScaleShaderType::kQuantize;
  }

  void _updateFromJSONObj(const JSONLocation& json_loc) final {}

  void _postDRDataJSONUpdate(const JSONLocation& json_loc) override {
    // FIXME(scb): allow override here? (base, coerced, override consistency)
    _validateDomainRangeSizes(
        this->_prntBaseScale.getDomainData(true)->getJSONLocation());
  }

  uint32_t _getNumValuesForAccumulation() const override {
    return this->_prntBaseScale.getRangeData()->size() + (this->_hasNullVal ? 1 : 0);
  }

  // FIXME(scb): Boilerplate + coupling. Should be containable to BaseScale + AccumRender.
  void _bindAccumulatorColors(GfxDriver::Material& material,
                              const std::string& attrName) final {
    RUNTIME_EX_ASSERT(this->_prntBaseScale.getRangeDataType() == QueryDataType::COLOR,
                      "Colors are currently the only supported accumulation types.");

    // use override if present otherwise base
    auto data = this->_getRangeVectorData();

    if (this->_hasNullVal) {
      data.push_back(this->_nullVal);
    }

    CHECK(static_cast<uint32_t>(data.size()) == _getNumValuesForAccumulation());
    material.setUniformAttribute(attrName, data);
  }

  void _validateDomainRangeSizes(const JSONLocation& json_loc) final {
    if (this->_ctx.isReadyForRender(this->_prntBaseScale)) {
      // Only doing this validation in the case where we're not distributed or we're not
      // in post-vega transform aggregation mode
      // TODO(croot): Find a better way to control when validation and evaluation is
      // performed. This would be better controlled by a proper dataflow DAG
      // representation

      // Quantize Scales require a Domain size of exactly 2

      // FIXME(scb): allow override here? (base, coerced, override consistency)
      auto domain_size = this->_prntBaseScale.getDomainData()->size();

      RUNTIME_EX_ASSERT(domain_size == 2,
                        RapidJSONUtils::createJsonParseError(
                            json_loc,
                            "Quantize Scale requires exactly two Domain values (has " +
                                std::to_string(domain_size) + ")"));
    }
  }
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_QUANTIZE_SCALE_H_
