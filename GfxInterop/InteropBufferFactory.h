#pragma once

#include <string_view>

#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxInterop/InteropMappableBuffer.h"
#include "GfxInterop/InteropMappedBuffer.h"

namespace gfx {

enum class InteropType { kHostDevice, kExternalProprietaryApi };

struct InteropBufferCreateInfo : public BufferCreateInfo {
  InteropBufferCreateInfo(
      const InteropType interop_type,
      const BufferType buffer_type,
      const uint64_t size,
      const BufferUsageBits usage =
          BufferUsageBits::kNone)  // NOTE: uses defaults for access_type/freq as those
                                   // will be determined later.
      : BufferCreateInfo{buffer_type, size, usage}, interop_type{interop_type} {}

  InteropType interop_type;
};

struct InteropBufferFactory {
  static std::unique_ptr<InteropMappableBuffer> createInteropMappableBuffer(
      ResourceManager& resource_mgr,
      std::string_view resource_tracking_string,
      const InteropBufferCreateInfo& create_info);

  static void destroyInteropMappableBuffer(
      ResourceManager& resource_mgr,
      std::unique_ptr<InteropMappableBuffer> mappable_buffer);

  /**
   * This is a sink for the InteropMappableBuffer unique_ptr argument. Upon a successful
   * map, the unique_ptr will be destroyed and the new mapped state will be returned. If
   * an error is thrown during the mapping, the unique_ptr will be untouched. The
   * unique_ptr<InteropMappableBuffer> argument is a reference for stronger exception
   * safety.
   */
  [[nodiscard]] static std::unique_ptr<InteropMappedBuffer> mapBuffer(
      std::unique_ptr<InteropMappableBuffer>& mappable_buffer);

  /**
   * This is a sink for the InteropMappedBuffer unique_ptr argument. Upon a successful
   * unmap, the unique_ptr will be destroyed and a restored unmapped state will be
   * returned. If an error is thrown during the mapping, the unique_ptr will be untouched.
   * The unique_ptr<InteropMappedBuffer> argument is a reference for stronger exception
   * safety.
   */
  [[nodiscard]] static std::unique_ptr<InteropMappableBuffer> unmapBuffer(
      std::unique_ptr<InteropMappedBuffer>& mapped_buffer) noexcept;
};

}  // namespace gfx
