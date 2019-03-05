#include "Scale.h"
#include "Utils.h"

// Scale type instantiation
#define ENABLE_ORDINAL 1
#define ENABLE_QUANTITATIVE 1
#define ENABLE_QUANTIZE 1
#define ENABLE_THRESHOLD 1

// Domain type instantiation
#define ENABLE_NUMERIC_TYPES 1
#define ENABLE_COLOR_TYPES 1
#define ENABLE_STRING_TYPES 1
#define ENABLE_OTHER_TYPES 1  // bool, shape enum

// Single type: ENABLE_NUMERIC_TYPES 1, all other ENABLE_*_TYPES 0
// set this to 1 which will then only enable UINT for domain and range
#define ENABLE_SINGLE_TYPE 0

#if ENABLE_ORDINAL
#include "OrdinalScale.h"
#endif
#if ENABLE_QUANTITATIVE
#include "QuantitativeScale.h"
#endif
#if ENABLE_QUANTIZE
#include "QuantizeScale.h"
#endif
#if ENABLE_THRESHOLD
#include "ThresholdScale.h"
#endif

#include <GfxDriver/Colors/ColorHCL.h>
#include <GfxDriver/Colors/ColorHSL.h>
#include <GfxDriver/Colors/ColorLAB.h>
#include <GfxDriver/Colors/ColorRGBA.h>
#include <boost/any.hpp>
#include <type_traits>

namespace QueryRenderer {

using ::GfxDriver::ColorHCL;
using ::GfxDriver::ColorHSL;
using ::GfxDriver::ColorLAB;
using ::GfxDriver::ColorRGBA;

namespace {
template <typename DomainType, typename RangeType>
ScaleShPtr createScalePtr(const JSONLocation& json_loc,
                          QueryRendererContext& ctx,
                          const QueryDataType domainType,
                          const QueryDataType rangeType,
                          const std::string& scaleName,
                          const ScaleType scaleType,
                          const ScaleInterpType interpType = ScaleInterpType::UNDEFINED) {
  ScaleShPtr base_scale_ptr =
      std::make_shared<BaseScale>(json_loc, ctx, scaleName, scaleType);
  CHECK(base_scale_ptr);
  std::unique_ptr<ScaleImplBase> scale_impl_ptr;
  switch (scaleType) {
#if ENABLE_QUANTITATIVE
    case ScaleType::LINEAR:
      scale_impl_ptr = std::make_unique<QuantitativeScale<DomainType, RangeType>>(
          json_loc, ctx, *base_scale_ptr.get(), domainType, rangeType, interpType);
      break;

    // log, pow, and sqrt only supported for double domain types
    // TODO: support float?
    // NOTE: DomainType should have been validated before hand (scb:??)
    case ScaleType::LOG:
    case ScaleType::POW:
    case ScaleType::SQRT: {
      // TODO(croot): support float?
      bool isValid = std::is_same<DomainType, double>::value;
      CHECK(isValid);
      scale_impl_ptr = std::make_unique<QuantitativeScale<double, RangeType>>(
          json_loc, ctx, *base_scale_ptr.get(), domainType, rangeType, interpType);
    }
#endif
    break;

    case ScaleType::ORDINAL:
#if ENABLE_ORDINAL
      scale_impl_ptr = std::make_unique<OrdinalScale<DomainType, RangeType>>(
          json_loc, ctx, *base_scale_ptr.get(), domainType, rangeType);
#endif
      break;

    case ScaleType::QUANTIZE:
#if ENABLE_QUANTIZE
      scale_impl_ptr = std::make_unique<QuantizeScale<DomainType, RangeType>>(
          json_loc, ctx, *base_scale_ptr.get(), domainType, rangeType);
#endif
      break;

    case ScaleType::THRESHOLD:
#if ENABLE_THRESHOLD
      scale_impl_ptr = std::make_unique<ThresholdScale<DomainType, RangeType>>(
          json_loc, ctx, *base_scale_ptr.get(), domainType, rangeType);
#endif
      break;

    default:
      THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
          json_loc, "Scale type " + to_string(scaleType) + " is unsupported."));
  }

  CHECK(scale_impl_ptr);
  base_scale_ptr->setScaleImpl(std::move(scale_impl_ptr));

  ScaleDomainRangeDataUqPtr domain_data_ptr =
      std::make_unique<ScaleDomainRangeData<DomainType>>(
          ctx, true, "domain", domainType, false);
  CHECK(domain_data_ptr);
  ScaleDomainRangeDataUqPtr range_data_ptr =
      std::make_unique<ScaleDomainRangeData<RangeType>>(
          ctx, false, "range", rangeType, true);
  CHECK(range_data_ptr);

  // TODO(scb): move ownership to scale_impl_ptr?
  base_scale_ptr->setDomainData(std::move(domain_data_ptr));
  base_scale_ptr->setRangeData(std::move(range_data_ptr));

  base_scale_ptr->updateFromJSONObj(json_loc);

  return base_scale_ptr;
}

template <typename DomainType>
ScaleShPtr createRangeColorScalePtr(const JSONLocation& json_loc,
                                    QueryRendererContext& ctx,
                                    const QueryDataType domainType,
                                    const QueryDataType rangeType,
                                    const std::string& scaleName,
                                    ScaleType scaleType) {
  CHECK(rangeType == QueryDataType::COLOR);
  ::GfxDriver::ColorType colorType;
  ScaleInterpType interpType;
  std::tie(colorType, interpType) = getScaleRangeColorTypeFromJSONObj(json_loc);

  switch (colorType) {
    case ::GfxDriver::ColorType::RGBA:
      return createScalePtr<DomainType, ColorRGBA>(
          json_loc, ctx, domainType, rangeType, scaleName, scaleType, interpType);
    case ::GfxDriver::ColorType::HSL:
      return createScalePtr<DomainType, ColorHSL>(
          json_loc, ctx, domainType, rangeType, scaleName, scaleType, interpType);
    case ::GfxDriver::ColorType::LAB:
      return createScalePtr<DomainType, ColorLAB>(
          json_loc, ctx, domainType, rangeType, scaleName, scaleType, interpType);
    case ::GfxDriver::ColorType::HCL:
      return createScalePtr<DomainType, ColorHCL>(
          json_loc, ctx, domainType, rangeType, scaleName, scaleType, interpType);
    default:
      THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
          json_loc,
          "Unsupported color type: " + std::to_string(static_cast<int>(colorType)) +
              ". Cannot create scale with color range."));
  }
  return nullptr;
}

template <typename DomainType>
ScaleShPtr createRangeSymbolShapeEnumPtr(const JSONLocation& json_loc,
                                         QueryRendererContext& ctx,
                                         const QueryDataType domainType,
                                         const QueryDataType rangeType,
                                         const std::string& scaleName,
                                         ScaleType scaleType) {
  CHECK(rangeType == QueryDataType::SYMBOL_SHAPE_ENUM);
  RUNTIME_EX_ASSERT(
      scaleType == ScaleType::ORDINAL || scaleType == ScaleType::THRESHOLD,
      RapidJSONUtils::createJsonParseError(json_loc,
                                           "Symbol shapes can only be used as the range "
                                           "for ordinal or threshold scales."));
  return createScalePtr<DomainType, unsigned int>(
      json_loc, ctx, domainType, rangeType, scaleName, scaleType);
}

template <typename RangeType>
ScaleShPtr createDomainColorScalePtr(const JSONLocation& json_loc,
                                     QueryRendererContext& ctx,
                                     const QueryDataType domainType,
                                     const QueryDataType rangeType,
                                     const std::string& scaleName,
                                     ScaleType scaleType) {
  CHECK(domainType == QueryDataType::COLOR);
  const auto domain_loc = json_loc.getMember(JSONSchema_v1::Scales::kDomainProp);
  CHECK(domain_loc.isValid() && domain_loc.isArray() && domain_loc.size());

  const auto domain_item_loc = domain_loc[0];
  CHECK(domain_loc.isString());
  auto colorType = ::GfxDriver::getColorTypeFromColorString(domain_loc.getString());
  switch (colorType) {
    case ::GfxDriver::ColorType::RGBA:
      return createScalePtr<ColorRGBA, RangeType>(
          json_loc, ctx, domainType, rangeType, scaleName, scaleType);
    case ::GfxDriver::ColorType::HSL:
      return createScalePtr<ColorHSL, RangeType>(
          json_loc, ctx, domainType, rangeType, scaleName, scaleType);
    case ::GfxDriver::ColorType::LAB:
      return createScalePtr<ColorLAB, RangeType>(
          json_loc, ctx, domainType, rangeType, scaleName, scaleType);
    case ::GfxDriver::ColorType::HCL:
      return createScalePtr<ColorHCL, RangeType>(
          json_loc, ctx, domainType, rangeType, scaleName, scaleType);
    default:
      THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
          domain_item_loc,
          "Unsupported color type: " + std::to_string(static_cast<int>(colorType)) +
              ". Cannot create scale with color range."));
  }
  return nullptr;
}

}  // namespace

ScaleShPtr createScale(const JSONLocation& json_loc,
                       QueryRendererContext& ctx,
                       const std::string& name,
                       ScaleType type) {
  std::string scaleName(name);
  if (!scaleName.length()) {
    scaleName = getScaleNameFromJSONObj(json_loc);
  }

  RUNTIME_EX_ASSERT(scaleName.length() > 0,
                    RapidJSONUtils::createJsonParseError(
                        json_loc, "Scales must have a \"name\" property"));

  ScaleType scaleType(type);
  if (scaleType == ScaleType::UNDEFINED) {
    scaleType = getScaleTypeFromJSONObj(json_loc);
  }

  RUNTIME_EX_ASSERT(scaleType != ScaleType::UNDEFINED,
                    RapidJSONUtils::createJsonParseError(
                        json_loc, "Scale type for \"" + scaleName + "\" is undefined."));

  QueryDataType domainType = getScaleDomainDataTypeFromJSONObj(json_loc, ctx, scaleType);
  QueryDataType rangeType = getScaleRangeDataTypeFromJSONObj(json_loc, ctx, scaleType);

  RUNTIME_EX_ASSERT(
      isScaleDomainCompatible(scaleType, domainType),
      RapidJSONUtils::createJsonParseError(json_loc,
                                           "Domain type " + to_string(domainType) +
                                               " is not supported for a " +
                                               to_string(scaleType) + " scale."));

  RUNTIME_EX_ASSERT(
      isScaleRangeCompatible(scaleType, rangeType),
      RapidJSONUtils::createJsonParseError(json_loc,
                                           "Range type " + to_string(domainType) +
                                               " is not supported for a " +
                                               to_string(scaleType) + " scale."));

  switch (domainType) {
#if ENABLE_NUMERIC_TYPES

    case QueryDataType::UINT:
      switch (rangeType) {
        case QueryDataType::UINT:
          return createScalePtr<unsigned int, unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
#if !ENABLE_SINGLE_TYPE
        case QueryDataType::INT:
          return createScalePtr<unsigned int, int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::FLOAT:
          return createScalePtr<unsigned int, float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::UINT64:
          return createScalePtr<unsigned int, uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT64:
          return createScalePtr<unsigned int, int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::DOUBLE:
          return createScalePtr<unsigned int, double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::COLOR:
          return createRangeColorScalePtr<unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::SYMBOL_SHAPE_ENUM:
          return createRangeSymbolShapeEnumPtr<unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
#endif
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
              json_loc,
              "Range type is unsupported: " +
                  std::to_string(static_cast<int>(rangeType))));
      }
#if !ENABLE_SINGLE_TYPE
    case QueryDataType::INT:
      switch (rangeType) {
        case QueryDataType::UINT:
          return createScalePtr<int, unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT:
          return createScalePtr<int, int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::FLOAT:
          return createScalePtr<int, float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::UINT64:
          return createScalePtr<int, uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT64:
          return createScalePtr<int, int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::DOUBLE:
          return createScalePtr<int, double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::COLOR:
          return createRangeColorScalePtr<int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::SYMBOL_SHAPE_ENUM:
          return createRangeSymbolShapeEnumPtr<int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
              json_loc,
              "Range type is unsupported: " +
                  std::to_string(static_cast<int>(rangeType))));
      }
    case QueryDataType::UINT64:
      switch (rangeType) {
        case QueryDataType::UINT:
          return createScalePtr<uint64_t, unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT:
          return createScalePtr<uint64_t, int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::FLOAT:
          return createScalePtr<uint64_t, float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::UINT64:
          return createScalePtr<uint64_t, uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT64:
          return createScalePtr<uint64_t, int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::DOUBLE:
          return createScalePtr<uint64_t, double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::COLOR:
          return createRangeColorScalePtr<uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::SYMBOL_SHAPE_ENUM:
          return createRangeSymbolShapeEnumPtr<uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
              json_loc,
              "Range type is unsupported: " +
                  std::to_string(static_cast<int>(rangeType))));
      }
    case QueryDataType::INT64:
      switch (rangeType) {
        case QueryDataType::UINT:
          return createScalePtr<int64_t, unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT:
          return createScalePtr<int64_t, int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::FLOAT:
          return createScalePtr<int64_t, float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::UINT64:
          return createScalePtr<int64_t, uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT64:
          return createScalePtr<int64_t, int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::DOUBLE:
          return createScalePtr<int64_t, double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::COLOR:
          return createRangeColorScalePtr<int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::SYMBOL_SHAPE_ENUM:
          return createRangeSymbolShapeEnumPtr<int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
              json_loc,
              "Range type is unsupported: " +
                  std::to_string(static_cast<int>(rangeType))));
      }
    case QueryDataType::FLOAT:
      switch (rangeType) {
        case QueryDataType::UINT:
          return createScalePtr<float, unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT:
          return createScalePtr<float, int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::FLOAT:
          return createScalePtr<float, float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::UINT64:
          return createScalePtr<float, uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT64:
          return createScalePtr<float, int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::DOUBLE:
          return createScalePtr<float, double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::COLOR:
          return createRangeColorScalePtr<float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::SYMBOL_SHAPE_ENUM:
          return createRangeSymbolShapeEnumPtr<float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
              json_loc,
              "Range type is unsupported: " +
                  std::to_string(static_cast<int>(rangeType))));
      }
#endif

    case QueryDataType::DOUBLE:
      switch (rangeType) {
        case QueryDataType::UINT:
          return createScalePtr<double, unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT:
          return createScalePtr<double, int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::FLOAT:
          return createScalePtr<double, float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::UINT64:
          return createScalePtr<double, uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT64:
          return createScalePtr<double, int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::DOUBLE:
          return createScalePtr<double, double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::COLOR:
          return createRangeColorScalePtr<double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::SYMBOL_SHAPE_ENUM:
          return createRangeSymbolShapeEnumPtr<double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
              json_loc,
              "Range type is unsupported: " +
                  std::to_string(static_cast<int>(rangeType))));
      }
#endif

#if ENABLE_COLOR_TYPES
    case QueryDataType::COLOR:
      switch (rangeType) {
        case QueryDataType::UINT:
          return createDomainColorScalePtr<unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT:
          return createDomainColorScalePtr<int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::FLOAT:
          return createDomainColorScalePtr<float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::UINT64:
          return createDomainColorScalePtr<uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT64:
          return createDomainColorScalePtr<int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::DOUBLE:
          return createDomainColorScalePtr<double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::COLOR:
          return createRangeColorScalePtr<ColorRGBA>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::SYMBOL_SHAPE_ENUM:
          RUNTIME_EX_ASSERT(
              scaleType == ScaleType::ORDINAL,
              RapidJSONUtils::createJsonParseError(
                  json_loc,
                  "Symbol shapes can only be used as the range for ordinal scales."));
          return createDomainColorScalePtr<unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
              json_loc,
              "Range type is unsupported: " +
                  std::to_string(static_cast<int>(rangeType))));
      }
#endif
#if ENABLE_STRING_TYPES
    case QueryDataType::STRING:
      switch (rangeType) {
        case QueryDataType::UINT:
          return createScalePtr<std::string, unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT:
          return createScalePtr<std::string, int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::FLOAT:
          return createScalePtr<std::string, float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::UINT64:
          return createScalePtr<std::string, uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT64:
          return createScalePtr<std::string, int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::DOUBLE:
          return createScalePtr<std::string, double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::COLOR:
          return createRangeColorScalePtr<std::string>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::SYMBOL_SHAPE_ENUM:
          return createRangeSymbolShapeEnumPtr<std::string>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
              json_loc,
              "Range type is unsupported: " +
                  std::to_string(static_cast<int>(rangeType))));
      }
#endif
#if ENABLE_OTHER_TYPES
    case QueryDataType::BOOL:
      // NOTE: using unsigned ints for booleans. Doing this shouldn't be too wasteful
      // memory-wise as the domains/ranges of any boolean type scale should be no more
      // than two. Ultimately using unsigned ints for 2 reasons:
      // 1) the inability to get a bool pointer for std::vector<bool>
      //    (i.e. bool* boolptr = &boolvec[0]; // this results in errors)
      // 2) although glsl supports a bool type, setting a uniform boolean array
      //    requires using the glUniform{2|3|4}{f|i|ui}, which means the booleans need
      //    to be stored in 32-bit registers when passed as uniforms
      // TODO(croot): one way to possibly avert doing this is to use a
      // ScaleDomainRangeData class template specialization for booleans
      switch (rangeType) {
        case QueryDataType::UINT:
          return createScalePtr<unsigned int, unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT:
          return createScalePtr<unsigned int, int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::FLOAT:
          return createScalePtr<unsigned int, float>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::UINT64:
          return createScalePtr<unsigned int, uint64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::INT64:
          return createScalePtr<unsigned int, int64_t>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::DOUBLE:
          return createScalePtr<unsigned int, double>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::COLOR:
          return createRangeColorScalePtr<unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        case QueryDataType::SYMBOL_SHAPE_ENUM:
          return createRangeSymbolShapeEnumPtr<unsigned int>(
              json_loc, ctx, domainType, rangeType, scaleName, scaleType);
        default:
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
              json_loc,
              "Range type is unsupported: " +
                  std::to_string(static_cast<int>(rangeType))));
      }
    case QueryDataType::SYMBOL_SHAPE_ENUM:
      THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
          json_loc, "Symbol shapes are not supported as domain values."));
#endif
    default:
      THROW_RUNTIME_EX(
          RapidJSONUtils::createJsonParseError(json_loc, "Domain type is unsupported."));
  }
  CHECK(false);
  return nullptr;
}

}  // namespace QueryRenderer
