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

  uint32_t _getNumValuesForAccumulation() const override {
    return this->_prntBaseScale.getRangeData()->size() + (this->_hasNullVal ? 1 : 0);
  }

  // FIXME(scb): Boilerplate + coupling. Should be containable to BaseScale + AccumRender.
  void _bindAccumulatorColors(::GfxDriver::GL::GLShader& shader,
                              const std::string& attrName) final {
    RUNTIME_EX_ASSERT(this->_prntBaseScale.getRangeDataType() == QueryDataType::COLOR,
                      "Colors are currently the only supported accumulation types.");

    // use override if present otherwise base
    auto data = this->_getRangeVectorData();

    if (this->_hasNullVal) {
      data.push_back(this->_nullVal);
    }

    CHECK(static_cast<uint32_t>(data.size()) == _getNumValuesForAccumulation());
    shader.setUniformAttribute(attrName, data, true);
  }
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_QUANTIZE_SCALE_H_
