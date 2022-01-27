#include "ExecuteRenderInterface/RenderQueryUtils/thrust/ThrustGeoImplFactory.h"

#include "ExecuteRenderInterface/RenderQueryUtils/thrust/ThrustLines.h"
#include "ExecuteRenderInterface/RenderQueryUtils/thrust/ThrustPolygons.h"

namespace QueryRenderer {

template <>
std::unique_ptr<LineDataConverterInterface>
ThrustImplFactory::createGeoConverterCuda<LineDataConverterInterface>() {
  return std::make_unique<LineDataConverterImpl<ThrustDeviceSystem::kCuda>>();
}

template <>
std::unique_ptr<PolygonDataConverterInterface>
ThrustImplFactory::createGeoConverterCuda<PolygonDataConverterInterface>() {
  return std::make_unique<PolygonDataConverterImpl<ThrustDeviceSystem::kCuda>>();
}

}  // namespace QueryRenderer
