#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpExecutorImplFactory.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpExecutorImplSpecialized.h"

namespace QueryRenderer {

std::unique_ptr<ThrustOpExecutorInterface>
ThrustExecutorImplFactory::createXformOpExecutorCuda(
    DataMgrThrustContext& thrust_context) {
  return std::make_unique<ThrustOpExecutorImpl<ThrustDeviceSystem::kCuda>>(
      thrust_context);
}

}  // namespace QueryRenderer
