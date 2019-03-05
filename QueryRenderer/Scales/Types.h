#ifndef QUERYRENDERER_SCALES_TYPES_H_
#define QUERYRENDERER_SCALES_TYPES_H_

#include <functional>
#include <memory>
#include <vector>

namespace QueryRenderer {

enum class ScaleType {
  LINEAR = 0,
  LOG,
  POW,
  SQRT,
  ORDINAL,
  QUANTIZE,
  THRESHOLD,
  UNDEFINED
};
enum class ScaleInterpType {
  InterpolateRgb = 0,
  InterpolateHsl,
  InterpolateHslLong,
  InterpolateLab,
  InterpolateHcl,
  InterpolateHclLong,
  UNDEFINED
};

enum class AccumulatorType : uint8_t {
  MIN = 0x01,
  MAX = 0x02,
  BLEND = 0x04,
  PCT = 0x08,
  DENSITY = 0x10,
  UNDEFINED = DENSITY + 1,
  ALL = 0xFF
};

// Domain / range validity flags
enum class ScaleDRChangedFlags : uint8_t {
  None = 0,
  DomainSize = 1,
  DomainVals = 2,
  Domain = 3,  // DomainSize | DomainVals
  RangeSize = 4,
  RangeVals = 8,
  Range = 12  // RangeSize | RangeVals
};
inline ScaleDRChangedFlags operator&(ScaleDRChangedFlags lhs, ScaleDRChangedFlags rhs) {
  return static_cast<ScaleDRChangedFlags>(static_cast<uint8_t>(lhs) &
                                          static_cast<uint8_t>(rhs));
}
inline ScaleDRChangedFlags operator|(ScaleDRChangedFlags lhs, ScaleDRChangedFlags rhs) {
  return static_cast<ScaleDRChangedFlags>(static_cast<uint8_t>(lhs) |
                                          static_cast<uint8_t>(rhs));
}
inline ScaleDRChangedFlags& operator|=(ScaleDRChangedFlags& lhs,
                                       ScaleDRChangedFlags rhs) {
  lhs = lhs | rhs;
  return lhs;
}

class BaseScaleDomainRangeData;
using ScaleDomainRangeDataUqPtr = std::unique_ptr<BaseScaleDomainRangeData>;
using ScaleDomainRangeDataShPtr = std::shared_ptr<BaseScaleDomainRangeData>;

class BaseScale;
using ScaleShPtr = std::shared_ptr<BaseScale>;
using ScaleWkPtr = std::weak_ptr<BaseScale>;

class BaseScaleRef;
using ScaleRefShPtr = std::shared_ptr<BaseScaleRef>;
using ScaleRefWkPtr = std::weak_ptr<BaseScaleRef>;

class ScaleAccumRender;
using ScaleAccumRenderUqPtr = std::unique_ptr<ScaleAccumRender>;

std::string to_string(const ScaleType scaleType);
std::string to_string(const AccumulatorType accumType);
std::string to_string(const ScaleInterpType interpType);
std::vector<std::string> getScaleInterpTypes(
    const std::vector<ScaleInterpType>& interps = {});

bool isQuantitativeScale(const ScaleType type);

class JSONLocation;

template <typename T>
using ValidateFuncT = std::function<void(const JSONLocation&, const T&)>;

template <typename T>
using ConvertFuncT = std::function<T(const T&)>;

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_TYPES_H_
