#pragma once

#include <cstdint>
#include <optional>
#include <ostream>
#include <string>
#include <vector>

#include <boost/noncopyable.hpp>

#include "GfxDriver/Resources/Resource.h"
#include "GfxDriver/Resources/Types.h"

namespace gfx {

// There is no device limit available for this, so just pick a
// reasonably high number
static constexpr uint32_t kQueryPoolMaxSize = 512;

// Always use 64-bit timestamps as 32-bit isn't enough duration
using Timestamp = uint64_t;

//
// QueryPool class
//
class QueryPool : public Resource {
 public:
  enum class Type { kTimestamp };
  enum class GetResultMode { kNone, kWait, kWithAvailability };

  explicit QueryPool(const DeviceContext& device_context,
                     std::string_view resource_tracking_string);
  ~QueryPool() override = default;

  // From Resource
  ResourceHandle getResourceHandle() const override = 0;

  // Reset all or a range of pool values
  virtual void reset(std::optional<uint32_t> first_query = std::nullopt,
                     std::optional<uint32_t> query_count = std::nullopt) = 0;

  //
  // Timestamps
  //
  // Get raw Timestamp values
  //
  virtual std::vector<Timestamp> getTimestampResults(
      std::optional<uint32_t> first_query = std::nullopt,
      std::optional<uint32_t> query_count = std::nullopt,
      std::optional<GetResultMode> get_result_mode = std::nullopt) = 0;

  // Convert a Timestamp value to a duration in microseconds
  // On NVidia this is 1 to 1
  virtual uint64_t timestampToMicroseconds(Timestamp timestamp) = 0;
};

std::string to_string(const gfx::QueryPool::Type& type);
std::string to_string(const gfx::QueryPool::GetResultMode& option);

}  // namespace gfx

std::ostream& operator<<(std::ostream& os, const gfx::QueryPool::Type& type);
std::ostream& operator<<(std::ostream& os, const gfx::QueryPool::GetResultMode& option);
