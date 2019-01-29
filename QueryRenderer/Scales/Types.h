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

class BaseScaleDomainRangeData;
using ScaleDomainRangeDataShPtr = std::shared_ptr<BaseScaleDomainRangeData>;

class BaseScale;
using ScaleShPtr = std::shared_ptr<BaseScale>;
using ScaleWkPtr = std::weak_ptr<BaseScale>;

class BaseScaleRef;
using ScaleRefShPtr = std::shared_ptr<BaseScaleRef>;
using ScaleRefWkPtr = std::weak_ptr<BaseScaleRef>;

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
