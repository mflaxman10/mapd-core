#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpExecutorImplFactory.h"
#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpExecutorImplSpecialized.h"
#include "QueryRenderer/Utils/thrust/ThrustExecutionContext.h"

namespace QueryRenderer {

class ThrustOpExecutor {
 public:
  ThrustOpExecutor(DataMgrThrustContext& thrust_context) {
    switch (active_device_system) {
      case ThrustDeviceSystem::kCuda:
#ifdef HAVE_CUDA
        impl_ = ThrustExecutorImplFactory::createXformOpExecutor(
            ThrustDeviceSystem::kCuda, thrust_context);
        break;
#else
        UNREACHABLE();
#endif
      case ThrustDeviceSystem::kTbb:
#ifndef HAVE_CUDA
        impl_ = ThrustExecutorImplFactory::createXformOpExecutor(ThrustDeviceSystem::kTbb,
                                                                 thrust_context);
        break;
#else
        UNREACHABLE();
#endif
    }
  }

  template <typename OpEvaluatorClass, typename... Targs>
  AggDataList executeOp(OpEvaluatorClass& op, Targs&&... Fargs) {
    return impl_->executeOp(op, std::forward<Targs>(Fargs)...);
  }

 private:
  std::unique_ptr<ThrustOpExecutorInterface> impl_;
};

}  // namespace QueryRenderer
