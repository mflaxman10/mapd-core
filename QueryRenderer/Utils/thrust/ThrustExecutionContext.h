#pragma once

#include <boost/noncopyable.hpp>

#include "DataMgr/Allocators/ThrustAllocator.h"

#ifdef HAVE_CUDA
#include "DataMgr/Allocators/thrust/DataMgrAllocationPolicy.h"
#endif

namespace QueryRenderer {

#ifdef HAVE_CUDA
/**
 * @brief Execution context for thrust code. This context currently stores an allocator
 * and a device execution policy instance to be used when running thrust endpoints.
 * Defaults to using a ThrustAllocator and DataMgrAllocationPolicy.
 * @code
 * ThrustExecutionContext<Allocator, DeviceExecutionPolicy>
 * thrust_context(std::move(allocator));
 * ...
 * thrust::sort(thrust_context.device_policy, ...);
 * @endcode
 */
template <typename Allocator = ThrustAllocator,
          typename DeviceExecutionPolicy = Data_Namespace::DataMgrAllocationPolicy>
struct ThrustExecutionContext : private boost::noncopyable {
  ThrustExecutionContext(Allocator&& in_allocator)
      : allocator(std::move(in_allocator)), device_policy(allocator) {}
  ThrustExecutionContext(ThrustExecutionContext<Allocator, DeviceExecutionPolicy>&& other)
      : allocator(std::move(other.allocator)), device_policy(allocator) {}
  Allocator allocator;
  const DeviceExecutionPolicy device_policy;
};
#else
template <typename Allocator = ThrustAllocator>
struct ThrustExecutionContext {
  Allocator allocator;
};
#endif

/**
 * @brief a simple redefine of the context defaults for readability
 */
using DataMgrThrustContext = ThrustExecutionContext<>;  // use template defaults

}  // namespace QueryRenderer
